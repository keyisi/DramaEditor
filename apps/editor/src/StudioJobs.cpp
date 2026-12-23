#include "StudioModel.h"

#include <QBuffer>
#include <QDir>
#include <QDesktopServices>
#include <QFileInfo>
#include <QPointer>
#include <QSaveFile>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QSet>
#include <QTemporaryFile>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <utility>

using namespace studio;

namespace {

const QStringList extensions{"*.mp4", "*.mov", "*.mkv", "*.avi", "*.webm", "*.m4v", "*.mpg", "*.mpeg",
                             "*.ts", "*.m2ts", "*.flv", "*.mxf", "*.3gp",
                             "*.wmv", "*.mts", "*.wav", "*.m4a", "*.mp3", "*.aac", "*.flac", "*.ogg",
                             "*.opus", "*.jpg", "*.jpeg", "*.png", "*.webp", "*.bmp", "*.tif", "*.tiff"};

// Keep Qt Quick's list<url> typed through the picker, preview and drop entry points.
QStringList localSources(const QList<QUrl>& urls, QStringList& failures) {
    QStringList result;
    QSet<QString> seen;
    const auto collect = [&](const QFileInfo& file) {
        if (!file.isFile() || !file.isReadable()) {
            failures.append(QStringLiteral("文件不存在或无权读取 · ") + file.fileName());
            return;
        }
        if (!QDir::match(extensions, file.fileName())) {
            failures.append(QStringLiteral("暂不支持此文件类型 · ") + file.fileName());
            return;
        }
        const auto path = file.canonicalFilePath();
        if (path.isEmpty()) {
            failures.append(QStringLiteral("无法解析文件路径 · ") + file.fileName());
        } else if (!seen.contains(path)) {
            seen.insert(path);
            result.append(path);
        }
    };
    for (const auto& url : urls) {
        if (!url.isLocalFile() || url.toLocalFile().isEmpty()) {
            failures.append(QStringLiteral("请先将素材保存到本地，再选择文件导入"));
            continue;
        }
        const auto file = QFileInfo(url.toLocalFile());
        if (file.isDir()) {
            const auto files = QDir(file.filePath()).entryInfoList(extensions, QDir::Files | QDir::Readable,
                                                                   QDir::Name | QDir::IgnoreCase);
            if (files.isEmpty()) failures.append(QStringLiteral("此目录下没有可读取的媒体文件 · ") + file.fileName());
            for (const auto& candidate : files) collect(candidate);
        } else collect(file);
    }
    return result;
}

bool publish(const QString& path, const QByteArray& bytes) {
    if (path.isEmpty() || bytes.isEmpty() || QFileInfo::exists(path)) return false;
    QTemporaryFile temporary(QFileInfo(path).dir().filePath(".drama-output-XXXXXX"));
    if (!temporary.open() || temporary.write(bytes) != bytes.size() || !temporary.flush()) return false;
    temporary.close();
    if (!temporary.rename(path)) return false;
    temporary.setAutoRemove(false);
    return true;
}

QString subtitleTime(qint64 frame, de::Rational fps) {
    const auto ms = de::secondsToMsFloor(de::frameToSeconds(frame, fps));
    return QString("%1:%2:%3,%4").arg(ms / 3600000, 2, 10, QChar('0')).arg(ms / 60000 % 60, 2, 10, QChar('0'))
        .arg(ms / 1000 % 60, 2, 10, QChar('0')).arg(ms % 1000, 3, 10, QChar('0'));
}

} // namespace

QStringList StudioModel::mediaFilters() const {
    return {QStringLiteral("媒体文件 (%1)").arg(extensions.join(' ')), QStringLiteral("所有文件 (*)")};
}

de::media::Progress StudioModel::beginJob(const QString& name) {
    player_.pause();
    cancel_ = std::make_shared<std::atomic_bool>(false);
    job_ = name;
    progress_ = 0;
    emit jobChanged();
    return [this, flag = cancel_](int value) {
        QMetaObject::invokeMethod(this, [this, flag, value] {
            if (flag != cancel_ || !busy()) return;
            progress_ = value;
            emit jobChanged();
        }, Qt::QueuedConnection);
    };
}

void StudioModel::endJob() {
    job_.clear();
    progress_ = 0;
    cancel_.reset();
    emit jobChanged();
}

void StudioModel::cancelJob() {
    if (!cancel_) return;
    *cancel_ = true;
    job_ = QStringLiteral("正在取消");
    emit jobChanged();
}

void StudioModel::deriveVideo(bool reverse) {
    const auto item = editable(selectedId());
    if (!item) return;
    const auto* asset = document_.asset(key(item->media.assetId));
    if (!asset || asset->kind != "video" || item->lane == de::Lane::Music) {
        notify(QStringLiteral("请选中视频片段"));
        return;
    }
    if (!reverse && (frame() < item->start || frame() >= item->start + item->length)) {
        notify(QStringLiteral("请把播放头放到要定格的视频内"));
        return;
    }
    if (tools_.ffmpeg.isEmpty() || tools_.ffprobe.isEmpty()) {
        notify(QStringLiteral("请先在设置中指定媒体工具"));
        return;
    }
    const QDir project(projectPath());
    if (projectPath().isEmpty() || !project.mkpath("media")) {
        notify(QStringLiteral("无法写入项目媒体目录"));
        return;
    }
    if (reverse && !prepareCache()) return;
    backToProject();
    derivedClip_ = selectedId();
    derivedFrame_ = frame();
    reversing_ = reverse;
    const int first = int(item->media.sourceIn);
    const int count = int(item->media.sourceLength);
    const int target = reverse ? first : first + int(de::mulDivFloor(derivedFrame_ - item->start, count, item->length));
    const auto path = project.filePath("media/" + key(de::Uuid::generate()) + (reverse ? ".mp4" : ".png"));
    auto progress = beginJob(reverse ? QStringLiteral("正在倒放视频和原声") : QStringLiteral("正在提取定格画面"));
    derived_.setFuture(QtConcurrent::run([tools = tools_, source = *asset, rate = document_.state.profile.fps,
                                         flag = cancel_, progress, reverse, first, count, target, path,
                                         cache = cacheDirectory()] {
        using namespace de::media;
        ImportBatch batch;
        const auto unchanged = [&] {
            const QFileInfo file(source.path);
            return file.isFile() && (source.bytes < 0 || file.size() == source.bytes) &&
                   (source.modified < 0 || file.lastModified().toMSecsSinceEpoch() == source.modified);
        };
        if (!unchanged()) {
            batch.failures << QStringLiteral("原片已移动或发生变化，请重新链接");
            return batch;
        }
        if (reverse) {
            auto error = de::media::reverseClip(tools, source, first, count, rate, path, flag,
                                                [progress](int p) { progress(p * 9 / 10); });
            if (!error.isEmpty()) { batch.failures << error; return batch; }
        } else {
            const auto image = decodeStill(tools, source.path, double(target) * rate.den / rate.num,
                                           std::clamp(source.size.width(), 2, 8192), flag);
            QByteArray data;
            QBuffer buffer(&data);
            if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG") ||
                !unchanged() || *flag || !publish(path, data)) {
                batch.failures << QStringLiteral("定格失败，请检查源视频和可用磁盘空间");
                return batch;
            }
            progress(90);
        }
        batch = inspectMedia(tools, {path}, cache, rate, flag, [progress](int p) { progress(90 + p / 10); });
        if (*flag || batch.assets.size() != 1) {
            QFile::remove(path);
            batch.assets.clear();
        } else {
            auto& generated = batch.assets.front();
            generated.frames = reverse ? count : qRound(3 * de::toDouble(rate));
            generated.name = (reverse ? QStringLiteral("倒放 · ") : QStringLiteral("定格 · ")) + source.name.left(120);
            generated.group = "local";
            // Show these reusable, project-owned files in the local bin.
            generated.internal = false;
        }
        return batch;
    }));
}

void StudioModel::finishDerived() {
    const auto batch = derived_.result();
    const bool cancelled = cancel_->load();
    endJob();
    if (batch.assets.isEmpty()) {
        notify(cancelled ? QStringLiteral("操作已取消") : batch.failures.value(0, QStringLiteral("生成素材失败")));
        return;
    }
    const auto& asset = batch.assets.front();
    const auto item = document_.clip(derivedClip_);
    if (!item || cancelled) {
        QFile::remove(asset.path);
        notify(QStringLiteral("操作已取消"));
        return;
    }
    auto next = document_;
    de::Uuid tail;
    const de::ClipMedia media{uuid(asset.key), 0, 0, asset.frames};
    auto changed = reversing_
        ? de::SequenceEdit::replaceWindow(next.state, *item, media, asset.name.toStdString())
        : de::SequenceEdit::freeze(next.state, *item, derivedFrame_, media, asset.name.toStdString(), tail);
    if (!accept(changed)) { QFile::remove(asset.path); return; }
    next.assets.append(asset);
    next.selected = key(changed.value());
    next.cursor = derivedFrame_;
    if (!reversing_) {
        const auto row = document_.rowFor(*item);
        next.rows.insert(next.selected, row);
        next.rows.insert(key(tail), row);
        auto settings = next.settings.value(derivedClip_);
        if (!settings.isEmpty()) next.settings[key(tail)] = settings;
        for (const auto& field : {"animation", "transition", "fadeIn", "fadeOut", "linkedFrom"})
            settings.remove(field);
        next.settings[next.selected] = settings;
    }
    if (!commit(std::move(next), reversing_ ? "reverse" : "freeze")) {
        QFile::remove(asset.path);
        return;
    }
    refreshPerformance();
    notify(reversing_ ? QStringLiteral("已倒放所选视频，原文件已保留")
                      : QStringLiteral("已插入 3 秒定格，拖动边缘可改变时长"));
}

void StudioModel::importFiles(const QList<QUrl>& urls, const QString& group, const QString& bin) {
    beginImport(urls, group, {}, -1, {}, bin);
}

void StudioModel::importFolder(const QUrl& folder, const QString& group, const QString& bin) {
    beginImport({folder}, group, {}, -1, {}, bin);
}

void StudioModel::dropFiles(const QList<QUrl>& urls, const QString& track, int frame) {
    if (busy() || !document_.tracks.contains(track)) return;
    if (document_.locked(track)) { notify(QStringLiteral("目标轨道已锁定")); return; }
    selectTrack(track);
    if (std::any_of(urls.cbegin(), urls.cend(), [](const auto& url) {
        return url.toLocalFile().endsWith(".srt", Qt::CaseInsensitive);
    })) {
        if (urls.size() == 1) importSubtitles(urls.first());
        else notify(QStringLiteral("请一次拖入一个 UTF-8 SRT 字幕文件"));
        return;
    }
    beginImport(urls, "local", track, frame);
}

void StudioModel::revealAsset(const QString& id) {
    const auto* asset = document_.asset(id);
    if (!asset) return;
    const auto directory = QFileInfo(asset->path).absolutePath();
    if (!QDir(directory).exists() || !QDesktopServices::openUrl(QUrl::fromLocalFile(directory)))
        notify(QStringLiteral("找不到素材所在目录，请重新链接"));
}

bool StudioModel::editBin(const QString& previous, const QString& name) {
    if (busy()) return false;
    const auto label = name.trimmed();
    const auto index = document_.bins.indexOf(previous);
    const bool create = previous.isEmpty();
    const bool remove = !create && name.isEmpty();
    if (!create && index < 0) { notify(QStringLiteral("该素材文件夹已不存在")); return false; }
    if (!remove && !validLabel(label)) { notify(QStringLiteral("文件夹名称应为 1 至 48 个字符")); return false; }
    if (create && document_.bins.size() >= 512) { notify(QStringLiteral("当前项目文件夹数量已达上限")); return false; }
    if (previous == label) return true;
    auto next = document_;
    if (!create) next.bins.removeAt(index);
    if (!remove) {
        if (next.bins.contains(label, Qt::CaseInsensitive)) {
            notify(QStringLiteral("已存在同名素材文件夹"));
            return false;
        }
        next.bins.insert(create ? next.bins.size() : index, label);
    }
    if (!create) {
        for (auto it = next.notes.begin(); it != next.notes.end(); ++it)
            if (it->bin == previous) it->bin = label;
    }
    if (!commit(std::move(next), "bin")) return false;
    if (remove) notify(QStringLiteral("已移除文件夹，项目素材和原文件均已保留"));
    return true;
}

bool StudioModel::organizeAsset(const QString& id, const QString& bin,
                                const QString& keywords, bool favorite) {
    if (busy() || !document_.asset(id)) return false;
    if (!bin.isEmpty() && !document_.bins.contains(bin)) {
        notify(QStringLiteral("请选择已有的素材文件夹"));
        return false;
    }
    AssetNotes notes{bin, {}, favorite};
    static const QRegularExpression delimiters(QStringLiteral("[,，、;；]"));
    for (const auto& value : keywords.split(delimiters, Qt::SkipEmptyParts)) {
        const auto tag = value.trimmed();
        if (tag.isEmpty() || notes.keywords.contains(tag, Qt::CaseInsensitive)) continue;
        if (!validLabel(tag) || notes.keywords.size() >= 24) {
            notify(QStringLiteral("每项素材最多 24 个关键词，每个词最多 48 个字符"));
            return false;
        }
        notes.keywords.append(tag);
    }
    if (document_.notes.value(id) == notes) return true;
    auto next = document_;
    if (notes == AssetNotes{}) next.notes.remove(id);
    else next.notes.insert(id, notes);
    return commit(std::move(next), "organize");
}

void StudioModel::removeAsset(const QString& id) {
    if (busy() || !document_.asset(id)) return;
    for (const auto& clip : de::SequenceEdit::clips(document_.state)) {
        if (key(clip.media.assetId) == id) { notify(QStringLiteral("素材仍在时间线上使用")); return; }
    }
    auto next = document_;
    next.assets.removeIf([&](const Asset& item) { return item.key == id; });
    next.notes.remove(id);
    if (commit(std::move(next), "removeAsset")) notify(QStringLiteral("已从本项目移除，源文件保留，可撤销"));
}

void StudioModel::relinkAsset(const QString& id, const QUrl& source) {
    const auto* asset = document_.asset(id);
    if (busy() || !asset || !source.isLocalFile()) return;
    if (!QFileInfo(source.toLocalFile()).isFile()) { notify(QStringLiteral("请选择一个本地文件")); return; }
    for (const auto& clip : de::SequenceEdit::clips(document_.state)) {
        if (key(clip.media.assetId) == id && document_.locked(document_.rowFor(clip))) {
            notify(QStringLiteral("请先解锁使用此素材的轨道")); return;
        }
    }
    beginImport({source}, asset->group, {}, -1, id);
}

void StudioModel::finishRelink(const de::media::ImportBatch& batch) {
    const auto id = std::exchange(relinkId_, {});
    const auto* original = document_.asset(id);
    if (!original || batch.assets.size() != 1) {
        notify(batch.failures.isEmpty() ? QStringLiteral("重新链接失败，原素材已保留") : batch.failures.first());
        return;
    }
    auto replacement = batch.assets.first();
    if (replacement.kind != original->kind || (original->audio && !replacement.audio)) {
        notify(QStringLiteral("新文件类型或音轨与原素材不匹配，未替换")); return;
    }
    replacement.group = original->sample && original->kind == "image" ? "local" : original->group;
    if (replacement.kind == "image") replacement.frames = original->frames;
    auto next = document_;
    const auto result = de::TimelineEditor::apply(next.state, de::RelinkMediaCommand{
        uuid(id), uuid(replacement.key), replacement.kind == "image" ? de::kMaxTimelineFrames : replacement.frames,
        original->name.toStdString(), replacement.name.toStdString()});
    if (!result) { notify(QString::fromStdString(result.error().message)); return; }
    for (const auto& clip : result.value().changedClips) {
        auto it = next.settings.find(key(clip));
        if (it != next.settings.end()) it->remove("sourceGrade");
    }
    for (auto& item : next.assets) if (item.key == id) item = replacement;
    if (next.notes.contains(id)) next.notes.insert(replacement.key, next.notes.take(id));
    if (commit(std::move(next), "relink")) {
        emit assetsImported(replacement.group, replacement.key);
        notify(QStringLiteral("已重新链接 %1 个片段，剪辑位置保持不变").arg(result.value().changedClips.size()));
    }
}

void StudioModel::beginImport(const QList<QUrl>& urls, const QString& group, const QString& track, int frame,
                              const QString& relinkId, const QString& bin) {
    if (busy()) return;
    if (!bin.isEmpty() && !document_.bins.contains(bin)) {
        notify(QStringLiteral("素材文件夹已变更，请重新选择"));
        return;
    }
    if (tools_.ffmpeg.isEmpty() || tools_.ffprobe.isEmpty()) {
        notify(QStringLiteral("请在工具设置中选择 FFmpeg 和 FFprobe")); return;
    }
    if (projectPath().isEmpty()) { notify(QStringLiteral("请先创建项目")); return; }
    QStringList rejected;
    const auto paths = localSources(urls, rejected);
    if (paths.isEmpty()) {
        notify(rejected.isEmpty() ? QStringLiteral("没有收到文件路径，请重新选择素材") : rejected.first());
        return;
    }
    if (paths.size() > 500) { notify(QStringLiteral("一次最多导入 500 个文件，请分批选择")); return; }
    if (!prepareCache()) return;
    const auto cache = cacheDirectory();
    const auto progressCallback = beginJob(relinkId.isEmpty() ? QStringLiteral("导入素材") : QStringLiteral("重新链接素材"));
    relinkId_ = relinkId;
    importGroup_ = group;
    importBin_ = bin;
    dropTrack_ = track;
    dropFrame_ = frame;
    importer_.setFuture(QtConcurrent::run([tools = tools_, paths, cache, rate = document_.state.profile.fps,
                                          flag = cancel_, progressCallback, rejected] {
        auto batch = de::media::inspectMedia(tools, paths, cache, rate, flag, progressCallback);
        batch.failures.append(rejected);
        return batch;
    }));
}

void StudioModel::finishImport() {
    const bool canceled = cancel_->load();
    const auto batch = importer_.result();
    endJob();
    if (canceled) { relinkId_.clear(); notify(QStringLiteral("已取消导入")); return; }
    if (!relinkId_.isEmpty()) { finishRelink(batch); refreshPerformance(); return; }
    auto next = document_;
    int imported = 0;
    int filed = 0;
    int added = 0;
    QStringList failures = batch.failures;
    const bool initialCut = dropTrack_.isEmpty() && document_.duration() == 0;
    const auto pictureRow = targetRow("V1");
    auto soundRow = targetRow("A1");
    if (pictureRow == soundRow && next.tracks.size() > 1)
        for (const auto& row : trackOrder()) if (row != pictureRow) { soundRow = row; break; }
    QString firstImported;
    QList<QPair<QString, Asset>> placements;
    for (auto asset : batch.assets) {
        if ((importGroup_ == "music" || importGroup_ == "sound") && !asset.audio) {
            failures.append(asset.name + QStringLiteral(" · 没有音轨"));
            continue;
        }
        asset.group = importGroup_.isEmpty() ? "local" : importGroup_;
        const auto duplicate = std::find_if(next.assets.cbegin(), next.assets.cend(), [&](const auto& current) {
            return current.path == asset.path && current.group == asset.group &&
                   current.modified == asset.modified && current.bytes == asset.bytes;
        });
        if (duplicate == next.assets.cend()) {
            next.assets.append(asset);
            if (!importBin_.isEmpty()) next.notes[asset.key].bin = importBin_;
            if (firstImported.isEmpty()) firstImported = asset.key;
            ++imported;
        } else {
            asset = *duplicate;
            if (!importBin_.isEmpty() && next.notes.value(asset.key).bin != importBin_) {
                next.notes[asset.key].bin = importBin_;
                if (firstImported.isEmpty()) firstImported = asset.key;
                ++filed;
            }
        }

        // In a new empty project, the first batch is also the first cut.
        QString track = dropTrack_;
        if (initialCut) {
            const bool audio = asset.kind == "audio" || importGroup_ == "music" || importGroup_ == "sound";
            track = audio ? soundRow : pictureRow;
        }
        if (!track.isEmpty()) placements.append({track, asset});
    }
    // A soundtrack imported before the pictures must not create a leading gap.
    if (initialCut) std::stable_partition(placements.begin(), placements.end(),
                                        [&](const auto& pair) { return pair.first == pictureRow; });
    int position = dropFrame_;
    int audioStart = 0;
    const bool separateAudio = initialCut && soundRow != pictureRow;
    QString firstClip;
    for (const auto& [track, asset] : std::as_const(placements)) {
        if (separateAudio && track == soundRow) position = audioStart;
        if (insert(next, asset, track, position, 0, -1, importGroup_ == "music" || importGroup_ == "sound")) {
            ++added;
            if (firstClip.isEmpty()) firstClip = next.selected;
            if (position >= 0) position = next.cursor + asset.frames;
            if (separateAudio && track == soundRow) audioStart = position;
        } else failures.append(asset.name + QStringLiteral(" · 未添加到目标轨道"));
    }
    if (imported || added || filed) {
        if (initialCut && added) {
            next.cursor = 0;
            next.selected = firstClip;
        }
        if (!commit(std::move(next), "import")) return;
        if (!firstImported.isEmpty()) emit assetsImported(importGroup_, firstImported);
    }
    if (!imported && !added && !filed && !batch.assets.isEmpty()) {
        bindCache();
        refresh(false);
    }
    refreshPerformance();
    QString message = QStringLiteral("已导入 %1 项").arg(imported);
    if (filed) message += QStringLiteral(" · 已归档现有素材 %1 项").arg(filed);
    if (added) message += QStringLiteral(" · 已加入时间线 %1 项").arg(added);
    if (!imported && !added && !filed && failures.isEmpty()) message = QStringLiteral("所选素材已在素材库中");
    if (!failures.isEmpty()) message += QStringLiteral(" · %1 项未完成：%2").arg(failures.size()).arg(failures.first());
    notify(message);
}

bool StudioModel::snapshot(const QUrl& destination) {
    if (!destination.isLocalFile() || player_.length() <= 0 || player_.picture().isNull()) return false;
    const auto path = destination.toLocalFile();
    QBuffer data;
    data.open(QIODevice::WriteOnly);
    const auto frame = player_.capture();
    if (QFileInfo(path).suffix().toLower() != "png" || !frame.save(&data, "PNG") || !publish(path, data.data())) {
        notify(QStringLiteral("截图失败，请选择尚未存在的 PNG 文件")); return false;
    }
    lastOutput_ = path;
    notify(QStringLiteral("已保存当前画面 · ") + QFileInfo(path).fileName());
    return true;
}

bool StudioModel::importSubtitles(const QUrl& source) {
    if (busy()) return false;
    const auto row = activeTrack();
    if (row.isEmpty()) { notify(QStringLiteral("请先添加轨道")); return false; }
    if (document_.locked(row)) { notify(QStringLiteral("轨道已锁定")); return false; }
    QFile data(source.toLocalFile());
    if (!source.isLocalFile() || QFileInfo(data).suffix().toLower() != "srt" ||
        !data.open(QIODevice::ReadOnly) || data.size() > 4 * 1024 * 1024) {
        notify(QStringLiteral("请选择本机不超过 4 MB 的 UTF-8 SRT 字幕文件"));
        return false;
    }
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    QString contents = decoder.decode(data.read(4 * 1024 * 1024 + 1));
    if (decoder.hasError() || contents.contains(QChar::Null) || data.error() != QFileDevice::NoError) {
        notify(QStringLiteral("字幕解码失败，请保存为 UTF-8 后重试"));
        return false;
    }
    const auto lines = contents.replace("\r\n", "\n").replace('\r', '\n').split('\n');
    static const QRegularExpression index(R"(^[0-9]+$)");
    static const QRegularExpression timing(
        R"(^([0-9]{1,2}):([0-5][0-9]):([0-5][0-9])[,\.]([0-9]{3})\s*-->\s*([0-9]{1,2}):([0-5][0-9]):([0-5][0-9])[,\.]([0-9]{3})$)");
    de::ImportCaptionsCommand batch;
    qsizetype pos = 0;
    while (pos < lines.size()) {
        if (lines[pos].trimmed().isEmpty()) { ++pos; continue; }
        if (index.match(lines[pos].trimmed()).hasMatch()) ++pos;
        const auto parsed = timing.match(lines.value(pos).trimmed());
        if (!parsed.hasMatch()) {
            notify(QStringLiteral("字幕第 %1 行时间格式无效，未导入").arg(pos + 1));
            return false;
        }
        const auto timestamp = [&parsed](int start) -> qint64 {
            return ((parsed.captured(start).toInt() * 60 + parsed.captured(start + 1).toInt()) * 60 +
                    parsed.captured(start + 2).toInt()) * 1000 + parsed.captured(start + 3).toInt();
        };
        ++pos;
        QStringList text;
        while (pos < lines.size() && !lines[pos].trimmed().isEmpty()) {
            if (timing.match(lines[pos].trimmed()).hasMatch()) {
                notify(QStringLiteral("字幕第 %1 行前缺少空行").arg(pos + 1));
                return false;
            }
            text.append(lines[pos++]);
        }
        batch.cues.push_back({timestamp(1), timestamp(5), text.join('\n').trimmed().toStdString()});
    }
    auto next = document_;
    const auto result = de::TimelineEditor::apply(next.state, batch);
    if (!result) { notify(QString::fromStdString(result.error().message)); return false; }
    for (const auto& id : result.value().changedClips) next.rows.insert(key(id), row);
    next.selected = key(result.value().changedClips.front());
    next.cursor = int(next.clip(next.selected)->start);
    if (!commit(std::move(next), "captions")) return false;
    notify(QStringLiteral("已导入 %1 条字幕到%2").arg(batch.cues.size()).arg(trackLabel(row)));
    return true;
}

bool StudioModel::exportSubtitles(const QUrl& destination, bool markedOnly) {
    if (!destination.isLocalFile() || busy()) return false;
    if (document_.state.captions.empty()) { notify(QStringLiteral("时间线上没有字幕")); return false; }
    if (markedOnly && !hasTimelineRange()) { notify(QStringLiteral("请先在时间线上标记选段")); return false; }
    const auto error = library_.checkRevision(document_);
    if (!error.isEmpty()) { notify(error); return false; }
    const int first = markedOnly ? timelineIn() : 0, end = markedOnly ? timelineOut() : frames();
    const auto path = destination.toLocalFile();
    const auto rate = document_.state.profile.fps;
    QString output;
    int index = 0;
    for (const auto& line : document_.state.captions) {
        if (line.endFrame <= first || line.beginFrame >= end) continue;
        const auto in = std::max<qint64>(first, line.beginFrame) - first;
        const auto out = std::min<qint64>(end, line.endFrame) - first;
        output += QString::number(++index) + "\r\n" + subtitleTime(in, rate) + " --> "
            + subtitleTime(out, rate) + "\r\n" + QString::fromStdString(line.text).replace("\n", "\r\n")
            + "\r\n\r\n";
    }
    if (index == 0) { notify(QStringLiteral("所选区间中没有字幕")); return false; }
    if (QFileInfo(path).suffix().toLower() != "srt" || !publish(path, output.toUtf8())) {
        notify(QStringLiteral("无法导出字幕，请选择尚未存在的 SRT 文件")); return false;
    }
    lastOutput_ = path;
    notify(QStringLiteral("已导出 %1 条字幕").arg(index));
    return true;
}

bool StudioModel::exportMp4(const QUrl& destination, int shortSide, int quality, bool markedOnly) {
    if (!destination.isLocalFile() || busy()) return false;
    if (frames() <= 0) { notify(QStringLiteral("请先向时间线添加素材")); return false; }
    if (tools_.ffmpeg.isEmpty() || tools_.ffprobe.isEmpty()) {
        notify(QStringLiteral("请在工具设置中选择 FFmpeg 和 FFprobe")); return false;
    }
    const auto error = library_.checkRevision(document_);
    if (!error.isEmpty()) { notify(error); return false; }
    const auto path = destination.toLocalFile();
    if (QFileInfo::exists(path) || QFileInfo(path).suffix().toLower() != "mp4") {
        notify(QStringLiteral("请选择尚未存在的 MP4 文件")); return false;
    }
    if (markedOnly && !hasTimelineRange()) { notify(QStringLiteral("请先在时间线上标记选段")); return false; }
    const int first = markedOnly ? timelineIn() : 0, end = markedOnly ? timelineOut() : frames();
    const auto progressCallback = beginJob(markedOnly ? QStringLiteral("导出时间线选段") : QStringLiteral("导出 MP4"));
    exportPath_ = path;
    exporter_.setFuture(QtConcurrent::run([plan = document_.composition(), tools = tools_, path, shortSide,
                                          quality, flag = cancel_, progressCallback, first, end] {
        return de::media::writeMp4(plan, tools, path, shortSide, quality, flag, progressCallback, first, end);
    }));
    return true;
}

void StudioModel::finishExport() {
    const auto error = exporter_.result();
    endJob();
    if (!error.isEmpty()) { notify(error); return; }
    lastOutput_ = exportPath_;
    notify(QStringLiteral("导出完成 · ") + QFileInfo(lastOutput_).fileName());
}
