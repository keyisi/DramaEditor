#include "drama/services/SavedPrimaryEdit.h"

#include <limits>
#include <utility>

#include "drama/TimelineEditor.h"
#include "drama/storage/IProjectRepository.h"
#include "drama/storage/SqliteProjectRepository.h"

namespace de {

Result<ProjectSnapshot> commitSavedPrimaryEdit(IProjectRepository& repository,
                                               const ProjectState& state, std::int64_t revision,
                                               const EditCommand& command, const Principal& principal) {
    using EditResult = Result<ProjectSnapshot>;
    const char* kind = nullptr;
    if (std::holds_alternative<SplitClipCommand>(command)) kind = "split_clip";
    if (std::holds_alternative<DeleteSegmentCommand>(command)) kind = "delete_segment";
    if (!kind || !state.connected.empty()) {
        return EditResult::err(ErrorCode::UnsupportedMedia, "磁盘项目当前支持主线分割和删除");
    }
    if (revision < 0 || revision == std::numeric_limits<std::int64_t>::max()) {
        return EditResult::err(ErrorCode::ValidationFailed, "项目修订无效");
    }
    ProjectSnapshot updated{state, revision + 1};
    const auto edited = TimelineEditor::apply(updated.state, command);
    if (!edited) return EditResult::err(edited.error());

    const auto saved = repository.save(updated.state, updated.revision, kind, "{}", "{}",
                                       principal.id, revision);
    if (!saved) return EditResult::err(saved.error());
    return EditResult::ok(std::move(updated));
}

Result<ProjectSnapshot> appendImportedMedia(SqliteProjectRepository& repository,
                                            const ProjectState& state, std::int64_t revision,
                                            const std::filesystem::path& source, std::int64_t frames,
                                            const Principal& principal) {
    using EditResult = Result<ProjectSnapshot>;
    if (revision < 0 || revision == std::numeric_limits<std::int64_t>::max()) {
        return EditResult::err(ErrorCode::ValidationFailed, "项目修订无效");
    }
    AddClipCommand clip;
    clip.assetId = Uuid::generate();
    clip.sourceLength = frames;
    StoredProject updated{state, revision + 1, {{clip.assetId, source}}};
    const auto applied = TimelineEditor::apply(updated.state, clip);
    if (!applied) return EditResult::err(applied.error());
    const auto saved = repository.saveSnapshot(updated, "import_media", "{}", "{}", principal.id, revision);
    if (!saved) return EditResult::err(saved.error());
    return EditResult::ok({std::move(updated.state), updated.revision});
}

}  // namespace de
