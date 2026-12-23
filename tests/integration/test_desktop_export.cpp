#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>
#include <string_view>

#include "EditorViewModel.h"
#include "drama/TimelineEditor.h"
#include "drama/storage/SqliteProjectRepository.h"

namespace {

bool check(bool condition, const char* message) {
    if (!condition) qCritical() << message;
    return condition;
}

int verifyLibraryOpen() {
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    const auto directory = temporary.filePath(QStringLiteral("短剧 & 库.dramalib"));
    const auto source = temporary.filePath(QStringLiteral("样片.mkv"));
    QFile placeholder(source);
    if (!placeholder.open(QIODevice::WriteOnly) || placeholder.write("fixture") != 7) return 1;
    placeholder.close();
    auto opened = de::SqliteProjectRepository::open({directory.toStdU16String(), true});
    if (!check(opened.isOk(), "Cannot open fixture database")) return 1;
    de::StoredProject project;
    project.state.profile.projectId = de::Uuid::generate();
    project.state.profile.eventId = de::Uuid::generate();
    project.state.profile.name = "桌面保存项目";
    project.state.profile.fps = {30, 1};
    de::AddClipCommand clip;
    clip.assetId = de::Uuid::generate();
    clip.sourceIn = 5;
    clip.sourceLength = 8;
    if (!de::TimelineEditor::apply(project.state, clip)) return 1;
    project.assets.push_back({clip.assetId, source.toStdU16String()});
    project.revision = 1;
    if (!opened.value().saveSnapshot(project, "create", "{}", "{}", "test")) return 1;

    EditorViewModel editor;
    if (!check(editor.openSavedLibrary(QUrl::fromLocalFile(directory)) && editor.savedProjects().size() == 1,
               "Cannot list saved projects")) return 1;
    const auto selected = editor.savedProjects().front().toMap();
    const auto projectId = selected.value(QStringLiteral("id")).toString();
    if (!check(editor.openSavedProject(projectId), "Cannot load saved project")) return 1;
    EditorViewModel stale;
    if (!check(stale.openSavedLibrary(QUrl::fromLocalFile(directory)) && stale.openSavedProject(projectId),
               "Cannot open the original revision in a second view")) return 1;

    editor.appendClip();
    if (!check(editor.savedProject() && editor.durationFrames() == 8 && editor.clips().size() == 1,
               "Append should not change a saved project")) return 1;
    const auto shown = editor.clips().front().toMap();
    if (!check(shown.value(QStringLiteral("sourceIn")).toLongLong() == 5 &&
               shown.value(QStringLiteral("name")).toString() == QStringLiteral("样片.mkv"),
               "Wrong source start or asset label in desktop view")) return 1;

    editor.selectClip(0);
    editor.setPlayhead(3);
    editor.splitAtPlayhead();
    if (!check(editor.durationFrames() == 8 && editor.clips().size() == 2 &&
               editor.clips().front().toMap().value(QStringLiteral("length")).toLongLong() == 3,
               "Split should preserve duration and leave three frames on the left")) return 1;
    editor.selectClip(0);
    editor.removeSelected();
    if (!check(editor.durationFrames() == 5 && editor.clips().size() == 1,
               "Removing the left segment should leave five frames")) return 1;

    stale.selectClip(0);
    stale.setPlayhead(2);
    stale.splitAtPlayhead();
    if (!check(stale.statusText().contains(QStringLiteral("REVISION_MISMATCH")) &&
               stale.durationFrames() == 8 && stale.clips().size() == 1 &&
               stale.clips().front().toMap() == shown,
               "The stale split must report a revision mismatch and preserve its original view")) return 1;

    EditorViewModel reopened;
    if (!check(reopened.openSavedLibrary(QUrl::fromLocalFile(directory)) &&
               reopened.savedProjects().size() == 1 && reopened.openSavedProject(projectId),
               "Cannot reopen the edited project")) return 1;
    const auto saved = reopened.savedProjects().front().toMap();
    if (!check(reopened.savedProject() && reopened.durationFrames() == 5 &&
               reopened.clips().size() == 1 && saved.value(QStringLiteral("revision")).toLongLong() == 3,
               "Expected revision three with one five-frame clip")) return 1;
    const auto remaining = reopened.clips().front().toMap();
    return check(remaining.value(QStringLiteral("sourceIn")).toLongLong() == 8 &&
                 remaining.value(QStringLiteral("length")).toLongLong() == 5 &&
                 remaining.value(QStringLiteral("name")).toString() == QStringLiteral("样片.mkv"),
                 "Reopened clip must preserve the edited source range and original asset label") ? 0 : 1;
}

int verifyExport(const QStringList& args) {
    EditorViewModel editor;
    if (!check(editor.openSavedLibrary(QUrl::fromLocalFile(args[1])) && editor.openSavedProject(args[2]),
               "Cannot load export fixture")) return 1;
    if (args.size() == 6) {
        if (!check(editor.durationFrames() == 18 && !editor.clips().isEmpty(),
                   "Expected the original eighteen-frame export fixture")) return 1;
        const auto clipCount = editor.clips().size();
        editor.selectClip(0);
        editor.setPlayhead(5);
        editor.splitAtPlayhead();
        if (!check(editor.durationFrames() == 18 && editor.clips().size() == clipCount + 1,
                   "Could not split the first export clip at frame five")) return 1;
        editor.selectClip(0);
        editor.removeSelected();
        if (!check(editor.durationFrames() == 13 && editor.clips().size() == clipCount,
                   "Edited export fixture must contain thirteen frames")) return 1;
    }
    editor.configureFfmpeg(QUrl::fromLocalFile(args[3]));
    if (!check(editor.exportAvailable(), "Worker or FFmpeg unavailable")) return 1;
    QEventLoop wait;
    QObject::connect(&editor, &EditorViewModel::changed, &wait, [&] {
        if (!editor.exportBusy()) wait.quit();
    });
    QTimer::singleShot(30'000, &wait, &QEventLoop::quit);
    editor.exportSavedProject(QUrl::fromLocalFile(args[4]));
    if (editor.exportBusy()) wait.exec();
    qInfo().noquote() << editor.exportStatus();
    return check(!editor.exportBusy() && editor.exportStatus() == QStringLiteral("MP4 导出完成") &&
                 QFile::exists(args[4]), "Desktop export did not finish") ? 0 : 1;
}

}  // namespace

static int verifyPreview(const QStringList& args) {
    EditorViewModel editor;
    editor.configureFfmpeg(QUrl::fromLocalFile(args[4]));
    if (!check(editor.openSavedLibrary(QUrl::fromLocalFile(args[2])) && editor.openSavedProject(args[3]),
               "Cannot load preview fixture")) return 1;
    const auto hasColor = [&](bool red) {
        QEventLoop wait;
        QObject::connect(&editor, &EditorViewModel::previewChanged, &wait, [&] {
            if (editor.previewStatus() != QStringLiteral("正在读取画面…")) wait.quit();
        });
        QTimer::singleShot(12'000, &wait, &QEventLoop::quit);
        if (editor.previewStatus() == QStringLiteral("正在读取画面…")) wait.exec();
        const QImage image(editor.previewImage().toLocalFile());
        if (image.size() != QSize(640, 360)) {
            qCritical().noquote() << editor.previewStatus();
            return false;
        }
        const auto color = image.pixelColor(320, 180);
        return red ? color.red() > 200 && color.blue() < 50
                   : color.blue() > 200 && color.red() < 50;
    };
    if (!check(editor.durationFrames() == 3 && hasColor(true), "Frame 0 should be red")) return 1;
    editor.setPlayhead(1);
    if (!check(hasColor(false), "Frame 1 should be blue")) return 1;
    editor.setPlayhead(0);
    editor.setPlayhead(1);
    editor.setPlayhead(2);
    if (!check(hasColor(true), "Only the latest scrub should publish a red frame 2")) return 1;
    editor.setPlayhead(3);
    return check(editor.previewImage().isEmpty(), "Project end must clear preview") ? 0 : 1;
}

static int verifyPlayback(const QStringList& args) {
    EditorViewModel editor;
    editor.configureFfmpeg(QUrl::fromLocalFile(args[4]));
    if (!check(editor.openSavedLibrary(QUrl::fromLocalFile(args[2])) && editor.openSavedProject(args[3]) &&
               editor.playbackAvailable() && editor.durationFrames() > 75, "Cannot load playback fixture")) return 1;
    const auto waitFor = [&](auto condition) {
        if (condition()) return true;
        QEventLoop loop;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &loop, [&] { if (condition()) loop.quit(); });
        QTimer::singleShot(12'000, &loop, &QEventLoop::quit);
        timer.start(10);
        loop.exec();
        if (!condition()) qCritical().noquote() << editor.playbackStatus();
        return condition();
    };
    editor.togglePlayback();
    if (!check(waitFor([&] { return editor.playbackPlaying() && editor.playhead() >= 32; }),
               "Playback did not cross the first cut")) return 1;
    editor.togglePlayback();
    if (!check(waitFor([&] { return !editor.playbackPlaying(); }), "Playback did not pause")) return 1;
    editor.setPlayhead(48);
    editor.togglePlayback();
    if (!check(waitFor([&] { return editor.playbackPlaying() && editor.playhead() >= 54; }),
               "Playback did not resume after seeking")) return 1;
    if (!check(waitFor([&] { return !editor.playbackPlaying() && editor.playhead() == editor.durationFrames() - 1; }),
               "Playback did not finish at the project's last frame")) return 1;
    return 0;
}

static int verifyImport(const QStringList& args) {
    EditorViewModel editor;
    editor.configureFfmpeg(QUrl::fromLocalFile(args[3]));
    const auto folder = QUrl::fromLocalFile(args[2]);
    const auto name = QStringLiteral("导入验收");
    if (!check(editor.createProject(folder, name) && editor.importAvailable() && editor.clips().isEmpty(),
               "Cannot create empty project")) return 1;
    if (!check(!editor.createProject(folder, name), "Existing library must not be overwritten")) return 1;
    const auto import = [&](const QString& path) {
        QEventLoop loop;
        QObject::connect(&editor, &EditorViewModel::changed, &loop, [&] {
            if (!editor.importBusy()) loop.quit();
        });
        QTimer::singleShot(15'000, &loop, &QEventLoop::quit);
        editor.importMedia(QUrl::fromLocalFile(path));
        if (!editor.importBusy()) return false;
        loop.exec();
        qInfo().noquote() << editor.importStatus();
        return !editor.importBusy();
    };
    if (!check(import(args[4]) && editor.durationFrames() == 30 && editor.clips().size() == 1,
               "Cannot append imported video")) return 1;
    if (!check(import(args[5]) && editor.durationFrames() == 30 && editor.clips().size() == 1 &&
               editor.importStatus().contains(QStringLiteral("无法导入")), "Invalid import altered the project")) return 1;
    const auto project = editor.savedProjects().front().toMap().value(QStringLiteral("id")).toString();
    const auto library = QDir(args[2]).filePath(QStringLiteral("导入验收.dramalib"));
    const auto reopened = de::SqliteProjectRepository::open({library.toStdU16String(), false, true});
    if (!check(reopened.isOk(), "Cannot reopen imported project library")) return 1;
    const QStringList exportArgs{args.front(), library, project, args[3], args[6]};
    return verifyExport(exportArgs);
}

int main(int argc, char* argv[]) {
    if (argc == 5 && std::string_view(argv[1]) == "--play") {
        QGuiApplication application(argc, argv);
        return verifyPlayback(application.arguments());
    }
    QCoreApplication application(argc, argv);
    const auto args = application.arguments();
    if (args.size() == 1) return verifyLibraryOpen();
    if (args.size() == 5 && args[1] == QStringLiteral("--preview")) return verifyPreview(args);
    if (args.size() == 7 && args[1] == QStringLiteral("--import")) return verifyImport(args);
    if (args.size() == 5 || (args.size() == 6 && args[5] == QStringLiteral("--edit"))) return verifyExport(args);
    return 64;
}
