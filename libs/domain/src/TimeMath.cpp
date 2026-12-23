#include "drama/TimeMath.h"

#include <cstdio>
#include <limits>
#include <numeric>

namespace de {
namespace {

constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();

bool mulOverflows(std::int64_t a, std::int64_t b) {
    if (a == 0 || b == 0) return false;
    return a > kInt64Max / b;
}

// floor(a*b/c) on operands already reduced against c.
struct Reduced {
    std::int64_t a, b, c;
};

Reduced reduceAgainstDenominator(std::int64_t a, std::int64_t b, std::int64_t c) {
    std::int64_t g = std::gcd(a, c);
    if (g > 1) {
        a /= g;
        c /= g;
    }
    g = std::gcd(b, c);
    if (g > 1) {
        b /= g;
        c /= g;
    }
    return Reduced{a, b, c};
}

}  // namespace

bool mulDivFloorChecked(std::int64_t a, std::int64_t b, std::int64_t c,
                        std::int64_t& out) {
    if (c <= 0 || a < 0 || b < 0) return false;
    const Reduced r = reduceAgainstDenominator(a, b, c);
    const std::int64_t q = r.a / r.c;
    const std::int64_t rem = r.a % r.c;
    if (mulOverflows(q, r.b)) return false;
    if (mulOverflows(rem, r.b)) return false;
    const std::int64_t hi = q * r.b;
    const std::int64_t lo = (rem * r.b) / r.c;
    if (hi > kInt64Max - lo) return false;
    out = hi + lo;
    return true;
}

std::int64_t mulDivFloor(std::int64_t a, std::int64_t b, std::int64_t c) {
    std::int64_t out = 0;
    if (!mulDivFloorChecked(a, b, c, out)) {
        // Only reachable outside the documented project limits; clamp rather
        // than wrap so a corrupted input cannot silently produce a negative
        // frame index.
        return kInt64Max;
    }
    return out;
}

std::int64_t mulDivCeil(std::int64_t a, std::int64_t b, std::int64_t c) {
    const std::int64_t floorValue = mulDivFloor(a, b, c);
    const Reduced r = reduceAgainstDenominator(a, b, c);
    const bool exact = ((r.a % r.c) * (r.b % r.c)) % r.c == 0;
    return exact ? floorValue : floorValue + 1;
}

std::int64_t frameToSample(std::int64_t frame, Rational fps, int sampleRate) {
    if (frame <= 0) return 0;
    if (sampleRate <= 0 || !isPositive(fps)) return 0;
    return mulDivFloor(frame, static_cast<std::int64_t>(fps.den) * sampleRate,
                       fps.num);
}

std::int64_t framesToSamples(std::int64_t beginFrame, std::int64_t endFrame,
                             Rational fps, int sampleRate) {
    if (endFrame <= beginFrame) return 0;
    return frameToSample(endFrame, fps, sampleRate) -
           frameToSample(beginFrame, fps, sampleRate);
}

WideRational frameToSeconds(std::int64_t frame, Rational fps) {
    if (!isPositive(fps) || frame <= 0) return WideRational{0, 1};
    std::int64_t num = frame * static_cast<std::int64_t>(fps.den);
    std::int64_t den = fps.num;
    const std::int64_t g = std::gcd(num, den);
    if (g > 1) {
        num /= g;
        den /= g;
    }
    return WideRational{num, den};
}

std::int64_t secondsToFrameFloor(const WideRational& seconds, Rational fps) {
    if (seconds.num <= 0) return 0;
    if (!isPositive(fps) || seconds.den <= 0) return 0;
    const std::int64_t denominator = seconds.den * static_cast<std::int64_t>(fps.den);
    return mulDivFloor(seconds.num, fps.num, denominator);
}

std::int64_t secondsToFrameCeil(const WideRational& seconds, Rational fps) {
    if (seconds.num <= 0) return 0;
    if (!isPositive(fps) || seconds.den <= 0) return 0;
    const std::int64_t denominator = seconds.den * static_cast<std::int64_t>(fps.den);
    return mulDivCeil(seconds.num, fps.num, denominator);
}

std::int64_t secondsToMsFloor(const WideRational& seconds) {
    if (seconds.num <= 0) return 0;
    return mulDivFloor(seconds.num, 1000, seconds.den);
}

std::int64_t secondsToMsCeil(const WideRational& seconds) {
    if (seconds.num <= 0) return 0;
    return mulDivCeil(seconds.num, 1000, seconds.den);
}

std::string formatTimecode(std::int64_t frame, Rational fps) {
    if (!isPositive(fps)) return "00:00:00:00";
    if (frame < 0) frame = 0;
    const std::int64_t nominal =
        (static_cast<std::int64_t>(fps.num) + fps.den / 2) / fps.den;
    if (nominal <= 0) return "00:00:00:00";
    const std::int64_t ff = frame % nominal;
    const std::int64_t totalSeconds = frame / nominal;
    const std::int64_t ss = totalSeconds % 60;
    const std::int64_t mm = (totalSeconds / 60) % 60;
    const std::int64_t hh = totalSeconds / 3600;
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%02lld:%02lld:%02lld:%02lld",
                  static_cast<long long>(hh), static_cast<long long>(mm),
                  static_cast<long long>(ss), static_cast<long long>(ff));
    return std::string(buffer);
}

}  // namespace de
