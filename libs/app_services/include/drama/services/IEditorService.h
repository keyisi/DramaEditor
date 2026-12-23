#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "drama/EditCommand.h"
#include "drama/Model.h"
#include "drama/Result.h"
#include "drama/services/WriteContext.h"

namespace de {

struct ProjectQuery {
    Uuid projectId{};
};

struct ProjectSnapshot {
    ProjectState state{};
    std::int64_t revision{0};
};

struct EditReceipt {
    std::int64_t revision{0};
    std::int64_t historyId{0};
    std::vector<Uuid> createdClips{};
    Impact impact{};
};

enum class HistoryDirection { Undo, Redo };

// Thin application boundary. The QML adaptor and the MCP bridge both talk to
// this interface and nothing else, which is what makes "同一套编辑命令" true
// (spec section 1).
class IEditorService {
public:
    virtual ~IEditorService() = default;

    virtual Result<ProjectSnapshot> read(const ProjectQuery& query,
                                         const Principal& principal) = 0;

    virtual Result<Impact> preview(const EditCommand& command,
                                   const WriteContext& context) = 0;

    virtual Result<EditReceipt> execute(const EditCommand& command,
                                        const WriteContext& context) = 0;

    // Undo/redo is a command of its own: it names the history entry it expects
    // to move, so an MCP call cannot silently undo a human edit.
    virtual Result<EditReceipt> historyStep(const Uuid& projectId,
                                            HistoryDirection direction,
                                            std::int64_t expectedHistoryId,
                                            const WriteContext& context) = 0;
};

}  // namespace de
