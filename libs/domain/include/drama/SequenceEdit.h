#pragma once

#include "drama/TimelineEditor.h"

namespace de {

// UI hit tests resolve to project frames. This adapter turns them into stable
// segment IDs and source windows before the kernel validates the change.
enum class Lane { Primary, Overlay, Music, Titles };

struct SequenceClip {
    Uuid id;
    Lane lane{Lane::Primary};
    std::int64_t start{0};
    std::int64_t length{0};
    ClipMedia media{};
    std::string name;
    double gain{0};
    bool muted{false};
    int zOrder{0};  // V1 = 0, V2 and above = 1, 2, ...; A1 and below = -1, -2, ...
};

class SequenceEdit {
public:
    // Round an absolute boundary to the nearest target frame, ties upward.
    // Returns -1 for an invalid rate or an out-of-range input or result.
    static std::int64_t convertFrame(std::int64_t frame, Rational from, Rational to);
    static Result<Uuid> changeRate(ProjectState& project, Rational fps);
    static std::vector<SequenceClip> clips(const ProjectState& project);
    static Result<Uuid> add(ProjectState& project, Lane lane, const ClipMedia& media,
                            const std::string& name, std::int64_t start, bool magnetic = true,
                            int zOrder = 0);
    static Result<Uuid> caption(ProjectState& project, Uuid id, const std::string& text,
                                std::int64_t start, std::int64_t length);
    static Result<Uuid> move(ProjectState& project, const SequenceClip& clip, std::int64_t start,
                             bool magnetic = true);
    static Result<Uuid> moveGroup(ProjectState& project, const std::vector<Uuid>& ids, std::int64_t delta);
    static Result<Uuid> moveToTrack(ProjectState& project, const SequenceClip& clip,
                                    int zOrder, std::int64_t start);
    static Result<Uuid> trim(ProjectState& project, const SequenceClip& clip, std::int64_t left,
                             std::int64_t right, std::int64_t available, bool pinOrphans = false,
                             bool magnetic = true);
    static Result<Uuid> retime(ProjectState& project, const SequenceClip& clip, double speed);
    static Result<Uuid> split(ProjectState& project, const SequenceClip& clip, std::int64_t frame);
    static Result<Uuid> freeze(ProjectState& project, const SequenceClip& clip, std::int64_t frame,
                               const ClipMedia& still, const std::string& name, Uuid& continuation);
    static Result<Uuid> replaceWindow(ProjectState& project, const SequenceClip& clip,
                                      const ClipMedia& media, const std::string& name);
    static Result<Uuid> marker(ProjectState& project, Uuid id, std::int64_t frame, const std::string& text);
    static Result<Uuid> duplicate(ProjectState& project, const SequenceClip& clip);
    static Result<Uuid> removeRow(ProjectState& project, const std::vector<SequenceClip>& clips);
    static Result<Uuid> remove(ProjectState& project, const SequenceClip& clip, AttachedPolicy policy);
};

} // namespace de
