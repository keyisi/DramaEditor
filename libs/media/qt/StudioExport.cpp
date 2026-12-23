#include "StudioMedia.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace de::media {
namespace {

QString number(double value) { return QString::number(value, 'f', 9); }

QString diagnostic(QProcess& process, const QString& fallback) {
    const auto message = QString::fromUtf8(process.readAllStandardError()).trimmed();
    return message.isEmpty() ? fallback : fallback + " · " + message.section('\n', 0, 0).left(160);
}

void stop(QProcess& process) {
    if (process.state() == QProcess::NotRunning) return;
    process.kill();
    process.waitForFinished(2500);
}

QSize evenSize(QSize size) {
    return {std::max(2, size.width() / 2 * 2), std::max(2, size.height() / 2 * 2)};
}

class VideoReader {
public:
    ~VideoReader() { stop(process_); }
    QImage read(const MediaTools& tools, const Layer& layer, Rational fps, QSize canvas,
                int frame, const CancelFlag& cancel, QString& error) {
        const int target = layer.sourceFrame(frame);
        if (target == current_ && !last_.isNull()) return last_;
        if (current_ < 0) {
            const QSize natural = layer.asset.size.isEmpty() ? canvas : layer.asset.size;
            size_ = evenSize(natural.scaled(canvas, Qt::KeepAspectRatio));
            current_ = target - 1;
            const auto filters = QString("fps=%1/%2,scale=%3:%4:flags=bicubic,format=bgra")
                .arg(fps.num).arg(fps.den).arg(size_.width()).arg(size_.height());
            process_.start(tools.ffmpeg, {"-hide_banner", "-loglevel", "error", "-nostdin",
                "-ss", number(double(target) * fps.den / fps.num),
                "-protocol_whitelist", "file,pipe", "-threads", "2", "-i", layer.asset.path,
                "-an", "-map", "0:V:0", "-vf", filters, "-frames:v",
                QString::number(layer.sourceIn + layer.sourceFrames - target),
                "-threads", "2", "-f", "rawvideo", "pipe:1"}, QIODevice::ReadOnly);
            if (!process_.waitForStarted(5000)) {
                error = QStringLiteral("无法启动视频解码");
                return {};
            }
        }
        while (current_ < target) {
            QImage decoded(size_, QImage::Format_ARGB32);
            const auto bytes = decoded.sizeInBytes();
            qsizetype read = 0;
            while (read < bytes && !*cancel) {
                const auto n = process_.read(reinterpret_cast<char*>(decoded.bits()) + read, bytes - read);
                if (n > 0) read += n;
                else if (!process_.waitForReadyRead(12000) && process_.bytesAvailable() == 0) {
                    error = diagnostic(process_, QStringLiteral("源视频不足或解码超时") + " · " + layer.name);
                    return {};
                }
            }
            if (*cancel) return {};
            ++current_;
            last_ = std::move(decoded);
        }
        return last_;
    }

private:
    QProcess process_;
    QSize size_;
    int current_{-1};
    QImage last_;
};

void appendAudio(QStringList& args, const Composition& plan, int firstFrame, int endFrame) {
    const auto samples = framesToSamples(firstFrame, endFrame, plan.fps, plan.audioRate);
    QStringList graph;
    QString mix;
    int streams = 0;
    for (const auto& layer : plan.layers) {
        if (!layer.audible()) continue;
        ++streams;
        const int from = std::max(layer.start, firstFrame);
        const int to = std::min(layer.start + layer.length, endFrame);
        const auto start = framesToSamples(firstFrame, from, plan.fps, plan.audioRate);
        const auto count = framesToSamples(layer.start, layer.start + layer.length, plan.fps, plan.audioRate);
        const double duration = layer.length / plan.rate();
        args << "-ss" << number(layer.sourceIn / plan.rate()) << "-t"
             << number(layer.sourceFrames / plan.rate()) << "-protocol_whitelist" << "file,pipe"
             << "-i" << layer.asset.path;
        QStringList filters{"aresample=" + QString::number(plan.audioRate), "aformat=sample_fmts=fltp:channel_layouts=stereo",
                            "asetpts=PTS-STARTPTS"};
        double speed = layer.speed();
        while (speed > 2) { filters << "atempo=2"; speed /= 2; }
        while (speed > 0 && speed < 0.5) { filters << "atempo=0.5"; speed *= 2; }
        if (std::abs(speed - 1.0) > 0.000001) filters << "atempo=" + number(speed);
        filters << "volume=" + number(layer.settings.value("gain").toDouble()) + "dB";
        filters << QString("apad=whole_len=%1").arg(count) << QString("atrim=end_sample=%1").arg(count);
        const auto in = std::min(duration, layer.settings.value("fadeIn").toDouble());
        const auto out = std::min(duration, layer.settings.value("fadeOut").toDouble());
        if (in > 0) filters << "afade=t=in:st=0:d=" + number(in);
        if (out > 0) filters << "afade=t=out:st=" + number(duration - out) + ":d=" + number(out);
        // Apply the envelope and retiming in the original clip's clock. A range
        // export must not restart the fade at the in point or shift a late cue.
        if (from > layer.start || to < layer.start + layer.length) {
            filters << QString("atrim=start_sample=%1:end_sample=%2")
                .arg(framesToSamples(layer.start, from, plan.fps, plan.audioRate))
                .arg(framesToSamples(layer.start, to, plan.fps, plan.audioRate))
                    << "asetpts=PTS-STARTPTS";
        }
        if (start) filters << QString("adelay=%1S:all=1").arg(start);
        const auto label = QString("[a%1]").arg(streams);
        graph << QString("[%1:a:0]").arg(streams) + filters.join(',') + label;
        mix += label;
    }
    if (streams == 0) {
        graph << QString("anullsrc=r=%1:cl=stereo,atrim=end_sample=%2[audio]").arg(plan.audioRate).arg(samples);
    } else {
        graph << mix + QString("amix=inputs=%1:normalize=0:duration=longest,apad=whole_len=%2,atrim=end_sample=%2[audio]")
                             .arg(streams).arg(samples);
    }
    args << "-filter_complex" << graph.join(';') << "-map" << "0:v:0" << "-map" << "[audio]";
}

bool waitForTool(QProcess& process, const CancelFlag& cancel, int timeout) {
    QElapsedTimer elapsed;
    elapsed.start();
    if (!process.waitForStarted(5000)) return false;
    while (process.state() != QProcess::NotRunning) {
        if ((cancel && *cancel) || elapsed.elapsed() >= timeout) {
            stop(process);
            return false;
        }
        process.waitForFinished(80);
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

bool verifyMp4(const MediaTools& tools, const QString& path, const QSize& size, int frames,
               const CancelFlag& cancel = {}, bool expectAudio = true, const Composition* expected = nullptr) {
    QProcess probe;
    probe.start(tools.ffprobe, {"-v", "error", "-show_entries",
        "stream=width,height,nb_frames,codec_name,field_order,sample_aspect_ratio,avg_frame_rate,sample_rate", "-of", "json", path}, QIODevice::ReadOnly);
    if (!waitForTool(probe, cancel, 15000)) return false;
    const auto json = QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
    const auto streams = json.value("streams").toVariant().toList();
    if (streams.size() != (expectAudio ? 2 : 1)) return false;
    if (expectAudio && streams.back().toMap().value("codec_name").toString() != "aac") return false;
    const auto stream = streams.front().toMap();
    if (expected) {
        const auto sar = expected->pixelAspect;
        const auto rate = expected->fps;
        const auto order = expected->fieldOrder == "tff" ? "tt" : expected->fieldOrder == "bff" ? "bb" : "progressive";
        if (streams.back().toMap().value("sample_rate").toInt() != expected->audioRate ||
            stream.value("sample_aspect_ratio") != QString("%1:%2").arg(sar.num).arg(sar.den) ||
            stream.value("field_order") != order ||
            stream.value("avg_frame_rate") != QString("%1/%2").arg(rate.num).arg(rate.den)) return false;
    }
    return stream.value("width").toInt() == size.width() && stream.value("height").toInt() == size.height() &&
           stream.value("nb_frames").toInt() == frames && stream.value("codec_name").toString() == "h264";
}

QString checkSource(const Asset& asset, const QString& name) {
    const QFileInfo file(asset.path);
    if (!file.exists() || !file.isFile()) return QStringLiteral("素材离线 · ") + name;
    if ((asset.bytes >= 0 && file.size() != asset.bytes) ||
        (asset.modified >= 0 && file.lastModified().toMSecsSinceEpoch() != asset.modified))
        return QStringLiteral("素材已经变化，请重新导入 · ") + name;
    return {};
}

QString checkSources(const Composition& plan) {
    for (const auto& layer : plan.layers) {
        if (!layer.visual() && !layer.audible()) continue;
        if (const auto error = checkSource(layer.asset, layer.name); !error.isEmpty()) return error;
    }
    return {};
}

} // namespace

QString reverseClip(const MediaTools& tools, const Asset& asset, int first, int count,
                    Rational fps, const QString& output, const CancelFlag& cancel, const Progress& progress) {
    const QString cancelled = QStringLiteral("已取消倒放");
    if (cancel && *cancel) return cancelled;
    if (asset.kind != "video" || asset.size.isEmpty() || !isPositive(fps) ||
        first < 0 || count <= 0 || asset.frames > kMaxTimelineFrames || qint64(first) + count > asset.frames)
        return QStringLiteral("倒放选段无效或超出视频范围");
    const QFileInfo destination(output);
    if (!destination.isAbsolute() || destination.suffix().toLower() != "mp4" || destination.exists())
        return QStringLiteral("请选择尚未存在的 MP4 文件");
    if (const auto error = checkSource(asset, asset.name); !error.isEmpty()) return error;
    QTemporaryDir temporary(destination.dir().filePath(".drama-reverse-XXXXXX"));
    if (!temporary.isValid()) return QStringLiteral("目标文件夹不可写");
    QFile list(temporary.filePath("parts.ffconcat"));
    if (!list.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return QStringLiteral("无法创建倒放清单");
    auto run = [&](const QStringList& options, int timeout) -> QString {
        if (cancel && *cancel) return cancelled;
        QProcess process;
        process.setStandardOutputFile(QProcess::nullDevice());
        QStringList args{"-v", "error", "-xerror", "-nostdin", "-n", "-protocol_whitelist", "file"};
        process.start(tools.ffmpeg, args + options, QIODevice::ReadOnly);
        if (waitForTool(process, cancel, timeout)) return {};
        return cancel && *cancel ? cancelled : diagnostic(process, QStringLiteral("倒放处理失败或超时"));
    };

    // Both reverse filters buffer their entire input. Limit decoded video to
    // about 192 MiB per part and keep audio in PCM until the final AAC encode.
    const auto width = asset.size.width(), height = asset.size.height();
    if (width > 8192 || height > 8192) return QStringLiteral("画幅超出编码上限");
    const bool odd = width % 2 || height % 2;
    const int bytes = width * height * 3 / (odd ? 1 : 2);
    const int chunk = std::clamp(192 * 1024 * 1024 / bytes, 1, 240);
    const QString rate = QString("%1/%2").arg(fps.num).arg(fps.den);
    const int end = first + count;
    for (int to = end; to > first;) {
        const int from = std::max(first, to - chunk);
        // Seek early and preserve absolute timestamps so each part samples
        // the same project grid even when source and project rates differ.
        const auto seek = std::max<qint64>(0, frameToSample(from, fps, 1) - 1);
        const auto video = QString("fps=%1:round=up,trim=start_pts=%2:end_pts=%3,"
                                   "setpts=PTS-STARTPTS,format=%4,reverse")
            .arg(rate).arg(from).arg(to).arg(odd ? "yuv444p" : "yuv420p");
        QStringList args{"-copyts", "-start_at_zero", "-ss", QString::number(seek),
                         "-threads", "2", "-i", asset.path, "-map", "0:V:0", "-vf", video,
                         "-c:v", "libx264", "-threads:v", "4", "-preset", "veryfast", "-crf", "18",
                         "-r", rate, "-fps_mode", "cfr", "-bf", "0",
                         "-video_track_timescale", QString::number(fps.num)};
        if (asset.audio) {
            const auto base = seek * 48000;
            // first_pts uses the input sample rate. Normalize it before
            // aligning the stream with the 48 kHz project clock.
            const auto audio = QString("aresample=48000,aresample=48000:async=1:first_pts=%1,apad=whole_len=%3,"
                                       "atrim=start_sample=%2:end_sample=%3,areverse,asetpts=N/SR/TB")
                .arg(base).arg(frameToSample(from, fps, 48000) - base)
                .arg(frameToSample(to, fps, 48000) - base);
            args << "-map" << "0:a:0" << "-af" << audio << "-ac" << "2" << "-c:a" << "pcm_s16le";
        }
        const QString part = QString("%1.mov").arg(from);
        args << temporary.filePath(part);
        if (const auto error = run(args, 120000); !error.isEmpty()) return error;
        // ffconcat uses microseconds. Difference absolute boundaries to avoid
        // accumulating a rounding error for each new part.
        const auto duration = framesToSamples(end - to, end - from, fps, 1000000);
        const auto entry = QString("file %1\nduration %2us\n").arg(part).arg(duration).toLatin1();
        if (list.write(entry) != entry.size()) return QStringLiteral("无法写入倒放清单");
        to = from;
        if (progress) progress((end - to) * 90 / count);
    }
    if (!list.flush()) return QStringLiteral("无法写入倒放清单");
    list.close();
    const QString staged = temporary.filePath("reverse.mp4");
    QStringList join{"-f", "concat", "-safe", "1", "-i", list.fileName(), "-map", "0:v:0", "-c:v", "copy"};
    if (asset.audio)
        join << "-map" << "0:a:0" << "-af" << "asetpts=N/SR/TB" << "-c:a" << "aac" << "-b:a" << "192k";
    join << "-movflags" << "+faststart" << staged;
    if (const auto error = run(join, 120000 + count * 5); !error.isEmpty()) return error;
    if (progress) progress(99);
    if (!verifyMp4(tools, staged, asset.size, count, cancel, asset.audio))
        return cancel && *cancel ? cancelled : QStringLiteral("倒放帧数、分辨率或音视频轨道校验失败");
    if (const auto error = checkSource(asset, asset.name); !error.isEmpty()) return error;
    if (cancel && *cancel) return cancelled;
    if (!QFile::rename(staged, output)) return QStringLiteral("目标已存在或文件无法写入");
    if (progress) progress(100);
    return {};
}

QString writeMp4(const Composition& original, const MediaTools& tools, const QString& output,
                 int shortSide, int quality, const CancelFlag& cancel, const Progress& progress,
                 int firstFrame, int endFrame) {
    Composition plan = original;
    const QFileInfo destination(output);
    if (plan.frames <= 0 || plan.size.isEmpty() || !isPositive(plan.fps)) return QStringLiteral("时间线为空");
    if (endFrame == -1) endFrame = plan.frames;
    if (firstFrame < 0 || firstFrame >= endFrame || endFrame > plan.frames)
        return QStringLiteral("导出选段超出时间线范围");
    const auto outputFrames = endFrame - firstFrame;
    plan.layers.removeIf([=](const Layer& layer) {
        return layer.start >= endFrame || layer.start + layer.length <= firstFrame;
    });
    if (!destination.isAbsolute() || destination.suffix().toLower() != "mp4" || destination.exists())
        return QStringLiteral("请选择尚未存在的 MP4 文件");
    if (const auto error = checkSources(plan); !error.isEmpty()) return error;
    QTemporaryDir temporary(destination.dir().filePath(".drama-render-XXXXXX"));
    if (!temporary.isValid()) return QStringLiteral("目标文件夹不可写");
    const QString staged = temporary.filePath("render.mp4");
    const bool interlaced = plan.fieldOrder != "progressive";
    QSize size = plan.size;
    if (shortSide != 0) {
        shortSide = std::clamp(shortSide, 120, 2160);
        size = evenSize(size.scaled(shortSide, shortSide, Qt::KeepAspectRatioByExpanding));
    }
    if (interlaced && size.height() % 4)
        return QStringLiteral("隔行输出高度需要是 4 的倍数，请选择项目原尺寸或其他分辨率");
    if (size.width() > 8192 || size.height() > 8192) return QStringLiteral("画幅超出编码上限");
    QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin", "-n", "-f", "rawvideo",
        "-pixel_format", "bgra", "-video_size", QString("%1x%2").arg(size.width()).arg(size.height()),
        "-framerate", QString("%1/%2").arg(plan.fps.num).arg(plan.fps.den), "-i", "pipe:0"};
    appendAudio(args, plan, firstFrame, endFrame);
    QStringList filters;
    if (interlaced) {
        filters << "scale=iw:ih:interl=1" << "format=yuv420p" << "setfield=" + plan.fieldOrder;
        args << "-flags" << "+ilme+ildct" << "-x264-params" << plan.fieldOrder + "=1";
    }
    filters << QString("setsar=%1/%2").arg(plan.pixelAspect.num).arg(plan.pixelAspect.den);
    args << "-vf" << filters.join(',');
    args << "-c:v" << "libx264" << "-threads" << "6" << "-preset" << "veryfast" << "-crf"
         << QString::number(std::clamp(quality, 15, 30)) << "-pix_fmt" << "yuv420p" << "-c:a" << "aac"
         << "-b:a" << "192k" << "-ar" << QString::number(plan.audioRate) << "-movflags" << "+faststart" << staged;
    if (args.join(' ').size() > 31000) return QStringLiteral("音频条目过多，请分段导出");
    QProcess encoder;
    encoder.setStandardOutputFile(QProcess::nullDevice());
    encoder.start(tools.ffmpeg, args);
    if (!encoder.waitForStarted(5000)) return QStringLiteral("无法启动 FFmpeg，请检查工具设置");
    FrameComposer composer;
    QHash<QString, QImage> stills;
    std::map<QString, VideoReader> readers;
    QString error;
    int percent = -1;
    // Sample two distinct instants for each interlaced frame. The audio mix
    // and encoder stay on the original frame grid, including range exports.
    if (interlaced) {
        plan.fps.num *= 2;
        plan.frames *= 2;
        for (auto& layer : plan.layers) {
            layer.start *= 2;
            layer.length *= 2;
            layer.sourceIn *= 2;
            layer.sourceFrames *= 2;
        }
    }
    auto source = [&](const Layer& layer, int frame) -> QImage {
        if (layer.kind == "image") {
            if (stills.size() > 5 && !stills.contains(layer.asset.key)) stills.clear();
            auto& image = stills[layer.asset.key];
            if (image.isNull()) image = readStill(layer.asset.path, size);
            if (image.isNull()) error = QStringLiteral("无法解码图片 · ") + layer.name;
            return image;
        }
        return readers[layer.id].read(tools, layer, plan.fps, size, frame, cancel, error);
    };
    for (int frame = firstFrame; frame < endFrame && !*cancel; ++frame) {
        const int tick = interlaced ? frame * 2 : frame;
        auto image = composer.render(plan, size, tick, source);
        if (interlaced && !image.isNull() && error.isEmpty() && !*cancel) {
            const auto second = composer.render(plan, size, tick + 1, source);
            if (second.isNull()) { error = QStringLiteral("无法生成第二场"); break; }
            if (second.cacheKey() != image.cacheKey()) {
                const int parity = plan.fieldOrder == "tff" ? 1 : 0;
                for (int y = parity; y < size.height(); y += 2)
                    std::memcpy(image.scanLine(y), second.constScanLine(y), size.width() * 4);
            }
        }
        if (!error.isEmpty() || *cancel) break;
        const auto bytes = image.sizeInBytes();
        if (image.isNull() || encoder.write(reinterpret_cast<const char*>(image.constBits()), bytes) != bytes) {
            error = diagnostic(encoder, QStringLiteral("无法写入编码器"));
            break;
        }
        while (encoder.bytesToWrite() > bytes && !*cancel) {
            if (!encoder.waitForBytesWritten(15000)) {
                error = diagnostic(encoder, QStringLiteral("视频编码超时"));
                break;
            }
        }
        if (!error.isEmpty()) break;
        for (const auto& layer : plan.layers) {
            if (layer.kind == "video" && layer.start + layer.length == (frame + 1) * (interlaced ? 2 : 1)) readers.erase(layer.id);
        }
        const int next = (frame - firstFrame + 1) * 98 / outputFrames;
        if (next != percent) { progress(next); percent = next; }
    }
    if (*cancel || !error.isEmpty()) {
        stop(encoder);
        return *cancel ? QStringLiteral("已取消导出") : error;
    }
    encoder.closeWriteChannel();
    if (!encoder.waitForFinished(60000) || encoder.exitStatus() != QProcess::NormalExit || encoder.exitCode()) {
        stop(encoder);
        return diagnostic(encoder, QStringLiteral("编码失败"));
    }
    progress(99);
    if (!verifyMp4(tools, staged, size, outputFrames, cancel, true, &original))
        return QStringLiteral("导出校验失败，请检查帧率、尺寸、场序、像素比例和音频采样率");
    if (const auto changed = checkSources(plan); !changed.isEmpty()) return changed;
    if (*cancel) return QStringLiteral("已取消导出");
    if (!QFile::rename(staged, output)) return QStringLiteral("目标已存在或文件无法写入");
    progress(100);
    return {};
}

} // namespace de::media
