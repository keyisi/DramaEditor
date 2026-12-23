#include "MicroTest.h"

#include "drama/TimelineEditor.h"
#include "drama/media/PrimaryExportPlan.h"

namespace {

de::ProjectState project30() {
    de::ProjectState project;
    project.profile.projectId = de::Uuid::generate();
    project.profile.fps = {30, 1};
    return project;
}

de::Uuid add(de::ProjectState& project, std::int64_t begin, std::int64_t length) {
    de::AddClipCommand clip;
    clip.assetId = de::Uuid::generate();
    clip.sourceIn = begin;
    clip.sourceLength = length;
    auto result = de::TimelineEditor::apply(project, clip);
    MT_CHECK(result.isOk());
    return result.value().changedClips.at(0);
}

}  // namespace

MT_TEST(media_plan_follows_moved_and_trimmed_primary_clips) {
    auto project = project30();
    const auto first = add(project, 4, 11);
    const auto second = add(project, 35, 7);
    MT_CHECK(de::TimelineEditor::apply(project, de::MoveClipCommand{
        second, de::PrimaryPlacement{first}}).isOk());
    MT_CHECK(de::TimelineEditor::apply(project, de::TrimClipCommand{first, 5, 4}).isOk());

    auto result = de::buildPrimaryExportPlan(project, 4);
    MT_CHECK(result.isOk());
    const auto& plan = result.value();
    MT_CHECK(plan.projectId == project.profile.projectId);
    MT_EQ(plan.revision, std::int64_t{4});
    MT_EQ(plan.durationFrames, std::int64_t{11});
    MT_EQ(plan.items.size(), std::size_t{2});
    MT_CHECK(plan.items[0].clipId == second);
    MT_EQ(plan.items[0].timelineStart, std::int64_t{0});
    MT_EQ(plan.items[0].media.sourceIn, std::int64_t{35});
    MT_CHECK(plan.items[1].clipId == first);
    MT_EQ(plan.items[1].timelineStart, std::int64_t{7});
    MT_EQ(plan.items[1].media.sourceIn, std::int64_t{5});
    MT_EQ(plan.items[1].lengthFrames, std::int64_t{4});
}

MT_TEST(media_plan_rejects_gap_and_unavailable_profile) {
    auto project = project30();
    add(project, 0, 30);
    project.profile.fps = {30000, 1001};
    auto result = de::buildPrimaryExportPlan(project, 1);
    MT_CHECK(!result.isOk());
    MT_CHECK(result.error().code == de::ErrorCode::UnsupportedMedia);
    project.profile.fps = {30, 1};
    MT_CHECK(de::TimelineEditor::apply(project, de::InsertGapCommand{std::nullopt, 4}).isOk());
    result = de::buildPrimaryExportPlan(project, 2);
    MT_CHECK(!result.isOk());
    MT_CHECK(result.error().code == de::ErrorCode::UnsupportedMedia);
}
