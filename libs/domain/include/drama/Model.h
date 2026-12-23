#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "drama/Rational.h"
#include "drama/Uuid.h"

namespace de {

// ---------------------------------------------------------------------------
// Persisted media model (spec section 4, "实体")
// ---------------------------------------------------------------------------

enum class MediaState { Online, Offline, Unprobed };
enum class RoleCategory { Dialogue, Music, Effects, Video };

struct Role {
    Uuid id{};
    std::string name;
    RoleCategory category{RoleCategory::Dialogue};
    bool muted{false};
};

struct Marker {
    Uuid id{};
    std::int64_t frame{0};
    std::string text;
};

// Captions are bound to project-absolute time and live on a single track in P0:
// no overlap allowed, and ripple edits keep their absolute position.
struct Caption {
    Uuid id{};
    std::int64_t beginFrame{0};
    std::int64_t endFrame{0};
    std::string language{"zh"};
    std::string text;
};

// ---------------------------------------------------------------------------
// Timeline
// ---------------------------------------------------------------------------

enum class SegmentKind { Clip, Gap };

// Source window on the asset grid: [sourceIn, sourceIn + sourceLength).
struct ClipMedia {
    Uuid assetId{};
    int streamIndex{0};
    std::int64_t sourceIn{0};
    std::int64_t sourceLength{0};

    bool isSet() const { return !assetId.isNil(); }
};

// An element of the primary story line. Consecutive elements always form a
// contiguous run starting at frame 0; the position of an element is therefore
// the prefix sum of the lengths before it, and is never stored.
struct Segment {
    Uuid id{};
    SegmentKind kind{SegmentKind::Clip};
    ClipMedia media{};
    std::string name;
    Uuid roleId{};
    double gainDb{0.0};
    bool muted{false};
    std::int64_t lengthFrames{0};

    bool isGap() const { return kind == SegmentKind::Gap; }
};

// A connected clip hangs off a primary segment:
//   start = hostStart + hostOffsetFrames - childOffsetFrames
// Both offsets are validated against their own half-open intervals.
struct ConnectedClip {
    Uuid id{};
    Uuid hostId{};
    std::int64_t hostOffsetFrames{0};
    std::int64_t childOffsetFrames{0};
    ClipMedia media{};
    std::string name;
    Uuid roleId{};
    double gainDb{0.0};
    bool muted{false};
    std::int64_t lengthFrames{0};
    int zOrder{0};
};

struct Anchor {
    Uuid hostId{};
    std::int64_t hostOffsetFrames{0};
    std::int64_t childOffsetFrames{0};
};

struct ProjectProfile {
    Uuid projectId{};
    Uuid eventId{};
    std::string name;
    Rational fps{30000, 1001};
    int width{1920};
    int height{1080};
    std::string colorSpec{"rec709"};
    int audioRate{48000};
};

// Immutable-ish snapshot of one project at one revision. Every command receives
// a copy, mutates it, and only a fully validated result is committed.
class ProjectState {
public:
    ProjectProfile profile{};
    std::vector<Segment> primary{};
    std::vector<ConnectedClip> connected{};
    std::vector<Role> roles{};
    std::vector<Marker> markers{};
    std::vector<Caption> captions{};

    // --- primary queries -----------------------------------------------------
    std::int64_t primaryDuration() const;
    std::int64_t timelineEnd() const;
    std::optional<std::int64_t> primaryStart(const Uuid& segmentId) const;
    const Segment* findPrimary(const Uuid& segmentId) const;
    Segment* findPrimary(const Uuid& segmentId);
    std::size_t primaryIndex(const Uuid& segmentId) const;  // npos when absent

    // --- connected queries ---------------------------------------------------
    const ConnectedClip* findConnected(const Uuid& clipId) const;
    ConnectedClip* findConnected(const Uuid& clipId);
    std::optional<std::int64_t> connectedStart(const ConnectedClip& clip) const;
    std::vector<const ConnectedClip*> childrenOf(const Uuid& hostId) const;

    // --- generic -------------------------------------------------------------
    // Absolute start of any clip id (primary or connected).
    std::optional<std::int64_t> startOf(const Uuid& clipId) const;
    // Absolute end, allowing connected clips to overhang the primary tail.
    std::optional<std::int64_t> endOf(const Uuid& clipId) const;
    bool hasClip(const Uuid& clipId) const;

    static constexpr std::size_t npos = static_cast<std::size_t>(-1);
};

}  // namespace de
