#include "StudioModel.h"
#include "drama/TimeMath.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMediaDevices>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <algorithm>
#include <numeric>

using namespace studio;
namespace {
QString projectsPath() {
    const auto custom = qEnvironmentVariable("DRAMAEDITOR_PROJECTS");
    if (!custom.isEmpty() && QDir::isAbsolutePath(custom)) return QDir::cleanPath(custom);
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Projects";
}

bool validName(const QString& name) {
    static const QRegularExpression invalid(QStringLiteral(R"([\x00-\x1f<>:"/\\|?*])"));
    static const QRegularExpression reserved(QStringLiteral(R"(^(con|prn|aux|nul|com[1-9]|lpt[1-9])($|\.))"),
                                             QRegularExpression::CaseInsensitiveOption);
    return !name.isEmpty() && name.size() <= 80 && !name.endsWith('.') &&
           !invalid.match(name).hasMatch() && !reserved.match(name).hasMatch();
}

QString executable(const QString& tool, const QSettings& settings) {
    const QString file = tool + ".exe";
    const QStringList candidates{
        qEnvironmentVariable(("DRAMAEDITOR_" + tool.toUpper() + "_EXE").toUtf8().constData()),
        settings.value("tools/" + tool).toString(), QDir(QCoreApplication::applicationDirPath()).filePath(file),
        QStandardPaths::findExecutable(file)};
    for (const auto& path : candidates) {
        const QFileInfo info(path);
        if (info.isAbsolute() && info.isExecutable() && info.isFile()) return info.canonicalFilePath();
    }
    return {};
}

QString clockTime() { return QTime::currentTime().toString("HH:mm"); }

} // namespace

StudioModel::StudioModel(QObject* parent, const QString& projectsRoot)
    : QObject(parent), projectsRoot_(projectsRoot.isEmpty() ? projectsPath() : projectsRoot),
      preferences_(projectsRoot_ + "/studio.ini", QSettings::IniFormat) {
    tools_ = {executable("ffmpeg", preferences_), executable("ffprobe", preferences_)};
    snapping_ = preferences_.value("timeline/snapping", true).toBool();
    auto* devices = new QMediaDevices(this);
    connect(devices, &QMediaDevices::audioOutputsChanged, this, &StudioModel::refreshPerformance);
    refreshPerformance();
    connect(&player_, &StudioPlayer::pictureChanged, this, &StudioModel::pictureChanged);
    connect(&player_, &StudioPlayer::playingChanged, this, &StudioModel::playingChanged);
    connect(&player_, &StudioPlayer::failed, this, &StudioModel::notify);
    connect(&player_, &StudioPlayer::frameChanged, this, [this] {
        if (source_.isEmpty()) document_.cursor = player_.frame();
        emit frameChanged();
    });
    connect(&importer_, &QFutureWatcherBase::finished, this, &StudioModel::finishImport);
    connect(&derived_, &QFutureWatcherBase::finished, this, &StudioModel::finishDerived);
    connect(&exporter_, &QFutureWatcherBase::finished, this, &StudioModel::finishExport);
}

StudioModel::~StudioModel() {
    if (cancel_) *cancel_ = true;
    importer_.waitForFinished();
    derived_.waitForFinished();
    exporter_.waitForFinished();
}

void StudioModel::start(const QString& folder) {
    QDir().mkpath(projectsRoot_);
    const auto last = folder.isEmpty() ? preferences_.value("currentFolder").toString() : folder;
    const auto lastId = folder.isEmpty() ? preferences_.value("currentProject").toString() : QString{};
    if (last.isEmpty()) {
        if (openSample()) return;
    } else if (openRecent(last) && !projects_.isEmpty()) {
        const auto id = lastId.isEmpty() ? projects_.first().toMap().value("id").toString() : lastId;
        if (openProject(id)) return;
    }
    // Preserve the previous selection in studio.ini until the user chooses a
    // replacement. A missing removable drive must not silently switch projects.
    const auto reason = status_;
    document_ = Document::blank(QStringLiteral("未载入项目"));
    refresh();
    notify(reason.isEmpty() ? QStringLiteral("无法打开项目，请重新选择素材库") : reason);
}

QString StudioModel::projectName() const { return QString::fromStdString(document_.state.profile.name); }

QString StudioModel::ratio() const {
    const auto& profile = document_.state.profile;
    const int w = profile.width * document_.pixelAspect.num;
    const int h = profile.height * document_.pixelAspect.den;
    const int factor = std::max(1, std::gcd(w, h));
    return QString("%1:%2").arg(w / factor).arg(h / factor);
}

QVariantMap StudioModel::selection() const {
    for (const auto& value : clipList_) {
        auto item = value.toMap();
        if (item.value("id") != selectedId()) continue;
        if (adjustment_) {
            const auto change = adjustment_->clip(selectedId());
            if (change) item.insert("settings", adjustment_->parameters(*change));
        }
        return item;
    }
    return {};
}

QString StudioModel::sourceName() const {
    const auto* item = document_.asset(source_);
    return item ? item->name : QString{};
}

void StudioModel::notify(const QString& message) {
    status_ = message;
    emit statusChanged();
    if (!message.isEmpty()) emit notification(message);
}

void StudioModel::adopt(Document next, Library library) {
    player_.pause();
    adjustment_.reset();
    undo_.clear();
    redo_.clear();
    timelineIn_ = 0;
    timelineOut_ = -1;
    activeTrack_.clear();
    document_ = std::move(next);
    library_ = std::move(library);
    initializeCache();
    refreshPerformance();
    pendingFolder_ = library_.directory;
    auto entries = recent();
    entries.removeAll(library_.directory);
    entries.prepend(library_.directory);
    while (entries.size() > 10) entries.removeLast();
    preferences_.setValue("recentLibraries", entries);
    preferences_.setValue("currentFolder", library_.directory);
    preferences_.setValue("currentProject", key(document_.state.profile.projectId));
    preferences_.sync();
    status_.clear();
    lastOutput_.clear();
    saveTime_ = QFileInfo(library_.directory + "/library.sqlite3").lastModified().time().toString("HH:mm");
    refresh();
    emit statusChanged();
    emit projectsChanged();
    emit projectOpened();
}

bool StudioModel::create(Document next, const QString& directory, bool sample) {
    if (busy() || directory.isEmpty()) return false;
    const QFileInfo target(directory);
    if (target.exists() || !target.dir().exists()) {
        notify(QStringLiteral("该项目已存在，或所选目录不可用"));
        return false;
    }
    QTemporaryDir staging(target.dir().filePath(".drama-create-XXXXXX"));
    if (!staging.isValid()) { notify(QStringLiteral("无法在所选位置创建项目")); return false; }
    Library library{staging.path()};
    if (sample) {
        const auto error = next.addSamples(staging.path(), true);
        if (!error.isEmpty()) { notify(error); return false; }
    }
    if (!sample && !next.assets.isEmpty()) {
        const QDir old(library_.directory);
        for (auto& asset : next.assets) {
            const auto relative = old.relativeFilePath(asset.path);
            if (!relative.startsWith("media/")) continue;
            const auto copy = QDir(staging.path()).filePath(relative);
            if (!QDir().mkpath(QFileInfo(copy).path()) || !QFile::copy(asset.path, copy)) {
                notify(QStringLiteral("复制内置素材失败，原项目已保留"));
                return false;
            }
            asset.path = copy;
            asset.modified = QFileInfo(copy).lastModified().toMSecsSinceEpoch();
        }
        const QDir cache(cacheDirectory());
        QDir().mkpath(staging.filePath("cache"));
        for (const auto& file : cacheFiles(cache.path()))
            QFile::copy(cache.filePath(file), staging.filePath("cache/" + file));
    }
    const auto error = library.save(next, "create");
    if (!error.isEmpty()) { notify(error); return false; }
    if (!QDir().rename(staging.path(), directory)) {
        notify(QStringLiteral("项目目录无法创建，请检查名称和权限"));
        return false;
    }
    staging.setAutoRemove(false);
    const auto id = key(next.state.profile.projectId);
    if (!openRecent(directory)) return false;
    return openProject(id);
}

bool StudioModel::newProject(const QUrl& parentFolder, const QString& title, bool includeSample) {
    const auto name = title.trimmed();
    if (!parentFolder.isLocalFile() || !validName(name)) { notify(QStringLiteral("请输入有效的项目名称和保存位置")); return false; }
    return create(Document::blank(name), QDir(parentFolder.toLocalFile()).filePath(name + ".dramalib"), includeSample);
}

bool StudioModel::saveCopy(const QUrl& parentFolder, const QString& title) {
    const auto name = title.trimmed();
    if (!parentFolder.isLocalFile() || !validName(name)) { notify(QStringLiteral("请检查项目名称和保存位置")); return false; }
    Document next = document_;
    const auto profile = next.state.profile;
    const auto result = de::TimelineEditor::apply(next.state, de::SetProjectInfoCommand{
        name.toStdString(), profile.width, profile.height});
    if (!result) { notify(QString::fromStdString(result.error().message)); return false; }
    next.sample = false;
    return create(std::move(next), QDir(parentFolder.toLocalFile()).filePath(name + ".dramalib"), false);
}

bool StudioModel::openSample() {
    const auto folder = QDir(projectsRoot_).filePath(QStringLiteral("沿海公路.dramalib"));
    if (!QFileInfo::exists(folder)) return create(Document::blank(QStringLiteral("沿海公路")), folder, true);
    return openRecent(folder) && !projects_.isEmpty() && openProject(projects_.front().toMap().value("id").toString());
}

bool StudioModel::openLibrary(const QUrl& directory) {
    return directory.isLocalFile() && openRecent(directory.toLocalFile());
}

bool StudioModel::openRecent(const QString& directory) try {
    if (busy()) return false;
    const auto folder = QFileInfo(directory).canonicalFilePath();
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        notify(QStringLiteral("找不到素材库文件夹，请检查磁盘或重新选择位置"));
        return false;
    }
    auto repo = de::SqliteProjectRepository::open({folder.toStdU16String(), false, true});
    if (!repo) { notify(QString::fromStdString(repo.error().message)); return false; }
    const auto list = repo.value().listProjects();
    if (!list) { notify(QString::fromStdString(list.error().message)); return false; }
    QVariantList result;
    for (const auto& entry : list.value()) {
        result.append(QVariantMap{{"name", QString::fromStdString(entry.name)}, {"id", key(entry.id)},
                                  {"revision", QString::number(entry.revision)}});
    }
    if (result.isEmpty()) { notify(QStringLiteral("此素材库还没有项目")); return false; }
    pendingFolder_ = folder;
    projects_ = std::move(result);
    emit projectsChanged();
    return true;
} catch (const std::exception&) {
    notify(QStringLiteral("无法读取所选素材库"));
    return false;
}

bool StudioModel::openProject(const QString& id) {
    if (busy() || pendingFolder_.isEmpty()) return false;
    Document next;
    Library library;
    const auto error = library.load(pendingFolder_, id, next);
    if (!error.isEmpty()) { notify(error); return false; }
    adopt(std::move(next), std::move(library));
    return true;
}

void StudioModel::loadSamples() {
    if (busy()) return;
    if (projectPath().isEmpty()) { notify(QStringLiteral("请先新建或打开项目")); return; }
    auto next = document_;
    const auto error = next.addSamples(projectPath(), false);
    if (!error.isEmpty()) { notify(error); return; }
    if (commit(std::move(next), "samples")) notify(QStringLiteral("已将内置图片和配乐加入素材库"));
}

bool StudioModel::renameProject(const QString& title) {
    const auto name = title.trimmed();
    if (!validName(name)) { notify(QStringLiteral("项目名称包含保留字符或长度不合适")); return false; }
    if (name == projectName()) return true;
    auto next = document_;
    const auto& profile = document_.state.profile;
    const auto result = de::TimelineEditor::apply(next.state, de::SetProjectInfoCommand{
        name.toStdString(), profile.width, profile.height});
    if (!result) { notify(QString::fromStdString(result.error().message)); return false; }
    return commit(std::move(next), "rename");
}

QString StudioModel::applyProjectSettings(const QVariantMap& input) {
    if (busy() || projectPath().isEmpty()) return QStringLiteral("请先打开项目并等待当前任务完成");
    auto next = document_;
    if (const auto error = next.configure(input); !error.isEmpty()) return error;
    if (next.projectSettings() == projectSettings()) return {};
    if (!commit(std::move(next), "projectSettings")) return status_;
    notify(QStringLiteral("项目设置已更新，可按 Ctrl+Z 撤销"));
    return {};
}

void StudioModel::convertRange(de::Rational previous) {
    const auto fps = document_.state.profile.fps;
    if (previous == fps) return;
    timelineIn_ = int(de::SequenceEdit::convertFrame(timelineIn_, previous, fps));
    if (timelineOut_ >= 0) timelineOut_ = int(de::SequenceEdit::convertFrame(timelineOut_, previous, fps));
    if (timelineOut_ >= 0 && timelineOut_ <= timelineIn_) { timelineIn_ = 0; timelineOut_ = -1; }
}

bool StudioModel::setRatio(const QString& value) {
    const QMap<QString, QSize> sizes{{"16:9", {1920, 1080}}, {"9:16", {1080, 1920}},
                                    {"1:1", {1080, 1080}}, {"4:3", {1440, 1080}}, {"3:4", {1080, 1440}}};
    const auto& p = document_.state.profile;
    QSize size;
    if (value == "source") {
        const auto visualSize = [](const Asset* asset) {
            return asset && (asset->kind == "video" || asset->kind == "image") ? asset->size : QSize{};
        };
        size = visualSize(document_.asset(sourceId()));
        if (size.isEmpty()) {
            const auto item = document_.clip(selectedId());
            if (item && item->lane != de::Lane::Music && item->lane != de::Lane::Titles)
                size = visualSize(document_.asset(key(item->media.assetId)));
        }
        if (size.isEmpty()) {
            const auto plan = document_.composition();
            for (const auto* layer : plan.visibleLayers(frame())) {
                if (!layer->visual()) continue;
                size = visualSize(&layer->asset);
                if (!size.isEmpty()) break;
            }
        }
        if (size.isEmpty()) {
            for (const auto& asset : std::as_const(document_.assets)) {
                size = visualSize(&asset);
                if (!size.isEmpty()) break;
            }
        }
        if (size.isEmpty()) {
            notify(QStringLiteral("请先导入视频或图片，再使用原素材比例"));
            return false;
        }

        // Prefer an exact multiple of the reduced aspect, including for UHD and odd-sized stills.
        const int divisor = std::gcd(size.width(), size.height());
        const QSize unit(size.width() / divisor, size.height() / divisor);
        const int heightStep = document_.fieldOrder == "progressive" ? 2 : 4;
        const int step = heightStep == 4 && unit.height() % 2 ? 4 : 2;
        const int minimum = 1 + 63 / std::min(unit.width(), unit.height()) / step;
        const int maximum = 4096 / std::max(unit.width(), unit.height()) / step;
        if (minimum <= maximum) {
            size = unit * (step * std::clamp(qRound(double(divisor) / step), minimum, maximum));
        } else {
            // Some ratios have no exact representation on an even 64..4096 canvas.
            const double low = 64.0 / std::min(size.width(), size.height());
            const double high = 4096.0 / std::max(size.width(), size.height());
            if (low > high) {
                notify(QStringLiteral("素材过宽或过高，无法在 64 至 4096 像素范围内保持原比例"));
                return false;
            }
            const double scale = std::clamp(1.0, low, high);
            size = QSize(2 * qRound(size.width() * scale / 2),
                         heightStep * qRound(size.height() * scale / heightStep));
        }
        if (size == QSize(p.width, p.height) && document_.pixelAspect == de::Rational{1,1}) return false;
    } else {
        if (!sizes.contains(value) || ratio() == value) return false;
        // Keep a UHD project at UHD resolution when switching portrait/landscape.
        size = sizes.value(value) * (std::min(p.width, p.height) == 2160 ? 2 : 1);
    }
    auto next = document_;
    const auto result = de::TimelineEditor::apply(next.state,
        de::SetProjectInfoCommand{next.state.profile.name, size.width(), size.height()});
    if (!result) { notify(QString::fromStdString(result.error().message)); return false; }
    next.pixelAspect = {1,1};
    next.preset = QStringLiteral("自定义");
    return commit(std::move(next), "canvas");
}

void StudioModel::revealProject() {
    if (!projectPath().isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(projectPath()));
}
void StudioModel::revealOutput() {
    if (!lastOutput_.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(lastOutput_).path()));
}

void StudioModel::configureTool(const QString& name, const QUrl& file) {
    if (busy() || !file.isLocalFile() || (name != "ffmpeg" && name != "ffprobe")) return;
    const QFileInfo info(file.toLocalFile());
    if (!info.isFile() || !info.isExecutable() || info.suffix().toLower() != "exe") {
        notify(QStringLiteral("请选择本机可执行程序")); return;
    }
    const auto location = info.canonicalFilePath();
    if (name == "ffmpeg") tools_.ffmpeg = location;
    else tools_.ffprobe = location;
    preferences_.setValue("tools/" + name, location);
    emit toolsChanged();
    refreshPlayer();
    notify(QStringLiteral("已更新媒体工具路径"));
}

bool StudioModel::save() {
    if (busy() || projectPath().isEmpty()) return false;
    const auto error = library_.checkRevision(document_);
    if (!error.isEmpty()) { notify(error); return false; }
    const auto saved = library_.save(document_, "save", document_.metadata());
    if (!saved.isEmpty()) { notify(saved); return false; }
    saveTime_ = clockTime();
    emit documentChanged();
    notify(QStringLiteral("已保存项目 · ") + projectName());
    return true;
}

bool StudioModel::commit(Document next, const QString& operation) {
    if (busy()) return false;
    if (projectPath().isEmpty()) { notify(QStringLiteral("请先新建或打开项目")); return false; }
    adjustment_.reset();
    if (operation != "track" && operation != "projectSettings") {
        const auto before = de::SequenceEdit::clips(document_.state);
        const auto after = de::SequenceEdit::clips(next.state);
        for (const auto& lane : document_.tracks.keys()) {
            if (!document_.locked(lane)) continue;
            const auto positions = [lane](const Document& doc, const auto& clips) {
                QMap<QString, QPair<qint64, qint64>> result;
                for (const auto& clip : clips) if (doc.rowFor(clip) == lane && (clip.media.isSet() || clip.lane == de::Lane::Titles))
                    result.insert(key(clip.id), {clip.start, clip.length});
                return result;
            };
            if (positions(document_, before) != positions(next, after)) {
                refresh();
                notify(QStringLiteral("此操作会移动已锁定的 %1，请先解锁").arg(trackLabel(lane)));
                return false;
            }
        }
    }
    next.cursor = std::clamp(next.cursor, 0, next.duration());
    if (!next.clip(next.selected)) next.selected.clear();
    if (operation != "moveGroup") next.multiSelected.clear();
    const auto error = library_.save(next, operation, document_.metadata());
    if (!error.isEmpty()) { refresh(); notify(error); return false; }
    undo_.append(std::move(document_));
    if (undo_.size() > 100) undo_.removeFirst();
    redo_.clear();
    document_ = std::move(next);
    convertRange(undo_.last().state.profile.fps);
    saveTime_ = clockTime();
    refresh(operation != "bin" && operation != "organize" && operation != "marker");
    return true;
}

void StudioModel::replay(QList<Document>& from, QList<Document>& to, const QString& name) {
    if (busy() || from.isEmpty()) return;
    discardAdjustment();
    const auto error = library_.save(from.last(), name, document_.metadata());
    if (!error.isEmpty()) { notify(error); return; }
    to.append(std::move(document_));
    document_ = from.takeLast();
    bindCache();
    if (document_.assets.size() != to.last().assets.size()) refreshPerformance();
    convertRange(to.last().state.profile.fps);
    saveTime_ = clockTime();
    refresh();
}

void StudioModel::undo() { replay(undo_, redo_, "undo"); }
void StudioModel::redo() { replay(redo_, undo_, "redo"); }

void StudioModel::refresh(bool reloadPlayer) {
    if (timelineIn_ >= frames() || timelineOut_ > frames()) {
        timelineIn_ = 0;
        timelineOut_ = -1;
    }
    const auto assets = document_.assetList();
    const bool changed = assetList_ != assets;
    if (changed) assetList_ = assets;
    if (!document_.tracks.contains(activeTrack_)) activeTrack_.clear();
    emit activeTrackChanged();
    clipList_ = document_.clipList();
    if (reloadPlayer) refreshPlayer();
    emit documentChanged();
    emit timelineRangeChanged();
    if (changed) emit assetsChanged();
    emit selectionChanged();
}

void StudioModel::refreshPlayer() {
    source_.clear();
    sourceIn_ = sourceOut_ = 0;
    player_.load(document_.composition(), document_.cursor, tools_);
    emit sourceChanged();
    emit sourceRangeChanged();
    emit frameChanged();
}

void StudioModel::select(const QString& id) {
    if (!id.isEmpty() && !document_.clip(id)) return;
    discardAdjustment();
    backToProject();
    player_.pause();
    document_.multiSelected.clear();
    document_.selected = id;
    emit selectionChanged();
}

void StudioModel::selectClips(const QStringList& ids) {
    if (busy()) return;
    const QSet<QString> requested(ids.cbegin(), ids.cend());
    QStringList accepted;
    for (const auto& value : clipList_) {
        const auto clip = value.toMap();
        const auto id = clip.value("id").toString();
        if (requested.contains(id) && clip.value("kind") != "gap" &&
            !document_.locked(clip.value("track").toString())) accepted.append(id);
    }
    if (accepted.size() < 2) { select(accepted.value(0)); return; }
    discardAdjustment();
    backToProject();
    player_.pause();
    document_.selected.clear();
    document_.multiSelected = std::move(accepted);
    emit selectionChanged();
}

void StudioModel::seek(int frame) {
    backToProject();
    player_.seek(frame);
    document_.cursor = player_.frame();
}

void StudioModel::seekMonitor(int frame) { player_.seek(frame); }
void StudioModel::step(int delta) { player_.seek(player_.frame() + delta); }
void StudioModel::toggleSnapping() {
    if (busy()) return;
    snapping_ = !snapping_;
    preferences_.setValue("timeline/snapping", snapping_);
    if (!snapping_ && selection().value("kind") == "gap") select({});
    emit snappingChanged();
    notify(snapping_ ? QStringLiteral("吸附已开启 · 主轨按顺序插入")
                     : QStringLiteral("吸附已关闭 · 可在主轨空白处自由放置"));
}

void StudioModel::togglePlay() { player_.toggle(); }
void StudioModel::pause() { player_.pause(); }
void StudioModel::toggleMute() { player_.setMuted(!player_.muted()); emit mutedChanged(); }
QString StudioModel::timecode(int frame) const {
    frame = std::max(0, frame);
    const auto rate = document_.state.profile.fps;
    if (document_.display == "frames") return QString::number(frame);
    if (document_.display == "milliseconds") {
        const auto ms = de::secondsToMsFloor(de::frameToSeconds(frame, rate));
        return QString("%1:%2:%3.%4").arg(ms / 3600000, 2, 10, QChar('0'))
            .arg(ms / 60000 % 60, 2, 10, QChar('0')).arg(ms / 1000 % 60, 2, 10, QChar('0'))
            .arg(ms % 1000, 3, 10, QChar('0'));
    }
    if (document_.display == "drop") {
        const int skip = rate == de::kFps5994 ? 4 : 2;
        const int minute = 899 * skip, block = minute * 10 + skip;
        const qint64 labels = qint64(frame) + skip * (9 * (frame / block) +
                              std::max(0, frame % block - skip) / minute);
        auto result = QString::fromStdString(de::formatTimecode(labels, rate));
        result[result.size() - 3] = ';';
        return result;
    }
    return QString::fromStdString(de::formatTimecode(frame, rate));
}

void StudioModel::previewAsset(const QString& id) {
    const auto* asset = document_.asset(id);
    if (!asset) return;
    if (!QFileInfo::exists(asset->path)) { notify(QStringLiteral("素材离线，请检查原文件")); return; }
    source_ = id;
    sourceIn_ = 0;
    sourceOut_ = asset->frames;
    Composition plan;
    plan.size = asset->size.isEmpty() ? QSize(1920, 1080) : asset->size;
    plan.frames = asset->frames;
    plan.fps = document_.state.profile.fps;
    Layer layer;
    layer.asset = *asset;
    layer.id = id;
    layer.name = asset->name;
    layer.kind = asset->kind;
    layer.length = layer.sourceFrames = asset->frames;
    plan.layers.append(std::move(layer));
    player_.load(plan, 0, tools_);
    emit sourceChanged();
    emit sourceRangeChanged();
    emit frameChanged();
}

void StudioModel::markSourceIn() {
    if (source_.isEmpty() || monitorFrames() <= 0) return;
    sourceIn_ = std::min(monitorFrame(), monitorFrames() - 1);
    if (sourceIn_ >= sourceOut_) sourceOut_ = monitorFrames();
    emit sourceRangeChanged();
}

void StudioModel::markSourceOut() {
    if (source_.isEmpty() || monitorFrames() <= 0) return;
    // The visible frame is included. The stored upper bound is exclusive.
    sourceOut_ = std::min(monitorFrame() + 1, monitorFrames());
    if (sourceOut_ <= sourceIn_) sourceIn_ = 0;
    emit sourceRangeChanged();
}

void StudioModel::clearSourceRange() {
    if (source_.isEmpty()) return;
    sourceIn_ = 0;
    sourceOut_ = monitorFrames();
    emit sourceRangeChanged();
}

void StudioModel::markIn() {
    if (!source_.isEmpty()) return markSourceIn();
    if (frames() == 0) return;
    timelineIn_ = std::min(frame(), frames() - 1);
    if (timelineIn_ >= timelineOut_) timelineOut_ = -1;
    emit timelineRangeChanged();
}

void StudioModel::markOut() {
    if (!source_.isEmpty()) return markSourceOut();
    if (frames() == 0) return;
    timelineOut_ = std::min(frame() + 1, frames());
    if (timelineOut_ <= timelineIn_) timelineIn_ = 0;
    emit timelineRangeChanged();
}

void StudioModel::clearRange() {
    if (!source_.isEmpty()) return clearSourceRange();
    timelineIn_ = 0;
    timelineOut_ = -1;
    emit timelineRangeChanged();
}

void StudioModel::playRange() {
    if (playing()) { pause(); return; }
    if (!source_.isEmpty()) player_.playRange(sourceIn(), sourceOut());
    else player_.playRange(timelineIn(), timelineOut());
}

void StudioModel::appendSource() {
    const auto* asset = document_.asset(source_);
    if (!asset || busy()) return;
    addAsset(source_, activeTrack(), -1, asset->group == "music" || asset->group == "sound");
}

void StudioModel::backToProject() {
    if (!source_.isEmpty()) refreshPlayer();
}
