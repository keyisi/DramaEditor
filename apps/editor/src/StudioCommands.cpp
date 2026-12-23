#include "StudioModel.h"

#include <QDir>
#include <QFileInfo>
#include <QPainter>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

using namespace studio;
using de::Lane;
using de::SequenceEdit;

namespace {

const QMap<QString, QStringList> resetFields{
    {"grade", {"temperature", "exposure", "contrast", "saturation"}},
    {"wheels", {"shadowX", "shadowY", "midX", "midY", "highX", "highY"}},
    {"curve", {"curveShadows", "curveMid", "curveLights"}},
    {"video", {"scale", "positionX", "positionY", "rotate", "opacity", "flipX", "flipY", "cover"}},
    {"audio", {"fadeIn", "fadeOut"}}, {"animation", {"animation"}}};

} // namespace

bool studio::validSetting(const QString& name, const QVariant& value) {
    static const QMap<QString, QPair<double, double>> limits{
        {"temperature", {-100, 100}}, {"exposure", {-2, 2}}, {"contrast", {-100, 100}},
        {"saturation", {-100, 100}}, {"shadowX", {-1, 1}}, {"shadowY", {-1, 1}},
        {"midX", {-1, 1}}, {"midY", {-1, 1}}, {"highX", {-1, 1}}, {"highY", {-1, 1}},
        {"curveShadows", {-40, 40}}, {"curveMid", {-40, 40}}, {"curveLights", {-40, 40}},
        {"scale", {kMinimumScale, kMaximumScale}}, {"positionX", {-100, 100}}, {"positionY", {-100, 100}},
        {"rotate", {-180, 180}}, {"opacity", {0, 100}}, {"gain", {-60, 12}},
        {"fadeIn", {0, 5}}, {"fadeOut", {0, 5}}, {"speed", {0.25, 4}},
        {"fontSize", {18, 120}}, {"textY", {5, 95}}};
    static const QMap<QString, QStringList> presets{
        {"lut", {"none", "cinema", "warm", "cool", "mono", "vintage"}},
        {"animation", {"none", "fade", "zoomIn", "zoomOut", "slide"}},
        {"effect", {"none", "vignette", "punch", "mist", "mono"}},
        {"transition", {"none", "fade", "wipe", "white"}}};
    if (name == "flipX" || name == "flipY" || name == "muted" || name == "cover")
        return value.metaType().id() == QMetaType::Bool;
    if (presets.contains(name)) return presets.value(name).contains(value.toString());
    if (!limits.contains(name)) return false;
    const auto range = limits.value(name);
    bool numeric = false;
    const auto number = value.toDouble(&numeric);
    return numeric && std::isfinite(number) && number >= range.first && number <= range.second;
}

bool StudioModel::accept(const de::Result<de::Uuid>& result) {
    if (result) return true;
    notify(QString::fromStdString(result.error().message));
    return false;
}

std::optional<de::SequenceClip> StudioModel::editable(const QString& id) {
    if (busy()) return {};
    const auto item = document_.clip(id);
    if (!item) { notify(QStringLiteral("请先选中一个片段")); return {}; }
    if (document_.locked(document_.rowFor(*item))) { notify(QStringLiteral("轨道已锁定")); return {}; }
    return item;
}

QVariantList StudioModel::markers() const {
    QVariantList result;
    for (const auto& m : document_.state.markers)
        result.append(QVariantMap{{"id", key(m.id)}, {"frame", int(m.frame)},
                                   {"name", QString::fromStdString(m.text)}});
    return result;
}

void StudioModel::addMarker() {
    if (busy() || frames() < 1) return;
    auto next = document_;
    const auto label = QStringLiteral("标记 %1").arg(next.state.markers.size() + 1);
    if (accept(SequenceEdit::marker(next.state, {}, frame(), label.toStdString())))
        commit(std::move(next), "marker");
}

void StudioModel::removeMarker(const QString& id) {
    if (busy() || uuid(id).isNil()) return;
    auto next = document_;
    if (accept(SequenceEdit::marker(next.state, uuid(id), 0, {}))) commit(std::move(next), "marker");
}

void StudioModel::toggleMirror() {
    const auto item = editable(selectedId());
    if (!item || !item->media.isSet() || (item->lane != Lane::Primary && item->lane != Lane::Overlay)) return;
    adjust("flipX", !document_.parameters(*item).value("flipX").toBool(), true);
}

void StudioModel::trimAtPlayhead(bool removeLeft) {
    const auto item = editable(selectedId());
    if (!item) return;
    if (frame() <= item->start || frame() >= item->start + item->length) {
        notify(QStringLiteral("请把播放头放在要修剪的片段内部"));
        return;
    }
    trimClip(selectedId(), removeLeft ? int(frame() - item->start) : 0,
             removeLeft ? 0 : int(frame() - item->start - item->length));
}

void StudioModel::split() {
    if (busy()) return;
    if (!selectedId().isEmpty() && !editable(selectedId())) return;
    auto next = document_;
    bool changed = false;
    const QSet<QString> group(document_.multiSelected.cbegin(), document_.multiSelected.cend());
    for (const auto& item : SequenceEdit::clips(document_.state)) {
        if (item.lane == Lane::Primary && !item.media.isSet()) continue;
        const auto id = key(item.id);
        if ((!group.isEmpty() && !group.contains(id)) || (!selectedId().isEmpty() && id != selectedId()) || document_.locked(document_.rowFor(item)) ||
            frame() <= item.start || frame() >= item.start + item.length) continue;
        const auto result = SequenceEdit::split(next.state, item, frame());
        if (!accept(result)) return;
        const auto right = key(result.value());
        if (next.settings.contains(id)) next.settings.insert(right, next.settings.value(id));
        next.rows.insert(right, document_.rowFor(item));
        if (!changed) next.selected = right;
        changed = true;
    }
    if (!changed) { notify(QStringLiteral("播放头处没有可分割的片段")); return; }
    commit(std::move(next), "split");
}

void StudioModel::duplicate() {
    const auto item = editable(selectedId());
    if (!item) return;
    auto next = document_;
    const auto result = SequenceEdit::duplicate(next.state, *item);
    if (!accept(result)) return;
    next.selected = key(result.value());
    next.rows.insert(next.selected, document_.rowFor(*item));
    next.cursor = int(item->start + item->length);
    if (next.settings.contains(selectedId())) next.settings.insert(next.selected, next.settings.value(selectedId()));
    commit(std::move(next), "duplicate");
}

void StudioModel::remove() {
    if (busy()) return;
    if (!document_.multiSelected.isEmpty()) {
        const QSet<QString> group(document_.multiSelected.cbegin(), document_.multiSelected.cend());
        std::vector<de::SequenceClip> targets;
        auto next = document_;
        for (const auto& c : SequenceEdit::clips(document_.state)) {
            const auto id = key(c.id);
            if (!group.contains(id)) continue;
            if (document_.locked(document_.rowFor(c))) { notify(QStringLiteral("请先解锁所选轨道")); return; }
            targets.push_back(c);
            next.settings.remove(id);
            next.rows.remove(id);
        }
        if (qsizetype(targets.size()) != group.size()) return;
        // Keep unselected clips, including attached audio, at their original positions.
        if (!accept(SequenceEdit::removeRow(next.state, targets))) return;
        next.cursor = std::min(next.cursor, next.duration());
        if (commit(std::move(next), "deleteGroup"))
            notify(QStringLiteral("已删除 %1 个片段，可按 Ctrl+Z 撤销").arg(group.size()));
        return;
    }
    const auto item = editable(selectedId());
    if (!item) return;
    const auto count = document_.state.childrenOf(item->id).size();
    if (count) emit confirmRemoval(int(count));
    else removeConfirmed(!snapping_ && item->lane == Lane::Primary && item->media.isSet() &&
                         item->start + item->length < document_.state.primaryDuration());
}

void StudioModel::removeConfirmed(bool keepGap) {
    const auto item = editable(selectedId());
    if (!item) return;
    auto next = document_;
    const auto policy = keepGap ? de::AttachedPolicy::KeepGap : de::AttachedPolicy::Cascade;
    if (!accept(SequenceEdit::remove(next.state, *item, policy))) return;
    for (auto it = next.settings.begin(); it != next.settings.end();) {
        if (!next.clip(it.key())) it = next.settings.erase(it);
        else ++it;
    }
    next.selected.clear();
    next.cursor = int(item->start);
    for (const auto& candidate : de::SequenceEdit::clips(next.state)) {
        if (!snapping_ && candidate.lane == Lane::Primary && !candidate.media.isSet()) continue;
        if (document_.rowFor(candidate) == document_.rowFor(*item) && candidate.start <= item->start) next.selected = key(candidate.id);
    }
    commit(std::move(next), "delete");
}

void StudioModel::moveSelection(int delta) {
    if (busy() || !delta || document_.multiSelected.isEmpty()) return;
    std::vector<de::Uuid> ids;
    for (const auto& id : document_.multiSelected) ids.push_back(uuid(id));
    auto next = document_;
    if (!accept(SequenceEdit::moveGroup(next.state, ids, delta))) return;
    next.cursor = std::min(next.cursor, next.duration());
    commit(std::move(next), "moveGroup");
}

void StudioModel::moveClip(const QString& id, int start, bool bypassSnap) {
    const auto item = editable(id);
    if (!item || item->start == start) return;
    auto next = document_;
    if (!accept(SequenceEdit::move(next.state, *item, start, snapping_ && !bypassSnap))) return;
    const auto moved = next.clip(id);
    if (!moved || moved->start == item->start) return;
    next.selected = id;
    next.cursor = int(moved->start);
    commit(std::move(next), "move");
}

void StudioModel::trimClip(const QString& id, int left, int right, bool pinOrphans, bool bypassSnap) {
    const auto item = editable(id);
    if (!item || (left == 0 && right == 0)) return;
    const auto* asset = document_.asset(key(item->media.assetId));
    const auto available = !asset || asset->kind == "image" ? int(de::kMaxTimelineFrames) : asset->frames;
    auto next = document_;
    const auto result = SequenceEdit::trim(next.state, *item, left, right, available, pinOrphans,
                                           snapping_ && !bypassSnap);
    if (!result && result.error().code == de::ErrorCode::AnchorConflict &&
        item->lane == Lane::Primary && !pinOrphans) {
        player_.pause();
        emit confirmTrim(id, left, right, bypassSnap);
        return;
    }
    if (!accept(result)) return;
    next.selected = id;
    const auto trimmed = next.clip(id);
    if (trimmed) next.cursor = int(trimmed->start + (right ? trimmed->length - 1 : 0));
    commit(std::move(next), "trim");
}

void StudioModel::moveToTrack(const QString& id, const QString& track, int start) {
    const auto item = editable(id);
    if (!item || !document_.tracks.contains(track)) return;
    if (document_.rowFor(*item) == track) { moveClip(id, start); return; }
    if (document_.locked(track)) { notify(QStringLiteral("目标轨道已锁定")); return; }
    if (item->lane != Lane::Titles && !item->media.isSet()) return;
    auto next = document_;
    const int placement = item->lane == Lane::Music ? -1 : track == "V1" ? 0 : 1;
    const auto moved = item->lane == Lane::Titles
        ? SequenceEdit::move(next.state, *item, start, false)
        : SequenceEdit::moveToTrack(next.state, *item, placement, start);
    if (!accept(moved)) return;
    next.selected = key(moved.value());
    next.rows.insert(next.selected, track);
    next.cursor = start;
    if (commit(std::move(next), "moveTrack")) selectTrack(track);
}

QString StudioModel::targetRow(const QString& preferred) const {
    if (document_.tracks.contains(preferred)) return preferred;
    return trackOrder().value(0);
}

QString StudioModel::activeTrack() const {
    return activeTrack_.isEmpty() ? targetRow("V1") : activeTrack_;
}

QString StudioModel::trackLabel(const QString& track) const {
    const auto order = trackOrder();
    const auto index = order.indexOf(track);
    return index < 0 ? QString{} : QStringLiteral("轨道 %1").arg(order.size() - index);
}

void StudioModel::selectTrack(const QString& track) {
    if (!document_.tracks.contains(track) || activeTrack_ == track) return;
    activeTrack_ = track;
    emit activeTrackChanged();
}

void StudioModel::addTrack() {
    if (busy()) return;
    const auto names = trackOrder();
    int number = 1;
    if (names.value(0).startsWith('R')) number = names.first().mid(1).toInt() + 1;
    if (number > kMaxTrackNumber) {
        number = 1;
        while (number <= kMaxTrackNumber && names.contains("R" + QString::number(number))) ++number;
    }
    if (number > kMaxTrackNumber) { notify(QStringLiteral("已达到轨道上限")); return; }
    const auto name = names.isEmpty() ? QStringLiteral("V1") : "R" + QString::number(number);
    auto next = document_;
    next.tracks.insert(name, QVariantMap{{"locked", false}, {"visible", true}});
    if (commit(std::move(next), "addTrack")) {
        selectTrack(name);
        emit trackAdded(name);
        notify(QStringLiteral("已添加") + trackLabel(name));
    }
}

void StudioModel::removeTrack(const QString& track, bool confirmed) {
    if (busy() || !document_.tracks.contains(track)) return;
    const auto label = trackLabel(track);
    if (document_.locked(track)) { notify(QStringLiteral("请先解锁") + label); return; }
    std::vector<de::SequenceClip> targets;
    for (const auto& c : SequenceEdit::clips(document_.state)) {
        if (c.lane == Lane::Primary && !c.media.isSet()) continue;
        if (document_.rowFor(c) == track) targets.push_back(c);
    }
    if (!targets.empty() && !confirmed) {
        player_.pause();
        emit confirmTrackRemoval(track, int(targets.size()));
        return;
    }
    auto next = document_;
    if ((!targets.empty() || track == "V1") && !accept(SequenceEdit::removeRow(next.state, targets))) return;
    for (const auto& clip : targets) {
        next.settings.remove(key(clip.id));
        next.rows.remove(key(clip.id));
    }
    if (const auto current = next.clip(next.selected); current && next.rowFor(*current) == track)
        next.selected.clear();
    next.tracks.remove(track);
    if (commit(std::move(next), "removeTrack")) notify(QStringLiteral("已删除%1，可按 Ctrl+Z 撤销").arg(label));
}

void StudioModel::toggleTrack(const QString& track, const QString& field) {
    if (!document_.tracks.contains(track) || busy()) return;
    auto next = document_;
    auto options = next.tracks.value(track).toMap();
    options[field] = !options.value(field).toBool();
    next.tracks[track] = options;
    commit(std::move(next), "track");
}

void StudioModel::toggleLock(const QString& track) { toggleTrack(track, "locked"); }
void StudioModel::toggleVisibility(const QString& track) { toggleTrack(track, "visible"); }

bool StudioModel::insert(Document& next, const Asset& asset, const QString& track, int frame,
                         int sourceIn, int sourceOut, bool audioOnly) {
    if (!next.tracks.contains(track)) { notify(QStringLiteral("请先添加轨道")); return false; }
    if (next.locked(track)) { notify(QStringLiteral("目标轨道已锁定")); return false; }
    if (!QFileInfo::exists(asset.path)) { notify(QStringLiteral("素材离线，请检查原文件")); return false; }
    if (audioOnly && !asset.audio) { notify(QStringLiteral("素材没有声音")); return false; }
    const auto lane = asset.kind == "audio" || audioOnly ? Lane::Music
                    : track == "V1" ? Lane::Primary : Lane::Overlay;
    if (frame < 0) {
        frame = 0;
        for (const auto& item : SequenceEdit::clips(next.state))
            if ((item.media.isSet() || item.lane == Lane::Titles) && next.rowFor(item) == track)
                frame = std::max(frame, int(item.start + item.length));
    }
    if (sourceOut < 0) sourceOut = asset.frames;
    if (sourceIn < 0 || sourceIn >= sourceOut || sourceOut > asset.frames) {
        notify(QStringLiteral("素材选段超出了源文件范围"));
        return false;
    }
    const auto result = SequenceEdit::add(next.state, lane, {uuid(asset.key), 0, sourceIn, sourceOut - sourceIn},
                                          asset.name.toStdString(), frame, snapping_);
    if (!accept(result)) return false;
    next.selected = key(result.value());
    next.rows.insert(next.selected, track);
    next.cursor = int(next.state.startOf(result.value()).value_or(0));
    return true;
}

void StudioModel::addPictureInPicture(const QString& id) {
    const auto* asset = document_.asset(id);
    if (!asset || busy()) return;
    auto next = document_;
    const auto overlay = targetRow("V2");
    if (overlay.isEmpty()) { notify(QStringLiteral("请先添加轨道")); return; }
    const bool ranged = id == source_;
    if (!insert(next, *asset, overlay, frame(), ranged ? sourceIn_ : 0, ranged ? sourceOut_ : -1)) return;
    next.settings[next.selected] = {{"scale", 44}, {"positionX", 25}, {"positionY", -23}};
    commit(std::move(next), "pictureInPicture");
}

void StudioModel::addAsset(const QString& id, const QString& track, int frame, bool audioOnly) {
    const auto* asset = document_.asset(id);
    if (!asset || busy()) return;
    auto next = document_;
    const bool ranged = id == source_;
    if (insert(next, *asset, track, frame, ranged ? sourceIn_ : 0, ranged ? sourceOut_ : -1, audioOnly))
        commit(std::move(next), "append");
}

void StudioModel::appendAssets(const QStringList& ids, const QString& track, bool audioOnly) {
    if (busy() || ids.isEmpty()) return;
    auto next = document_;
    for (const auto& id : ids) {
        const auto* asset = document_.asset(id);
        if (!asset) { notify(QStringLiteral("素材已变更，请重新选择")); return; }
        if (!insert(next, *asset, track, -1, 0, -1, audioOnly)) return;
    }
    const auto count = ids.size();
    if (commit(std::move(next), "appendAssets"))
        notify(QStringLiteral("已按素材列表顺序加入 %1 项，可一次撤销").arg(count));
}

void StudioModel::linkAudio() {
    const auto item = editable(selectedId());
    if (!item) return;
    const auto* media = document_.asset(key(item->media.assetId));
    if (!media || !media->audio || (item->lane != Lane::Primary && item->lane != Lane::Overlay)) {
        notify(QStringLiteral("请选择含声音的视频，以连接或合回音频")); return;
    }
    auto next = document_;
    bool linked = false;
    for (const auto& connection : document_.state.connected) {
        if (connection.zOrder >= 0 ||
            document_.settings.value(key(connection.id)).value("linkedFrom") != selectedId()) continue;
        const auto child = document_.clip(key(connection.id));
        if (child && document_.locked(document_.rowFor(*child))) { notify(QStringLiteral("声音所在轨道已锁定")); return; }
        if (!child || !accept(SequenceEdit::remove(next.state, *child, de::AttachedPolicy::Cascade))) return;
        next.settings.remove(key(connection.id));
        linked = true;
    }
    if (!linked) {
        auto target = targetRow("A1");
        if (target == document_.rowFor(*item) || document_.locked(target)) {
            target.clear();
            for (const auto& row : trackOrder())
                if (row != document_.rowFor(*item) && !document_.locked(row)) { target = row; break; }
        }
        if (target.isEmpty()) { notify(QStringLiteral("请先添加或解锁另一条轨道")); return; }
        const auto added = SequenceEdit::add(next.state, Lane::Music, item->media, item->name, item->start);
        if (!accept(added)) return;
        const auto adjusted = de::TimelineEditor::apply(next.state, de::TrimClipCommand{
            added.value(), item->media.sourceIn, item->media.sourceLength, {}, item->length});
        if (!adjusted) { notify(QString::fromStdString(adjusted.error().message)); return; }
        next.rows.insert(key(added.value()), target);
        next.settings[key(added.value())].insert("linkedFrom", selectedId());
    }
    const auto result = de::TimelineEditor::apply(next.state, de::SetClipAudioCommand{item->id, {}, !linked});
    if (!result) { notify(QString::fromStdString(result.error().message)); return; }
    if (commit(std::move(next), "audioLink"))
        notify(linked ? QStringLiteral("音频已合回视频") : QStringLiteral("音频已分离到另一条轨道"));
}

void StudioModel::addCaption(const QString& text) {
    if (busy() || text.trimmed().isEmpty()) return;
    const auto target = activeTrack();
    if (target.isEmpty()) { notify(QStringLiteral("请先添加轨道")); return; }
    if (document_.locked(target)) { notify(QStringLiteral("轨道已锁定")); return; }
    auto next = document_;
    int start = frame();
    int end = start + qRound(3 * fps());
    for (const auto& existing : next.state.captions) {
        if (existing.beginFrame <= start && existing.endFrame > start) {
            start = int(existing.endFrame);
            end = start + qRound(3 * fps());
        } else if (existing.beginFrame > start) {
            end = std::min(end, int(existing.beginFrame));
            break;
        }
    }
    if (next.duration() > start) end = std::min(end, next.duration());
    const auto added = SequenceEdit::caption(next.state, {}, text.trimmed().toStdString(), start, end - start);
    if (!accept(added)) return;
    next.selected = key(added.value());
    next.rows.insert(next.selected, target);
    next.cursor = start;
    commit(std::move(next), "caption");
}

void StudioModel::editCaption(const QString& id, const QString& text) {
    const auto item = editable(id);
    if (!item || item->lane != Lane::Titles || text.toStdString() == item->name) return;
    auto next = document_;
    if (!accept(SequenceEdit::caption(next.state, item->id, text.trimmed().toStdString(), item->start, item->length))) {
        emit selectionChanged();
        return;
    }
    commit(std::move(next), "caption");
}

void StudioModel::addSticker(const QString& symbol) {
    if (busy() || symbol.isEmpty() || symbol.size() > 16) return;
    if (projectPath().isEmpty()) { notify(QStringLiteral("请先新建或打开项目")); return; }
    auto next = document_;
    Asset sticker;
    const auto overlay = targetRow("V2");
    if (overlay.isEmpty()) { notify(QStringLiteral("请先添加轨道")); return; }
    sticker.key = key(de::Uuid::generate());
    sticker.path = QDir(projectPath()).filePath("media/" + sticker.key + ".png");
    sticker.kind = "image";
    sticker.name = QStringLiteral("贴纸 · ") + symbol;
    sticker.group = "local";
    sticker.frames = qRound(fps() * 3);
    sticker.size = QSize(512, 512);
    sticker.thumbnail = sticker.path;
    sticker.internal = true;
    QImage canvas(sticker.size, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    QFont font("Segoe UI Symbol");
    font.setPixelSize(340);
    painter.setFont(font);
    painter.setPen(QColor("#ffc94c"));
    painter.drawText(canvas.rect(), Qt::AlignCenter, symbol);
    painter.end();
    if (!QDir(projectPath()).mkpath("media") || !canvas.save(sticker.path)) {
        notify(QStringLiteral("贴纸文件写入失败")); return;
    }
    sticker.bytes = QFileInfo(sticker.path).size();
    sticker.modified = QFileInfo(sticker.path).lastModified().toMSecsSinceEpoch();
    next.assets.append(sticker);
    if (!insert(next, sticker, overlay, frame())) { QFile::remove(sticker.path); return; }
    next.settings[next.selected]["scale"] = kStickerScale;
    if (!commit(std::move(next), "sticker")) QFile::remove(sticker.path);
}

void StudioModel::discardAdjustment() {
    if (!adjustment_) return;
    adjustment_.reset();
    refreshPlayer();
    emit selectionChanged();
}

void StudioModel::adjust(const QString& field, const QVariant& value, bool final) {
    if (!validSetting(field, value)) { discardAdjustment(); return; }
    const auto item = editable(selectedId());
    if (!item) return;
    if (!adjustment_) {
        backToProject();
        player_.pause();
        adjustment_ = document_;
    }
    auto& next = *adjustment_;
    if (field == "speed") {
        next.state = document_.state;
        if (!accept(SequenceEdit::retime(next.state, *item, value.toDouble()))) { discardAdjustment(); return; }
    } else if (field == "gain" || field == "muted") {
        de::SetClipAudioCommand audio;
        audio.clipId = item->id;
        if (field == "gain") audio.gainDb = value.toDouble();
        else audio.muted = value.toBool();
        const auto result = de::TimelineEditor::apply(next.state, audio);
        if (!result) { discardAdjustment(); notify(QString::fromStdString(result.error().message)); return; }
    } else {
        next.settings[selectedId()][field] = value;
        if (field == "animation" || field == "effect" || field == "contrast" ||
            field == "saturation" || field == "lut" || field == "transition")
            next.settings[selectedId()].remove("template");
    }
    if (final) {
        Document applied = std::move(next);
        adjustment_.reset();
        commit(std::move(applied), "adjust");
    } else {
        player_.load(next.composition(), document_.cursor, tools_);
        emit selectionChanged();
    }
}

void StudioModel::resetGroup(const QString& group) {
    const auto item = editable(selectedId());
    if (!item || !resetFields.contains(group)) return;
    auto next = document_;
    for (const auto& field : resetFields.value(group)) next.settings[selectedId()].remove(field);
    if (group == "grade" || group == "animation") next.settings[selectedId()].remove("template");
    if (group == "audio") {
        const auto result = de::TimelineEditor::apply(next.state, de::SetClipAudioCommand{item->id, 0.0, false});
        if (!result) { notify(QString::fromStdString(result.error().message)); return; }
    }
    commit(std::move(next), "reset");
}

void StudioModel::applyPreset(const QString& category, const QString& id) {
    const auto item = editable(selectedId());
    if (!item) return;
    if ((item->lane != Lane::Primary && item->lane != Lane::Overlay) || !item->media.isSet()) {
        notify(QStringLiteral("请先选中画面片段")); return;
    }
    if (category != "template") { adjust(category, id, true); return; }
    const QMap<QString, QVariantMap> presets{
        {"travel", {{"lut", "warm"}, {"animation", "zoomIn"}, {"saturation", 12}}},
        {"drama", {{"lut", "cinema"}, {"effect", "vignette"}, {"contrast", 14}}},
        {"memory", {{"lut", "vintage"}, {"animation", "fade"}, {"effect", "mist"}}},
        {"clean", {}}};
    if (!presets.contains(id)) return;
    auto next = document_;
    auto& values = next.settings[selectedId()];
    for (const auto& field : {"lut", "animation", "saturation", "contrast", "effect", "transition"}) values.remove(field);
    values.insert(presets.value(id));
    if (id == "clean") values.remove("template");
    else values.insert("template", id);
    commit(std::move(next), "template");
}
