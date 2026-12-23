#include "MicroTest.h"

#include "drama/TimelineEditor.h"
#include "drama/SequenceEdit.h"
#include "drama/TimeMath.h"

namespace {

de::ProjectState makeProject() {
    de::ProjectState project;
    project.profile.fps = de::kFps2997;
    project.profile.width = 1920;
    project.profile.height = 1080;
    return project;
}

de::Uuid appendClip(de::ProjectState& project, std::int64_t lengthFrames) {
    de::AddClipCommand command;
    command.assetId = de::Uuid::generate();
    command.sourceIn = 0;
    command.sourceLength = lengthFrames;
    command.name = "clip";
    command.placement = de::PrimaryPlacement{std::nullopt};
    auto result = de::TimelineEditor::apply(project, command);
    MT_CHECK(result.isOk());
    return result.value().changedClips.front();
}

de::Uuid attachClip(de::ProjectState& project, const de::Uuid& hostId,
                    std::int64_t hostOffset, std::int64_t childOffset,
                    std::int64_t lengthFrames) {
    de::AddClipCommand command;
    command.assetId = de::Uuid::generate();
    command.sourceIn = 0;
    command.sourceLength = lengthFrames;
    command.name = "overlay";
    de::ConnectedPlacement placement;
    placement.anchor = de::Anchor{hostId, hostOffset, childOffset};
    command.placement = placement;
    auto result = de::TimelineEditor::apply(project, command);
    MT_CHECK(result.isOk());
    return result.value().changedClips.front();
}

}  // namespace

MT_TEST(project_rate_rounds_shared_cuts_and_source_windows_once) {
    using de::SequenceEdit;
    MT_EQ(SequenceEdit::convertFrame(1, de::kFps60, de::kFps30), 1);
    MT_EQ(SequenceEdit::convertFrame(24000, de::kFps23976, de::kFps2997), 30000);
    MT_EQ(SequenceEdit::convertFrame(60000, de::kFps5994, de::kFps24), 24024);
    MT_EQ(SequenceEdit::convertFrame(0, de::kFps30, de::Rational{0, 1}), -1);
    MT_EQ(SequenceEdit::convertFrame(-1, de::kFps30, de::kFps30), -1);
    auto p = makeProject();
    p.profile.fps = de::kFps30;
    appendClip(p, 3);
    const auto host = appendClip(p, 3);
    appendClip(p, 3);
    const auto child = attachClip(p, host, 2, 1, 11);
    p.findPrimary(host)->media.sourceIn = 3;
    p.findConnected(child)->media.sourceIn = 9;
    p.findConnected(child)->media.sourceLength = 6;
    MT_CHECK(SequenceEdit::caption(p, {}, "字幕", 3, 3));
    MT_CHECK(SequenceEdit::marker(p, {}, 6, "切点"));
    MT_CHECK(SequenceEdit::changeRate(p, de::kFps24));
    MT_CHECK(p.profile.fps == de::kFps24);
    MT_EQ(p.primaryDuration(), 7);
    MT_EQ(*p.primaryStart(host), 2);
    MT_EQ(p.findPrimary(host)->lengthFrames, 3);
    MT_EQ(p.findPrimary(host)->media.sourceIn, 2);
    MT_EQ(p.findPrimary(host)->media.sourceLength, 3);
    MT_EQ(*p.startOf(child), 3);
    MT_EQ(*p.endOf(child), 12);
    MT_EQ(p.findConnected(child)->media.sourceIn, 7);
    MT_EQ(p.findConnected(child)->media.sourceLength, 5);
    MT_EQ(p.captions.front().beginFrame, 2);
    MT_EQ(p.captions.front().endFrame, 5);
    MT_EQ(p.markers.front().frame, 5);
}

MT_TEST(project_rate_preserves_host_and_rejects_lost_anchors_atomically) {
    auto p = makeProject();
    p.profile.fps = de::kFps60;
    const auto host = appendClip(p, 10);
    const auto child = attachClip(p, host, 9, 3, 4);
    auto conflict = p;
    attachClip(conflict, host, 9, 0, 4);
    MT_CHECK(!de::SequenceEdit::changeRate(conflict, de::kFps30));
    MT_EQ(conflict.primaryDuration(), 10);
    MT_EQ(conflict.findConnected(child)->hostOffsetFrames, 9);
    MT_CHECK(conflict.profile.fps == de::kFps60);
    MT_CHECK(de::SequenceEdit::changeRate(p, de::kFps30));
    MT_CHECK(p.findConnected(child)->hostId == host);
    MT_EQ(p.findConnected(child)->hostOffsetFrames, 4);
    MT_EQ(p.findConnected(child)->childOffsetFrames, 1);
    MT_EQ(*p.startOf(child), 3);
    MT_EQ(*p.endOf(child), 5);
}

MT_TEST(project_rate_rejects_zero_length_and_overflow_without_modification) {
    auto p = makeProject();
    p.profile.fps = de::kFps60;
    appendClip(p, 5);
    appendClip(p, 1);
    MT_CHECK(!de::SequenceEdit::changeRate(p, de::kFps30));
    MT_EQ(p.primary[0].lengthFrames, 5);
    MT_CHECK(p.profile.fps == de::kFps60);
    MT_CHECK(de::SequenceEdit::marker(p, {}, de::kMaxTimelineFrames, "末尾"));
    p.profile.fps = de::kFps30;
    MT_CHECK(!de::SequenceEdit::changeRate(p, de::kFps60));
    MT_EQ(p.primaryDuration(), 6);
    MT_EQ(p.markers.front().frame, de::kMaxTimelineFrames);
}

MT_TEST(free_primary_placement_respects_frame_gaps_and_anchor_positions) {
    auto project = makeProject();
    const auto a = appendClip(project, 30);
    const auto b = appendClip(project, 40);
    const auto child = attachClip(project, b, 17, 0, 6);
    auto second = de::SequenceEdit::clips(project)[1];
    MT_CHECK(de::SequenceEdit::move(project, second, 51, false));
    MT_EQ(*project.primaryStart(a), 0);
    MT_EQ(*project.primaryStart(b), 51);
    MT_EQ(*project.startOf(child), 68);
    MT_EQ(project.primary.size(), 3U);
    MT_CHECK(project.primary[1].isGap());
    const auto music = attachClip(project, project.primary[1].id, 4, 0, 10);
    second = de::SequenceEdit::clips(project)[2];
    MT_CHECK(!de::SequenceEdit::move(project, second, 29, false));
    MT_EQ(*project.primaryStart(b), 51);
    MT_CHECK(de::SequenceEdit::move(project, second, 31, false));
    MT_EQ(*project.primaryStart(b), 31);
    MT_EQ(*project.startOf(music), 34);
    MT_EQ(*project.startOf(child), 48);
    const auto first = de::SequenceEdit::clips(project).front();
    MT_CHECK(de::SequenceEdit::trim(project, first, 3, -4, 30, false, false));
    MT_EQ(*project.primaryStart(a), 3);
    MT_EQ(*project.primaryStart(b), 31);
    MT_EQ(project.findPrimary(a)->media.sourceIn, 3);
    MT_EQ(project.findPrimary(a)->lengthFrames, 23);
    const de::ClipMedia media{de::Uuid::generate(), 0, 0, 5};
    auto added = de::SequenceEdit::add(project, de::Lane::Primary, media, "insert", 26, false);
    MT_CHECK(added);
    MT_EQ(*project.primaryStart(added.value()), 26);
    MT_EQ(*project.primaryStart(b), 31);
    MT_CHECK(!de::SequenceEdit::add(project, de::Lane::Primary, media, "occupied", 25, false));
    MT_CHECK(!de::SequenceEdit::add(project, de::Lane::Primary, media, "too far", de::kMaxTimelineFrames, false));
    MT_EQ(project.primaryDuration(), 71);
}

MT_TEST(timeline_append_and_positions) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto b = appendClip(project, 80);
    MT_EQ(project.primaryDuration(), 180);
    MT_EQ(*project.primaryStart(a), 0);
    MT_EQ(*project.primaryStart(b), 100);
}

MT_TEST(studio_relink_rejects_short_media_and_preserves_connected_anchors) {
    auto project = makeProject();
    const auto host = appendClip(project, 120);
    const auto child = attachClip(project, host, 40, 0, 72);
    const auto original = project.primary.front().media.assetId;
    project.connected.front().media.assetId = original;
    project.connected.front().media.sourceIn = 68;
    de::RelinkMediaCommand cmd{original, de::Uuid::generate(), 130, "clip", "replacement"};
    MT_CHECK(!de::TimelineEditor::apply(project, cmd));
    MT_EQ(project.primary.front().media.assetId, original);
    cmd.availableFrames = 140;
    MT_CHECK(de::TimelineEditor::apply(project, cmd));
    MT_EQ(project.primary.front().media.assetId, cmd.replacement);
    MT_EQ(project.connected.front().media.assetId, cmd.replacement);
    MT_EQ(project.primary.front().name, "replacement");
    MT_EQ(project.connected.front().name, "overlay");
    MT_EQ(*project.startOf(child), 40);
    MT_EQ(project.connected.front().media.sourceIn, 68);
}

MT_TEST(studio_trim_reanchors_only_after_explicit_choice) {
    auto project = makeProject();
    const auto host = appendClip(project, 120);
    attachClip(project, host, 0, 0, 35);
    attachClip(project, host, 75, 0, 10);
    const auto first = de::SequenceEdit::clips(project).front();
    MT_CHECK(!de::SequenceEdit::trim(project, first, 30, 0, 120));
    MT_EQ(project.primaryDuration(), 120);
    MT_CHECK(de::SequenceEdit::trim(project, first, 30, 0, 120, true));
    MT_EQ(project.primaryDuration(), 90);
    MT_EQ(project.connected.front().hostOffsetFrames, 0);
    MT_EQ(project.connected.back().hostOffsetFrames, 45);
    const auto trimmed = de::SequenceEdit::clips(project).front();
    MT_CHECK(!de::SequenceEdit::trim(project, trimmed, 0, -55, 120));
    MT_CHECK(de::SequenceEdit::trim(project, trimmed, 0, -55, 120, true));
    MT_EQ(project.connected.back().hostOffsetFrames, 34);
}

MT_TEST(studio_retime_and_split_use_source_boundaries) {
    auto project = makeProject();
    const auto host = appendClip(project, 120);
    attachClip(project, host, 60, 0, 10);
    auto first = de::SequenceEdit::clips(project).front();
    MT_CHECK(de::SequenceEdit::retime(project, first, 2.0));
    MT_EQ(project.primaryDuration(), 60);
    MT_EQ(project.connected.front().hostOffsetFrames, 30);
    first = de::SequenceEdit::clips(project).front();
    MT_CHECK(de::SequenceEdit::split(project, first, 20));
    MT_EQ(project.primary.front().media.sourceLength, 40);
    MT_EQ(project.primary.back().media.sourceIn, 40);
    MT_EQ(project.primary.back().media.sourceLength, 80);
    MT_EQ(project.connectedStart(project.connected.front()).value(), 30);
    const auto right = de::SequenceEdit::clips(project).at(1);
    MT_CHECK(!de::SequenceEdit::trim(project, right, 0, 1, 120));
    MT_EQ(project.primaryDuration(), 60);
    MT_CHECK(de::SequenceEdit::trim(project, right, 5, -2, 120));
    MT_EQ(project.primary.back().media.sourceIn, 50);
    MT_EQ(project.primary.back().media.sourceLength, 66);
    MT_EQ(project.primary.back().lengthFrames, 33);
}

MT_TEST(studio_subtitles_batch_resolves_shared_boundaries_and_rolls_back) {
    for (const auto rate : {de::kFps23976, de::kFps2997, de::kFps5994, de::kFps30}) {
        auto project = makeProject();
        project.profile.fps = rate;
        const auto ms = [rate](int f) { return de::secondsToMsFloor(de::frameToSeconds(f, rate)); };
        const de::ImportCaptionsCommand list{{{ms(11), ms(29), "第一句"}, {ms(29), ms(37), "第二句"}}};
        MT_CHECK(de::TimelineEditor::apply(project, list));
        MT_EQ(project.captions[0].beginFrame, 11);
        MT_EQ(project.captions[0].endFrame, 29);
        MT_EQ(project.captions[1].beginFrame, 29);
        MT_EQ(project.captions[1].endFrame, 37);
        MT_CHECK(!de::TimelineEditor::apply(project, list));
        de::ImportCaptionsCommand bad{{{2000, 2250, "第三句"}, {2200, 2400, "第四句"}}};
        MT_CHECK(!de::TimelineEditor::apply(project, bad));
        MT_EQ(project.captions.size(), std::size_t{2});
        MT_CHECK(de::TimelineEditor::apply(project, de::ImportCaptionsCommand{
            {{2000, 2501, "第三句"}, {2501, 3000, "第四句"}}}));
        MT_EQ(project.captions[2].endFrame, project.captions[3].beginFrame);
    }
}

MT_TEST(studio_caption_edit_split_and_overlap_rejection_are_atomic) {
    auto project = makeProject();
    auto caption = de::SequenceEdit::caption(project, {}, "沿海公路", 15, 30);
    MT_CHECK(caption);
    MT_CHECK(!de::SequenceEdit::caption(project, {}, "冲突", 30, 30));
    MT_EQ(project.captions.size(), std::size_t{1});
    MT_CHECK(de::SequenceEdit::split(project, de::SequenceEdit::clips(project).front(), 22));
    MT_EQ(project.captions.size(), std::size_t{2});
    MT_EQ(project.captions.front().endFrame, 22);
    MT_EQ(project.captions.back().beginFrame, 22);
    MT_CHECK(!de::SequenceEdit::move(project, de::SequenceEdit::clips(project).back(), 17));
    MT_EQ(project.captions.back().beginFrame, 22);
}

MT_TEST(studio_audio_needs_a_host_and_supports_adjusting_both_edges) {
    auto project = makeProject();
    de::ClipMedia media{de::Uuid::generate(), 0, 0, 40};
    auto id = de::SequenceEdit::add(project, de::Lane::Music, media, "音乐", 10);
    MT_CHECK(id);
    MT_CHECK(project.primary.front().isGap());
    MT_EQ(project.primaryDuration(), 50);
    MT_CHECK(de::SequenceEdit::trim(project, de::SequenceEdit::clips(project).back(), 5, -5, 40));
    MT_EQ(project.connectedStart(project.connected.front()).value(), 15);
    MT_EQ(project.connected.front().lengthFrames, 30);
    MT_EQ(project.connected.front().media.sourceIn, 5);
}

MT_TEST(studio_track_round_trip_preserves_retimed_media_mix_and_other_anchors) {
    using de::SequenceEdit;
    auto project = makeProject();
    const de::ClipMedia media{de::Uuid::generate(), 3, 12, 80};
    const auto added = SequenceEdit::add(project, de::Lane::Primary, media, "scene", 0);
    MT_CHECK(added);
    const auto id = added.value();
    const auto role = de::Uuid::generate();
    project.primary.front().roleId = role;
    MT_CHECK(SequenceEdit::retime(project, SequenceEdit::clips(project).front(), 2));
    MT_CHECK(de::TimelineEditor::apply(project, de::SetClipAudioCommand{id, -7.5, true}));
    const auto other = appendClip(project, 30);
    const auto child = attachClip(project, id, 18, 5, 22);
    const auto first = SequenceEdit::clips(project).front();
    MT_EQ(first.zOrder, 0);
    MT_CHECK(SequenceEdit::moveToTrack(project, first, 3, 90));
    MT_CHECK(project.primary.front().isGap());
    MT_EQ(project.findConnected(child)->hostId, project.primary.front().id);
    MT_EQ(*project.startOf(child), 13);
    MT_EQ(*project.startOf(other), 40);
    MT_EQ(project.timelineEnd(), 130);
    const auto top = SequenceEdit::clips(project).back();
    MT_EQ(top.id, id);
    MT_EQ(top.zOrder, 3);
    MT_EQ(top.start, 90);
    MT_EQ(top.length, 40);
    MT_EQ(project.findConnected(id)->roleId, role);
    const auto oldHost = project.findConnected(id)->hostId;
    // Overlap by one frame. Failure must preserve both connections and gaps.
    MT_CHECK(!SequenceEdit::moveToTrack(project, top, 0, 1));
    MT_EQ(project.findConnected(id)->hostId, oldHost);
    MT_EQ(*project.startOf(id), 90);
    MT_EQ(project.primaryDuration(), 130);
    MT_EQ(project.connected.size(), 2U);
    MT_CHECK(SequenceEdit::moveToTrack(project, top, 0, 0));
    MT_EQ(project.primary.size(), 2U);
    MT_EQ(project.timelineEnd(), 70);
    MT_EQ(*project.startOf(other), 40);
    MT_EQ(*project.startOf(child), 13);
    MT_EQ(project.findConnected(child)->hostId, id);
    MT_EQ(project.findConnected(child)->childOffsetFrames, 5);
    const auto& restored = project.primary.front();
    MT_EQ(restored.id, id);
    MT_EQ(restored.media.assetId, media.assetId);
    MT_EQ(restored.media.streamIndex, 3);
    MT_EQ(restored.media.sourceIn, 12);
    MT_EQ(restored.media.sourceLength, 80);
    MT_EQ(restored.lengthFrames, 40);
    MT_EQ(restored.roleId, role);
    MT_EQ(restored.gainDb, -7.5);
    MT_CHECK(restored.muted);
}

MT_TEST(studio_connected_tracks_survive_trim_split_freeze_duplicate_and_move) {
    using de::SequenceEdit;
    auto project = makeProject();
    const auto shot = appendClip(project, 150);
    attachClip(project, shot, 10, 0, 5);
    MT_EQ(SequenceEdit::clips(project).back().zOrder, 1);
    const de::ClipMedia media{de::Uuid::generate(), 0, 0, 40};
    MT_CHECK(SequenceEdit::add(project, de::Lane::Overlay, media, "overlay", 20, true, 4));
    MT_CHECK(SequenceEdit::move(project, SequenceEdit::clips(project).back(), 30));
    MT_CHECK(SequenceEdit::trim(project, SequenceEdit::clips(project).back(), 3, -2, 40));
    const auto overlay = SequenceEdit::clips(project).back();
    MT_EQ(overlay.zOrder, 4);
    MT_EQ(overlay.start, 33);
    const de::ClipMedia still{de::Uuid::generate(), 0, 0, 6};
    de::Uuid tail;
    auto freeze = SequenceEdit::freeze(project, overlay, 43, still, "freeze", tail);
    MT_CHECK(freeze);
    MT_EQ(project.findConnected(overlay.id)->zOrder, 4);
    MT_EQ(project.findConnected(freeze.value())->zOrder, 4);
    MT_EQ(project.findConnected(tail)->zOrder, 4);
    MT_EQ(*project.startOf(tail), 49);
    auto copy = SequenceEdit::duplicate(project, SequenceEdit::clips(project).back());
    MT_CHECK(copy);
    MT_EQ(project.findConnected(copy.value())->zOrder, 4);
}

MT_TEST(studio_start_above_an_empty_v1_then_fill_or_remove) {
    using de::SequenceEdit;
    auto project = makeProject();
    const de::ClipMedia media{de::Uuid::generate(), 0, 0, 50};
    auto top = SequenceEdit::add(project, de::Lane::Overlay, media, "V4", 0, true, 3);
    MT_CHECK(top);
    auto empty = project;
    MT_CHECK(SequenceEdit::remove(empty, SequenceEdit::clips(empty).back(), de::AttachedPolicy::Cascade));
    MT_EQ(empty.timelineEnd(), 0);
    MT_CHECK(SequenceEdit::add(project, de::Lane::Primary, media, "V1", -1));
    MT_EQ(project.primary.size(), 1U);
    MT_EQ(*project.startOf(top.value()), 0);
    MT_EQ(project.timelineEnd(), 50);
}

MT_TEST(studio_track_moves_reclaim_only_unused_tail_and_reject_mixed_media) {
    using de::SequenceEdit;
    auto project = makeProject();
    appendClip(project, 50);
    const de::ClipMedia media{de::Uuid::generate(), 0, 0, 20};
    MT_CHECK(!SequenceEdit::add(project, de::Lane::Overlay, media, "video", 0, true, -2));
    MT_CHECK(!SequenceEdit::add(project, de::Lane::Music, media, "music", 0, true, 2));
    MT_CHECK(SequenceEdit::add(project, de::Lane::Music, media, "music", 10));
    const auto music = SequenceEdit::clips(project).back();
    MT_EQ(music.zOrder, -1);
    MT_CHECK(!SequenceEdit::moveToTrack(project, music, 0, 60));
    MT_CHECK(!SequenceEdit::moveToTrack(project, music, 2, 60));
    MT_CHECK(!SequenceEdit::moveToTrack(project, music, -3, de::kMaxTimelineFrames - 19));
    MT_EQ(*project.startOf(music.id), 10);
    MT_EQ(project.primaryDuration(), 50);
    MT_CHECK(SequenceEdit::moveToTrack(project, music, -3, 120));
    MT_EQ(project.primaryDuration(), 140);
    MT_CHECK(SequenceEdit::retime(project, SequenceEdit::clips(project).back(), 2));
    MT_EQ(project.timelineEnd(), 130);
    auto copy = SequenceEdit::duplicate(project, SequenceEdit::clips(project).back());
    MT_CHECK(copy);
    MT_EQ(project.findConnected(copy.value())->zOrder, -3);
    MT_EQ(project.timelineEnd(), 140);
    MT_CHECK(SequenceEdit::move(project, SequenceEdit::clips(project).back(), 30));
    MT_EQ(project.timelineEnd(), 130);
    MT_CHECK(SequenceEdit::add(project, de::Lane::Overlay, media, "video", 80));
    const auto overlay = SequenceEdit::clips(project).back();
    MT_EQ(overlay.zOrder, 1);
    MT_CHECK(!SequenceEdit::moveToTrack(project, overlay, -1, 0));
    MT_CHECK(!SequenceEdit::moveToTrack(project, SequenceEdit::clips(project).front(), -1, 0));
    MT_CHECK(SequenceEdit::move(project, music, 12));
    MT_EQ(project.findConnected(music.id)->zOrder, -3);
    MT_EQ(*project.startOf(overlay.id), 80);
    MT_EQ(project.timelineEnd(), 100);
    MT_CHECK(SequenceEdit::moveToTrack(project, overlay, 5, 7));
    MT_EQ(project.findConnected(overlay.id)->zOrder, 5);
    MT_EQ(project.primary.size(), 1U);
    MT_EQ(project.timelineEnd(), 50);
}

MT_TEST(timeline_insert_before_shifts_following_segments) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto b = appendClip(project, 80);

    de::AddClipCommand command;
    command.assetId = de::Uuid::generate();
    command.sourceLength = 50;
    command.placement = de::PrimaryPlacement{a};
    auto result = de::TimelineEditor::apply(project, command);
    MT_CHECK(result.isOk());

    MT_EQ(project.primary.size(), std::size_t{3});
    MT_EQ(*project.primaryStart(a), 50);
    MT_EQ(*project.primaryStart(b), 150);
}

MT_TEST(timeline_gap_is_a_real_segment) {
    auto project = makeProject();
    appendClip(project, 100);

    de::InsertGapCommand gap;
    gap.lengthFrames = 40;
    auto result = de::TimelineEditor::apply(project, gap);
    MT_CHECK(result.isOk());
    MT_EQ(project.primaryDuration(), 140);
    MT_CHECK(project.primary.back().isGap());
}

MT_TEST(timeline_connected_start_formula) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto child = attachClip(project, a, 60, 5, 20);
    MT_EQ(*project.startOf(child), 55);
}

MT_TEST(timeline_connected_requires_host) {
    auto project = makeProject();
    de::AddClipCommand command;
    command.assetId = de::Uuid::generate();
    command.sourceLength = 30;
    de::ConnectedPlacement placement;
    placement.anchor = de::Anchor{de::Uuid::generate(), 10, 0};
    command.placement = placement;
    auto result = de::TimelineEditor::apply(project, command);
    MT_CHECK(!result.isOk());
    MT_EQ(static_cast<int>(result.error().code),
          static_cast<int>(de::ErrorCode::AnchorConflict));
}

MT_TEST(timeline_connected_offsets_are_bounded) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);

    // hostOffset == host length is outside the half-open interval.
    de::AddClipCommand command;
    command.assetId = de::Uuid::generate();
    command.sourceLength = 10;
    de::ConnectedPlacement placement;
    placement.anchor = de::Anchor{a, 100, 0};
    command.placement = placement;
    MT_CHECK(!de::TimelineEditor::apply(project, command).isOk());

    // childOffset == child length is likewise invalid.
    de::AddClipCommand second;
    second.assetId = de::Uuid::generate();
    second.sourceLength = 10;
    de::ConnectedPlacement secondPlacement;
    secondPlacement.anchor = de::Anchor{a, 10, 10};
    second.placement = secondPlacement;
    MT_CHECK(!de::TimelineEditor::apply(project, second).isOk());

    // Negative derived start is rejected.
    de::AddClipCommand third;
    third.assetId = de::Uuid::generate();
    third.sourceLength = 10;
    de::ConnectedPlacement thirdPlacement;
    thirdPlacement.anchor = de::Anchor{a, 0, 5};
    third.placement = thirdPlacement;
    MT_CHECK(!de::TimelineEditor::apply(project, third).isOk());
}

// The worked example from spec section 2, rule 6.
MT_TEST(timeline_spec_example_split_move_trim) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);   // A: 0..100
    appendClip(project, 80);                  // B: 100..180
    const auto child = attachClip(project, a, 60, 5, 20);
    MT_EQ(*project.startOf(child), 55);

    // Split A at 50: the anchor migrates to the right half at offset 10.
    de::SplitClipCommand split;
    split.clipId = a;
    split.atProjectFrame = 50;
    auto splitResult = de::TimelineEditor::apply(project, split);
    MT_CHECK(splitResult.isOk());
    MT_EQ(splitResult.value().changedClips.size(), std::size_t{3});  // left, right, child

    const auto* connected = project.findConnected(child);
    MT_CHECK(connected != nullptr);
    const auto hostId = connected->hostId;
    MT_EQ(connected->hostOffsetFrames, 10);
    MT_EQ(*project.startOf(child), 55);

    // The right half carries the original tail: 50..100, now only 50 frames.
    const auto* right = project.findPrimary(hostId);
    MT_CHECK(right != nullptr);
    MT_EQ(right->lengthFrames, 50);

    // Move that half after B: its start becomes 50 + 80 = 130, anchor follows.
    de::MoveClipCommand move;
    move.clipId = hostId;
    move.placement = de::PrimaryPlacement{std::nullopt};
    auto moveResult = de::TimelineEditor::apply(project, move);
    MT_CHECK(moveResult.isOk());
    const auto hostStart = project.primaryStart(hostId);
    MT_CHECK(hostStart.has_value());
    MT_EQ(*hostStart, 130);
    MT_EQ(*project.startOf(child), 135);

    // A 70-frame head trim of the host cuts the anchor away: refused.
    de::TrimClipCommand trim;
    trim.clipId = hostId;
    trim.sourceIn = 70;
    trim.sourceLength = 10;
    auto trimResult = de::TimelineEditor::apply(project, trim);
    MT_CHECK(!trimResult.isOk());
    MT_EQ(static_cast<int>(trimResult.error().code),
          static_cast<int>(de::ErrorCode::AnchorConflict));
}

MT_TEST(timeline_head_trim_keeps_anchor_on_same_source_frame) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto child = attachClip(project, a, 60, 5, 20);
    const auto beforeStart = *project.startOf(child);  // 55

    de::TrimClipCommand trim;  // remove 10 frames from the head
    trim.clipId = a;
    trim.sourceIn = 10;
    trim.sourceLength = 90;
    auto result = de::TimelineEditor::apply(project, trim);
    MT_CHECK(result.isOk());

    // The host keeps its timeline start, so keeping the anchor on the same
    // source frame means its offset drops by the trimmed amount and its
    // absolute position moves back with the picture.
    MT_EQ(project.findConnected(child)->hostOffsetFrames, 50);
    MT_EQ(*project.startOf(child), beforeStart - 10);
}

MT_TEST(timeline_ripple_delete_collapses) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto b = appendClip(project, 80);

    de::DeleteSegmentCommand remove;
    remove.clipId = a;
    auto result = de::TimelineEditor::apply(project, remove);
    MT_CHECK(result.isOk());
    MT_EQ(project.primaryDuration(), 80);
    MT_EQ(*project.primaryStart(b), 0);
}

MT_TEST(timeline_delete_with_children_needs_a_policy) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    appendClip(project, 80);
    const auto child = attachClip(project, a, 40, 0, 10);

    // Reanchor without providing a target is a conflict, and nothing changes.
    de::DeleteSegmentCommand wrong;
    wrong.clipId = a;
    wrong.policy = de::AttachedPolicy::Reanchor;
    MT_CHECK(!de::TimelineEditor::apply(project, wrong).isOk());
    MT_CHECK(project.findPrimary(a) != nullptr);
    MT_CHECK(project.findConnected(child) != nullptr);

    // keep_gap keeps the timeline length and re-anchors onto the gap.
    de::DeleteSegmentCommand keep;
    keep.clipId = a;
    keep.policy = de::AttachedPolicy::KeepGap;
    auto keepResult = de::TimelineEditor::apply(project, keep);
    MT_CHECK(keepResult.isOk());
    MT_EQ(project.primaryDuration(), 180);
    const auto* moved = project.findConnected(child);
    MT_CHECK(moved != nullptr);
    MT_EQ(project.findPrimary(moved->hostId)->isGap(), true);
    MT_EQ(*project.startOf(child), 40);
}

MT_TEST(timeline_cascade_delete_removes_children) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto child = attachClip(project, a, 40, 0, 10);

    de::DeleteSegmentCommand remove;
    remove.clipId = a;
    remove.policy = de::AttachedPolicy::Cascade;
    MT_CHECK(de::TimelineEditor::apply(project, remove).isOk());
    MT_CHECK(project.findConnected(child) == nullptr);
    MT_EQ(project.primaryDuration(), 0);
}

MT_TEST(timeline_self_insert_is_a_no_op) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto b = appendClip(project, 80);

    de::MoveClipCommand move;  // move B before itself
    move.clipId = b;
    move.placement = de::PrimaryPlacement{b};
    auto result = de::TimelineEditor::apply(project, move);
    MT_CHECK(result.isOk());
    MT_CHECK(result.value().changedClips.empty());
    MT_EQ(*project.primaryStart(a), 0);
    MT_EQ(*project.primaryStart(b), 100);
}

MT_TEST(timeline_split_rejects_boundaries) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);

    de::SplitClipCommand atStart;
    atStart.clipId = a;
    atStart.atProjectFrame = 0;
    MT_CHECK(!de::TimelineEditor::apply(project, atStart).isOk());

    de::SplitClipCommand atEnd;
    atEnd.clipId = a;
    atEnd.atProjectFrame = 100;
    MT_CHECK(!de::TimelineEditor::apply(project, atEnd).isOk());

    de::SplitClipCommand inside;
    inside.clipId = a;
    inside.atProjectFrame = 1;
    MT_CHECK(de::TimelineEditor::apply(project, inside).isOk());
    MT_EQ(project.primary.size(), std::size_t{2});
    MT_EQ(project.primaryDuration(), 100);
}

MT_TEST(timeline_split_connected_clip_keeps_absolute_starts) {
    auto project = makeProject();
    const auto a = appendClip(project, 200);
    const auto child = attachClip(project, a, 100, 0, 60);
    MT_EQ(*project.startOf(child), 100);

    de::SplitClipCommand split;
    split.clipId = child;
    split.atProjectFrame = 130;
    auto result = de::TimelineEditor::apply(project, split);
    MT_CHECK(result.isOk());
    MT_EQ(project.connected.size(), std::size_t{2});

    const auto* left = project.findConnected(child);
    MT_CHECK(left != nullptr);
    MT_EQ(left->lengthFrames, 30);
    MT_EQ(*project.startOf(child), 100);

    const auto rightId = result.value().changedClips.back();
    MT_EQ(*project.startOf(rightId), 130);
}

MT_TEST(timeline_move_keeps_clip_type) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);
    const auto child = attachClip(project, a, 50, 0, 10);

    de::MoveClipCommand bad;
    bad.clipId = child;
    bad.placement = de::PrimaryPlacement{std::nullopt};
    MT_CHECK(!de::TimelineEditor::apply(project, bad).isOk());
}

MT_TEST(timeline_preview_does_not_mutate) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);

    de::SplitClipCommand split;
    split.clipId = a;
    split.atProjectFrame = 40;
    auto preview = de::TimelineEditor::preview(project, split);
    MT_CHECK(preview.isOk());
    MT_EQ(project.primary.size(), std::size_t{1});
    MT_EQ(project.primaryDuration(), 100);
}

MT_TEST(timeline_audio_gain_bounds) {
    auto project = makeProject();
    const auto a = appendClip(project, 100);

    de::SetClipAudioCommand loud;
    loud.clipId = a;
    loud.gainDb = 20.0;
    MT_CHECK(!de::TimelineEditor::apply(project, loud).isOk());

    de::SetClipAudioCommand ok;
    ok.clipId = a;
    ok.gainDb = -6.0;
    ok.muted = true;
    MT_CHECK(de::TimelineEditor::apply(project, ok).isOk());
    MT_EQ(project.findPrimary(a)->gainDb, -6.0);
    MT_EQ(project.findPrimary(a)->muted, true);

    de::SetClipAudioCommand empty;
    empty.clipId = a;
    MT_CHECK(!de::TimelineEditor::apply(project, empty).isOk());
}
