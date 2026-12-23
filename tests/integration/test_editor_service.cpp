#include "MicroTest.h"

#include "drama/services/EditorService.h"

namespace {

struct Fixture {
    de::EditorService service;
    de::Uuid projectId;
    de::Principal principal{"test-client", "测试客户端", "mcp"};
    std::int64_t revision{0};
    de::Uuid assetId = de::Uuid::generate();

    Fixture() {
        auto created = service.createProject(de::Uuid::generate(), "测试项目", de::kFps2997,
                                             1920, 1080);
        MT_CHECK(created.isOk());
        projectId = created.value();
    }

    de::WriteContext context() const {
        de::WriteContext ctx;
        ctx.principal = principal;
        ctx.scope = de::ScopeId::project(projectId);
        ctx.expectedRevision = revision;
        ctx.requestKey = de::Uuid::generate();
        return ctx;
    }

    de::AddClipCommand clip(std::int64_t length) const {
        de::AddClipCommand command;
        command.assetId = assetId;
        command.sourceLength = length;
        return command;
    }
};

}  // namespace

MT_TEST(service_append_and_revision_bump) {
    Fixture f;
    auto receipt = f.service.execute(f.clip(120), f.context());
    MT_CHECK(receipt.isOk());
    MT_EQ(receipt.value().revision, std::int64_t{1});

    auto snapshot = f.service.read(de::ProjectQuery{f.projectId}, f.principal);
    MT_CHECK(snapshot.isOk());
    MT_EQ(snapshot.value().revision, std::int64_t{1});
    MT_EQ(snapshot.value().state.primaryDuration(), std::int64_t{120});
}

MT_TEST(service_rejects_stale_revision) {
    Fixture f;
    MT_CHECK(f.service.execute(f.clip(60), f.context()).isOk());

    auto stale = f.context();  // still says revision 0
    auto result = f.service.execute(f.clip(60), stale);
    MT_CHECK(!result.isOk());
    MT_EQ(static_cast<int>(result.error().code),
          static_cast<int>(de::ErrorCode::RevisionMismatch));
    MT_EQ(result.error().currentRevision, std::int64_t{1});
}

MT_TEST(service_idempotent_replay_returns_same_receipt) {
    Fixture f;
    auto ctx = f.context();
    const auto command = f.clip(90);

    auto first = f.service.execute(command, ctx);
    MT_CHECK(first.isOk());

    // Same key, same parameters: the retry must return the original receipt
    // even though the revision has already advanced.
    auto second = f.service.execute(command, ctx);
    MT_CHECK(second.isOk());
    MT_EQ(second.value().revision, first.value().revision);
    MT_EQ(second.value().historyId, first.value().historyId);

    auto snapshot = f.service.read(de::ProjectQuery{f.projectId}, f.principal);
    MT_EQ(snapshot.value().state.primary.size(), std::size_t{1});
}

MT_TEST(service_idempotency_conflict_on_different_parameters) {
    Fixture f;
    auto ctx = f.context();

    MT_CHECK(f.service.execute(f.clip(90), ctx).isOk());
    auto result = f.service.execute(f.clip(30), ctx);
    MT_CHECK(!result.isOk());
    MT_EQ(static_cast<int>(result.error().code),
          static_cast<int>(de::ErrorCode::IdempotencyConflict));
}

MT_TEST(service_rejects_write_without_request_key) {
    Fixture f;
    auto ctx = f.context();
    ctx.requestKey = de::Uuid::nil();
    auto result = f.service.execute(f.clip(30), ctx);
    MT_CHECK(!result.isOk());
    MT_EQ(static_cast<int>(result.error().code),
          static_cast<int>(de::ErrorCode::ValidationFailed));
}

MT_TEST(service_undo_redo_round_trip) {
    Fixture f;
    const auto first = f.service.execute(f.clip(120), f.context());
    MT_CHECK(first.isOk());
    f.revision = first.value().revision;

    auto undo = f.service.historyStep(f.projectId, de::HistoryDirection::Undo,
                                      first.value().historyId, f.context());
    MT_CHECK(undo.isOk());
    f.revision = undo.value().revision;

    auto afterUndo = f.service.read(de::ProjectQuery{f.projectId}, f.principal);
    MT_EQ(afterUndo.value().state.primary.size(), std::size_t{0});

    auto redo = f.service.historyStep(f.projectId, de::HistoryDirection::Redo,
                                      first.value().historyId, f.context());
    MT_CHECK(redo.isOk());

    auto afterRedo = f.service.read(de::ProjectQuery{f.projectId}, f.principal);
    MT_EQ(afterRedo.value().state.primary.size(), std::size_t{1});
    MT_EQ(afterRedo.value().state.primaryDuration(), std::int64_t{120});
}

MT_TEST(service_undo_requires_matching_history_head) {
    Fixture f;
    const auto first = f.service.execute(f.clip(60), f.context());
    f.revision = first.value().revision;
    const auto second = f.service.execute(f.clip(60), f.context());
    f.revision = second.value().revision;

    // Naming the older entry must not silently undo the newer one.
    auto result = f.service.historyStep(f.projectId, de::HistoryDirection::Undo,
                                        first.value().historyId, f.context());
    MT_CHECK(!result.isOk());
    MT_EQ(static_cast<int>(result.error().code),
          static_cast<int>(de::ErrorCode::RevisionMismatch));
}

MT_TEST(service_new_edit_discards_redo_branch) {
    Fixture f;
    const auto first = f.service.execute(f.clip(60), f.context());
    f.revision = first.value().revision;

    auto undo = f.service.historyStep(f.projectId, de::HistoryDirection::Undo,
                                      first.value().historyId, f.context());
    f.revision = undo.value().revision;

    auto fresh = f.service.execute(f.clip(30), f.context());
    MT_CHECK(fresh.isOk());
    f.revision = fresh.value().revision;

    auto redo = f.service.historyStep(f.projectId, de::HistoryDirection::Redo,
                                      first.value().historyId, f.context());
    MT_CHECK(!redo.isOk());
}

MT_TEST(service_noop_preserves_revision_and_redo) {
    Fixture f;
    auto first = f.service.execute(f.clip(60), f.context());
    MT_CHECK(first.isOk());
    MT_EQ(first.value().createdClips.size(), std::size_t{1});
    const auto clip = first.value().createdClips.front();

    f.revision = first.value().revision;
    auto second = f.service.execute(f.clip(60), f.context());
    MT_CHECK(second.isOk());
    f.revision = second.value().revision;
    auto undone = f.service.historyStep(f.projectId, de::HistoryDirection::Undo,
                                        second.value().historyId, f.context());
    MT_CHECK(undone.isOk());
    f.revision = undone.value().revision;

    const auto context = f.context();
    const de::MoveClipCommand move{clip, de::PrimaryPlacement{clip}};
    auto noop = f.service.execute(move, context);
    MT_CHECK(noop.isOk());
    MT_EQ(noop.value().revision, f.revision);
    MT_EQ(noop.value().historyId, first.value().historyId);

    auto redo = f.service.historyStep(f.projectId, de::HistoryDirection::Redo,
                                      second.value().historyId, f.context());
    MT_CHECK(redo.isOk());
    auto replay = f.service.execute(move, context);
    MT_CHECK(replay.isOk());
    MT_EQ(replay.value().revision, f.revision);
}

MT_TEST(service_preview_is_side_effect_free) {
    Fixture f;
    const auto appended = f.service.execute(f.clip(100), f.context());
    MT_CHECK(appended.isOk());
    f.revision = appended.value().revision;

    const auto clipId = appended.value().createdClips.front();
    de::SplitClipCommand split;
    split.clipId = clipId;
    split.atProjectFrame = 40;

    auto preview = f.service.preview(split, f.context());
    MT_CHECK(preview.isOk());
    MT_EQ(preview.value().changedClips.size(), std::size_t{2});

    auto snapshot = f.service.read(de::ProjectQuery{f.projectId}, f.principal);
    MT_EQ(snapshot.value().state.primary.size(), std::size_t{1});
    MT_EQ(snapshot.value().revision, f.revision);
}

MT_TEST(service_unknown_project_is_not_found) {
    Fixture f;
    auto ctx = f.context();
    ctx.scope = de::ScopeId::project(de::Uuid::generate());
    auto result = f.service.execute(f.clip(30), ctx);
    MT_CHECK(!result.isOk());
    MT_EQ(static_cast<int>(result.error().code),
          static_cast<int>(de::ErrorCode::NotFound));
}
