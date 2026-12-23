#include "StudioModel.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItemGrabResult>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <cmath>

namespace {

bool check(bool condition, const QString& label) {
    if (!condition) qCritical().noquote() << "FAILED" << label;
    return condition;
}

bool waitJob(StudioModel& model, int timeout = 45000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (model.busy() && elapsed.elapsed() < timeout) QTest::qWait(20);
    return check(!model.busy(), "Job timed out: " + model.status());
}

QVariantMap first(const QVariantList& list, const QString& field, const QString& value) {
    for (const auto& item : list) if (item.toMap().value(field).toString() == value) return item.toMap();
    return {};
}

bool runTool(const QString& exe, const QStringList& args, QByteArray* output = nullptr) {
    QProcess process;
    process.start(exe, args, QIODevice::ReadOnly);
    if (!process.waitForFinished(30000) || process.exitCode()) {
        qCritical().noquote() << process.errorString() << process.readAllStandardError().right(500);
        return false;
    }
    if (output) *output = process.readAllStandardOutput();
    return true;
}

QQuickItem* visualItem(QQuickItem* root, const QString& name);

template<typename Predicate>
bool waitUntil(Predicate ready, int timeout = 5000) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < timeout) QTest::qWait(20);
    return ready();
}

QImage renderedTile(QQuickItem* tile) {
    if (!tile) return {};
    const auto grab = tile->grabToImage(QSize(96, 54));
    if (!grab || !waitUntil([&] { return !grab->image().isNull(); })) return {};
    return grab->image();
}

bool moviePreviews(StudioModel& model, QQuickWindow* window) {
    const auto asset = model.selection().value("assetId").toString();
    const auto name = "filmstrip_" + model.selectedId() + "_";
    const auto lookup = [window](const QString& key) { return visualItem(window->contentItem(), key); };
    const auto ready = [](const QQuickItem* item) {
        return item && item->property("status").toInt() == 1 &&
               item->property("source").toUrl().host() == "studioframes" &&
               item->property("requested").toInt() == item->property("frameNumber").toInt();
    };
    if (!check(waitUntil([&] { return ready(lookup(name + "0")) && ready(lookup(name + "5")); }),
               "Timeline video frames ready")) return false;
    QPointer<QQuickItem> a = lookup(name + "0");
    QPointer<QQuickItem> b = lookup(name + "5");
    const auto start = renderedTile(a);
    const auto later = renderedTile(b);
    if (!check(a && b && !start.isNull() && !later.isNull() && start != later &&
               a->property("frameNumber").toInt() == 0 && b->property("frameNumber").toInt() > 0,
               "Filmstrip decodes different pictures along the clip")) return false;
    QPointer<QQuickItem> preview = lookup("thumbnail_" + asset);
    if (!check(preview && preview->isVisible(), "Video card visible")) return false;
    const auto cursor = model.frame();
    const auto selected = model.selectedId();
    QTest::mouseMove(window, preview->mapToScene({preview->width() * 0.70, preview->height() * 0.6}).toPoint());
    if (!check(waitUntil([&] { return ready(preview) && preview->property("requested").toInt() >= 40; }) &&
               model.frame() == cursor && model.selectedId() == selected && model.sourceId().isEmpty(),
               "Skimming previews 70 percent of the movie without seeking the project")) return false;
    const auto capture = qEnvironmentVariable("DRAMAEDITOR_TEST_CAPTURE");
    if (!capture.isEmpty() && !window->grabWindow().save(QDir(capture).filePath("studio-video.png"))) return false;
    QTest::mouseMove(window, QPoint(18, 10));
    if (!check(waitUntil([&] { return preview && !preview->property("usingFrame").toBool(); }),
               "Leaving the card restores its poster")) return false;
    qInfo() << "Verified distinct video thumbnails and non-destructive browser skimming";
    return true;
}

int trackCenter(QQuickWindow* window, const QString& track) {
    auto* label = visualItem(window->contentItem(), "timelineTrack_" + track);
    return label ? label->mapToScene(label->boundingRect().center()).toPoint().y() : -1;
}

bool dropLocalFiles(QQuickWindow* window, const QString& target, const QList<QUrl>& urls, const QString& track = {}) {
    auto* item = visualItem(window->contentItem(), target);
    if (!item || !item->isVisible()) return false;
    auto at = item->mapToScene({item->width() * 0.45, item->height() * 0.5}).toPoint();
    if (!track.isEmpty()) at.setY(trackCenter(window, track));
    QMimeData data;
    data.setUrls(urls);
    QDragEnterEvent enter(at, Qt::CopyAction, &data, Qt::LeftButton, {});
    QCoreApplication::sendEvent(window, &enter);
    QDragMoveEvent move(at, Qt::CopyAction, &data, Qt::LeftButton, {});
    QCoreApplication::sendEvent(window, &move);
    QDropEvent drop(at, Qt::CopyAction, &data, Qt::NoButton, {});
    QCoreApplication::sendEvent(window, &drop);
    return drop.isAccepted();
}

bool editingTools(StudioModel& model, const QDir& work, const QString& video, QQuickWindow* window) {
    if (!model.newProject(QUrl::fromLocalFile(work.path()), "时间线操作")) return false;
    model.importFiles({QUrl::fromLocalFile(video)}, "local");
    if (!waitJob(model) || !check(model.frames() == 60, "Load video with sound")) return false;
    auto* timeline = visualItem(window->contentItem(), "timelineWorkspace");
    if (!timeline) return false;
    timeline->forceActiveFocus();
    QTest::qWait(100);
    const auto point = visualItem(window->contentItem(), "timelineSurface");
    if (!check(point != nullptr, "Timeline input surface")) return false;
    const auto center = point->mapToScene(point->boundingRect().center()).toPoint();
    QTest::keyClick(window, Qt::Key_Z);
    QTest::mouseClick(window, Qt::LeftButton, {}, center);
    if (!check(timeline->property("manualScale").toReal() > 0, "Click zoom")) return false;
    QTest::keyClick(window, Qt::Key_H);
    const auto offset = timeline->property("scrollX").toReal();
    QTest::mousePress(window, Qt::LeftButton, {}, center);
    QTest::mouseMove(window, center - QPoint(40, 0), 15);
    QTest::mouseRelease(window, Qt::LeftButton, {}, center - QPoint(40, 0));
    if (!check(timeline->property("scrollX").toReal() > offset, "Hand pan")) return false;
    QTest::keyClick(window, Qt::Key_V);
    QTest::keyClick(window, Qt::Key_Z, Qt::ShiftModifier);
    QTest::keyClick(window, Qt::Key_S);
    if (!check(!timeline->property("snapping").toBool() && timeline->property("manualScale").toReal() == 0,
               "Toggle snap and fit")) return false;
    const auto videoId = model.selectedId();
    auto* shot = visualItem(window->contentItem(), "timelineClip_" + videoId);
    auto* snapButton = visualItem(window->contentItem(), "timelineSnap");
    if (!check(shot && snapButton && !snapButton->property("active").toBool(), "Snap button state")) return false;
    const auto origin = shot->mapToScene(shot->boundingRect().center()).toPoint();
    const auto dest = origin + QPoint(qRound(timeline->property("pxPerFrame").toDouble() * 11), 0);
    QTest::mousePress(window, Qt::LeftButton, {}, origin);
    QTest::mouseMove(window, dest, 20);
    QTest::mouseRelease(window, Qt::LeftButton, {}, dest);
    QTest::qWait(100);
    if (!check(model.frames() == 71 && model.selection()["start"] == 11 &&
               model.clips().first().toMap()["kind"] == "gap", "Mouse release preserves free V1 position")) return false;
    model.undo();
    if (!check(model.frames() == 60 && model.selection()["start"] == 0, "Undo free move")) return false;
    model.redo();
    if (!check(model.selection()["start"] == 11, "Redo free move")) return false;
    model.undo();
    model.seek(24);
    model.split();
    const auto rightId = model.selectedId();
    model.moveClip(rightId, 25);
    if (!check(model.selection()["start"] == 25, "One frame gap stays open")) return false;
    model.moveClip(rightId, 23);
    if (!check(model.selection()["start"] == 25 && model.status().contains("重叠"), "Protect neighboring clip")) return false;
    model.select(videoId);
    model.trimClip(videoId, 3, -3);
    if (!check(model.selection()["start"] == 3 && first(model.clips(), "id", rightId)["start"] == 25,
               "Free trim leaves neighbor in place")) return false;
    model.remove();
    if (!check(first(model.clips(), "id", rightId)["start"] == 25, "Free delete keeps neighboring shot")) return false;
    const auto freeProject = model.projectPath();
    if (!check(model.openRecent(freeProject) && model.openProject(model.projects().first().toMap()["id"].toString()) &&
               !model.snapping() && first(model.clips(), "id", rightId)["start"] == 25,
               "Free timeline reopens with space intact")) return false;
    QTest::mouseClick(window, Qt::LeftButton, {}, snapButton->mapToScene(snapButton->boundingRect().center()).toPoint());
    if (!check(model.snapping() && timeline->property("snapping").toBool(), "Toolbar restores snapping")) return false;
    if (!model.newProject(QUrl::fromLocalFile(work.path()), "吸附恢复")) return false;
    model.importFiles({QUrl::fromLocalFile(video)}, "local");
    if (!waitJob(model) || !check(model.frames() == 60, "Reload normal timeline")) return false;
    const auto original = model.selection()["assetId"];
    model.moveClip(model.selectedId(), 11);
    if (!check(model.selection()["start"] == 0, "Restored magnetic placement")) return false;
    model.moveClip(model.selectedId(), 11, true);
    if (!check(model.selection()["start"] == 11 && model.snapping(), "Temporary snap bypass")) return false;
    model.undo();
    timeline->forceActiveFocus();
    qInfo() << "Verified actual V1 drag, one-frame gap, trim/delete, save/reopen, toolbar, S and temporary bypass";
    model.seek(15);
    QTest::keyClick(window, Qt::Key_M);
    if (!check(model.markers().size() == 1 && model.markers().first().toMap()["frame"] == 15, "M sets marker")) return false;
    const auto mark = model.markers().first().toMap()["id"].toString();
    model.removeMarker(mark);
    if (!check(model.markers().isEmpty(), "Remove marker")) return false;
    model.undo();
    QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier);
    if (!check(model.clips().size() == 2 && model.selection()["sourceIn"] == 15, "Ctrl+K splits at marker")) return false;
    model.undo();
    QTest::keyClick(window, Qt::Key_Q);
    if (!check(model.frames() == 45 && model.selection()["sourceIn"] == 15, "Q removes left")) return false;
    model.seek(30);
    QTest::keyClick(window, Qt::Key_W);
    if (!check(model.frames() == 30 && model.selection()["sourceIn"] == 15, "W removes right")) return false;
    model.undo();
    model.undo();
    model.seek(15);
    QTest::keyClick(window, Qt::Key_H, Qt::AltModifier);
    if (!check(model.selection()["settings"].toMap()["flipX"].toBool(), "Mirror shortcut")) return false;
    model.freezeFrame();
    if (!waitJob(model) || !check(model.frames() == 150 && model.clips().size() == 3 &&
        model.selection()["kind"] == "image" && model.selection()["start"] == 15 &&
        model.selection()["length"] == 90 && model.selection()["settings"].toMap()["flipX"].toBool() &&
        model.clips().last().toMap()["sourceIn"] == 15, "Freeze splits and inserts: " + model.status())) return false;
    model.undo();
    if (!check(model.frames() == 60 && model.clips().size() == 1 && model.assets().size() == 1, "Undo entire freeze")) return false;
    model.reverseClip();
    model.cancelJob();
    if (!waitJob(model) || !check(model.assets().size() == 1 && model.selection()["assetId"] == original,
                                  "Cancel reverse without changing the edit")) return false;
    model.seek(10);
    model.trimAtPlayhead(true);
    model.seek(40);
    model.trimAtPlayhead(false);
    model.adjust("speed", 2.0, true);
    model.reverseClip();
    if (!waitJob(model) || !check(model.frames() == 20 && model.selection()["sourceIn"] == 0 &&
        model.selection()["assetId"] != original && model.selection()["hasAudio"].toBool() &&
        model.selection()["settings"].toMap()["speed"] == 2.0, "Reverse selected 40 frames: " + model.status())) return false;
    model.undo();
    if (!check(model.selection()["assetId"] == original && model.selection()["sourceIn"] == 10, "Undo reverse")) return false;
    model.redo();
    model.seek(10);
    model.freezeFrame();
    if (!waitJob(model) || !check(model.frames() == 110, "Freeze after reverse at 2x")) return false;
    const auto project = model.projectPath();
    if (!check(model.openRecent(project) && model.openProject(model.projects().first().toMap()["id"].toString()) &&
               model.markers().size() == 1 && model.markers().first().toMap()["id"] == mark &&
               model.frames() == 110 && model.clips().size() == 3 && model.selection()["kind"] == "image",
               "Reopen marker, reverse and freeze: " + model.status())) return false;
    QTest::qWait(300);
    const auto capture = qEnvironmentVariable("DRAMAEDITOR_TEST_CAPTURE");
    if (!capture.isEmpty()) window->grabWindow().save(QDir(capture).filePath("timeline-tools.png"));
    auto file = work.filePath("倒放镜像定格.mp4");
    if (!check(model.exportMp4(QUrl::fromLocalFile(file), 540, 18) && waitJob(model) &&
               QFileInfo(file).size() > 10000, "Export edited movie: " + model.status())) return false;
    const de::media::MediaTools tools{model.ffmpegPath(), model.ffprobePath()};
    const auto sample = [&](const QString& path, int frame) {
        return de::media::decodeStill(tools, path, frame / 30., 160).convertToFormat(QImage::Format_RGB32);
    };
    const auto near = [](const QImage& a, const QImage& b) {
        if (a.isNull() || a.size() != b.size()) return false;
        qint64 total = 0;
        for (int y = 0; y < a.height(); ++y)
            for (int x = 0; x < a.width(); ++x) total += std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y)));
        return double(total) / (a.width() * a.height()) < 5.0;
    };
    const auto frozen = sample(video, 29).mirrored(true, false);
    if (!check(near(sample(file, 0), sample(video, 49).mirrored(true, false)) &&
               near(sample(file, 12), frozen) && near(sample(file, 98), frozen) &&
               near(sample(file, 109), sample(video, 11).mirrored(true, false)),
               "Exported frames match mirrored reversed source, hold and resume")) return false;
    qInfo() << "Verified Q/W, Ctrl+K, marker persistence, mirror, freeze, reverse with audio, retime and output pixels";
    return true;
}

bool multiTrack(StudioModel& model, QQuickWindow* window, const QDir& work, const QString& video,
                const QString& photo, const QString& audio) {
    // Exercise both historical workspace formats without touching a real project.
    auto source = studio::Document::blank("旧版轨道");
    const auto cue = de::SequenceEdit::caption(source.state, {}, "旧字幕", 0, 20);
    if (!cue) return false;
    auto metadata = QJsonDocument::fromJson(source.metadata()).object();
    metadata.remove("rows");
    for (int version : {1, 2}) {
        metadata["studioVersion"] = version;
        de::StoredProject old;
        old.state = source.state;
        old.workspaceData = QJsonDocument(metadata).toJson().toStdString();
        studio::Document migrated;
        if (!check(migrated.fromStored(old, work.path()).isEmpty() &&
                   migrated.clipList().first().toMap()["track"] == "T1", "Open old project")) return false;
        old.workspaceData = migrated.metadata().toStdString();
        studio::Document restored;
        if (!check(restored.fromStored(old, work.path()).isEmpty() &&
                   restored.clipList() == migrated.clipList(), "Preserve old caption after upgrade")) return false;
    }
    if (!model.newProject(QUrl::fromLocalFile(work.path()), "多轨验收")) return false;
    model.importFiles({QUrl::fromLocalFile(video)}, "local");
    if (!waitJob(model) || !check(model.frames() == 60 && model.trackOrder() ==
        QStringList{"T1", "V3", "V2", "V1", "A1", "A2", "A3"}, "Default track order")) return false;
    const auto videoId = model.selectedId();
    const auto transfer = [&](const QString& id, const QString& lane) {
        QTest::qWait(100);
        auto* shot = visualItem(window->contentItem(), "timelineClip_" + id);
        auto* surface = visualItem(window->contentItem(), "timelineSurface");
        if (!shot || !surface) return false;
        const auto from = shot->mapToScene(shot->boundingRect().center()).toPoint();
        const auto bottom = surface->mapToScene({0, surface->height()}).toPoint().y();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        // Taller filmstrips can put the intended destination below the viewport.
        // Hold at the lower edge and wait for real autoscroll before releasing.
        if (trackCenter(window, lane) >= bottom - 8) {
            QTest::mouseMove(window, {from.x(), bottom - 4}, 25);
            if (!waitUntil([&] { return trackCenter(window, lane) < bottom - 10; }, 2500)) {
                QTest::mouseRelease(window, Qt::LeftButton, {}, from);
                return false;
            }
        }
        const QPoint to(from.x(), trackCenter(window, lane));
        QTest::mouseMove(window, to, 25);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QTest::qWait(80);
        return first(model.clips(), "id", id)["track"] == lane;
    };
    if (!check(transfer(videoId, "V3") && model.frames() == 60 && model.selection()["start"] == 0,
               "Drag V1 straight up to V3: " + model.status())) return false;
    if (!check(transfer(videoId, "V2") && transfer(videoId, "V1") && model.frames() == 60,
               "Drag V3 through V2 back to V1")) return false;
    const auto click = [&](const QString& name, Qt::MouseButton button = Qt::LeftButton) {
        QTest::qWait(100);
        auto* item = visualItem(window->contentItem(), name);
        if (!item || !item->isVisible()) return false;
        const auto at = item->mapToScene(item->boundingRect().center()).toPoint();
        QTest::mouseClick(window, button, {}, at);
        QTest::qWait(100);
        return true;
    };
    if (!check(transfer(videoId, "A1") && model.selection()["kind"] == "video" &&
               transfer(videoId, "T1") && model.selection()["kind"] == "video" && transfer(videoId, "V1"),
               "Video remains video over former audio and title rows")) return false;
    if (!check(click("timelineAddTrack") && model.trackOrder().first() == "R1" &&
               model.activeTrack() == "R1", "Create universal row from toolbar")) return false;
    if (!check(transfer(videoId, "R1"), "Move video to custom track")) return false;
    model.toggleLock("R1");
    model.moveToTrack(videoId, "V1", 0);
    model.removeTrack("R1");
    if (!check(model.selection()["track"] == "R1" && model.tracks().contains("R1"), "Lock custom track")) return false;
    model.toggleLock("R1");
    if (!check(transfer(videoId, "V1"), "Return from R1")) return false;
    if (!check(click("timelineAddTrack") && model.trackOrder().first() == "R2", "Create another universal row")) return false;
    model.importFiles({QUrl::fromLocalFile(photo), QUrl::fromLocalFile(audio)}, "local");
    if (!waitJob(model)) return false;
    const auto photoId = first(model.assets(), "kind", "image")["id"].toString();
    const auto soundId = first(model.assets(), "kind", "audio")["id"].toString();
    model.addAsset(soundId, "R2", 0);
    const auto sound = model.selectedId();
    if (!check(model.selection()["track"] == "R2" && transfer(sound, "V2") && model.selection()["kind"] == "audio" && transfer(sound, "R2"),
               "Transfer between audio lanes")) return false;
    model.addAsset(photoId, "R1", 0);
    const auto still = model.selectedId();
    model.trimClip(still, 0, -90);
    model.addAsset(first(model.assets(), "kind", "video")["id"].toString(), "V2", 0);
    if (!check(model.selection()["track"] == "V2" && model.selection()["settings"].toMap().value("scale",100) == 100,
               "Regular V2 drop uses full size")) return false;
    model.toggleVisibility("R2");
    model.removeTrack("V3");
    const auto project = model.projectPath();
    if (!check(model.openRecent(project) && model.openProject(model.projects().first().toMap()["id"].toString()) &&
               model.trackOrder() == QStringList{"R2","R1","T1","V2","V1","A1","A2","A3"} &&
               !model.tracks()["R2"].toMap()["visible"].toBool() && first(model.clips(),"id",still)["track"] == "R1" &&
               first(model.clips(),"id",sound)["track"] == "R2", "Restore custom tracks and IDs")) return false;
    model.seek(10);
    QTest::qWait(300);
    const auto capture = qEnvironmentVariable("DRAMAEDITOR_TEST_CAPTURE");
    if (!capture.isEmpty()) window->grabWindow().save(QDir(capture).filePath("multitrack.png"));
    const auto output = work.filePath("多轨成片.mp4");
    if (!check(model.exportMp4(QUrl::fromLocalFile(output), 540, 21) && waitJob(model) &&
               QFileInfo(output).size() > 1000, "Export custom tracks: " + model.status())) return false;
    const auto decoded = de::media::decodeStill({model.ffmpegPath(), model.ffprobePath()}, output, 0.4, 160);
    const auto turquoise = [](const QImage& image) {
        if (image.isNull()) return false;
        const auto rgb = image.pixelColor(image.width()/2, image.height()/2);
        return std::abs(rgb.red()-42) < 12 && std::abs(rgb.green()-197) < 12 && std::abs(rgb.blue()-171) < 12;
    };
    if (!check(turquoise(model.picture()) && turquoise(decoded), "R1 above later V2 in monitor and MP4")) return false;
    if (!check(click("timelineTrack_R1", Qt::RightButton) && click("timelineRemoveTrack") &&
               model.tracks().contains("R1") && click("deleteTrackConfirmed") && !model.tracks().contains("R1") &&
               first(model.clips(), "id", still).isEmpty() && model.assets().size() == 3,
               "Confirm non-empty track removal, preserve sources")) return false;
    model.undo();
    if (!check(first(model.clips(), "id", still)["track"] == "R1", "Undo track deletion")) return false;
    model.selectTrack("T1");
    model.seek(0);
    model.addCaption("通用轨");
    const auto caption = model.selectedId();
    if (!check(transfer(caption, "A1") && model.selection()["text"] == "通用轨",
               "Drag title to former audio row")) return false;
    model.seek(15);
    model.split();
    const auto tail = model.selectedId();
    if (!check(tail != caption && model.selection()["track"] == "A1", "Split keeps title row")) return false;
    model.toggleLock("R1");
    model.removeTrack("V1", true);
    const auto reopen = [&] {
        return model.openRecent(project) && model.openProject(model.projects().first().toMap()["id"].toString());
    };
    if (!check(!model.tracks().contains("V1") && reopen() && !model.tracks().contains("V1") &&
               first(model.clips(),"id",still)["start"] == 0 && first(model.clips(),"id",sound)["start"] == 0 &&
               first(model.clips(),"id",tail)["track"] == "A1" && first(model.clips(),"id",videoId).isEmpty(),
               "Delete host without deleting other rows or moving locked content: " + model.status())) return false;
    model.toggleLock("R1");
    for (const auto& row : model.trackOrder()) model.removeTrack(row, true);
    if (!check(model.tracks().isEmpty() && model.frames() == 0 && model.clips().isEmpty() &&
               model.assets().size() == 3 && reopen() && model.tracks().isEmpty(),
               "All rows including defaults removable and stay deleted")) return false;
    if (!check(click("timelineAddTrack") && model.tracks().size() == 1, "Add row after zero")) return false;
    const auto row = model.activeTrack();
    model.addAsset(soundId, row, 0);
    const auto music = model.selectedId();
    const auto end = model.frames();
    model.addAsset(photoId, row, end);
    model.addAsset(first(model.assets(), "kind", "video")["id"].toString(), row, -1);
    model.seek(0);
    model.addCaption("同轨字幕");
    if (!check(reopen() && model.tracks().size() == 1 && first(model.clips(),"id",music)["kind"] == "audio" &&
               first(model.clips(),"kind","video")["track"] == row && first(model.clips(),"kind","text")["track"] == row &&
               first(model.clips(),"kind","image")["start"] == end, "Mixed media on one row survives reopen")) return false;
    if (!check(click("timelineClip_" + music, Qt::RightButton) && click("timelineCycleClip") &&
               model.selectedId() == music, "Select underlying audio on mixed row")) return false;
    if (!check(click("timelineTrack_" + row, Qt::RightButton) && click("timelineRemoveTrack") &&
               click("deleteTrackConfirmed") && model.tracks().isEmpty() && model.frames() == 0,
               "Delete last nonempty row via UI")) return false;
    model.undo();
    if (!check(model.tracks().size() == 1 && first(model.clips(),"id",music)["track"] == row,
               "Undo last row removal")) return false;
    qInfo() << "Verified universal tracks, mixed media, moving captions, host deletion, zero rows, undo and MP4";
    return true;
}

bool clipAppearance(StudioModel& model, QQuickWindow* window, const QDir& work) {
    // Use the bundled stills and score so the filmstrip has recognizably
    // different frames and nonconstant audio levels on both types of clips.
    const auto movie = work.filePath("沿海公路_镜头合集.mp4");
    const auto audio = work.filePath("配乐.m4a");
    const QDir samples(studio::samplePath());
    if (!runTool(model.ffmpegPath(), {"-v", "error", "-framerate", "1/2", "-start_number", "1",
                                     "-i", samples.filePath("shot-%d.jpg"), "-i", samples.filePath("coast.m4a"),
                                     "-vf", "scale=320:180,fps=30", "-t", "12", "-c:v", "libx264",
                                     "-pix_fmt", "yuv420p", "-c:a", "aac", movie, "-map", "1:a:0",
                                     "-ss", "10", "-t", "4", "-c:a", "aac", audio})) return false;
    if (!model.newProject(QUrl::fromLocalFile(work.path()), "片段外观")) return false;
    model.importFiles({QUrl::fromLocalFile(movie), QUrl::fromLocalFile(audio)}, "local");
    if (!waitJob(model)) return false;
    const auto video = first(model.clips(), "kind", "video")["id"].toString();
    const auto sound = first(model.clips(), "kind", "audio")["id"].toString();
    model.trimClip(sound, 48, -36);
    model.select(video);
    for (int frame : {40, 48, 71, 98, 249, 306, 338}) {
        model.seek(frame);
        model.split();
    }
    model.select({});
    model.seek(0);
    const auto lookup = [window](const QString& key) { return visualItem(window->contentItem(), key); };
    auto* timeline = lookup("timelineWorkspace");
    if (!timeline || !timeline->setProperty("manualScale", 2.3)) return false;
    if (!check(waitUntil([&] {
        auto* tile = lookup("filmstrip_" + video + "_0");
        return tile && tile->property("status").toInt() == 1 && lookup("wave_" + video) && lookup("wave_" + sound);
    }), "Filmstrip and both source and standalone waveforms ready")) return false;
    const auto* header = lookup("clipTitle_" + video);
    const auto* strip = lookup("filmstrip_" + video + "_0");
    const auto* embedded = lookup("wave_" + video);
    const auto* standalone = lookup("wave_" + sound);
    const auto* videoClip = lookup("timelineClip_" + video);
    const auto* audioClip = lookup("timelineClip_" + sound);
    if (!check(header && header->property("text") == QFileInfo(movie).fileName() &&
               header->height() == 18 && strip->height() == 39 && embedded->height() == 17 &&
               videoClip && videoClip->height() == 74 && audioClip && audioClip->height() == 51 &&
               standalone->height() == 33, "Clip header, picture and waveform proportions")) return false;
    const auto hasInk = [](QQuickItem* item, const QColor& ink) {
        const auto image = renderedTile(item);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x, y) == ink) return true;
        return false;
    };
    // Canvas paint is asynchronous even after the filmstrip has its first tile.
    if (!check(waitUntil([&] { return hasInk(lookup("wave_" + video), QColor("#078185")); }),
               "Embedded waveform pixels") ||
        !check(waitUntil([&] { return hasInk(lookup("wave_" + sound), QColor("#1189bb")); }),
               "Standalone waveform pixels")) {
        const auto dir = qEnvironmentVariable("DRAMAEDITOR_TEST_CAPTURE");
        if (!dir.isEmpty()) {
            window->grabWindow().save(QDir(dir).filePath("wave-check.png"));
            renderedTile(lookup("wave_" + video)).save(QDir(dir).filePath("wave-video.png"));
            renderedTile(lookup("wave_" + sound)).save(QDir(dir).filePath("wave-audio.png"));
        }
        return false;
    }
    const auto capture = qEnvironmentVariable("DRAMAEDITOR_TEST_CAPTURE");
    if (!capture.isEmpty()) {
        QTest::qWait(4400); // Let the import message disappear before capturing the rows.
        const auto image = window->grabWindow();
        const auto position = videoClip->mapToScene({0, 0});
        const auto area = QRectF(position.x() - 10, position.y() - 50, 860, 210);
        const auto ratio = qreal(image.width()) / window->width();
        if (!image.copy(QRectF(area.topLeft() * ratio, area.size() * ratio).toRect())
                 .save(QDir(capture).filePath("clip-style.png"))) return false;
    }
    timeline->setProperty("manualScale", 0.0);
    if (!timeline->setProperty("compact", true)) return false;
    QTest::qWait(80);
    const auto* compact = lookup("timelineClip_" + video);
    const bool reduced = compact && compact->height() == 40 && lookup("wave_" + video);
    timeline->setProperty("compact", false);
    qInfo() << "Verified filmstrip headers, embedded waveform and standalone audio";
    return check(reduced, "Compact mode retains embedded waveform");
}

bool performanceSettings(StudioModel& model, const QDir& work, const QString& movie, const QString& still) {
    if (!model.newProject(QUrl::fromLocalFile(work.path()), "性能与缓存")) return false;
    const auto preset = model.projectSettings();
    if (!check(!model.setRatio("source") && model.projectSettings() == preset,
               "Empty project cannot adopt a missing source size")) return false;
    model.setPreviewWidth(640);
    model.setPreviewWidth(0);
    model.setOutputDevice("invalid-device");
    if (!check(model.performance()["previewWidth"] == 640 && model.performance()["deviceId"].toString().isEmpty() &&
               !model.performance()["devices"].toList().isEmpty(), "Preview and output validation")) return false;
    model.setOutputDevice({});
    const auto root = work.filePath("临时缓存");
    if (!QDir().mkpath(root)) return false;
    model.setCacheRoot(QUrl::fromLocalFile(root));
    const QDir cache(model.performance()["cachePath"].toString());
    if (!check(cache.path().startsWith(root + "/DramaEditorCache/") && cache.exists(), "Dedicated cache path")) return false;
    const auto source = QUrl::fromLocalFile(movie);
    model.importFiles({source, QUrl::fromLocalFile(still)}, "local");
    if (!waitJob(model)) return false;
    if (!check(model.picture().width() == 640 && model.performance()["cacheCount"] == 2 &&
               model.assets().size() == 2 && model.projectSettings() == preset,
               "Preview changes are independent of project and export")) return false;
    const auto id = first(model.assets(), "kind", "image")["id"].toString();
    const auto length = model.frames();
    model.appendAssets({id, "missing"}, model.activeTrack());
    if (!check(model.frames() == length, "Invalid batch rolls back the whole edit")) return false;
    model.previewAsset(id);
    if (!check(model.setRatio("source") && model.ratio() == "9:5" && model.projectSettings()["width"] == 180,
               "Source preview sets the original aspect and size")) return false;
    model.undo();
    if (!check(model.projectSettings() == preset && model.frames() == length, "Undo source ratio")) return false;
    QFile keep(cache.filePath("0123456789abcdef01234567.jpg"));
    if (!keep.open(QIODevice::WriteOnly) || keep.write("preserve") != 8) return false;
    keep.close();
    model.setCacheRoot(QUrl::fromLocalFile(movie));
    if (!check(model.performance()["cachePath"] == cache.path(), "Reject a non-directory cache root")) return false;
    model.clearCache();
    if (!check(model.performance()["cacheCount"] == 0 && QFileInfo(keep).size() == 8 &&
               QFileInfo(movie).size() > 0 && QFileInfo(still).size() > 0 && model.frames() == length &&
               QFileInfo::exists(model.projectPath() + "/library.sqlite3"), "Clear only known generated files")) return false;
    model.importFiles({source}, "local");
    if (!waitJob(model)) return false;
    const auto library = model.projectPath();
    if (!check(model.openRecent(library) && model.openProject(model.projects().first().toMap()["id"].toString()) &&
               model.performance()["cachePath"] == cache.path() && model.performance()["cacheCount"] == 2 &&
               !first(model.clips(), "kind", "video")["wave"].toList().isEmpty() &&
               first(model.assets(), "kind", "video")["thumb"].toUrl().toLocalFile().startsWith(cache.path() + "/"),
               "Reopen external thumbnail and waveform cache")) return false;
    if (!check(model.saveCopy(QUrl::fromLocalFile(work.path()), "独立缓存副本") &&
               model.performance()["cachePath"] != cache.path() && model.performance()["cacheCount"] == 2,
               "Save As uses a separate cache")) return false;
    model.setCacheRoot({});
    model.setPreviewWidth(1100);
    if (!check(!model.performance()["customCache"].toBool() && model.performance()["cacheCount"] == 2 &&
               model.assets().size() == 2 && cache.entryList({"*.jpg", "*.json"}, QDir::Files).size() == 3 &&
               !first(model.assets(), "kind", "video")["thumb"].toUrl().isEmpty(),
               "Reimport restores cache, switching copies without removing originals")) return false;
    qInfo() << "Verified preview quality, audio fallback, cache isolation and source aspect ratio";
    return true;
}

bool projectProfiles(StudioModel& model, const QDir& work, const QString& movie) {
    if (!model.newProject(QUrl::fromLocalFile(work.path()), "项目参数")) return false;
    model.importFiles({QUrl::fromLocalFile(movie)}, "local");
    if (!waitJob(model)) return false;
    model.seek(15);
    model.addMarker();
    model.markIn();
    model.seek(29);
    model.markOut();
    auto settings = model.projectSettings();
    settings["fps"] = "60/1";
    settings["display"] = "frames";
    const auto result = model.applyProjectSettings(settings);
    if (!check(result.isEmpty() && model.frames() == 120 && model.timecode(60) == "60" &&
               model.markers().first().toMap()["frame"] == 30 && model.timelineIn() == 30 &&
               model.timelineOut() == 60, "60 fps conversion: " + result)) return false;
    model.undo();
    if (!check(model.frames() == 60 && model.timelineIn() == 15 && model.timelineOut() == 30 &&
               model.timecode(30) == "00:00:01:00", "Undo project conversion")) return false;
    model.redo();
    if (!check(model.frames() == 120 && model.fps() == 60, "Redo project conversion")) return false;
    settings["fieldOrder"] = "tff";
    if (!check(!model.applyProjectSettings(settings).isEmpty() && model.projectSettings()["fieldOrder"] == "progressive",
               "Invalid interlace rate rejected atomically")) return false;
    settings["fps"] = "25/1";
    settings["width"] = 320;
    settings["height"] = 240;
    settings["pixelAspect"] = "4/3";
    settings["audioRate"] = 44100;
    settings["display"] = "milliseconds";
    const auto error = model.applyProjectSettings(settings);
    const auto path = model.projectPath();
    if (!check(error.isEmpty() && model.frames() == 50 && model.ratio() == "16:9" &&
               model.timecode(13) == "00:00:00.520" && model.openRecent(path) &&
               model.openProject(model.projects().first().toMap()["id"].toString()) &&
               model.projectSettings() == settings, "Reopen custom settings: " + error + model.status())) return false;
    for (const auto& field : {"tff", "bff", "progressive"}) {
        settings["fieldOrder"] = field;
        if (settings["fieldOrder"] == "progressive") {
            settings["display"] = "drop";
            settings["fps"] = "30000/1001";
        }
        if (!check(model.applyProjectSettings(settings).isEmpty(), "Apply " + QString(field))) return false;
        const auto output = work.filePath(QString(field) + ".mp4");
        if (!model.exportMp4(QUrl::fromLocalFile(output), 0, 21) || !waitJob(model)) return false;
        if (!check(QFileInfo(output).size() > 1000, "Project export " + QString(field) + " " + model.status())) return false;
        QByteArray bytes;
        if (!runTool(model.ffprobePath(), {"-v","error","-show_streams","-of","json",output}, &bytes)) return false;
        const auto streams = QJsonDocument::fromJson(bytes).object()["streams"].toArray();
        const auto v = streams.first().toObject();
        const auto expected = settings["fieldOrder"] == "tff" ? "tt" : settings["fieldOrder"] == "bff" ? "bb" : "progressive";
        if (!check(v["field_order"].toString() == expected && v["sample_aspect_ratio"] == "4:3" &&
                   v["width"] == 320 && v["height"] == 240 && v["avg_frame_rate"].toString() == settings["fps"].toString() &&
                   streams.last().toObject()["sample_rate"] == "44100", "Inspect encoded video and audio")) return false;
    }
    if (!check(model.timecode(1800) == "00:01:00;02" && model.timecode(17982) == "00:10:00;00",
               "29.97 DF labels")) return false;
    settings["fps"] = "60000/1001";
    if (!check(model.applyProjectSettings(settings).isEmpty() && model.timecode(3600) == "00:01:00;04",
               "59.94 DF labels")) return false;
    settings["width"] = 3840;
    settings["height"] = 2160;
    settings["fps"] = "24/1";
    settings["audioRate"] = 48000;
    settings["pixelAspect"] = "1/1";
    settings["display"] = "timecode";
    if (!check(model.applyProjectSettings(settings).isEmpty() && model.frames() == 48,
               "Apply 4K at 24 fps")) return false;
    model.seek(0);
    model.markIn();
    model.seek(2);
    model.markOut();
    const auto uhd = work.filePath("原尺寸4K.mp4");
    if (!model.exportMp4(QUrl::fromLocalFile(uhd), 0, 21, true) || !waitJob(model) ||
        !check(QFileInfo(uhd).size() > 1000, "4K 24p range export: " + model.status())) return false;
    qInfo() << "Verified project profiles, retiming, undo, DF, PAR, 44.1 kHz, 4K 24p and progressive/TFF/BFF outputs";
    return true;
}

bool exerciseMedia(StudioModel& model, const QString& directory, QQuickWindow* window) {
    if (model.ffmpegPath().isEmpty() || model.ffprobePath().isEmpty()) {
        qInfo() << "FFmpeg tool paths unavailable. Skipping optional movie round trip.";
        return true;
    }
    QDir work(directory);
    const auto video = work.filePath(QStringLiteral("橙蓝镜头 #1 & 100% 空格.MP4"));
    const auto audio = work.filePath(QStringLiteral("独立配乐.wav"));
    const auto video2 = work.filePath(QStringLiteral("带声音的镜头.mp4"));
    const auto photo = work.filePath(QStringLiteral("背景图.png"));
    QImage image(180, 100, QImage::Format_RGB32);
    image.fill(QColor("#2ac5ab"));
    if (!image.save(photo)) return false;
    if (!runTool(model.ffmpegPath(), {"-v", "error", "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=30:duration=2",
                                      "-c:v", "libx264", "-pix_fmt", "yuv420p", video})) return false;
    if (!runTool(model.ffmpegPath(), {"-v", "error", "-f", "lavfi", "-i", "sine=f=660:r=48000:d=2", audio})) return false;
    if (!runTool(model.ffmpegPath(), {"-v", "error", "-i", video, "-i", audio,
                                      "-map", "0:v", "-map", "1:a", "-c:v", "copy", "-c:a", "aac", video2})) return false;

    if (!check(model.newProject(QUrl::fromLocalFile(directory), "测试剪辑 & 01"), model.status())) return false;
    auto* picker = window->property("filesDialog").value<QObject*>();
    const auto chosen = QUrl::fromLocalFile(video);
    if (!check(picker, "Find the native file dialog") ||
        !check(picker->setProperty("selectedFile", chosen), "Select an external video") ||
        !check(picker->property("selectedFiles").value<QList<QUrl>>() == QList<QUrl>{chosen},
               "File dialog reports the selected URL") ||
        !check(QMetaObject::invokeMethod(picker, "accepted"), "Exercise the QML file picker")) return false;
    if (!check(model.busy(), "File picker starts import: " + model.status())) return false;
    if (!waitJob(model) || !check(model.clips().size() == 1 && model.frames() == 60, "Import silent movie " + model.status()))
        return false;
    const auto videoId = model.selectedId();
    qInfo() << "Verified QML selectedFiles to external MP4 import with Unicode, #, % and spaces";
    if (!moviePreviews(model, window)) return false;
    // Exercise rapid delegate recycling, in-flight video decoding and transport teardown.
    const int passes = qBound(0, qEnvironmentVariableIntValue("DRAMAEDITOR_TEST_SCRUB_PASSES"), 500);
    for (int pass = 0; pass < passes; ++pass) {
        model.seek(20);
        model.adjust("speed", 2.0, true);
        model.seek(1 + (pass * 13) % 28);
        model.split();
        if (pass % 3 == 0) model.togglePlay();
        QTest::qWait(25 + (pass * 37) % 135);
        model.pause();
        model.undo();
        model.undo();
        if (!check(model.frames() == 60 && model.selectedId() == videoId &&
                   model.clips().size() == 1, "Rapid playback and split undo")) return false;
        if ((pass + 1) % 10 == 0) qInfo() << "Completed seek/split/undo cycles" << pass + 1;
    }
    model.seek(20);
    QTest::qWait(400);
    const auto paused = model.picture();
    if (!check(!paused.isNull() && paused.pixelColor(paused.width() / 2, 10) != QColor(Qt::black), "Video preview")) return false;
    model.adjust("speed", 2.0, true);
    if (!check(model.frames() == 30, "Retime to 2x")) return false;
    model.seek(12);
    model.split();
    if (!check(model.clips().size() == 2 && model.selection().value("sourceIn").toInt() == 24, "Retime split")) return false;
    const auto rightName = "filmstrip_" + model.selectedId() + "_";
    if (!check(waitUntil([&] {
        auto* tile = visualItem(window->contentItem(), rightName + "0");
        auto* next = visualItem(window->contentItem(), rightName + "1");
        return tile && next && tile->property("requested").toInt() == 24 &&
               next->property("requested").toInt() > 24 && next->property("requested").toInt() % 2 == 0;
    }), "Split filmstrip starts at source-in and follows 2x speed")) return false;
    model.undo();
    model.undo();
    if (!check(model.frames() == 60 && model.selectedId() == videoId, "Undo retime")) return false;
    qInfo() << "Verified seek, retime, split and undo";
    if (!check(dropLocalFiles(window, "mediaShelf", {QUrl::fromLocalFile(audio), QUrl::fromLocalFile(photo),
               QUrl::fromLocalFile(video2)}) && model.busy(), "Drop multiple files into browser")) return false;
    if (!waitJob(model) || !check(model.assets().size() == 4 && model.clips().size() == 1, "Bin import " + model.status()))
        return false;
    const auto sourceAudio = first(model.assets(), "kind", "audio").value("id").toString();
    const auto sourcePhoto = first(model.assets(), "kind", "image").value("id").toString();
    model.removeAsset(sourcePhoto);
    if (!check(model.assets().size() == 3 && QFileInfo::exists(photo), "Removing asset leaves file intact")) return false;
    model.undo();
    if (!check(model.assets().size() == 4, "Undo asset removal")) return false;
    model.addAsset(sourceAudio, "A1", 0);
    if (!check(!model.selection().value("wave").toList().isEmpty(), "Waveform from audio")) return false;
    model.adjust("gain", -4, true);
    model.adjust("fadeIn", 0.1, true);
    model.addAsset(sourcePhoto, "V2", 15);
    model.trimClip(model.selectedId(), 0, -125);
    if (!check(model.frames() == 60 && model.selection().value("length").toInt() == 25, "Trim V2")) return false;
    model.seek(6);
    model.selectTrack("T1");
    model.addCaption("沿海公路");
    model.editCaption(model.selectedId(), "测试字幕");
    model.adjust("fontSize", 68, true);
    const auto subtitle = work.filePath("captions.srt");
    if (!check(model.exportSubtitles(QUrl::fromLocalFile(subtitle)), "SRT export")) return false;
    QFile sidecar(subtitle);
    if (!sidecar.open(QIODevice::ReadOnly)) return false;
    const auto contents = sidecar.readAll();
    if (!check(contents.contains("00:00:00,200") && contents.contains("测试字幕"), "SRT content")) return false;
    model.select(videoId);
    model.seek(20);
    model.adjust("temperature", 35, true);
    model.applyPreset("lut", "cinema");
    model.toggleLock("V1");
    const auto count = model.clips().size();
    model.split();
    if (!check(model.clips().size() == count, "Lock blocks split")) return false;
    model.select("");
    model.split();
    if (!check(model.clips().size() == count + 3 && first(model.clips(), "track", "V1")["length"] == 60,
               "No selection splits unlocked tracks only")) return false;
    model.undo();
    model.select(videoId);
    model.toggleLock("V1");
    model.select("");
    model.split();
    if (!check(model.clips().size() == count + 4, "Split across four layers")) return false;
    model.undo();
    model.select(videoId);
    if (!check(model.saveCopy(QUrl::fromLocalFile(directory), "副本 02"), model.status())) return false;
    if (!check(model.clips().size() == 4 && model.frames() == 60 &&
               model.selection().value("settings").toMap().value("temperature").toInt() == 35, "Persistent layers")) return false;
    const auto output = work.filePath(QStringLiteral("实际成片 & 带字幕.mp4"));
    qInfo() << "Verified importing other sources and composing four layers";
    if (!check(model.exportMp4(QUrl::fromLocalFile(output), 540, 21), "Start export")) return false;
    if (!waitJob(model) || !check(QFileInfo(output).size() > 10000, "MP4 export " + model.status())) return false;
    if (!check(!model.exportMp4(QUrl::fromLocalFile(output), 540, 21), "Protect existing output")) return false;
    QByteArray streams;
    if (!runTool(model.ffprobePath(), {"-v", "error", "-show_entries", "stream=codec_name,nb_frames,width,height",
                                        "-of", "json", output}, &streams)) return false;
    const auto info = QJsonDocument::fromJson(streams).object()["streams"].toArray();
    if (!check(info.size() == 2 && info[0].toObject()["nb_frames"].toString() == "60" &&
               info[1].toObject()["codec_name"].toString() == "aac", "Video/audio tracks")) return false;
    QByteArray overlay;
    if (!runTool(model.ffmpegPath(), {"-v", "error", "-ss", "0.8", "-i", output, "-map", "0:v:0",
                                      "-vf", "crop=8:8:716:142,scale=1:1", "-frames:v", "1",
                                      "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"}, &overlay)) return false;
    if (!check(overlay.size() == 3 && std::abs(quint8(overlay[0]) - 42) <= 12 &&
               std::abs(quint8(overlay[1]) - 197) <= 12 && std::abs(quint8(overlay[2]) - 171) <= 12,
               "Decoded V2 overlay pixel " + overlay.toHex())) return false;
    QByteArray audioPcm;
    if (!runTool(model.ffmpegPath(), {"-v", "error", "-i", output, "-map", "0:a:0", "-ac", "1",
                                      "-ar", "8000", "-f", "s16le", "pipe:1"}, &audioPcm)) return false;
    int peak = 0;
    for (qsizetype i = 0; i + 1 < audioPcm.size(); i += 2)
        peak = std::max(peak, std::abs(int(qFromLittleEndian<qint16>(audioPcm.constData() + i))));
    if (!check(audioPcm.size() >= 31990 && peak > 1000 && peak < 3600, "Decoded A1 signal " + QString::number(peak)))
        return false;
    model.seek(17);
    model.markIn();
    model.seek(36);
    model.markOut();
    if (!check(model.hasTimelineRange() && model.timelineIn() == 17 && model.timelineOut() == 37,
               "Inclusive out point converted to half-open interval")) return false;
    const auto excerpt = work.filePath("片段 [17-36].mp4");
    if (!check(model.exportMp4(QUrl::fromLocalFile(excerpt), 540, 21, true) && waitJob(model) &&
               QFileInfo(excerpt).size() > 5000, "Range export " + model.status())) return false;
    if (!runTool(model.ffprobePath(), {"-v", "error", "-show_entries", "stream=codec_name,nb_frames,duration",
                                      "-of", "json", excerpt}, &streams)) return false;
    const auto shortInfo = QJsonDocument::fromJson(streams).object()["streams"].toArray();
    if (!check(shortInfo.size() == 2 && shortInfo[0].toObject()["nb_frames"].toString() == "20" &&
               std::abs(shortInfo[1].toObject()["duration"].toString().toDouble() - 20.0 / 30) < 0.005,
               "Range video and audio duration")) return false;
    if (!runTool(model.ffmpegPath(), {"-v", "error", "-i", excerpt, "-map", "0:v:0",
                                      "-vf", "crop=8:8:716:142,scale=1:1", "-frames:v", "1",
                                      "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"}, &overlay)) return false;
    if (!check(overlay.size() == 3 && std::abs(quint8(overlay[1]) - 197) < 12 &&
               std::abs(quint8(overlay[2]) - 171) < 12, "Range starts inside the V2 overlay")) return false;
    const auto rangeSrt = work.filePath("片段 [17-36].srt");
    if (!check(model.exportSubtitles(QUrl::fromLocalFile(rangeSrt), true), "Range SRT")) return false;
    QFile subtitleRange(rangeSrt);
    if (!check(subtitleRange.open(QIODevice::ReadOnly) &&
               subtitleRange.readAll().contains("00:00:00,000 --> 00:00:00,666"), "Truncate and rebase SRT")) return false;
    model.clearRange();
    qInfo() << "Verified 20-frame range including V2, trimmed audio and rebased SRT.";
    const auto canceled = work.filePath("cancel.mp4");
    model.exportMp4(QUrl::fromLocalFile(canceled), 540, 21);
    model.cancelJob();
    if (!waitJob(model) || !check(!QFileInfo::exists(canceled), "Canceled export must stay unpublished")) return false;
    const auto av = first(model.assets(), "name", QFileInfo(video2).fileName()).value("id").toString();
    model.addAsset(av, "V1", -1);
    const auto linkedCount = model.clips().size();
    model.linkAudio();
    if (!check(model.clips().size() == linkedCount + 1, "Extract audio")) return false;
    model.linkAudio();
    if (!check(model.clips().size() == linkedCount, "Rejoin audio")) return false;
    if (!check(model.newProject(QUrl::fromLocalFile(directory), "音频排在前面"), "Create mixed batch project")) return false;
    if (!check(model.editBin({}, "素材备选"), "New bin for batch")) return false;
    model.importFiles({QUrl::fromLocalFile(audio), QUrl::fromLocalFile(video2), QUrl::fromLocalFile(photo)}, "local", "素材备选");
    if (!waitJob(model) || !check(model.frames() == 210 && model.clips().size() == 3 &&
        model.selection().value("kind").toString() == "video" &&
        first(model.clips(), "track", "A1").value("start").toInt() == 0, "Picture first, music at frame zero"))
        return false;
    const auto imageInfo = first(model.assets(), "kind", "image");
    if (!check(imageInfo.value("bin") == "素材备选" &&
               model.organizeAsset(imageInfo.value("id").toString(), "素材备选", "封面", true),
               "Batch imports into the selected virtual bin")) return false;
    if (!check(model.editBin({}, "候选封面"), "Create second bin")) return false;
    model.importFiles({QUrl::fromLocalFile(photo)}, "local", "候选封面");
    if (!waitJob(model) || !check(model.assets().size() == 3 &&
        first(model.assets(), "kind", "image").value("bin") == "候选封面" &&
        first(model.assets(), "kind", "image").value("favorite").toBool(),
        "Reimport to another bin preserves the asset and favorite without duplication")) return false;
    model.undo();
    model.linkAudio();
    const auto tail = model.clips().last().toMap();
    if (!check(tail.value("track").toString() == "A1" && !tail.value("wave").toList().isEmpty(),
               "Waveform of separated video audio")) return false;
    if (!check(QFile::rename(photo, photo + ".moved"), "Temporarily take a test source offline")) return false;
    if (!check(model.renameProject("素材离线仍可编辑"), "Unrelated edit with offline asset")) return false;
    const auto offline = work.filePath("offline.mp4");
    if (!check(model.exportMp4(QUrl::fromLocalFile(offline), 540, 21) && waitJob(model) &&
               !QFileInfo::exists(offline) && model.status().contains("离线"), "Reject offline render")) return false;
    model.seek(5);
    model.markOut();
    if (!check(model.exportMp4(QUrl::fromLocalFile(offline), 540, 21, true) && waitJob(model) &&
               QFileInfo(offline).size() > 1000, "Ignore media outside marked range")) return false;
    model.clearRange();
    const auto oldPhoto = first(model.assets(), "kind", "image").value("id").toString();
    const auto relocated = work.filePath("找回的背景图.png");
    if (!check(QFile::rename(photo + ".moved", relocated), "Move test media")) return false;
    model.relinkAsset(oldPhoto, QUrl::fromLocalFile(audio));
    if (!waitJob(model) || !check(first(model.assets(), "kind", "image").value("id") == oldPhoto,
                                  "Wrong media type rejected")) return false;
    model.relinkAsset(oldPhoto, QUrl::fromLocalFile(relocated));
    if (!waitJob(model) || !check(model.frames() == 210 && first(model.clips(), "kind", "image").value("name") ==
                                  QFileInfo(relocated).fileName(), "Relink on timeline " + model.status())) return false;
    model.undo();
    if (!check(first(model.assets(), "kind", "image").value("offline").toBool(), "Undo relink")) return false;
    model.redo();
    if (!check(!first(model.assets(), "kind", "image").value("offline").toBool(), "Redo relink")) return false;
    const auto found = first(model.assets(), "kind", "image");
    if (!check(found.value("favorite").toBool() && found.value("bin") == "素材备选" &&
               found.value("keywords").toStringList() == QStringList{"封面"}, "Relink retains asset notes")) return false;
    model.removeAsset(first(model.assets(), "kind", "image").value("id").toString());
    if (!check(model.assets().size() == 3, "Protect asset still on timeline")) return false;
    const auto srt = work.filePath(QStringLiteral("对白.srt"));
    QFile lines(srt);
    if (!lines.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    lines.write("\xef\xbb\xbf");
    lines.write("1\r\n00:00:00,033 --> 00:00:00,950\r\n第一场\r\n镜头一\r\n\r\n"
                "2\r\n00:00:00,950 --> 00:00:02,000\r\n镜头二\r\n");
    lines.close();
    const auto previousCount = model.clips().size();
    model.dropFiles({QUrl::fromLocalFile(srt)}, "T1", 55);
    if (!check(model.clips().size() == previousCount + 2 && model.frame() == 1 &&
        model.selection().value("text") == "第一场\n镜头一", "SRT UTF-8 and line breaks: " + model.status())) return false;
    if (!check(!model.importSubtitles(QUrl::fromLocalFile(srt)) && model.clips().size() == previousCount + 2,
               "Overlapping batch rolls back")) return false;
    model.undo();
    if (!check(model.clips().size() == previousCount, "Single undo for whole subtitle batch")) return false;
    model.toggleLock("T1");
    if (!check(!model.importSubtitles(QUrl::fromLocalFile(subtitle)), "T1 lock blocks SRT import")) return false;
    model.toggleLock("T1");
    if (!check(model.importSubtitles(QUrl::fromLocalFile(subtitle)) && model.frame() == 6 &&
        model.selection().value("text") == "测试字幕", "Reimport exported SRT")) return false;
    if (!check(model.newProject(QUrl::fromLocalFile(directory), "外部拖放"), "New drop project")) return false;
    QTest::qWait(80);
    if (!check(dropLocalFiles(window, "monitorSurface", {chosen}) && model.busy() && waitJob(model) &&
               model.assets().size() == 1 && model.frames() == 60, "Drop MP4 in preview")) return false;
    QTest::qWait(100);
    if (!check(dropLocalFiles(window, "timelineSurface", {QUrl::fromLocalFile(video2)}, "V2") &&
               model.busy() && waitJob(model) && model.assets().size() == 2 &&
               model.selection()["track"] == "V2", "Drop external video onto V2")) return false;
    model.importFiles({QUrl::fromLocalFile(work.filePath("missing.mp4"))}, "local");
    if (!check(!model.busy() && model.status().contains("不存在"), "Missing file explanation")) return false;
    model.importFiles({QUrl::fromLocalFile(srt)}, "local");
    if (!check(!model.busy() && model.status().contains("类型"), "Unsupported file explanation")) return false;
    qInfo() << "Verified external file drops in browser, preview and timeline";
    qInfo() << "Verified 60 frames of generated material with V1, V2, A1 and T1, plus cancel and no-overwrite.";
    return performanceSettings(model, work, video2, relocated) && projectProfiles(model, work, video2) && multiTrack(model, window, work, video, relocated, audio) &&
           clipAppearance(model, window, work) && editingTools(model, work, video2, window);
}

QQuickItem* visualItem(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems()) {
        if (auto* match = visualItem(child, name)) return match;
    }
    return nullptr;
}

bool exerciseUi(StudioModel& model, const QString& directory) {
    QStringList warnings;
    QQmlApplicationEngine engine;
    model.bind(engine);
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&](const QList<QQmlError>& list) {
        for (const auto& item : list) warnings.append(item.toString());
    });
    engine.load(QUrl::fromLocalFile(STUDIO_QML_PATH));
    if (!check(!engine.rootObjects().isEmpty(), "Load native workbench")) return false;
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window) return false;
    const auto capture = qEnvironmentVariable("DRAMAEDITOR_TEST_CAPTURE");
    const auto shot = [&](const QString& name) {
        if (capture.isEmpty()) return true;
        QDir().mkpath(capture);
        const auto image = window->grabWindow();
        return image.save(QDir(capture).filePath(name + ".png")) &&
               image.scaledToWidth(1080, Qt::SmoothTransformation).save(QDir(capture).filePath(name + ".jpg"), "JPEG", 90);
    };
    const auto click = [&](const QString& name) {
        auto* item = visualItem(window->contentItem(), name);
        if (!item || !item->isVisible()) return false;
        QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(item->boundingRect().center()).toPoint());
        QTest::qWait(80);
        return true;
    };
    const auto drag = [window](QPoint start, QPoint end) {
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        for (int i = 1; i <= 8; ++i) QTest::mouseMove(window, start + (end - start) * i / 8, 12);
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        QTest::qWait(110);
    };
    for (const auto& size : {QSize(1440, 900), QSize(1000, 650), QSize(1672, 941)}) {
        window->resize(size);
        QTest::qWait(220);
        const auto* timeline = window->findChild<QQuickItem*>("timelineWorkspace");
        const auto* viewer = window->findChild<QQuickItem*>("monitorSurface");
        if (!check(window->size() == size && timeline && timeline->width() >= size.width() - 3 &&
                   viewer && viewer->width() >= 318,
                   "Layout at " + QString::number(size.width()))) return false;
        if (!check(shot("studio-" + QString::number(size.width())), "Capture UI")) return false;
        if (size.width() != 1440) {
            if (!check(click("settingsButton") && shot("settings-" + QString::number(size.width())), "Open project settings")) return false;
            if (!check(click("projectSections_2") && click("performancePreview_0") &&
                       model.performance()["previewWidth"] == 640 && click("refreshPerformance") &&
                       shot("performance-" + QString::number(size.width())) && click("performancePreview_1") &&
                       model.performance()["previewWidth"] == 1100 && click("projectSections_0"),
                       "Performance panel switches preview quality")) return false;
            auto* preset = visualItem(window->contentItem(), "projectPreset");
            if (!check(preset && preset->setProperty("currentIndex", 3) &&
                       QMetaObject::invokeMethod(preset, "activated", Q_ARG(int, 3)), "Choose 4K preset")) return false;
            if (size.width() == 1000) {
                QTest::keyClick(window, Qt::Key_Escape);
                QTest::qWait(100);
                if (!check(model.projectSettings()["width"] == 1920, "Cancel settings")) return false;
            } else {
                if (!check(click("applyProjectSettings") && model.projectSettings()["width"] == 3840 &&
                           model.projectSettings()["height"] == 2160, "Apply 4K preset")) return false;
                model.undo();
                QTest::qWait(100);
            }
        }
    }
    QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
    if (!check(window->property("uiPercent").toInt() == 90, "Shrink workspace")) return false;
    QTest::keyClick(window, Qt::Key_Equal, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_Equal, Qt::ControlModifier);
    QTest::qWait(100);
    if (!check(window->property("uiPercent").toInt() == 110 && shot("studio-zoom"), "Enlarge workspace")) return false;
    QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
    QTest::qWait(100);
    if (!check(window->property("uiPercent").toInt() == 100, "Reset workspace")) return false;
    if (!check(model.frames() == 4108 && model.frame() == 854 && model.clips().size() == 12 &&
               model.assets().size() == 8, "Coast sequence and library")) return false;
    const auto original = model.picture();
    auto* tempSlider = visualItem(window->contentItem(), "slider_temperature");
    if (!check(tempSlider && tempSlider->width() > 150, "Temperature slider")) return false;
    const auto tempStart = tempSlider->mapToScene(tempSlider->boundingRect().center()).toPoint();
    drag(tempStart, tempStart + QPoint(31, 0));
    if (!check(model.picture() != original && model.canUndo(), "Grade mouse drag updates viewer")) return false;
    model.undo();
    if (!check(!model.canUndo() && model.picture() == original, "One revision per color gesture")) return false;
    auto* up = visualItem(window->contentItem(), "increase_temperature");
    if (!check(up && up->isVisible(), "Temperature step control")) return false;
    const auto at = up->mapToScene(up->boundingRect().center()).toPoint();
    const auto temperature = [&] { return model.selection()["settings"].toMap()["temperature"].toInt(); };
    const int before = temperature();
    QTest::mousePress(window, Qt::LeftButton, {}, at);
    QTest::qWait(800);
    QTest::mouseRelease(window, Qt::LeftButton, {}, at);
    if (!check(temperature() > before + 1 && model.canUndo(), "Hold to fine-tune temperature")) return false;
    model.undo();
    if (!check(!model.canUndo() && temperature() == before, "Undo the entire stepper gesture")) return false;
    const QImage source(studio::samplePath() + "/shot-7.jpg");
    const auto sky = original.pixelColor(20, 12);
    const auto baked = source.pixelColor(15, 8);
    if (std::abs(sky.green() - baked.green()) > 10 || std::abs(sky.blue() - baked.blue()) > 10) {
        qCritical() << "FAILED sample grade" << sky << baked << model.selection().value("settings");
        return false;
    }
    const auto sampleOutput = qEnvironmentVariable("DRAMAEDITOR_TEST_RENDER_SAMPLE");
    if (!sampleOutput.isEmpty()) {
        if (!check(model.exportMp4(QUrl::fromLocalFile(sampleOutput), 1080, 19), "Start sample export") ||
            !waitJob(model, 420000) || !check(QFileInfo(sampleOutput).size() > 1000000,
                                             "Sample export " + model.status())) return false;
        qInfo() << "Verified full-length 1080p sample export" << QFileInfo(sampleOutput).size();
    }
    model.adjust("temperature", -80, false);
    model.adjust("exposure", -0.5, true);
    if (!check(model.picture() != original && model.canUndo(), "Color changes affect display")) return false;
    model.undo();
    if (!check(model.picture() == original && !model.canUndo() && model.canRedo(), "Single undo for drag")) return false;
    if (!model.muted()) model.toggleMute();
    if (!check(click("playButton") && model.playing(), "Play button")) return false;
    QTest::qWait(350);
    QTest::keyClick(window, Qt::Key_Space);
    if (!check(!model.playing() && model.frame() > 854, "Space pauses advancing playback")) return false;
    QTest::keyClick(window, Qt::Key_Right);
    model.seek(854);
    if (!check(click("exportButton"), "Open export dialog")) return false;
    QTest::qWait(140);
    auto* dialog = window->findChild<QObject*>("exportDialog");
    if (!check(dialog && dialog->property("visible").toBool() && shot("studio-export"), "Export dialog visible")) return false;
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(80);
    if (!check(click("timelineMarkIn"), "Mark in on monitor")) return false;
    model.seek(860);
    QTest::keyClick(window, Qt::Key_O);
    if (!check(model.timelineIn() == 854 && model.timelineOut() == 861,
               "Set timeline range using button and keyboard")) return false;
    QTest::keyClick(window, Qt::Key_Space, Qt::ShiftModifier);
    QTest::qWait(450);
    if (!check(!model.playing() && model.frame() == 860, "Stop range preview on included frame")) return false;
    model.seek(1470);
    if (!check(click("timelineMarkOut") && model.timelineOut() == 1471 &&
               click("exportButton") && dialog->property("markedOnly").toBool() && shot("studio-export-range"),
               "Selected range is visible in export dialog")) return false;
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(70);
    QTest::keyClick(window, Qt::Key_X, Qt::AltModifier);
    if (!check(!model.hasTimelineRange(), "Clear range shortcut")) return false;
    model.seek(854);
    if (!check(click("inspectorTab_0") && shot("studio-inspector"), "Inspector tab")) return false;
    auto* grid = visualItem(window->contentItem(), "mediaShelf");
    if (!check(grid && grid->property("count").toInt() == model.assets().size() &&
               !visualItem(window->contentItem(), "browserCategory_1"), "Unified library contains all assets")) return false;
    const auto cellWidth = grid->property("cellWidth").toInt();
    const auto cellHeight = grid->property("cellHeight").toInt();
    drag(grid->mapToScene(QPointF(cellWidth - 3, 5)).toPoint(),
         grid->mapToScene(QPointF(10, cellHeight + 20)).toPoint());
    if (!check(grid->property("selectedCount").toInt() == 2 && shot("library-selection"),
               "Marquee from gutter selects two cards")) return false;
    if (!check(click("appendSelectedAssets") && model.clips().size() == 14, "Append marquee as a group")) return false;
    model.undo();
    QTest::qWait(120);
    if (!check(model.clips().size() == 12 && model.frame() == 854, "Undo entire selection")) return false;
    const auto cardName = "assetCard_" + model.assets().first().toMap().value("id").toString();
    if (!check(click(cardName) && !model.sourceId().isEmpty(), "Click media thumbnail")) return false;
    model.seekMonitor(30);
    if (!check(model.frame() == 854 && model.monitorFrame() == 30, "Source preview keeps project cursor")) return false;
    QTest::keyClick(window, Qt::Key_I);
    model.seekMonitor(64);
    if (!check(click("markOutButton") && model.sourceIn() == 30 && model.sourceOut() == 65 &&
               shot("studio-range"), "Set source in and out")) return false;
    if (!check(click("appendRangeButton") && model.frames() == 4143 && model.sourceId().isEmpty() &&
               model.selection().value("sourceIn").toInt() == 30 && model.selection().value("length").toInt() == 35,
               "Append 35 marked frames")) return false;
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
    QTest::qWait(80);
    if (!check(model.frames() == 4108 && model.frame() == 854, "Undo marked range on keyboard")) return false;
    const auto originalId = model.selectedId();
    const auto title = first(model.clips(), "track", "T1");
    const auto titleId = title.value("id").toString();
    const auto clipName = "timelineClip_" + titleId;
    const auto* target = visualItem(window->contentItem(), clipName);
    if (!check(target && target->width() > 80, "Visible T1 segment")) return false;
    const auto center = target->mapToScene(target->boundingRect().center()).toPoint();
    const auto edge = target->mapToScene({target->width() - 3, target->height() / 2}).toPoint();
    drag(center, center + QPoint(23, 0));
    if (!check(model.selectedId() == titleId && model.selection().value("start").toInt() > title.value("start").toInt(),
               "Drag title clip")) return false;
    model.undo();
    QTest::qWait(70);
    drag(edge, edge - QPoint(20, 0));
    if (!check(model.selectedId() == titleId && model.selection().value("length").toInt() < title.value("length").toInt(),
               "Trim title by dragging right handle")) return false;
    model.undo();
    QTest::qWait(70);
    const auto* card = visualItem(window->contentItem(), cardName);
    const auto* lane = visualItem(window->contentItem(), "timelineSurface");
    if (!check(card && lane, "Drag endpoints")) return false;
    drag(card->mapToScene(card->boundingRect().center()).toPoint(),
         QPoint(lane->mapToScene({lane->width() * 0.32, 0}).toPoint().x(), trackCenter(window, "V2")));
    if (!check(model.clips().size() == 13 && model.selection().value("track") == "V2",
               "Drag from media bin to V2: " + model.status())) return false;
    model.undo();
    model.select(originalId);
    model.seek(854);
    model.select(model.selectedId());
    model.split();
    if (!check(model.clips().size() == 13 && model.frames() == 4108, "Split through desktop model")) return false;
    model.undo();
    model.redo();
    model.undo();
    if (!check(model.clips().size() == 12, "Undo redo")) return false;
    const auto still = QUrl::fromLocalFile(QDir(directory).filePath("示例 帧.png"));
    if (!check(model.snapshot(still) && !model.snapshot(still), "Snapshot no overwrite")) return false;
    if (!check(click("activityButton"), "Open activity history")) return false;
    const auto* activity = window->findChild<QObject*>("activityPopup");
    if (!check(activity && activity->property("visible").toBool() && shot("studio-activity"),
               "Activity panel shows recent notifications")) return false;
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(70);
    if (!check(!activity->property("visible").toBool(), "Close notifications with Escape")) return false;
    if (auto* dismiss = visualItem(window->contentItem(), "dismissNotice"); dismiss && dismiss->isVisible())
        click("dismissNotice");
    const auto* mediaCard = visualItem(window->contentItem(), cardName);
    if (!mediaCard) return false;
    QTest::mouseClick(window, Qt::RightButton, {}, mediaCard->mapToScene(mediaCard->boundingRect().center()).toPoint());
    QTest::qWait(100);
    const auto* menu = window->findChild<QObject*>("assetContextMenu");
    if (!check(menu && menu->property("visible").toBool(), "Right-click opens asset tools")) return false;
    if (!check(click("organizeAssetAction"), "Open organization dialog")) return false;
    auto* keywords = visualItem(window->contentItem(), "assetKeywords");
    if (!check(keywords && keywords->isVisible() && click("assetFavorite"), "Favorite checkbox")) return false;
    keywords->setProperty("text", QStringLiteral("海岸，远景, 海岸，Scene A"));
    keywords->forceActiveFocus();
    if (!check(shot("studio-organize"), "Capture asset organization")) return false;
    QTest::keyClick(window, Qt::Key_Return);
    QTest::qWait(90);
    const auto media = model.assets().first().toMap();
    const auto assetKey = media.value("id").toString();
    if (!check(media.value("favorite").toBool() &&
               media.value("keywords").toStringList() == QStringList{"海岸", "远景", "Scene A"},
               "Normalize keywords and save favorite")) return false;
    if (!check(click("browserCategory_0") && click("binTab_2"), "Open favorites")) return false;
    auto* shelf = visualItem(window->contentItem(), "mediaShelf");
    if (!check(shelf && shelf->property("count").toInt() == 1, "Favorites filter")) return false;
    if (!check(click("browserCategory_0") && click("newMediaFolder"), "Open folder dialog")) return false;
    auto* folder = visualItem(window->contentItem(), "binName");
    if (!check(folder && folder->hasActiveFocus(), "New folder field receives keyboard focus")) return false;
    folder->setProperty("text", "外景 01");
    QTest::keyClick(window, Qt::Key_Return);
    QTest::qWait(120);
    if (!check(model.bins() == QStringList{"外景 01"} && shelf->property("count").toInt() == 0,
               "Open new empty folder")) return false;
    if (!check(model.organizeAsset(assetKey, "外景 01", "远景,Scene A", true), "Move asset into bin")) return false;
    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
    QTest::qWait(100);
    auto* search = visualItem(window->contentItem(), "mediaSearchField");
    if (!check(search && search->hasActiveFocus(), "Ctrl+F focuses media search")) return false;
    search->setProperty("text", "无结果");
    if (!check(shelf->property("count").toInt() == 0, "Search hides unrelated assets")) return false;
    search->setProperty("text", "远景 SCENE");
    QTest::qWait(90);
    if (!check(shelf->property("count").toInt() == 1 && shot("studio-search"),
               "Match multiple keywords without case sensitivity")) return false;
    QTest::keyClick(window, Qt::Key_Escape);
    if (!check(!model.editBin("", " 外景 01 ") && !model.editBin("", "   "),
               "Reject duplicate and blank folder names")) return false;
    if (!check(model.editBin("外景 01", "海边") && model.assets().first().toMap()["bin"] == "海边" &&
               model.editBin("海边", "") && model.assets().size() == 8 && model.clips().size() == 12 &&
               model.assets().first().toMap()["bin"].toString().isEmpty(), "Removing a bin keeps media and edits")) return false;
    model.undo();
    if (!check(model.saveCopy(QUrl::fromLocalFile(directory), "带分类的副本") &&
               model.bins() == QStringList{"海边"} && model.assets().first().toMap()["bin"] == "海边" &&
               model.assets().first().toMap()["favorite"].toBool() &&
               model.assets().first().toMap()["keywords"].toStringList() == QStringList{"远景", "Scene A"},
               "Bins, favorites and tags survive undo and re-opening a saved copy")) return false;
    qInfo() << "Verified bin management, favorites, keyword search and persistence";
    model.seek(921);
    model.addSticker("★");
    const auto stickerId = model.selectedId();
    const auto project = model.projectPath();
    if (!check(model.selection()["track"] == "V2" && model.selection()["settings"].toMap()["scale"] == 24,
               "A new sticker is placed at 24 percent")) return false;
    model.adjust("temperature", -22, true);
    if (!check(model.openRecent(project) && model.openProject(model.projects().first().toMap()["id"].toString()),
               "Reopen project with sticker at default size")) {
        qCritical().noquote() << model.status();
        return false;
    }
    if (!check(model.selectedId() == stickerId && model.frame() == 921 &&
               model.selection()["settings"].toMap()["scale"] == 24 &&
               model.selection()["settings"].toMap()["temperature"] == -22,
               "Restore sticker, grading, selection and playhead")) return false;
    qInfo() << "Verified sticker creation and reopening at 24 percent with grading";
    studio::Library library;
    studio::Document doc;
    const auto projectId = model.projects().first().toMap()["id"].toString();
    if (!check(library.load(project, projectId, doc).isEmpty(), "Load editable copy for validation")) return false;
    const auto originalRevision = library.revision;
    doc.settings[stickerId]["scale"] = 0.0;
    if (!check(!library.save(doc, "badScale").isEmpty() && library.revision == originalRevision &&
               library.checkRevision(doc).isEmpty(), "Invalid settings fail before writing a revision")) return false;
    const auto exampleDir = qEnvironmentVariable("DRAMAEDITOR_TEST_EXAMPLE_DIR");
    if (!exampleDir.isEmpty() && !check(QDir::isAbsolutePath(exampleDir) && !QFileInfo::exists(exampleDir) &&
        QDir().mkpath(exampleDir), "The optional example destination must be a new absolute directory")) return false;
    const auto exampleRoot = exampleDir.isEmpty() ? directory : exampleDir;
    if (!check(model.newProject(QUrl::fromLocalFile(exampleRoot), "沿海公路 原始示例", true) &&
               model.frame() == 854 && model.frames() == 4108 && model.assets().size() == 8 &&
               model.clips().size() == 12 && model.bins().isEmpty() && model.sample() &&
               model.projectPath() != project && library.checkRevision(doc).isEmpty(),
               "New project from the original sample leaves the edited library untouched")) return false;
    const auto demoSrt = QDir(exampleRoot).filePath("沿海公路.srt");
    if (!check(model.exportSubtitles(QUrl::fromLocalFile(demoSrt)), "Export the original sample captions")) return false;
    QFile sampleText(demoSrt);
    if (!sampleText.open(QIODevice::ReadOnly)) return false;
    const auto sampleBytes = sampleText.readAll();
    if (!check(sampleBytes.count(" --> ") == 4 && sampleBytes.contains("00:00:02,733 --> 00:00:23,266") &&
               sampleBytes.contains("直到日落"), "All four sample captions and exact frame-to-time conversion")) return false;
    qInfo() << "Verified independent sample library and four matching SRT captions";
    QTest::qWait(200);
    if (!check(warnings.isEmpty(), warnings.join('\n'))) return false;
    const int runs = qBound(1, qEnvironmentVariableIntValue("DRAMAEDITOR_TEST_MEDIA_RUNS"), 100);
    for (int round = 0; round < runs; ++round) {
        const auto batchRoot = QDir(directory).filePath(QString("测试媒体 %1").arg(round + 1));
        if (!QDir().mkpath(batchRoot)) return false;
        if (!exerciseMedia(model, batchRoot, window)) return false;
        if (runs > 1) qInfo() << "Finished full media round" << round + 1 << "of" << runs;
    }
    QTest::qWait(250);
    if (!check(warnings.isEmpty(), warnings.join('\n'))) return false;
    window->close();
    return true;
}

} // namespace

int main(int argc, char** argv) {
    QTemporaryDir testRoot;
    if (!testRoot.isValid()) return 1;
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    if (QGuiApplication::platformName() == "offscreen") {
        for (const auto& font : {"msyh.ttc", "msyhbd.ttc", "consola.ttf", "arial.ttf", "seguisym.ttf"})
            QFontDatabase::addApplicationFont("C:/Windows/Fonts/" + QString::fromLatin1(font));
    }
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(13);
    app.setFont(font);
    qmlRegisterType<StudioCanvas>("Drama.Studio", 1, 0, "StudioCanvas");
    StudioModel model(nullptr, testRoot.filePath("工作区"));
    const auto checkFolder = qEnvironmentVariable("DRAMAEDITOR_TEST_LIBRARY_COPY");
    if (!checkFolder.isEmpty()) {
        // Only the database is needed for the format check. Never open the source library in place.
        const auto copy = testRoot.filePath("兼容性检查.dramalib");
        const auto database = QDir(checkFolder).filePath("library.sqlite3");
        if (!check(QFileInfo(database + "-wal").size() == 0 && QDir().mkpath(copy) &&
                   QFile::copy(database, copy + "/library.sqlite3"), "Copy a checkpointed test library")) return 1;
        if (!model.openRecent(copy) || model.projects().isEmpty() ||
            !model.openProject(model.projects().first().toMap()["id"].toString())) {
            qCritical().noquote() << "Cannot restore the copied library:" << model.status();
            return 1;
        }
        qInfo() << "Verified copied library: assets" << model.assets().size()
                << "clips" << model.clips().size() << "frame" << model.frame();
        return model.projectPath().startsWith(testRoot.path() + "/") ? 0 : 1;
    }
    {
        StudioModel missing(nullptr, testRoot.filePath("恢复工作区"));
        missing.start(testRoot.filePath("已断开的外接盘.dramalib"));
        if (!check(missing.projectPath().isEmpty() && !missing.status().isEmpty() &&
                   !QFileInfo::exists(testRoot.filePath("恢复工作区/沿海公路.dramalib")),
                   "Missing library does not replace the recent project")) return 1;
        QQmlApplicationEngine recoveryEngine;
        missing.bind(recoveryEngine);
        recoveryEngine.load(QUrl::fromLocalFile(STUDIO_QML_PATH));
        auto* recoveryWindow = qobject_cast<QQuickWindow*>(recoveryEngine.rootObjects().value(0));
        if (!check(recoveryWindow, "Recovery window loads")) return 1;
        QTest::qWait(120);
        auto* recovery = visualItem(recoveryWindow->contentItem(), "projectRecovery");
        auto* showSample = visualItem(recoveryWindow->contentItem(), "recoverSample");
        if (!check(recovery && recovery->isVisible() && showSample && showSample->isVisible(),
                   "Show recovery actions instead of a blank editor")) return 1;
        QTest::mouseClick(recoveryWindow, Qt::LeftButton, {},
                          showSample->mapToScene(showSample->boundingRect().center()).toPoint());
        if (!check(waitUntil([&] { return !recovery->isVisible() && missing.frames() == 4108; }),
                   "Recover via sample button")) return 1;
        recoveryWindow->close();
    }
    model.start();
    if (!check(model.projectPath().startsWith(testRoot.path() + "/"), "Temporary studio library")) return 1;
    return exerciseUi(model, testRoot.path()) ? 0 : 1;
}
