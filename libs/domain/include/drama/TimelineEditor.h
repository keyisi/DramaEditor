#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "drama/EditCommand.h"
#include "drama/Model.h"
#include "drama/Result.h"

namespace de {

// The timeline kernel. Pure, synchronous, no I/O, no Qt, no allocation policy
// assumptions. Every mutation of a ProjectState goes through apply() so that
// the QML UI, the importer and the MCP bridge all share one set of invariants:
//
//   1. primary is a contiguous run from frame 0, positions are derived
//   2. segment length is a positive integer frame count
//   3. a connected clip's anchor survives host head-trims or is explicitly
//      re-anchored; it never silently drifts
//   4. a connected clip's absolute start is never negative
class TimelineEditor {
public:
    // Applies in place. On failure `project` is left untouched (the caller
    // passes a copy; this function still validates before mutating).
    static Result<Impact> apply(ProjectState& project, const EditCommand& command);

    // Place a primary add/move/trim without rippling unrelated shots.
    static Result<Uuid> applyAtFrame(ProjectState& project, const EditCommand& command,
                                     std::int64_t start);

    // Dry run on a copy; used by drag previews and by MCP `preview`.
    static Result<Impact> preview(const ProjectState& project,
                                  const EditCommand& command);
};

}  // namespace de
