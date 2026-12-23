#include "drama/media/PrimaryExportPlan.h"

#include <algorithm>

#include "drama/TimeMath.h"

namespace de {

Result<RenderPlan> buildPrimaryExportPlan(const ProjectState& project, std::int64_t revision) {
    using PlanResult = Result<RenderPlan>;
    const auto& profile = project.profile;
    if (profile.projectId.isNil() || revision < 0 || project.primary.empty()) {
        return PlanResult::err(ErrorCode::ValidationFailed, "项目为空或修订无效");
    }
    if (profile.width != 1920 || profile.height != 1080 || profile.fps.num != 30 ||
        profile.fps.den != 1 || profile.audioRate != 48000 || profile.colorSpec != "rec709") {
        return PlanResult::err(ErrorCode::UnsupportedMedia, "当前导出仅支持 1080p30 SDR 项目");
    }
    if (!project.connected.empty() || !project.captions.empty()) {
        return PlanResult::err(ErrorCode::UnsupportedMedia, "当前导出仅支持主线音画片段");
    }
    if (project.primary.size() > kMaxPrimaryExportClips) {
        return PlanResult::err(ErrorCode::UnsupportedMedia, "当前导出最多支持八个片段");
    }

    RenderPlan plan;
    plan.projectId = profile.projectId;
    plan.revision = revision;
    plan.fps = profile.fps;
    plan.width = profile.width;
    plan.height = profile.height;
    plan.audioRate = profile.audioRate;
    plan.colorSpec = profile.colorSpec;
    plan.items.reserve(project.primary.size());
    for (const auto& segment : project.primary) {
        const auto role = std::ranges::find(project.roles, segment.roleId, &Role::id);
        if (segment.isGap() || segment.media.streamIndex != 0 || segment.gainDb != 0.0 ||
            segment.muted || (role != project.roles.end() && role->muted)) {
            return PlanResult::err(ErrorCode::UnsupportedMedia, "项目包含当前无法导出的片段属性");
        }
        const auto length = segment.lengthFrames;
        const auto sourceIn = segment.media.sourceIn;
        if (segment.id.isNil() || !segment.media.isSet() || length <= 0 ||
            segment.media.sourceLength != length || sourceIn < 0 ||
            length > kMaxTimelineFrames - plan.durationFrames ||
            sourceIn > kMaxTimelineFrames - length) {
            return PlanResult::err(ErrorCode::ValidationFailed, "片段源区间或时长无效");
        }
        plan.items.push_back(RenderItem{segment.id, RenderTrack::Primary, 0, plan.durationFrames,
                                        length, segment.media, segment.gainDb, segment.muted,
                                        segment.roleId});
        plan.durationFrames += length;
    }
    return PlanResult::ok(std::move(plan));
}

}  // namespace de
