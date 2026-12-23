#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "drama/Model.h"
#include "drama/Result.h"
#include "drama/services/IEditorService.h"
#include "drama/services/WriteContext.h"

namespace de {

// In-memory reference implementation of IEditorService.
//
// It exists to make the vertical slice runnable before the SQLite repository is
// wired in, and it is the executable definition of the transaction contract:
// revision check -> idempotency lookup -> apply -> commit -> receipt.
//
// History keeps before/after timeline pairs (see docs/adr/0002). That is a
// deliberate P0 trade-off: correct and cheap to reason about, to be narrowed to
// per-command patches once a real project is profiled.
class EditorService final : public IEditorService {
public:
    EditorService() = default;

    // Library/event bootstrap for the first vertical slice.
    Result<Uuid> createProject(const Uuid& eventId, const std::string& name,
                               Rational fps, int width, int height);

    Result<ProjectSnapshot> read(const ProjectQuery& query,
                                 const Principal& principal) override;
    Result<Impact> preview(const EditCommand& command,
                           const WriteContext& context) override;
    Result<EditReceipt> execute(const EditCommand& command,
                                const WriteContext& context) override;
    Result<EditReceipt> historyStep(const Uuid& projectId,
                                    HistoryDirection direction,
                                    std::int64_t expectedHistoryId,
                                    const WriteContext& context) override;

    std::vector<ProjectProfile> listProjects() const;

private:
    struct HistoryEntry {
        std::int64_t id{0};
        ProjectState before{};
        ProjectState after{};
        std::string authorChannel;
        std::string authorId;
    };

    struct IdempotencyRecord {
        std::string requestDigest;
        EditReceipt receipt{};
    };

    struct ProjectEntry {
        ProjectState state{};
        std::int64_t revision{0};
        std::vector<HistoryEntry> history{};
        // Number of entries currently applied; the redo branch lives above it.
        std::size_t applied{0};
        std::map<IdempotencyKey, IdempotencyRecord> idempotency{};
    };

    ProjectEntry* find(const Uuid& projectId);
    const ProjectEntry* find(const Uuid& projectId) const;

    static std::string digest(const EditCommand& command,
                              const WriteContext& context);

    std::map<Uuid, ProjectEntry> projects_{};
    std::int64_t nextHistoryId_{1};
};

}  // namespace de
