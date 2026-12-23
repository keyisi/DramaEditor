#include "StudioMedia.h"

#include "drama/Uuid.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace de::media {
namespace {

QByteArray runTool(const QString& executable, const QStringList& args, const CancelFlag& cancel,
                   int timeout = 30000) {
    if (executable.isEmpty() || (cancel && *cancel)) return {};
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(executable, args, QIODevice::ReadOnly);
    if (!process.waitForStarted(5000)) return {};
    QElapsedTimer clock;
    clock.start();
    while (!process.waitForFinished(80) && process.state() != QProcess::NotRunning) {
        if ((cancel && *cancel) || clock.elapsed() > timeout || process.bytesAvailable() > 32 * 1024 * 1024) {
            process.kill();
            process.waitForFinished(2000);
            return {};
        }
    }
    if (process.exitCode() || process.exitStatus() != QProcess::NormalExit) return {};
    return process.readAllStandardOutput();
}

QVariantList analyzePeaks(const MediaTools& tools, const QString& source, double duration,
                          const CancelFlag& cancel) {
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    constexpr int rate = 4000;
    const int count = std::clamp(qRound(duration * 26), 96, 4096);
    const auto bucket = std::max<qint64>(1, qCeil(duration * rate / count));
    QList<int> peaks(count, 0);
    process.start(tools.ffmpeg, {"-v", "error", "-nostdin", "-protocol_whitelist", "file,pipe",
                  "-i", source, "-map", "0:a:0", "-ac", "1", "-ar", QString::number(rate),
                  "-f", "s16le", "pipe:1"}, QIODevice::ReadOnly);
    if (!process.waitForStarted(4000)) return {};
    QElapsedTimer clock;
    clock.start();
    QByteArray pcm;
    qint64 sample = 0;
    while (process.state() != QProcess::NotRunning || process.bytesAvailable() > 0) {
        if (*cancel || clock.elapsed() > 120000) {
            process.kill();
            process.waitForFinished(1500);
            return {};
        }
        process.waitForReadyRead(75);
        pcm += process.readAllStandardOutput();
        const auto bytes = pcm.size() - pcm.size() % 2;
        for (qsizetype i = 0; i < bytes; i += 2, ++sample) {
            const auto pos = std::min<qint64>(sample / bucket, count - 1);
            const int value = std::abs(static_cast<int>(qFromLittleEndian<qint16>(pcm.constData() + i)));
            peaks[pos] = std::max(peaks[pos], value);
        }
        pcm.remove(0, bytes);
    }
    if (process.exitCode() || sample == 0) return {};
    const int maxValue = std::max(1, *std::max_element(peaks.cbegin(), peaks.cend()));
    QVariantList normalized;
    normalized.reserve(count);
    for (const int peak : std::as_const(peaks)) normalized.append(std::sqrt(double(peak) / maxValue));
    return normalized;
}

bool probeAv(Asset& asset, const MediaTools& tools, Rational fps, const CancelFlag& cancel,
             QString& error) {
    const auto result = runTool(tools.ffprobe, {"-v", "error", "-protocol_whitelist", "file,pipe",
        "-show_entries", "format=duration:stream=codec_type,width,height,duration,color_transfer:stream_disposition=attached_pic:stream_side_data=rotation",
        "-of", "json", asset.path}, cancel);
    const auto doc = QJsonDocument::fromJson(result).object();
    double duration = doc.value("format").toObject().value("duration").toString().toDouble();
    bool video = false;
    double pictureDuration = 0;
    for (const auto& stream : doc.value("streams").toArray()) {
        const auto s = stream.toObject();
        if (s.value("codec_type").toString() == "audio") asset.audio = true;
        if (video || s.value("codec_type").toString() != "video" ||
            s.value("disposition").toObject().value("attached_pic").toInt()) continue;
        if (s.value("color_transfer") == "smpte2084" || s.value("color_transfer") == "arib-std-b67") {
            error = QStringLiteral("请先将 HDR 素材转换为 SDR");
            return false;
        }
        asset.size = {s.value("width").toInt(), s.value("height").toInt()};
        for (const auto& side : s.value("side_data_list").toArray()) {
            if (side.toObject().value("rotation").toInt() % 180 != 0) asset.size.transpose();
        }
        pictureDuration = s.value("duration").toString().toDouble();
        video = asset.size.isValid() && !asset.size.isEmpty();
    }
    if (pictureDuration > 0) duration = pictureDuration;
    if ((!video && !asset.audio) || !std::isfinite(duration) || duration <= 0 || duration > 43200) {
        error = QStringLiteral("没有可读取的音视频，或时长超出范围");
        return false;
    }
    asset.kind = video ? "video" : "audio";
    // The ffprobe decimal representation of exact frame boundaries may be
    // truncated by 0.5 microseconds. Resolve it once on the project frame grid.
    asset.frames = std::max(1, int(std::floor((duration + 0.00000051) * fps.num / fps.den)));
    return asset.frames <= kMaxTimelineFrames;
}

} // namespace

QString cacheKey(const Asset& asset) {
    const auto key = asset.path.toUtf8() + '\0' + QByteArray::number(asset.bytes) + '\0'
                   + QByteArray::number(asset.modified);
    return QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex().left(24));
}

QVariantList loadPeaks(const QString& path) {
    QFile data(path);
    if (!data.open(QIODevice::ReadOnly) || data.size() > 1024 * 1024) return {};
    return QJsonDocument::fromJson(data.readAll()).array().toVariantList();
}

QImage readStill(const QString& path, QSize target) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const auto original = reader.size();
    if (original.isValid() && target.isValid() && original.width() > target.width() * 2 &&
        original.height() > target.height() * 2) {
        reader.setScaledSize(original.scaled(target * 2, Qt::KeepAspectRatioByExpanding));
    }
    return reader.read();
}

QImage decodeStill(const MediaTools& tools, const QString& path, double time, int width,
                   const CancelFlag& cancel) {
    // Bound both dimensions of thumbnail requests, including portrait and panoramic clips.
    const QString scale = width <= 384
        ? QString("scale=%1:%1:force_original_aspect_ratio=decrease").arg(width)
        : QString("scale=%1:-2").arg(width);
    const auto data = runTool(tools.ffmpeg,
        {"-v", "error", "-nostdin", "-ss", QString::number(time, 'f', 7), "-protocol_whitelist", "file,pipe",
         "-threads", width <= 384 ? "1" : "0", "-i", path, "-map", "0:V:0", "-frames:v", "1",
         "-filter_threads", "1", "-vf", scale, "-c:v", "png", "-threads", "1",
         "-f", "image2pipe", "pipe:1"}, cancel, 12000);
    return QImage::fromData(data, "PNG");
}

ImportBatch inspectMedia(const MediaTools& tools, const QStringList& paths, const QString& cache,
                         Rational fps, const CancelFlag& cancel, const Progress& progress) {
    ImportBatch result;
    QDir().mkpath(cache);
    int index = 0;
    for (const auto& path : paths) {
        if (*cancel) break;
        progress(int(index++ * 100 / paths.size()));
        const QFileInfo file(path);
        Asset asset;
        asset.name = file.fileName();
        asset.key = QString::fromStdString(Uuid::generate().str());
        asset.path = file.canonicalFilePath();
        asset.modified = file.lastModified().toMSecsSinceEpoch();
        asset.bytes = file.size();
        const auto fail = [&](const QString& message) { result.failures.append(asset.name + " · " + message); };
        if (asset.path.isEmpty() || !file.isFile() || asset.bytes < 1) {
            fail(QStringLiteral("文件不可用"));
            continue;
        }
        const auto key = QDir(cache).filePath(cacheKey(asset));
        const auto suffix = file.suffix().toLower();
        static const QStringList photos = {"jpg", "jpeg", "png", "bmp", "webp", "tif", "tiff"};
        if (photos.contains(suffix)) {
            const auto photo = readStill(asset.path, QSize(384, 216));
            if (photo.isNull()) {
                fail(QStringLiteral("无法解码图片"));
                continue;
            }
            asset.kind = "image";
            asset.size = QImageReader(asset.path).size();
            asset.frames = qRound(5.0 * fps.num / fps.den);
            asset.thumbnail = asset.path;
        } else {
            QString error;
            if (!probeAv(asset, tools, fps, cancel, error)) {
                fail(error.isEmpty() ? QStringLiteral("媒体探测失败") : error);
                continue;
            }
            if (asset.kind == "video") {
                asset.thumbnail = key + ".jpg";
                if (!QFileInfo::exists(asset.thumbnail)) {
                    const auto picture = decodeStill(tools, asset.path, 0, 360, cancel);
                    if (picture.isNull() || !picture.save(asset.thumbnail, "JPEG", 88)) {
                        fail(QStringLiteral("无法提取画面"));
                        continue;
                    }
                }
            }
            if (asset.audio) {
                asset.peaks = loadPeaks(key + ".json");
                if (asset.peaks.isEmpty()) {
                    asset.peaks = analyzePeaks(tools, asset.path, double(asset.frames) * fps.den / fps.num, cancel);
                    QSaveFile peaksFile(key + ".json");
                    if (!asset.peaks.isEmpty() && peaksFile.open(QIODevice::WriteOnly)) {
                        peaksFile.write(QJsonDocument(QJsonArray::fromVariantList(asset.peaks)).toJson(QJsonDocument::Compact));
                        peaksFile.commit();
                    }
                }
            }
        }
        const QFileInfo after(asset.path);
        if (asset.bytes != after.size() || asset.modified != after.lastModified().toMSecsSinceEpoch()) {
            fail(QStringLiteral("导入中素材发生变化"));
            continue;
        }
        result.assets.append(std::move(asset));
    }
    return result;
}

} // namespace de::media
