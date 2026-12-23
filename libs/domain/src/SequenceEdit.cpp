#include "drama/SequenceEdit.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "drama/TimeMath.h"

namespace de {
namespace {

using Edit = Result<Uuid>;

Edit invalid(std::string message) {
    return Edit::err(ErrorCode::ValidationFailed, std::move(message));
}

Edit applyChange(ProjectState& project, const EditCommand& command, Uuid selection = {}) {
    auto result = TimelineEditor::apply(project, command);
    if (!result) return Edit::err(result.error());
    if (selection.isNil() && !result.value().changedClips.empty())
        selection = result.value().changedClips.back();
    return Edit::ok(selection);
}

std::optional<Uuid> before(const ProjectState& project, std::int64_t frame, Uuid exclude = {}) {
    if (frame < 0) return {};
    std::int64_t cursor = 0;
    for (const auto& segment : project.primary) {
        if (segment.id == exclude) continue;
        if (frame < cursor + (segment.lengthFrames + 1) / 2) return segment.id;
        cursor += segment.lengthFrames;
    }
    return {};
}

int connectedTrack(int zOrder) {
    return zOrder == 0 ? 1 : zOrder;  // Legacy overlays used zero.
}

Result<ConnectedPlacement> anchored(ProjectState& project, int zOrder, std::int64_t frame,
                                    std::int64_t length) {
    using PlacementResult = Result<ConnectedPlacement>;
    if (frame < 0 || length < 1 || frame > kMaxTimelineFrames - length)
        return PlacementResult::err(ErrorCode::ValidationFailed, "目标超出时间线");
    const auto duration = project.primaryDuration();
    if (frame >= duration) {
        // An audio-only edit or a drop beyond the current picture needs a host.
        auto gap = applyChange(project, InsertGapCommand{{}, frame + length - duration});
        if (!gap) return PlacementResult::err(gap.error());
    }
    std::int64_t cursor = 0;
    for (const auto& segment : project.primary) {
        if (frame >= cursor && frame < cursor + segment.lengthFrames)
            return PlacementResult::ok({{segment.id, frame - cursor, 0}, zOrder});
        cursor += segment.lengthFrames;
    }
    return PlacementResult::err(ErrorCode::AnchorConflict, "当前位置无法连接到主线");
}

// When a clip that supplied the old tail moves earlier, reclaim only the
// trailing space beyond all surviving media. Every anchor precedes its end.
void removeUnusedTail(ProjectState& project, std::int64_t previousEnd) {
    if (project.primary.empty() || !project.primary.back().isGap()) return;
    auto end = project.primaryDuration();
    if (previousEnd < end) return;
    std::int64_t required = 0;
    for (const auto& child : project.connected)
        required = std::max(required, project.connectedStart(child).value() + child.lengthFrames);
    while (!project.primary.empty() && project.primary.back().isGap() && end > required) {
        auto& gap = project.primary.back();
        const auto cut = std::min(end - required, gap.lengthFrames);
        end -= cut;
        gap.lengthFrames -= cut;
        if (gap.lengthFrames == 0) project.primary.pop_back();
    }
}

std::int64_t sourceDelta(std::int64_t frames, const SequenceClip& clip) {
    const auto count = mulDivFloor(std::abs(frames), clip.media.sourceLength, clip.length);
    return frames < 0 ? -count : count;
}

} // namespace

std::int64_t SequenceEdit::convertFrame(std::int64_t frame, Rational from, Rational to) {
    if (frame < 0 || frame > kMaxTimelineFrames || !isPositive(from) || !isPositive(to)) return -1;
    // The doubled numerator fits int64 for two positive int32 factors.
    // One extra bit of precision gives half-up rounding without floats.
    const auto numerator = std::int64_t{2} * from.den * to.num;
    const auto denominator = std::int64_t{from.num} * to.den;
    std::int64_t twice = 0;
    if (!mulDivFloorChecked(frame, numerator, denominator, twice) || twice > 2 * kMaxTimelineFrames)
        return -1;
    return (twice + 1) / 2;
}

Edit SequenceEdit::changeRate(ProjectState& project, Rational fps) {
    const auto from = project.profile.fps;
    if (!isPositive(from) || !isPositive(fps)) return invalid("项目帧率无效");
    fps = reduced(fps);
    const auto convert = [from, fps](std::int64_t frame) { return convertFrame(frame, from, fps); };
    const auto convertMedia = [&](ClipMedia& media) {
        if (!media.isSet() || media.sourceIn < 0 || media.sourceLength <= 0 ||
            media.sourceIn > kMaxTimelineFrames - media.sourceLength) return false;
        const auto first = convert(media.sourceIn);
        const auto end = convert(media.sourceIn + media.sourceLength);
        if (first < 0 || end <= first) return false;
        media.sourceIn = first;
        media.sourceLength = end - first;
        return true;
    };
    auto next = project;
    next.profile.fps = fps;
    struct Host {
        std::int64_t start, end, newStart, newEnd;
    };
    std::map<Uuid, Host> hosts;
    std::int64_t cursor = 0, newCursor = 0;
    // Shared cuts are rounded once. Per-clip duration rounding would drift.
    for (auto& shot : next.primary) {
        if (shot.lengthFrames <= 0 || shot.lengthFrames > kMaxTimelineFrames - cursor)
            return invalid("原时间线片段长度无效");
        const auto end = cursor + shot.lengthFrames;
        const auto newEnd = convert(end);
        if (newEnd < 0) return invalid("转换帧率后主线超出帧数上限");
        if (newEnd == newCursor) return invalid("转换帧率后片段或间隙不足一帧，请选择更高帧率");
        if (!shot.isGap() && !convertMedia(shot.media))
            return invalid("转换帧率后素材选段不足一帧或超出帧数上限");
        if (!hosts.emplace(shot.id, Host{cursor, end, newCursor, newEnd}).second)
            return invalid("主线片段标识重复");
        shot.lengthFrames = newEnd - newCursor;
        cursor = end;
        newCursor = newEnd;
    }
    for (auto& clip : next.connected) {
        const auto found = hosts.find(clip.hostId);
        if (found == hosts.end()) return invalid("找不到连接片段的宿主");
        const auto& host = found->second;
        if (clip.hostOffsetFrames < 0 || clip.hostOffsetFrames >= host.end - host.start ||
            clip.childOffsetFrames < 0 || clip.childOffsetFrames >= clip.lengthFrames)
            return invalid("连接片段的锚点无效");
        const auto anchor = host.start + clip.hostOffsetFrames;
        const auto start = anchor - clip.childOffsetFrames;
        if (start < 0 || clip.lengthFrames > kMaxTimelineFrames - start)
            return invalid("连接片段超出时间线范围");
        const auto first = convert(start);
        const auto end = convert(start + clip.lengthFrames);
        if (first < 0 || end < 0) return invalid("转换帧率后连接片段超出帧数上限");
        if (end == first) return invalid("转换帧率后连接片段不足一帧，请选择更高帧率");
        if (!convertMedia(clip.media)) return invalid("转换帧率后素材选段不足一帧或超出帧数上限");
        // The rounded anchor can coincide with an exclusive end. Keep both
        // starts unchanged and pin it to the closest shared frame instead.
        const auto lower = std::max(first, host.newStart);
        const auto upper = std::min(end, host.newEnd);
        if (upper <= lower)
            return Edit::err(ErrorCode::AnchorConflict, "转换帧率后连接片段与宿主没有共同帧，请调整连接位置");
        const auto pin = std::clamp(convert(anchor), lower, upper - 1);
        clip.lengthFrames = end - first;
        clip.hostOffsetFrames = pin - host.newStart;
        clip.childOffsetFrames = pin - first;
    }
    std::int64_t lastEnd = 0;
    for (auto& cue : next.captions) {
        cue.beginFrame = convert(cue.beginFrame);
        cue.endFrame = convert(cue.endFrame);
        if (cue.beginFrame < lastEnd || cue.endFrame <= cue.beginFrame)
            return invalid("转换帧率后字幕不足一帧、重叠或超出帧数上限");
        lastEnd = cue.endFrame;
    }
    for (auto& marker : next.markers) {
        marker.frame = convert(marker.frame);
        if (marker.frame < 0) return invalid("转换帧率后标记超出帧数上限");
    }
    project = std::move(next);
    return Edit::ok(project.profile.projectId);
}

std::vector<SequenceClip> SequenceEdit::clips(const ProjectState& project) {
    std::vector<SequenceClip> result;
    std::int64_t cursor = 0;
    for (const auto& clip : project.primary) {
        result.push_back({clip.id, Lane::Primary, cursor, clip.lengthFrames, clip.media,
                          clip.name, clip.gainDb, clip.muted});
        cursor += clip.lengthFrames;
    }
    for (const auto& clip : project.connected) {
        result.push_back({clip.id, clip.zOrder < 0 ? Lane::Music : Lane::Overlay,
                          project.connectedStart(clip).value_or(0), clip.lengthFrames,
                          clip.media, clip.name, clip.gainDb, clip.muted, connectedTrack(clip.zOrder)});
    }
    for (const auto& caption : project.captions) {
        result.push_back({caption.id, Lane::Titles, caption.beginFrame,
                          caption.endFrame - caption.beginFrame, {}, caption.text});
    }
    return result;
}

Edit SequenceEdit::add(ProjectState& project, Lane lane, const ClipMedia& media,
                       const std::string& name, std::int64_t start, bool magnetic, int zOrder) {
    if (lane == Lane::Titles || !media.isSet() || media.sourceLength <= 0 ||
        media.sourceLength > kMaxTimelineFrames || start > kMaxTimelineFrames ||
        (lane == Lane::Primary && zOrder != 0) || (lane == Lane::Music && zOrder > 0) ||
        (lane == Lane::Overlay && zOrder < 0))
        return invalid("请选择有效的素材和目标轨道");
    AddClipCommand add;
    add.assetId = media.assetId;
    add.streamIndex = media.streamIndex;
    add.sourceIn = media.sourceIn;
    add.sourceLength = media.sourceLength;
    add.name = name;
    if (lane == Lane::Primary) {
        // Upper tracks can be populated before V1. Fill their empty host
        // instead of inserting ahead of it and shifting every layer in time.
        if (start < 0 && !project.primary.empty() &&
            std::all_of(project.primary.begin(), project.primary.end(), [](const auto& s) { return s.isGap(); }))
            start = 0;
        if (magnetic && start >= 0) {
            std::int64_t position = 0;
            for (const auto& segment : project.primary) {
                position += segment.lengthFrames;
                if (position <= start) continue;
                if (segment.isGap()) return TimelineEditor::applyAtFrame(project, add, start);
                break;
            }
        }
        if (!magnetic && start >= 0) return TimelineEditor::applyAtFrame(project, add, start);
        add.placement = PrimaryPlacement{before(project, start)};
        return applyChange(project, add);
    }
    ProjectState next = project;
    start = std::max<std::int64_t>(0, start);
    if (zOrder == 0) zOrder = lane == Lane::Music ? -1 : 1;
    const auto placement = anchored(next, zOrder, start, media.sourceLength);
    if (!placement) return Edit::err(placement.error());
    add.placement = placement.value();
    auto added = applyChange(next, add);
    if (added) project = std::move(next);
    return added;
}

Edit SequenceEdit::caption(ProjectState& project, Uuid id, const std::string& text,
                           std::int64_t start, std::int64_t length) {
    if (length < 1 || length > kMaxTimelineFrames || start < 0 || start > kMaxTimelineFrames - length)
        return invalid("字幕时长或起点无效");
    if (id.isNil()) id = Uuid::generate();
    return applyChange(project, EditCaptionCommand{{id, start, start + length, "zh", text}}, id);
}

Edit SequenceEdit::move(ProjectState& project, const SequenceClip& clip, std::int64_t start, bool magnetic) {
    if (start < 0 || start > kMaxTimelineFrames) return invalid("目标超出时间线");
    if (clip.lane == Lane::Titles) return caption(project, clip.id, clip.name, start, clip.length);
    if (clip.lane == Lane::Primary && !magnetic)
        return TimelineEditor::applyAtFrame(project, MoveClipCommand{clip.id, PrimaryPlacement{}}, start);
    if (clip.lane == Lane::Primary)
        return applyChange(project, MoveClipCommand{clip.id, PrimaryPlacement{before(project, start, clip.id)}}, clip.id);
    const auto* child = project.findConnected(clip.id);
    if (!child) return invalid("连接片段不存在");
    return moveToTrack(project, clip, connectedTrack(child->zOrder), start);
}

Edit SequenceEdit::moveGroup(ProjectState& project, const std::vector<Uuid>& ids, std::int64_t delta) {
    std::set<Uuid> requested(ids.begin(), ids.end());
    if (ids.empty() || requested.size() != ids.size()) return invalid("请选择有效片段");
    std::vector<SequenceClip> targets;
    for (const auto& clip : clips(project)) {
        if (!requested.contains(clip.id)) continue;
        if (clip.lane == Lane::Primary && !clip.media.isSet()) return invalid("不能移动内部间隙");
        if (delta < -clip.start || delta > kMaxTimelineFrames - clip.length - clip.start)
            return invalid("所选片段超出时间线范围");
        targets.push_back(clip);
    }
    if (targets.size() != ids.size()) return invalid("选中的片段已变更");
    // Move hosts first, starting at the leading edge so adjacent selected
    // shots can occupy one another's old positions. Resolve from original
    // absolute frames so a child following its parent never moves twice.
    std::sort(targets.begin(), targets.end(), [delta](const auto& a, const auto& b) {
        if ((a.lane == Lane::Primary) != (b.lane == Lane::Primary)) return a.lane == Lane::Primary;
        return delta > 0 ? a.start > b.start : a.start < b.start;
    });
    auto next = project;
    for (const auto& clip : targets) {
        const auto target = clip.start + delta;
        if (next.startOf(clip.id) == target) continue;
        auto result = move(next, clip, target, false);
        if (!result) return result;
    }
    project = std::move(next);
    return Edit::ok(ids.front());
}

Edit SequenceEdit::moveToTrack(ProjectState& project, const SequenceClip& clip, int zOrder,
                               std::int64_t start) {
    const auto* shot = project.findPrimary(clip.id);
    const auto* child = project.findConnected(clip.id);
    if ((!shot && !child) || (shot && shot->isGap()) || clip.lane == Lane::Titles)
        return invalid("请选择音视频片段");
    if ((child && child->zOrder < 0) != (zOrder < 0))
        return invalid("移动时不能改变片段的媒体类型");
    const auto length = shot ? shot->lengthFrames : child->lengthFrames;
    if (start < 0 || start > kMaxTimelineFrames - length) return invalid("目标超出时间线");
    if (zOrder == 0 && shot)
        return TimelineEditor::applyAtFrame(project, MoveClipCommand{clip.id, PrimaryPlacement{}}, start);

    auto next = project;
    if (zOrder == 0) {
        // Stage at the end so applyAtFrame sees unchanged positions for every
        // other shot. It rebuilds the gaps and rebinds their surviving anchors.
        std::erase_if(next.connected, [&](const auto& c) { return c.id == clip.id; });
        next.primary.push_back({child->id, SegmentKind::Clip, child->media, child->name,
                                child->roleId, child->gainDb, child->muted, length});
        auto placed = TimelineEditor::applyAtFrame(next, MoveClipCommand{clip.id, PrimaryPlacement{}}, start);
        if (placed) project = std::move(next);
        return placed;
    }

    if (shot) {
        auto lifted = applyChange(next, DeleteSegmentCommand{clip.id, AttachedPolicy::KeepGap});
        if (!lifted) return lifted;
    }
    const auto target = anchored(next, zOrder, start, length);
    if (!target) return Edit::err(target.error());
    if (shot) {
        const auto& anchor = target.value().anchor;
        next.connected.push_back({shot->id, anchor.hostId, anchor.hostOffsetFrames, 0,
                                  shot->media, shot->name, shot->roleId, shot->gainDb,
                                  shot->muted, length, zOrder});
    }
    auto moved = applyChange(next, MoveClipCommand{clip.id, target.value()}, clip.id);
    if (!moved) return moved;
    removeUnusedTail(next, project.endOf(clip.id).value_or(0));
    project = std::move(next);
    return moved;
}

Edit SequenceEdit::trim(ProjectState& project, const SequenceClip& clip, std::int64_t left,
                        std::int64_t right, std::int64_t available, bool pinOrphans, bool magnetic) {
    if (left < -kMaxTimelineFrames || left > kMaxTimelineFrames ||
        right < -kMaxTimelineFrames || right > kMaxTimelineFrames || clip.length < 1)
        return invalid("修剪量超出范围");
    const auto length = clip.length + right - left;
    if (length < 1 || length > kMaxTimelineFrames) return invalid("请至少保留一帧");
    if (clip.lane == Lane::Titles)
        return caption(project, clip.id, clip.name, clip.start + left, length);
    const bool gap = !clip.media.isSet();
    const auto first = gap ? 0 : clip.media.sourceIn + sourceDelta(left, clip);
    const auto end = gap ? length : clip.media.sourceIn + clip.media.sourceLength + sourceDelta(right, clip);
    if (first < 0 || end > available || first >= end) return invalid("修剪范围超出源素材");
    ProjectState next = project;
    TrimClipCommand command{clip.id, first, end - first, {}, length};
    if (pinOrphans && clip.lane == Lane::Primary) {
        for (const auto& child : project.connected) {
            if (child.hostId != clip.id) continue;
            const auto source = gap ? child.hostOffsetFrames :
                clip.media.sourceIn + sourceDelta(child.hostOffsetFrames, clip);
            if (source >= first && source < end) continue;
            const auto offset = source < first ? 0 : length - 1;
            command.reanchor.push_back({child.id, {clip.id, offset, child.childOffsetFrames}});
        }
    }
    if (!magnetic && clip.lane == Lane::Primary && !gap)
        return TimelineEditor::applyAtFrame(project, command, clip.start + left);
    const auto edited = applyChange(next, command, clip.id);
    if (!edited) return edited;
    if (clip.lane != Lane::Primary && left != 0) {
        const auto moved = move(next, clip, clip.start + left);
        if (!moved) return moved;
    }
    if (clip.lane != Lane::Primary) removeUnusedTail(next, clip.start + clip.length);
    project = std::move(next);
    return edited;
}

Edit SequenceEdit::retime(ProjectState& project, const SequenceClip& clip, double speed) {
    if (!clip.media.isSet() || !std::isfinite(speed) || speed < 0.25 || speed > 4.0)
        return invalid("请选择可变速片段，速度范围为 0.25 至 4 倍");
    const auto length = std::max<std::int64_t>(1, std::llround(static_cast<double>(clip.media.sourceLength) / speed));
    auto result = applyChange(project, TrimClipCommand{clip.id, clip.media.sourceIn, clip.media.sourceLength, {}, length}, clip.id);
    if (result && clip.lane != Lane::Primary) removeUnusedTail(project, clip.start + clip.length);
    return result;
}

Edit SequenceEdit::split(ProjectState& project, const SequenceClip& clip, std::int64_t frame) {
    if (frame <= clip.start || frame >= clip.start + clip.length) return invalid("请把播放头放在片段内部");
    if (clip.lane != Lane::Titles) return applyChange(project, SplitClipCommand{clip.id, frame});
    ProjectState next = project;
    auto left = caption(next, clip.id, clip.name, clip.start, frame - clip.start);
    if (!left) return left;
    auto right = caption(next, {}, clip.name, frame, clip.start + clip.length - frame);
    if (right) project = std::move(next);
    return right;
}

Edit SequenceEdit::freeze(ProjectState& project, const SequenceClip& clip, std::int64_t frame,
                          const ClipMedia& still, const std::string& name, Uuid& continuation) {
    if ((clip.lane != Lane::Primary && clip.lane != Lane::Overlay) || !clip.media.isSet() ||
        frame < clip.start || frame >= clip.start + clip.length || !still.isSet() ||
        still.sourceLength < 1 || still.sourceLength > kMaxTimelineFrames)
        return invalid("请在所选视频的画面内定格");
    auto next = project;
    Uuid tail = clip.id;
    if (frame > clip.start) {
        auto right = split(next, clip, frame);
        if (!right) return right;
        tail = right.value();
    }
    if (clip.lane == Lane::Overlay) {
        const auto resume = frame + still.sourceLength;
        auto part = clip;
        part.id = tail;
        auto moved = move(next, part, resume);
        if (!moved) return moved;
    }
    auto result = add(next, clip.lane, still, name, frame, true, clip.zOrder);
    if (!result) return result;
    continuation = tail;
    project = std::move(next);
    return result;
}

Edit SequenceEdit::replaceWindow(ProjectState& project, const SequenceClip& clip,
                                 const ClipMedia& media, const std::string& name) {
    // The derived asset spans exactly the old source window. Keep this single
    // instance's ID, timeline duration, anchors, mix and grade unchanged.
    const auto replace = [&](auto* target) -> Edit {
        if (!target || !target->media.isSet() || !media.isSet() || media.sourceIn != 0 ||
            media.streamIndex != 0 || target->media.assetId != clip.media.assetId ||
            target->media.sourceIn != clip.media.sourceIn || target->media.sourceLength != media.sourceLength ||
            target->lengthFrames != clip.length || name.size() > 4096)
            return invalid("源片段已变化，无法替换");
        target->media = media;
        target->name = name;
        return Edit::ok(target->id);
    };
    if (clip.lane == Lane::Primary) return replace(project.findPrimary(clip.id));
    if (clip.lane == Lane::Overlay) return replace(project.findConnected(clip.id));
    return invalid("请选择视频片段");
}

Edit SequenceEdit::marker(ProjectState& project, Uuid id, std::int64_t frame, const std::string& text) {
    auto& markers = project.markers;
    if (!id.isNil()) {
        if (!std::erase_if(markers, [id](const auto& m) { return m.id == id; }))
            return invalid("标记不存在");
        return Edit::ok(id);
    }
    if (frame < 0 || frame > kMaxTimelineFrames || text.size() > 4096)
        return invalid("标记位置或名称无效");
    id = Uuid::generate();
    auto at = std::upper_bound(markers.begin(), markers.end(), frame,
                               [](auto f, const auto& m) { return f < m.frame; });
    markers.insert(at, Marker{id, frame, text});
    return Edit::ok(id);
}

Edit SequenceEdit::duplicate(ProjectState& project, const SequenceClip& clip) {
    const auto end = clip.start + clip.length;
    if (clip.lane == Lane::Titles) return caption(project, {}, clip.name, end, clip.length);
    if (!clip.media.isSet()) return applyChange(project, InsertGapCommand{before(project, end), clip.length});
    auto next = project;
    auto created = add(next, clip.lane, clip.media, clip.name, end, true, clip.zOrder);
    if (!created) return created;
    if (clip.media.sourceLength != clip.length) {
        auto trimmed = applyChange(next, TrimClipCommand{created.value(), clip.media.sourceIn,
                                                        clip.media.sourceLength, {}, clip.length});
        if (!trimmed) return trimmed;
        if (clip.lane != Lane::Primary) removeUnusedTail(next, end + clip.media.sourceLength);
    }
    auto audio = applyChange(next, SetClipAudioCommand{created.value(), clip.gain, clip.muted});
    if (!audio) return audio;
    project = std::move(next);
    return created;
}

Edit SequenceEdit::removeRow(ProjectState& project, const std::vector<SequenceClip>& clips) {
    auto next = project;
    for (const auto& clip : clips) {
        // Never cascade across workspace rows. Surviving clips keep their
        // frame positions even when all the original anchor hosts disappear.
        const auto policy = clip.lane == Lane::Primary ? AttachedPolicy::KeepGap : AttachedPolicy::Cascade;
        auto result = remove(next, clip, policy);
        if (!result) return result;
    }
    removeUnusedTail(next, next.primaryDuration());
    project = std::move(next);
    return Edit::ok(Uuid{});
}

Edit SequenceEdit::remove(ProjectState& project, const SequenceClip& clip, AttachedPolicy policy) {
    if (clip.lane == Lane::Titles) {
        Caption target;
        target.id = clip.id;
        return applyChange(project, EditCaptionCommand{target, true});
    }
    const auto previousEnd = project.endOf(clip.id).value_or(0);
    auto removed = applyChange(project, DeleteSegmentCommand{clip.id, policy});
    if (removed && (clip.lane == Lane::Music || clip.lane == Lane::Overlay))
        removeUnusedTail(project, previousEnd);
    return removed;
}

} // namespace de
