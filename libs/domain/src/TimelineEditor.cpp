#include "drama/TimelineEditor.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "drama/TimeMath.h"

namespace de {
namespace {

using ImpactResult = Result<Impact>;
using Check = Result<void>;

ImpactResult fail(ErrorCode code, std::string message, std::string field = {}) {
    return ImpactResult::err(code, std::move(message), std::move(field));
}

Check checkOk() { return Check::ok(); }

Check checkFail(ErrorCode code, std::string message, std::string field = {}) {
    return Check::err(code, std::move(message), std::move(field));
}

// Rule 3/9 of the anchor contract: the host must be a primary segment, both
// offsets must land inside their own half-open interval, and the derived start
// must not be negative.
Check validateAnchor(const ProjectState& project, const Anchor& anchor,
                     std::int64_t childLengthFrames) {
    const Segment* host = project.findPrimary(anchor.hostId);
    if (host == nullptr) {
        return checkFail(ErrorCode::AnchorConflict,
                         "连接片段必须先有主线宿主，且宿主不能是连接片段",
                         "anchor.hostId");
    }
    if (anchor.hostOffsetFrames < 0 || anchor.hostOffsetFrames >= host->lengthFrames) {
        return checkFail(ErrorCode::AnchorConflict,
                         "宿主偏移必须落在宿主片段内部 [0, 宿主长度)",
                         "anchor.hostOffsetFrames");
    }
    if (anchor.childOffsetFrames < 0 ||
        anchor.childOffsetFrames >= childLengthFrames) {
        return checkFail(ErrorCode::AnchorConflict, "子片段偏移必须落在子片段内部",
                         "anchor.childOffsetFrames");
    }
    const auto hostStart = project.primaryStart(anchor.hostId);
    if (!hostStart) {
        return checkFail(ErrorCode::Internal, "宿主片段位置不可求", "anchor.hostId");
    }
    if (*hostStart + anchor.hostOffsetFrames - anchor.childOffsetFrames < 0) {
        return checkFail(ErrorCode::AnchorConflict, "连接片段起点早于项目第 0 帧",
                         "anchor.childOffsetFrames");
    }
    return checkOk();
}

const Reanchor* findReanchor(const std::vector<Reanchor>& list, const Uuid& clipId) {
    for (const auto& r : list) {
        if (r.clipId == clipId) return &r;
    }
    return nullptr;
}

// Locates the primary segment whose half-open range contains `frame`, together
// with the offset of that frame inside the segment. Used when a split forces a
// connected clip's second half onto a new anchor (spec section 2, rule 4).
std::optional<std::pair<Uuid, std::int64_t>> hostForFrame(const ProjectState& project,
                                                          std::int64_t frame) {
    std::int64_t cursor = 0;
    for (const auto& segment : project.primary) {
        if (frame >= cursor && frame < cursor + segment.lengthFrames) {
            return std::make_pair(segment.id, frame - cursor);
        }
        cursor += segment.lengthFrames;
    }
    return std::nullopt;
}

// --------------------------------------------------------------------------
// add_clip
// --------------------------------------------------------------------------
ImpactResult addClip(ProjectState& project, const AddClipCommand& cmd) {
    if (cmd.sourceLength <= 0) {
        return fail(ErrorCode::ValidationFailed, "片段长度必须为正整数帧", "sourceLength");
    }
    if (cmd.sourceIn < 0) {
        return fail(ErrorCode::ValidationFailed, "源起点不能为负", "sourceIn");
    }
    if (cmd.sourceLength > kMaxTimelineFrames || cmd.sourceIn > kMaxTimelineFrames - cmd.sourceLength) {
        return fail(ErrorCode::ValidationFailed, "片段长度超过时间线上限", "sourceLength");
    }

    Impact impact;

    if (const auto* primary = std::get_if<PrimaryPlacement>(&cmd.placement)) {
        std::size_t index = project.primary.size();
        if (primary->beforeSegmentId) {
            const std::size_t found = project.primaryIndex(*primary->beforeSegmentId);
            if (found == ProjectState::npos) {
                return fail(ErrorCode::NotFound, "插入点片段不存在", "beforeSegmentId");
            }
            index = found;
        }
        Segment segment;
        segment.id = Uuid::generate();
        segment.kind = SegmentKind::Clip;
        segment.media = ClipMedia{cmd.assetId, cmd.streamIndex, cmd.sourceIn,
                                  cmd.sourceLength};
        segment.name = cmd.name;
        segment.roleId = cmd.roleId;
        segment.lengthFrames = cmd.sourceLength;
        project.primary.insert(project.primary.begin() +
                                   static_cast<std::ptrdiff_t>(index),
                               segment);
        impact.changedClips.push_back(segment.id);
        return ImpactResult::ok(std::move(impact));
    }

    const auto& connected = std::get<ConnectedPlacement>(cmd.placement);
    if (cmd.assetId.isNil()) {
        return fail(ErrorCode::ValidationFailed, "缺少素材", "assetId");
    }
    const Check anchorCheck =
        validateAnchor(project, connected.anchor, cmd.sourceLength);
    if (!anchorCheck) return ImpactResult::err(anchorCheck.error());

    ConnectedClip clip;
    clip.id = Uuid::generate();
    clip.hostId = connected.anchor.hostId;
    clip.hostOffsetFrames = connected.anchor.hostOffsetFrames;
    clip.childOffsetFrames = connected.anchor.childOffsetFrames;
    clip.media = ClipMedia{cmd.assetId, cmd.streamIndex, cmd.sourceIn, cmd.sourceLength};
    clip.name = cmd.name;
    clip.roleId = cmd.roleId;
    clip.lengthFrames = cmd.sourceLength;
    clip.zOrder = connected.zOrder;
    project.connected.push_back(clip);
    impact.changedClips.push_back(clip.id);
    return ImpactResult::ok(std::move(impact));
}

// --------------------------------------------------------------------------
// insert_gap
// --------------------------------------------------------------------------
ImpactResult insertGap(ProjectState& project, const InsertGapCommand& cmd) {
    if (cmd.lengthFrames <= 0) {
        return fail(ErrorCode::ValidationFailed, "间隙长度必须为正整数帧", "length");
    }
    std::size_t index = project.primary.size();
    if (cmd.beforeSegmentId) {
        const std::size_t found = project.primaryIndex(*cmd.beforeSegmentId);
        if (found == ProjectState::npos) {
            return fail(ErrorCode::NotFound, "插入点片段不存在", "beforeSegmentId");
        }
        index = found;
    }
    Segment gap;
    gap.id = Uuid::generate();
    gap.kind = SegmentKind::Gap;
    gap.lengthFrames = cmd.lengthFrames;
    project.primary.insert(project.primary.begin() + static_cast<std::ptrdiff_t>(index),
                           gap);

    Impact impact;
    impact.changedClips.push_back(gap.id);
    return ImpactResult::ok(std::move(impact));
}

// --------------------------------------------------------------------------
// move_clip
// --------------------------------------------------------------------------
ImpactResult moveClip(ProjectState& project, const MoveClipCommand& cmd) {
    Impact impact;

    if (Segment* segment = project.findPrimary(cmd.clipId)) {
        const auto* primary = std::get_if<PrimaryPlacement>(&cmd.placement);
        if (primary == nullptr) {
            return fail(ErrorCode::ValidationFailed, "移动命令必须保持片段类型：该片段在主线",
                        "placement");
        }
        const std::size_t oldIndex = project.primaryIndex(cmd.clipId);
        if (primary->beforeSegmentId && *primary->beforeSegmentId == cmd.clipId) {
            // "对自身前插视为无变化" (rule 1): not an error, not a revision.
            return ImpactResult::ok(std::move(impact));
        }
        std::vector<Segment> reordered;
        reordered.reserve(project.primary.size());
        for (std::size_t i = 0; i < project.primary.size(); ++i) {
            if (i != oldIndex) reordered.push_back(project.primary[i]);
        }
        std::size_t target = reordered.size();
        if (primary->beforeSegmentId) {
            std::size_t found = ProjectState::npos;
            for (std::size_t i = 0; i < reordered.size(); ++i) {
                if (reordered[i].id == *primary->beforeSegmentId) found = i;
            }
            if (found == ProjectState::npos) {
                return fail(ErrorCode::NotFound, "移动目标片段不存在", "placement.beforeSegmentId");
            }
            target = found;
        }
        reordered.insert(reordered.begin() + static_cast<std::ptrdiff_t>(target), *segment);

        bool identical = reordered.size() == project.primary.size();
        if (identical) {
            for (std::size_t i = 0; i < reordered.size(); ++i) {
                if (reordered[i].id != project.primary[i].id) {
                    identical = false;
                    break;
                }
            }
        }
        if (identical) {
            // "对自身前插视为无变化": no revision, no history (rule 1).
            return ImpactResult::ok(std::move(impact));
        }
        project.primary = std::move(reordered);
        impact.changedClips.push_back(cmd.clipId);
        impact.durationBefore = impact.durationAfter = project.primaryDuration();
        return ImpactResult::ok(std::move(impact));
    }

    ConnectedClip* clip = project.findConnected(cmd.clipId);
    if (clip == nullptr) {
        return fail(ErrorCode::NotFound, "片段不存在", "clipId");
    }
    const auto* connected = std::get_if<ConnectedPlacement>(&cmd.placement);
    if (connected == nullptr) {
        return fail(ErrorCode::ValidationFailed, "移动命令必须保持片段类型：该片段是连接片段",
                    "placement");
    }
    const Check anchorCheck = validateAnchor(project, connected->anchor, clip->lengthFrames);
    if (!anchorCheck) return ImpactResult::err(anchorCheck.error());

    clip->hostId = connected->anchor.hostId;
    clip->hostOffsetFrames = connected->anchor.hostOffsetFrames;
    clip->childOffsetFrames = connected->anchor.childOffsetFrames;
    clip->zOrder = connected->zOrder;
    impact.changedClips.push_back(clip->id);
    return ImpactResult::ok(std::move(impact));
}

// --------------------------------------------------------------------------
// trim_clip
// --------------------------------------------------------------------------
ImpactResult trimClip(ProjectState& project, const TrimClipCommand& cmd) {
    const auto length = cmd.timelineLength == 0 ? cmd.sourceLength : cmd.timelineLength;
    if (cmd.sourceLength <= 0 || length <= 0 || length > kMaxTimelineFrames ||
        cmd.sourceLength > kMaxTimelineFrames || cmd.sourceIn > kMaxTimelineFrames - cmd.sourceLength) {
        return fail(ErrorCode::ValidationFailed, "修剪后长度必须为正整数帧", "source");
    }
    if (cmd.sourceIn < 0) {
        return fail(ErrorCode::ValidationFailed, "源起点不能为负", "source");
    }

    Impact impact;

    Segment* segment = project.findPrimary(cmd.clipId);
    if (segment != nullptr) {
        const auto oldStart = segment->media.sourceIn;
        const auto oldLength = segment->lengthFrames;
        const auto oldSourceLength = segment->isGap() ? oldLength : segment->media.sourceLength;

        // Apply the new source window first. apply() operates on a copy, so a
        // conflict discovered below simply discards this state; validating the
        // children against the *new* length is what keeps the offsets honest.
        if (!segment->isGap()) {
            segment->media.sourceIn = cmd.sourceIn;
            segment->media.sourceLength = cmd.sourceLength;
        }
        segment->lengthFrames = length;

        for (auto& child : project.connected) {
            if (child.hostId != segment->id) continue;

            if (const Reanchor* reanchor = findReanchor(cmd.reanchor, child.id)) {
                const Check anchorCheck =
                    validateAnchor(project, reanchor->anchor, child.lengthFrames);
                if (!anchorCheck) return ImpactResult::err(anchorCheck.error());
                child.hostId = reanchor->anchor.hostId;
                child.hostOffsetFrames = reanchor->anchor.hostOffsetFrames;
                child.childOffsetFrames = reanchor->anchor.childOffsetFrames;
                impact.changedClips.push_back(child.id);
                continue;
            }

            // A head trim shifts every surviving anchor back by headTrim so it
            // keeps pointing at the same source frame. An anchor that would
            // leave [0, newLength) must be re-anchored explicitly (rule 3).
            const auto sourceFrame = oldStart + mulDivFloor(child.hostOffsetFrames, oldSourceLength, oldLength);
            const auto relative = sourceFrame - cmd.sourceIn;
            if (relative < 0 || relative >= cmd.sourceLength) {
                AnchorConflict conflict;
                conflict.clipId = child.id;
                conflict.reason = cmd.sourceIn > oldStart
                                      ? "修剪裁掉了连接片段锚点，需要显式重锚"
                                      : "修剪把连接片段锚点推到片段外，需要显式重锚";
                impact.anchorConflicts.push_back(conflict);
                return fail(ErrorCode::AnchorConflict, conflict.reason, "reanchor");
            }
            child.hostOffsetFrames = mulDivFloor(relative, length, cmd.sourceLength);
        }

        impact.changedClips.push_back(segment->id);
        return ImpactResult::ok(std::move(impact));
    }

    ConnectedClip* clip = project.findConnected(cmd.clipId);
    if (clip == nullptr) {
        return fail(ErrorCode::NotFound, "片段不存在", "clipId");
    }
    if (clip->childOffsetFrames >= length) {
        return fail(ErrorCode::AnchorConflict,
                    "修剪会裁掉连接片段自身的起点，请先重锚或缩短修剪量", "source");
    }
    clip->media.sourceIn = cmd.sourceIn;
    clip->media.sourceLength = cmd.sourceLength;
    clip->lengthFrames = length;
    // Keep the absolute start stable when the head is trimmed.
    impact.changedClips.push_back(clip->id);
    return ImpactResult::ok(std::move(impact));
}

// --------------------------------------------------------------------------
// split_clip
// --------------------------------------------------------------------------
ImpactResult splitClip(ProjectState& project, const SplitClipCommand& cmd) {
    const std::int64_t at = cmd.atProjectFrame;

    if (Segment* left = project.findPrimary(cmd.clipId)) {
        const std::size_t index = project.primaryIndex(cmd.clipId);
        const auto start = project.primaryStart(cmd.clipId);
        if (!start) return fail(ErrorCode::Internal, "片段位置不可求", "clipId");
        const std::int64_t length = left->lengthFrames;
        if (at <= *start || at >= *start + length) {
            return fail(ErrorCode::ValidationFailed, "分割点必须落在片段内部",
                        "atProjectFrame");
        }
        const std::int64_t offset = at - *start;

        Segment right = *left;
        right.id = Uuid::generate();
        if (!left->isGap()) {
            const auto cut = mulDivFloor(offset, left->media.sourceLength, length);
            if (cut < 1 || cut >= left->media.sourceLength)
                return fail(ErrorCode::ValidationFailed, "分割点距离源片段边缘不足一帧");
            right.media.sourceIn = left->media.sourceIn + cut;
            right.media.sourceLength = left->media.sourceLength - cut;
            left->media.sourceLength = cut;
        }
        right.lengthFrames = length - offset;

        left->lengthFrames = offset;

        // Anchors at or after the cut point belong to the right half; subtract
        // the cut offset so their absolute position does not move (rule 4).
        Impact impact;
        for (auto& child : project.connected) {
            if (child.hostId != left->id) continue;
            if (child.hostOffsetFrames < offset) continue;
            child.hostId = right.id;
            child.hostOffsetFrames -= offset;
            impact.changedClips.push_back(child.id);
        }

        project.primary.insert(
            project.primary.begin() + static_cast<std::ptrdiff_t>(index + 1), right);
        // `left` is dangling from here on: the insert may reallocate the vector.
        impact.changedClips.push_back(cmd.clipId);
        impact.changedClips.push_back(right.id);
        return ImpactResult::ok(std::move(impact));
    }

    ConnectedClip* clip = project.findConnected(cmd.clipId);
    if (clip == nullptr) {
        return fail(ErrorCode::NotFound, "片段不存在", "clipId");
    }
    const auto start = project.connectedStart(*clip);
    if (!start) {
        return fail(ErrorCode::AnchorConflict, "连接片段没有可用的主线宿主", "clipId");
    }
    const std::int64_t length = clip->lengthFrames;
    if (at <= *start || at >= *start + length) {
        return fail(ErrorCode::ValidationFailed, "分割点必须落在片段内部", "atProjectFrame");
    }
    const std::int64_t offset = at - *start;

    // Both halves must keep their absolute start, so each one re-binds to the
    // primary segment that owns its first frame, with childOffset 0 (spec
    // section 2, rule 4). No host for either start => refuse with a conflict
    // the user can resolve by re-anchoring.
    const auto leftHost = hostForFrame(project, *start);
    const auto rightHost = hostForFrame(project, at);
    if (!leftHost || !rightHost) {
        return fail(ErrorCode::AnchorConflict,
                    "分割后有半段起点没有主线宿主，需要显式重锚", "atProjectFrame");
    }

    ConnectedClip right = *clip;
    right.id = Uuid::generate();
    right.hostId = rightHost->first;
    right.hostOffsetFrames = rightHost->second;
    right.childOffsetFrames = 0;
    const auto cut = mulDivFloor(offset, clip->media.sourceLength, length);
    if (cut < 1 || cut >= clip->media.sourceLength)
        return fail(ErrorCode::ValidationFailed, "分割点距离源片段边缘不足一帧");
    right.media.sourceIn = clip->media.sourceIn + cut;
    right.media.sourceLength = clip->media.sourceLength - cut;
    right.lengthFrames = length - offset;

    clip->hostId = leftHost->first;
    clip->hostOffsetFrames = leftHost->second;
    clip->childOffsetFrames = 0;
    clip->media.sourceLength = cut;
    clip->lengthFrames = offset;

    Impact impact;
    impact.changedClips.push_back(clip->id);
    impact.changedClips.push_back(right.id);
    project.connected.push_back(right);
    return ImpactResult::ok(std::move(impact));
}

// --------------------------------------------------------------------------
// delete_segment
// --------------------------------------------------------------------------
ImpactResult deleteSegment(ProjectState& project, const DeleteSegmentCommand& cmd) {
    Impact impact;

    if (project.findPrimary(cmd.clipId) != nullptr) {
        const std::size_t index = project.primaryIndex(cmd.clipId);
        const Segment removed = project.primary[index];
        std::vector<Uuid> children;
        for (const auto& c : project.connected) {
            if (c.hostId == removed.id) children.push_back(c.id);
        }

        // keep_gap is valid whether or not the segment carries children: the
        // gap preserves the timeline length and the anchors stay put.
        std::optional<Uuid> gapId;
        if (cmd.policy == AttachedPolicy::KeepGap) {
            Segment gap;
            gap.id = Uuid::generate();
            gap.kind = SegmentKind::Gap;
            gap.lengthFrames = removed.lengthFrames;
            project.primary[index] = gap;
            gapId = gap.id;
            impact.changedClips.push_back(gap.id);
        }

        // Reanchor: every surviving child must appear in the request, so that a
        // host deletion can never silently drop a clip on the floor.
        if (!children.empty() && cmd.policy == AttachedPolicy::Reanchor) {
            for (const auto& childId : children) {
                const Reanchor* reanchor = findReanchor(cmd.reanchor, childId);
                if (reanchor == nullptr) {
                    AnchorConflict conflict;
                    conflict.clipId = childId;
                    conflict.reason = "宿主被删除，必须为重锚提供新的宿主与偏移";
                    impact.anchorConflicts.push_back(conflict);
                    return fail(ErrorCode::AnchorConflict, conflict.reason, "reanchor");
                }
                const ConnectedClip* child = project.findConnected(childId);
                const Check anchorCheck =
                    validateAnchor(project, reanchor->anchor, child->lengthFrames);
                if (!anchorCheck) return ImpactResult::err(anchorCheck.error());
            }
        }

        for (const auto& childId : children) {
            ConnectedClip* child = project.findConnected(childId);
            if (cmd.policy == AttachedPolicy::Cascade) {
                project.connected.erase(
                    std::remove_if(project.connected.begin(), project.connected.end(),
                                   [&](const ConnectedClip& c) { return c.id == childId; }),
                    project.connected.end());
                impact.changedClips.push_back(childId);
                continue;
            }
            if (cmd.policy == AttachedPolicy::KeepGap && gapId) {
                // Same length, same position: the anchor offset is unchanged.
                child->hostId = *gapId;
                impact.changedClips.push_back(childId);
                continue;
            }
            const Reanchor* reanchor = findReanchor(cmd.reanchor, childId);
            child->hostId = reanchor->anchor.hostId;
            child->hostOffsetFrames = reanchor->anchor.hostOffsetFrames;
            child->childOffsetFrames = reanchor->anchor.childOffsetFrames;
            impact.changedClips.push_back(childId);
        }

        if (cmd.policy == AttachedPolicy::Cascade) {
            project.primary.erase(project.primary.begin() +
                                  static_cast<std::ptrdiff_t>(index));
            impact.changedClips.push_back(removed.id);
        }
        return ImpactResult::ok(std::move(impact));
    }

    if (project.findConnected(cmd.clipId) != nullptr) {
        project.connected.erase(
            std::remove_if(project.connected.begin(), project.connected.end(),
                           [&](const ConnectedClip& c) { return c.id == cmd.clipId; }),
            project.connected.end());
        impact.changedClips.push_back(cmd.clipId);
        return ImpactResult::ok(std::move(impact));
    }

    return fail(ErrorCode::NotFound, "片段不存在", "clipId");
}

// --------------------------------------------------------------------------
// set_clip_audio
// --------------------------------------------------------------------------
ImpactResult setClipAudio(ProjectState& project, const SetClipAudioCommand& cmd) {
    if (!cmd.gainDb && !cmd.muted) {
        return fail(ErrorCode::ValidationFailed, "至少需要提供增益或静音状态之一");
    }
    if (cmd.gainDb && (!std::isfinite(*cmd.gainDb) || *cmd.gainDb < -60.0 || *cmd.gainDb > 12.0)) {
        return fail(ErrorCode::ValidationFailed, "增益必须在 -60 dB 到 +12 dB 之间",
                    "gainDb");
    }
    auto applyTo = [&](auto& clip) {
        if (cmd.gainDb) clip.gainDb = *cmd.gainDb;
        if (cmd.muted) clip.muted = *cmd.muted;
    };
    if (Segment* segment = project.findPrimary(cmd.clipId)) {
        applyTo(*segment);
    } else if (ConnectedClip* clip = project.findConnected(cmd.clipId)) {
        applyTo(*clip);
    } else {
        return fail(ErrorCode::NotFound, "片段不存在", "clipId");
    }
    Impact impact;
    impact.changedClips.push_back(cmd.clipId);
    return ImpactResult::ok(std::move(impact));
}

// --------------------------------------------------------------------------
ImpactResult editCaption(ProjectState& project, const EditCaptionCommand& cmd) {
    const auto& caption = cmd.caption;
    if (caption.id.isNil()) return fail(ErrorCode::ValidationFailed, "字幕缺少标识");
    auto& captions = project.captions;
    const auto match = std::find_if(captions.begin(), captions.end(),
                                    [&](const Caption& current) { return current.id == caption.id; });
    if (cmd.remove) {
        if (match == captions.end()) return fail(ErrorCode::NotFound, "字幕不存在");
        captions.erase(match);
    } else {
        if (caption.beginFrame < 0 || caption.endFrame <= caption.beginFrame ||
            caption.endFrame > kMaxTimelineFrames || caption.text.empty() || caption.text.size() > 4096)
            return fail(ErrorCode::ValidationFailed, "字幕文字或时间范围无效");
        for (const auto& other : captions) {
            if (other.id != caption.id && caption.beginFrame < other.endFrame &&
                other.beginFrame < caption.endFrame)
                return fail(ErrorCode::ValidationFailed, "字幕时间重叠，请移到空白位置");
        }
        if (match == captions.end()) captions.push_back(caption);
        else *match = caption;
        std::sort(captions.begin(), captions.end(),
                  [](const auto& a, const auto& b) { return a.beginFrame < b.beginFrame; });
    }
    Impact impact;
    impact.changedClips.push_back(caption.id);
    return ImpactResult::ok(std::move(impact));
}

ImpactResult importCaptions(ProjectState& project, const ImportCaptionsCommand& cmd) {
    const auto fps = project.profile.fps;
    if (!isPositive(fps) || cmd.cues.empty() || cmd.cues.size() > 10000)
        return fail(ErrorCode::ValidationFailed, "一次可导入 1 至 10000 条字幕");
    Impact impact;
    std::int64_t lastMs = 0, lastEnd = 0;
    for (const auto& cue : cmd.cues) {
        if (cue.beginMs < lastMs || cue.endMs <= cue.beginMs || cue.endMs > 43200000 ||
            cue.text.empty() || cue.text.size() > 4096)
            return fail(ErrorCode::ValidationFailed, "请检查字幕顺序、重叠、时长和文本长度");
        auto start = secondsToFrameFloor({cue.beginMs, 1000}, fps);
        const auto end = secondsToFrameCeil({cue.endMs, 1000}, fps);
        // Restore grid-aligned timestamps exported to integer milliseconds.
        if (secondsToMsFloor(frameToSeconds(start + 1, fps)) == cue.beginMs) ++start;
        // An adjacent pair can share a partial frame. Assign it once.
        start = std::max(start, lastEnd);
        if (end <= start || end > kMaxTimelineFrames)
            return fail(ErrorCode::ValidationFailed, "字幕不足一帧或超出时间线范围");
        const auto id = Uuid::generate();
        project.captions.push_back({id, start, end, "zh", cue.text});
        impact.changedClips.push_back(id);
        lastEnd = end;
        lastMs = cue.endMs;
    }
    std::sort(project.captions.begin(), project.captions.end(),
              [](const auto& a, const auto& b) { return a.beginFrame < b.beginFrame; });
    for (std::size_t i = 1; i < project.captions.size(); ++i)
        if (project.captions[i].beginFrame < project.captions[i - 1].endFrame)
            return fail(ErrorCode::ValidationFailed, "与已有字幕时间重叠，未导入任何字幕");
    return ImpactResult::ok(std::move(impact));
}

ImpactResult relinkMedia(ProjectState& project, const RelinkMediaCommand& cmd) {
    if (cmd.previous.isNil() || cmd.replacement.isNil() || cmd.previous == cmd.replacement ||
        cmd.availableFrames <= 0 || cmd.availableFrames > kMaxTimelineFrames)
        return fail(ErrorCode::ValidationFailed, "替换素材无效");
    Impact impact;
    const auto replace = [&](auto& clips) {
        for (auto& clip : clips) {
            if (clip.media.assetId != cmd.previous) continue;
            if (clip.media.sourceIn > cmd.availableFrames - clip.media.sourceLength) return false;
            clip.media.assetId = cmd.replacement;
            if (clip.name == cmd.oldName) clip.name = cmd.newName;
            impact.changedClips.push_back(clip.id);
        }
        return true;
    };
    if (!replace(project.primary) || !replace(project.connected))
        return fail(ErrorCode::ValidationFailed, "新文件时长不足，无法覆盖已使用的素材区间");
    return ImpactResult::ok(std::move(impact));
}

ImpactResult setProjectInfo(ProjectState& project, const SetProjectInfoCommand& cmd) {
    if (cmd.name.empty() || cmd.name.size() > 512 || cmd.width < 16 || cmd.height < 16 ||
        cmd.width > 8192 || cmd.height > 8192 || cmd.width % 2 || cmd.height % 2)
        return fail(ErrorCode::ValidationFailed, "项目名称或画布大小无效");
    project.profile.name = cmd.name;
    project.profile.width = cmd.width;
    project.profile.height = cmd.height;
    return ImpactResult::ok({});
}

// Post-conditions. A violation here is a kernel bug, not a user error.
// --------------------------------------------------------------------------
Check checkInvariants(const ProjectState& project) {
    std::int64_t total = 0;
    for (const auto& s : project.primary) {
        if (s.lengthFrames <= 0) {
            return checkFail(ErrorCode::Internal, "主线出现非正长度片段");
        }
        total += s.lengthFrames;
    }
    if (total > kMaxTimelineFrames) {
        return checkFail(ErrorCode::ValidationFailed, "时间线长度超过 12 小时上限");
    }
    for (const auto& c : project.connected) {
        const Segment* host = project.findPrimary(c.hostId);
        if (host == nullptr) {
            return checkFail(ErrorCode::Internal, "连接片段宿主丢失");
        }
        if (c.hostOffsetFrames < 0 || c.hostOffsetFrames >= host->lengthFrames) {
            return checkFail(ErrorCode::Internal, "连接片段宿主偏移越界");
        }
        if (c.childOffsetFrames < 0 || c.childOffsetFrames >= c.lengthFrames) {
            return checkFail(ErrorCode::Internal, "连接片段自身偏移越界");
        }
        const auto start = project.connectedStart(c);
        if (!start || *start < 0) {
            return checkFail(ErrorCode::Internal, "连接片段起点为负");
        }
        if (c.lengthFrames > kMaxTimelineFrames - *start)
            return checkFail(ErrorCode::ValidationFailed, "连接片段超出时间线上限");
    }
    return checkOk();
}

ImpactResult applyInPlace(ProjectState& project, const EditCommand& command) {
    return std::visit(
        [&project](const auto& cmd) -> ImpactResult {
            using T = std::decay_t<decltype(cmd)>;
            if constexpr (std::is_same_v<T, AddClipCommand>) {
                return addClip(project, cmd);
            } else if constexpr (std::is_same_v<T, InsertGapCommand>) {
                return insertGap(project, cmd);
            } else if constexpr (std::is_same_v<T, MoveClipCommand>) {
                return moveClip(project, cmd);
            } else if constexpr (std::is_same_v<T, TrimClipCommand>) {
                return trimClip(project, cmd);
            } else if constexpr (std::is_same_v<T, SplitClipCommand>) {
                return splitClip(project, cmd);
            } else if constexpr (std::is_same_v<T, DeleteSegmentCommand>) {
                return deleteSegment(project, cmd);
            } else if constexpr (std::is_same_v<T, SetClipAudioCommand>) {
                return setClipAudio(project, cmd);
            } else if constexpr (std::is_same_v<T, EditCaptionCommand>) {
                return editCaption(project, cmd);
            } else if constexpr (std::is_same_v<T, ImportCaptionsCommand>) {
                return importCaptions(project, cmd);
            } else if constexpr (std::is_same_v<T, RelinkMediaCommand>) {
                return relinkMedia(project, cmd);
            } else if constexpr (std::is_same_v<T, SetProjectInfoCommand>) {
                return setProjectInfo(project, cmd);
            } else {
                return fail(ErrorCode::NotImplemented, "未实现的编辑命令");
            }
        },
        command);
}

}  // namespace

Result<Impact> TimelineEditor::apply(ProjectState& project,
                                     const EditCommand& command) {
    const std::int64_t durationBefore = project.primaryDuration();

    // Work on a copy: "取消时整条命令无变化" (rule 2) then holds for free, and
    // a partially applied command can never leak into the committed state.
    ProjectState working = project;
    ImpactResult result = applyInPlace(working, command);
    if (!result) return ImpactResult::err(result.error());

    const Check invariants = checkInvariants(working);
    if (!invariants) return ImpactResult::err(invariants.error());

    Impact impact = result.take();
    impact.durationBefore = durationBefore;
    impact.durationAfter = working.primaryDuration();

    project = std::move(working);
    return ImpactResult::ok(std::move(impact));
}

Result<Uuid> TimelineEditor::applyAtFrame(ProjectState& project, const EditCommand& command,
                                          std::int64_t start) {
    using Edit = Result<Uuid>;
    Uuid id;
    if (const auto* move = std::get_if<MoveClipCommand>(&command)) id = move->clipId;
    else if (const auto* trim = std::get_if<TrimClipCommand>(&command)) id = trim->clipId;
    else if (!std::holds_alternative<AddClipCommand>(command))
        return Edit::err(ErrorCode::ValidationFailed, "此操作无法按帧放置");

    auto next = project;
    const auto result = applyInPlace(next, command);
    if (!result) return Edit::err(result.error());
    if (std::holds_alternative<AddClipCommand>(command)) id = result.value().changedClips.front();
    const auto* shot = next.findPrimary(id);
    if (!shot || shot->isGap() || start < 0 || start > kMaxTimelineFrames - shot->lengthFrames)
        return Edit::err(ErrorCode::ValidationFailed, "请将视频放在有效的主轨范围内");

    // Keep the absolute start of every other shot. Gaps are empty space,
    // but an audio or overlay anchor inside one still has a time to preserve.
    std::map<Uuid, std::int64_t> gapStarts;
    std::vector<Segment> layout;
    layout.reserve(project.primary.size() + 2);
    std::int64_t cursor = 0;
    const auto append = [&](const Segment& s, std::int64_t at) {
        if (at < cursor) return false;
        if (cursor < at) {
            Segment gap;
            gap.id = Uuid::generate();
            gap.kind = SegmentKind::Gap;
            gap.lengthFrames = at - cursor;
            layout.push_back(gap);
        }
        layout.push_back(s);
        cursor = at + s.lengthFrames;
        return true;
    };
    std::int64_t old = 0;
    bool placed = false;
    const auto occupied = [] {
        return Edit::err(ErrorCode::ValidationFailed, "与已有片段重叠，请拖到空白处或换一条轨道");
    };
    for (const auto& s : project.primary) {
        if (s.isGap()) gapStarts.emplace(s.id, old);
        else if (s.id != id) {
            if (!placed && start <= old) {
                if (!append(*shot, start)) return occupied();
                placed = true;
            }
            if (!append(s, old)) return occupied();
        }
        old += s.lengthFrames;
    }
    if (!placed && !append(*shot, start)) return occupied();
    next.primary = std::move(layout);
    std::int64_t required = cursor;
    for (const auto& child : next.connected) {
        if (const auto gap = gapStarts.find(child.hostId); gap != gapStarts.end())
            required = std::max(required, gap->second + child.hostOffsetFrames + 1);
    }
    if (required > cursor) {
        Segment tail;
        tail.id = Uuid::generate();
        tail.kind = SegmentKind::Gap;
        tail.lengthFrames = required - cursor;
        next.primary.push_back(tail);
    }
    for (auto& child : next.connected) {
        if (const auto gap = gapStarts.find(child.hostId); gap != gapStarts.end()) {
            const auto host = hostForFrame(next, gap->second + child.hostOffsetFrames);
            if (!host) return Edit::err(ErrorCode::AnchorConflict, "无法保留连接位置");
            child.hostId = host->first;
            child.hostOffsetFrames = host->second;
        }
    }
    const auto valid = checkInvariants(next);
    if (!valid) return Edit::err(valid.error());
    project = std::move(next);
    return Edit::ok(id);
}

Result<Impact> TimelineEditor::preview(const ProjectState& project,
                                       const EditCommand& command) {
    ProjectState scratch = project;
    return apply(scratch, command);
}

}  // namespace de
