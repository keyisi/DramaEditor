#include "EditorViewModel.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <exception>
#include <utility>

#include "drama/TimeMath.h"
#include "drama/TimelineEditor.h"
#include "drama/media/PrimaryExportPlan.h"
#include "drama/services/SavedPrimaryEdit.h"
#include "drama/storage/SqliteProjectRepository.h"

namespace {

QString toQString(const std::string& text) {
    return QString::fromUtf8(text.c_str(), static_cast<int>(text.size()));
}

QString frameCountText(std::int64_t frames) { return QString::number(frames) + " 帧"; }

std::filesystem::path localPath(const QString& path) {
    return std::filesystem::path(path.toStdU16String());
}

QString appProgram(const QString& name) {
    return QDir(QCoreApplication::applicationDirPath()).filePath(name);
}

bool isExecutable(const QString& path) {
    const QFileInfo file(path);
    return file.isAbsolute() && file.isFile() && file.isExecutable() &&
           file.suffix().compare(QStringLiteral("exe"), Qt::CaseInsensitive) == 0;
}

}  // namespace

EditorViewModel::EditorViewModel(QObject* parent) : QObject(parent) {
    const auto configured = qEnvironmentVariable("DRAMAEDITOR_FFMPEG_EXE");
    const auto bundled = appProgram(QStringLiteral("ffmpeg.exe"));
    if (isExecutable(configured)) ffmpeg_ = QFileInfo(configured).canonicalFilePath();
    else if (isExecutable(bundled)) ffmpeg_ = QFileInfo(bundled).canonicalFilePath();

    connect(&exportWorker_, &QProcess::readyReadStandardOutput, this, [this] {
        exportWorker_.readAllStandardOutput();
    });
    connect(&exportWorker_, &QProcess::readyReadStandardError, this, [this] {
        exportDiagnostics_ = (exportDiagnostics_ + exportWorker_.readAllStandardError()).right(4096);
    });
    connect(&exportWorker_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finishExport(QStringLiteral("无法启动导出工作进程"));
    });
    connect(&exportWorker_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (status == QProcess::NormalExit && code == 0) {
            finishExport(QStringLiteral("MP4 导出完成"));
        } else if (status == QProcess::NormalExit && code == 75) {
            finishExport(QStringLiteral("磁盘项目修订已变化，请重新打开项目后导出"));
        } else {
            exportDiagnostics_ = (exportDiagnostics_ + exportWorker_.readAllStandardError()).right(4096);
            const auto detail = QString::fromUtf8(exportDiagnostics_).trimmed().section('\n', 0, 0).left(160);
            finishExport(detail.isEmpty() ? QStringLiteral("导出失败（退出码 %1）").arg(code)
                                          : QStringLiteral("导出失败：%1").arg(detail));
        }
    });
    previewTimer_.setSingleShot(true);
    previewTimer_.setInterval(65);
    connect(&previewTimer_, &QTimer::timeout, this, &EditorViewModel::startPreview);
    connect(&previewWorker_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        finishPreview(status == QProcess::NormalExit ? code : -1);
    });
    connect(&previewWorker_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finishPreview(-1);
    });
    previewWorker_.setStandardOutputFile(QProcess::nullDevice());
    previewWorker_.setStandardErrorFile(QProcess::nullDevice());
    connect(&playback_, &ProjectPlayback::frameChanged, this, [this](int frame) { updatePlayhead(frame); });
    connect(&playback_, &ProjectPlayback::changed, this, [this] {
        const bool wasPlaying = std::exchange(wasPlaying_, playbackPlaying());
        if (wasPlaying && !playbackPlaying()) schedulePreview();
        emit playbackChanged();
    });
    importWorker_.setStandardErrorFile(QProcess::nullDevice());
    connect(&importWorker_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        finishImport(status == QProcess::NormalExit ? code : -1);
    });
    connect(&importWorker_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finishImport(-1);
    });
    bootstrap();
}

bool EditorViewModel::exportAvailable() const {
    return savedProject() && !state_.primary.empty() && !exportBusy_ && !importBusy_ && !ffmpeg_.isEmpty() &&
           isExecutable(appProgram(QStringLiteral("DramaMediaWorker.exe")));
}

bool EditorViewModel::importAvailable() const {
    const auto& profile = state_.profile;
    return savedProject() && !importBusy_ && !exportBusy_ && !ffmpeg_.isEmpty() &&
           isExecutable(appProgram(QStringLiteral("DramaMediaWorker.exe"))) &&
           profile.width == 1920 && profile.height == 1080 && profile.fps.num == 30 &&
           profile.fps.den == 1 && profile.audioRate == 48000 && profile.colorSpec == "rec709" &&
           state_.primary.size() < de::kMaxPrimaryExportClips;
}

EditorViewModel::~EditorViewModel() {
    importWorker_.disconnect(this);
    playback_.disconnect(this);
    previewWorker_.disconnect(this);
    exportWorker_.disconnect(this);
}

QString EditorViewModel::fpsText() const {
    return QStringLiteral("%1/%2 (%3)")
        .arg(state_.profile.fps.num)
        .arg(state_.profile.fps.den)
        .arg(QString::number(de::toDouble(state_.profile.fps), 'f', 3));
}

QString EditorViewModel::durationText() const {
    const auto frames = state_.primaryDuration();
    return frameCountText(frames) + QStringLiteral(" · ") +
           toQString(de::formatTimecode(frames, state_.profile.fps));
}

int EditorViewModel::durationFrames() const {
    const auto frames = state_.primaryDuration();
    return static_cast<int>(std::min<std::int64_t>(frames, 1000000000));
}

void EditorViewModel::bootstrap() {
    if (exportBusy_ || importBusy_) return;
    // Week-1 vertical slice: one event, one project, no media yet. Media import
    // arrives with the FFmpeg probe; until then clips are added with synthetic
    // asset ids so the timeline kernel can be exercised end to end.
    const de::Uuid eventId = de::Uuid::generate();
    auto created = service_.createProject(eventId, "未命名短剧", de::kFps2997, 1920, 1080);
    if (!created) {
        reportError(created.error());
        emit changed();
        return;
    }
    projectId_ = created.value();
    projectLibrary_.clear();
    assetPaths_.clear();
    revision_ = 0;
    historyId_ = 0;
    appliedHistory_ = 0;
    canUndo_ = false;
    canRedo_ = false;
    selectedIndex_ = -1;
    playhead_ = 0;
    statusText_ = QStringLiteral("已创建演示项目，或打开磁盘项目查看和导出");
    refresh();
    configurePlayback();
    schedulePreview();
}

void EditorViewModel::refresh() {
    if (!savedProject()) {
        auto snapshot = service_.read({projectId_}, principal_);
        if (!snapshot) {
            reportError(snapshot.error());
            return;
        }
        state_ = std::move(snapshot.value().state);
        revision_ = snapshot.value().revision;
    }
    projectName_ = toQString(state_.profile.name);

    QVariantList list;
    std::int64_t cursor = 0;
    int index = 0;
    for (const auto& segment : state_.primary) {
        QVariantMap item;
        item.insert("id", toQString(segment.id.str()));
        const auto assetPath = assetPaths_.value(toQString(segment.media.assetId.str()));
        const auto label = !segment.name.empty() ? toQString(segment.name)
            : assetPath.isEmpty() ? QStringLiteral("片段") : QFileInfo(assetPath).fileName();
        item.insert("name", segment.isGap() ? QStringLiteral("间隙") : label);
        item.insert("kind", segment.isGap() ? QStringLiteral("gap")
                                            : QStringLiteral("clip"));
        item.insert("start", static_cast<qlonglong>(cursor));
        item.insert("length", static_cast<qlonglong>(segment.lengthFrames));
        item.insert("sourceIn", static_cast<qlonglong>(segment.media.sourceIn));
        item.insert("index", index);
        list.append(item);
        cursor += segment.lengthFrames;
        ++index;
    }
    clips_ = list;

    if (selectedIndex_ >= clips_.size()) selectedIndex_ = static_cast<int>(clips_.size()) - 1;
    if (selectedIndex_ >= 0) {
        selectedClip_ = clips_.at(selectedIndex_).toMap();
    } else {
        selectedClip_ = QVariantMap{};
    }
    playhead_ = std::clamp(playhead_, 0, std::max(0, durationFrames()));
    timecodeText_ = toQString(de::formatTimecode(playhead_, state_.profile.fps));
    emit changed();
}

void EditorViewModel::reportError(const de::Error& error) {
    statusText_ = QStringLiteral("%1：%2")
                      .arg(QString::fromLatin1(de::toWireCode(error.code)),
                           toQString(error.message));
    emit changed();
}

bool EditorViewModel::execute(de::EditCommand command) {
    if (exportBusy_ || importBusy_) return false;
    if (savedProject()) return executeSavedEdit(command);
    de::WriteContext context;
    context.principal = principal_;
    context.scope = de::ScopeId::project(projectId_);
    context.expectedRevision = revision_;
    context.requestKey = de::Uuid::generate();

    auto receipt = service_.execute(command, context);
    if (!receipt) {
        reportError(receipt.error());
        return false;
    }
    historyId_ = receipt.value().historyId;
    appliedHistory_ += 1;
    canUndo_ = appliedHistory_ > 0;
    statusText_ = QStringLiteral("已提交，项目修订 %1").arg(receipt.value().revision);
    refresh();
    return true;
}

bool EditorViewModel::executeSavedEdit(const de::EditCommand& command) try {
    auto repository = de::SqliteProjectRepository::open({localPath(projectLibrary_), false, false});
    if (!repository) {
        reportError(repository.error());
        return false;
    }
    auto updated = de::commitSavedPrimaryEdit(repository.value(), state_, revision_, command, principal_);
    if (!updated) {
        if (updated.error().code == de::ErrorCode::RevisionMismatch) {
            statusText_ = QStringLiteral("REVISION_MISMATCH：磁盘项目有新修订，请重新打开后再编辑");
            emit changed();
        } else {
            reportError(updated.error());
        }
        return false;
    }
    state_ = std::move(updated.value().state);
    revision_ = updated.value().revision;
    statusText_ = QStringLiteral("已保存 · 修订 %1").arg(static_cast<qlonglong>(revision_));
    refresh();
    configurePlayback();
    schedulePreview();
    return true;
} catch (const std::exception&) {
    statusText_ = QStringLiteral("无法保存磁盘项目");
    emit changed();
    return false;
}

void EditorViewModel::appendClip() {
    if (savedProject()) return;
    de::AddClipCommand command;
    command.assetId = de::Uuid::generate();  // placeholder until media import lands
    command.sourceIn = 0;
    command.sourceLength = 120;  // 4 s at 29.97
    command.name = "S" + std::to_string(state_.primary.size() + 1);
    command.placement = de::PrimaryPlacement{std::nullopt};
    if (execute(command)) {
        selectedIndex_ = static_cast<int>(clips_.size()) - 1;
        refresh();
    }
}

void EditorViewModel::insertGap() {
    if (savedProject()) return;
    de::InsertGapCommand command;
    command.lengthFrames = 30;
    if (selectedIndex_ >= 0 && selectedIndex_ < static_cast<int>(clips_.size())) {
        const auto id = de::Uuid::parse(clips_.at(selectedIndex_)
                                            .toMap()
                                            .value("id")
                                            .toString()
                                            .toStdString());
        if (id) command.beforeSegmentId = *id;
    }
    execute(command);
}

void EditorViewModel::splitAtPlayhead() {
    if (selectedIndex_ < 0) {
        statusText_ = QStringLiteral("请先选择一个片段");
        emit changed();
        return;
    }
    de::SplitClipCommand command;
    const auto id = de::Uuid::parse(
        clips_.at(selectedIndex_).toMap().value("id").toString().toStdString());
    if (!id) return;
    command.clipId = *id;
    command.atProjectFrame = playhead_;
    execute(command);
}

void EditorViewModel::removeSelected() {
    if (selectedIndex_ < 0) return;
    const auto id = de::Uuid::parse(
        clips_.at(selectedIndex_).toMap().value("id").toString().toStdString());
    if (!id) return;
    de::DeleteSegmentCommand command;
    command.clipId = *id;
    command.policy = de::AttachedPolicy::Cascade;
    if (execute(command)) {
        selectedIndex_ = -1;
        refresh();
    }
}

void EditorViewModel::undo() {
    if (savedProject() || exportBusy_) return;
    de::WriteContext context;
    context.principal = principal_;
    context.scope = de::ScopeId::project(projectId_);
    context.expectedRevision = revision_;
    context.requestKey = de::Uuid::generate();
    auto result = service_.historyStep(projectId_, de::HistoryDirection::Undo,
                                       historyId_, context);
    if (!result) {
        reportError(result.error());
        return;
    }
    appliedHistory_ = std::max<std::int64_t>(0, appliedHistory_ - 1);
    canUndo_ = appliedHistory_ > 0;
    canRedo_ = true;
    historyId_ = result.value().historyId;
    statusText_ = QStringLiteral("已撤销");
    refresh();
}

void EditorViewModel::redo() {
    if (savedProject() || exportBusy_) return;
    de::WriteContext context;
    context.principal = principal_;
    context.scope = de::ScopeId::project(projectId_);
    context.expectedRevision = revision_;
    context.requestKey = de::Uuid::generate();
    auto result = service_.historyStep(projectId_, de::HistoryDirection::Redo,
                                       historyId_, context);
    if (!result) {
        reportError(result.error());
        return;
    }
    appliedHistory_ += 1;
    canUndo_ = true;
    historyId_ = result.value().historyId;
    statusText_ = QStringLiteral("已重做");
    refresh();
}

void EditorViewModel::selectClip(int index) {
    if (index < -1 || index >= clips_.size()) return;
    selectedIndex_ = index;
    refresh();
}

bool EditorViewModel::updatePlayhead(int frame) {
    const auto next = std::clamp(frame, 0, std::max(0, durationFrames()));
    if (next == playhead_) return false;
    playhead_ = next;
    timecodeText_ = toQString(de::formatTimecode(playhead_, state_.profile.fps));
    emit changed();
    return true;
}

void EditorViewModel::setPlayhead(int frame) {
    if (!updatePlayhead(frame)) return;
    playback_.seek(playhead_);
    if (!playbackPlaying()) schedulePreview();
}

void EditorViewModel::stepFrames(int delta) { setPlayhead(playhead_ + delta); }

bool EditorViewModel::openSavedLibrary(const QUrl& directory) try {
    if (exportBusy_ || importBusy_ || !directory.isLocalFile()) return false;
    const auto path = QFileInfo(directory.toLocalFile()).canonicalFilePath();
    auto repository = de::SqliteProjectRepository::open({localPath(path), false, true});
    if (!repository) {
        reportError(repository.error());
        return false;
    }
    const auto projects = repository.value().listProjects();
    if (!projects) {
        reportError(projects.error());
        return false;
    }
    QVariantList list;
    for (const auto& project : projects.value()) {
        list.append(QVariantMap{{"id", toQString(project.id.str())}, {"name", toQString(project.name)},
                                {"revision", QString::number(static_cast<qlonglong>(project.revision))}});
    }
    selectedLibrary_ = path;
    savedProjects_ = std::move(list);
    statusText_ = savedProjects_.isEmpty() ? QStringLiteral("此库中暂无项目") : QStringLiteral("请选择要打开的项目");
    emit changed();
    return true;
} catch (const std::exception&) {
    statusText_ = QStringLiteral("无法读取项目库");
    emit changed();
    return false;
}

bool EditorViewModel::openSavedProject(const QString& id) try {
    if (exportBusy_ || importBusy_ || !libraryOpen()) return false;
    const auto projectId = de::Uuid::parse(id.toStdString());
    if (!projectId || projectId->isNil()) return false;
    auto repository = de::SqliteProjectRepository::open({localPath(selectedLibrary_), false, true});
    if (!repository) {
        reportError(repository.error());
        return false;
    }
    auto snapshot = repository.value().loadSnapshot(*projectId);
    if (!snapshot) {
        reportError(snapshot.error());
        return false;
    }

    QHash<QString, QString> paths;
    for (const auto& asset : snapshot.value().assets) {
        paths.insert(toQString(asset.id.str()), QString::fromStdU16String(asset.path.u16string()));
    }
    state_ = std::move(snapshot.value().state);
    revision_ = snapshot.value().revision;
    projectId_ = *projectId;
    projectLibrary_ = selectedLibrary_;
    assetPaths_ = std::move(paths);
    selectedIndex_ = -1;
    playhead_ = 0;
    canUndo_ = false;
    canRedo_ = false;
    statusText_ = QStringLiteral("已打开磁盘项目 · 修订 %1").arg(static_cast<qlonglong>(revision_));
    exportStatus_.clear();
    importStatus_.clear();
    refresh();
    configurePlayback();
    schedulePreview();
    return true;
} catch (const std::exception&) {
    statusText_ = QStringLiteral("无法读取磁盘项目");
    emit changed();
    return false;
}

void EditorViewModel::configureFfmpeg(const QUrl& executable) {
    if (exportBusy_ || importBusy_) return;
    const auto candidate = executable.isLocalFile() ? executable.toLocalFile() : QString{};
    if (!isExecutable(candidate)) {
        statusText_ = QStringLiteral("请选择可运行的本机 FFmpeg 程序");
    } else {
        ffmpeg_ = QFileInfo(candidate).canonicalFilePath();
        statusText_ = QStringLiteral("FFmpeg 已配置");
        configurePlayback();
        schedulePreview();
    }
    emit changed();
}

void EditorViewModel::exportSavedProject(const QUrl& destination) {
    if (!exportAvailable() || !destination.isLocalFile()) return;
    const auto output = destination.toLocalFile();
    const QFileInfo file(output);
    if (!file.isAbsolute() || file.suffix() != QStringLiteral("mp4") || file.exists()) {
        finishExport(QStringLiteral("请选择一个尚不存在的 .mp4 文件"));
        return;
    }
    const auto plan = de::buildPrimaryExportPlan(state_, revision_);
    if (!plan) {
        finishExport(toQString(plan.error().message));
        return;
    }
    exportDiagnostics_.clear();
    exportBusy_ = true;
    exportStatus_ = QStringLiteral("正在导出 MP4…");
    statusText_ = exportStatus_;
    emit changed();
    exportWorker_.start(appProgram(QStringLiteral("DramaMediaWorker.exe")),
                        {QStringLiteral("export-project"), projectLibrary_, toQString(projectId_.str()),
                         ffmpeg_, output, QStringLiteral("h264_mf"),
                         QString::number(static_cast<qlonglong>(revision_))});
}

void EditorViewModel::finishExport(const QString& message) {
    exportBusy_ = false;
    exportStatus_ = message;
    statusText_ = message;
    emit changed();
}

void EditorViewModel::configurePlayback() {
    const auto worker = appProgram(QStringLiteral("DramaMediaWorker.exe"));
    const auto plan = savedProject() && !ffmpeg_.isEmpty() && isExecutable(worker)
        ? de::buildPrimaryExportPlan(state_, revision_) : de::Result<de::RenderPlan>{};
    if (!plan) {
        playback_.configure({}, {}, 0);
        return;
    }
    playback_.configure(worker, {projectLibrary_, toQString(projectId_.str()), ffmpeg_, QStringLiteral("h264_mf"),
                                QString::number(static_cast<qlonglong>(revision_))}, durationFrames());
}

void EditorViewModel::togglePlayback() { playback_.toggle(playhead_); }

bool EditorViewModel::createProject(const QUrl& parentDirectory, const QString& name) try {
    if (importBusy_ || exportBusy_ || !parentDirectory.isLocalFile()) return false;
    const auto title = name.trimmed();
    static const QRegularExpression invalid(QStringLiteral(R"([\x00-\x1F<>:"/\\|?*])"));
    const auto parent = QFileInfo(parentDirectory.toLocalFile()).canonicalFilePath();
    if (title.isEmpty() || title.size() > 80 || title.endsWith('.') || title.contains(invalid) ||
        parent.isEmpty() || !QFileInfo(parent).isDir()) {
        statusText_ = QStringLiteral("请选择有效目录并输入项目名称");
        emit changed();
        return false;
    }
    const auto folder = QDir(parent).filePath(title + QStringLiteral(".dramalib"));
    std::error_code error;
    if (!std::filesystem::create_directory(localPath(folder), error)) {
        statusText_ = QStringLiteral("无法创建新素材库，请检查权限或更换名称");
        emit changed();
        return false;
    }
    de::EditorService initializer;
    const auto created = initializer.createProject(de::Uuid::generate(), title.toStdString(), {30, 1}, 1920, 1080);
    if (!created) { reportError(created.error()); return false; }
    const auto snapshot = initializer.read({created.value()}, principal_);
    if (!snapshot) { reportError(snapshot.error()); return false; }
    {
        auto repository = de::SqliteProjectRepository::open({localPath(folder), true, false});
        if (!repository) { reportError(repository.error()); return false; }
        const auto saved = repository.value().save(snapshot.value().state, 0, "create_primary_project", "{}", "{}", principal_.id);
        if (!saved) { reportError(saved.error()); return false; }
    }
    return openSavedLibrary(QUrl::fromLocalFile(folder)) && openSavedProject(toQString(created.value().str()));
} catch (const std::exception&) {
    statusText_ = QStringLiteral("无法创建磁盘项目");
    emit changed();
    return false;
}

void EditorViewModel::importMedia(const QUrl& source) {
    if (!importAvailable() || !source.isLocalFile()) return;
    const auto canonical = QFileInfo(source.toLocalFile()).canonicalFilePath();
    const QFileInfo file(canonical);
    if (canonical.isEmpty() || !file.isFile()) {
        importStatus_ = QStringLiteral("素材文件不可用");
        statusText_ = importStatus_;
        emit changed();
        return;
    }
    importPath_ = canonical;
    importMtime_ = file.lastModified();
    importSize_ = file.size();
    importBusy_ = true;
    importStatus_ = QStringLiteral("正在检查素材…");
    statusText_ = importStatus_;
    emit changed();
    importWorker_.start(appProgram(QStringLiteral("DramaMediaWorker.exe")),
                        {QStringLiteral("probe-media"), ffmpeg_, importPath_});
}

void EditorViewModel::finishImport(int code) try {
    if (!importBusy_) return;
    importBusy_ = false;
    const auto setStatus = [this](const QString& message) {
        importStatus_ = message;
        statusText_ = message;
        emit changed();
    };
    bool ok = false;
    const auto frames = importWorker_.readAllStandardOutput().trimmed().toLongLong(&ok);
    if (code != 0 || !ok || frames <= 0 || frames > de::kMaxTimelineFrames) {
        setStatus(QStringLiteral("无法导入：请选择含视频和音频轨的可读取素材"));
        return;
    }
    const QFileInfo file(importPath_);
    if (!file.isFile() || file.size() != importSize_ || file.lastModified() != importMtime_) {
        setStatus(QStringLiteral("素材在检查期间发生变化，请重新选择"));
        return;
    }
    auto repository = de::SqliteProjectRepository::open({localPath(projectLibrary_), false, false});
    if (!repository) { setStatus(toQString(repository.error().message)); return; }
    auto updated = de::appendImportedMedia(repository.value(), state_, revision_, localPath(importPath_), frames, principal_);
    if (!updated) {
        setStatus(updated.error().code == de::ErrorCode::RevisionMismatch
                      ? QStringLiteral("磁盘项目有新修订，请重新打开后再导入") : toQString(updated.error().message));
        return;
    }
    playhead_ = durationFrames();
    state_ = std::move(updated.value().state);
    revision_ = updated.value().revision;
    assetPaths_.insert(toQString(state_.primary.back().media.assetId.str()), importPath_);
    selectedIndex_ = static_cast<int>(state_.primary.size()) - 1;
    importStatus_ = QStringLiteral("素材已追加并保存");
    statusText_ = importStatus_;
    refresh();
    configurePlayback();
    schedulePreview();
} catch (const std::exception&) {
    importBusy_ = false;
    importStatus_ = QStringLiteral("无法保存导入的素材");
    statusText_ = importStatus_;
    emit changed();
}

void EditorViewModel::schedulePreview() {
    ++requestedPreview_;
    previewTimer_.stop();
    const auto previous = previewImage_.toLocalFile();
    previewImage_.clear();
    if (!previous.isEmpty()) QFile::remove(previous);
    if (!savedProject()) previewStatus_ = QStringLiteral("打开已保存的项目以预览素材帧");
    else if (ffmpeg_.isEmpty()) previewStatus_ = QStringLiteral("请在任务面板选择 FFmpeg");
    else if (playhead_ >= durationFrames()) previewStatus_ = QStringLiteral("此处没有画面");
    else {
        previewStatus_ = QStringLiteral("正在读取画面…");
        previewTimer_.start();
    }
    emit previewChanged();
}

void EditorViewModel::startPreview() {
    if (previewWorker_.state() != QProcess::NotRunning || !savedProject() || ffmpeg_.isEmpty() ||
        playhead_ >= durationFrames()) return;
    const auto plan = de::buildPrimaryExportPlan(state_, revision_);
    const auto worker = appProgram(QStringLiteral("DramaMediaWorker.exe"));
    if (!plan || !previewDirectory_.isValid() || !isExecutable(worker)) {
        previewStatus_ = plan ? QStringLiteral("预览工作进程不可用") : toQString(plan.error().message);
        emit previewChanged();
        return;
    }
    const auto& items = plan.value().items;
    const auto item = std::find_if(items.begin(), items.end(), [this](const auto& clip) {
        return playhead_ >= clip.timelineStart && playhead_ - clip.timelineStart < clip.lengthFrames;
    });
    if (item == items.end()) return;
    const auto source = assetPaths_.value(toQString(item->media.assetId.str()));
    if (source.isEmpty()) {
        previewStatus_ = QStringLiteral("素材路径不可用");
        emit previewChanged();
        return;
    }
    runningPreview_ = requestedPreview_;
    previewJobPath_ = previewDirectory_.filePath(QString::number(static_cast<qulonglong>(runningPreview_)) +
                                                QStringLiteral(".png"));
    const auto frame = item->media.sourceIn + playhead_ - item->timelineStart;
    previewWorker_.start(worker, {QStringLiteral("preview-frame"), ffmpeg_, source,
                                  QString::number(static_cast<qlonglong>(frame)), previewJobPath_});
}

void EditorViewModel::finishPreview(int exitCode) {
    const auto path = std::exchange(previewJobPath_, {});
    if (runningPreview_ != requestedPreview_) {
        if (!path.isEmpty()) QFile::remove(path);
        if (savedProject() && !ffmpeg_.isEmpty() && playhead_ < durationFrames()) previewTimer_.start();
        return;
    }
    if (exitCode == 0 && QFileInfo(path).size() > 0) {
        previewImage_ = QUrl::fromLocalFile(path);
        previewStatus_.clear();
    } else {
        if (!path.isEmpty()) QFile::remove(path);
        previewStatus_ = exitCode == 66 ? QStringLiteral("素材文件不可用") : QStringLiteral("无法读取该帧");
    }
    emit previewChanged();
}
