#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "drama/Rational.h"

namespace de {

// ---------------------------------------------------------------------------
// Time contract (spec section 3)
//
// Project time is an int64 frame index on the half-open interval [a, b).
// Nothing in the domain stores seconds; seconds exist only for display and for
// the SRT boundary conversions below. All integer math avoids __int128 so the
// same translation units build with MSVC and clang.
// ---------------------------------------------------------------------------

// Greatest number of frames the P0 timeline may address (12 hours at 60 fps).
constexpr std::int64_t kMaxTimelineFrames = 12LL * 60 * 60 * 60;

// floor(a * b / c) for a >= 0, b >= 0, c > 0. Returns false on overflow.
bool mulDivFloorChecked(std::int64_t a, std::int64_t b, std::int64_t c,
                        std::int64_t& out);

// Same, with the precondition that the product fits in int64.
std::int64_t mulDivFloor(std::int64_t a, std::int64_t b, std::int64_t c);

// ceil(a * b / c) for a >= 0, b >= 0, c > 0.
std::int64_t mulDivCeil(std::int64_t a, std::int64_t b, std::int64_t c);

// Sample boundary of frame n: floor(n * D * rate / N). Used for both the
// segment start and the segment end so that length is always the difference of
// two absolute boundaries (no drift accumulation).
std::int64_t frameToSample(std::int64_t frame, Rational fps, int sampleRate);

// Absolute sample count covered by [beginFrame, endFrame).
std::int64_t framesToSamples(std::int64_t beginFrame, std::int64_t endFrame,
                             Rational fps, int sampleRate);

// Exact seconds of frame n: n * den / num.
WideRational frameToSeconds(std::int64_t frame, Rational fps);

// floor of a rational number of seconds onto the project frame grid.
std::int64_t secondsToFrameFloor(const WideRational& seconds, Rational fps);
// ceil, used for SRT end timestamps so a caption never loses its last frame.
std::int64_t secondsToFrameCeil(const WideRational& seconds, Rational fps);

std::int64_t secondsToMsFloor(const WideRational& seconds);
std::int64_t secondsToMsCeil(const WideRational& seconds);

// Non-drop-frame display "HH:MM:SS:FF". Drop-frame display is P1.
std::string formatTimecode(std::int64_t frame, Rational fps);

}  // namespace de
