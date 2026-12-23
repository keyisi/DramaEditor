#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "drama/Model.h"
#include "drama/Uuid.h"

namespace de {

// ---------------------------------------------------------------------------
// Placement (spec section 8): the single vocabulary shared by the UI drop
// handler, the MCP `add_clip` / `move_clip` tools, and the domain.
// ---------------------------------------------------------------------------
struct PrimaryPlacement {
    std::optional<Uuid> beforeSegmentId{};  // nullopt = append at the tail
};

struct ConnectedPlacement {
    Anchor anchor{};
    int zOrder{0};
};

using Placement = std::variant<PrimaryPlacement, ConnectedPlacement>;

// Explicit re-anchor request. Every affected clip id appears at most once and
// must be supplied when a host disappears and the user chooses to keep the
// child alive.
struct Reanchor {
    Uuid clipId{};
    Anchor anchor{};
};

enum class AttachedPolicy { Cascade, KeepGap, Reanchor };

struct AddClipCommand {
    Uuid assetId{};
    int streamIndex{0};
    std::int64_t sourceIn{0};
    std::int64_t sourceLength{0};
    Uuid roleId{};
    std::string name;
    Placement placement{PrimaryPlacement{}};
};

struct InsertGapCommand {
    std::optional<Uuid> beforeSegmentId{};
    std::int64_t lengthFrames{0};
};

struct MoveClipCommand {
    Uuid clipId{};
    Placement placement{PrimaryPlacement{}};
};

struct TrimClipCommand {
    Uuid clipId{};
    std::int64_t sourceIn{0};
    std::int64_t sourceLength{0};
    std::vector<Reanchor> reanchor{};
    // Zero selects the original 1:1 mapping, including for legacy callers.
    std::int64_t timelineLength{0};
};

struct SplitClipCommand {
    Uuid clipId{};
    std::int64_t atProjectFrame{0};
};

struct DeleteSegmentCommand {
    Uuid clipId{};
    AttachedPolicy policy{AttachedPolicy::Cascade};
    std::vector<Reanchor> reanchor{};
};

struct SetClipAudioCommand {
    Uuid clipId{};
    std::optional<double> gainDb{};
    std::optional<bool> muted{};
};

struct EditCaptionCommand {
    Caption caption;
    bool remove{false};
};

struct SubtitleCue {
    std::int64_t beginMs{0};
    std::int64_t endMs{0};
    std::string text;
};

struct ImportCaptionsCommand {
    std::vector<SubtitleCue> cues;
};

struct RelinkMediaCommand {
    Uuid previous;
    Uuid replacement;
    std::int64_t availableFrames{0};
    std::string oldName;
    std::string newName;
};

struct SetProjectInfoCommand {
    std::string name;
    int width{0};
    int height{0};
};

using EditCommand = std::variant<AddClipCommand, InsertGapCommand, MoveClipCommand,
                                 TrimClipCommand, SplitClipCommand,
                                 DeleteSegmentCommand, SetClipAudioCommand,
                                 EditCaptionCommand, SetProjectInfoCommand, ImportCaptionsCommand, RelinkMediaCommand>;

// ---------------------------------------------------------------------------
// Impact returned by preview()/execute(), shared by UI and MCP.
// ---------------------------------------------------------------------------
struct AnchorConflict {
    Uuid clipId{};
    std::string reason;
};

struct Impact {
    std::vector<Uuid> changedClips{};
    std::vector<AnchorConflict> anchorConflicts{};
    std::int64_t durationBefore{0};
    std::int64_t durationAfter{0};
    bool branchDisconnected{false};  // a host change drops an anchor chain
};

}  // namespace de
