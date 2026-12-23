#pragma once

#include <cstdint>
#include <optional>

namespace de {

// Project frame rate as an exact positive rational, e.g. 24000/1001.
// Locked after project creation (spec section 3).
struct Rational {
    std::int32_t num{1};
    std::int32_t den{1};
};

// Wider sibling used for intermediate time values, where num/den can exceed
// int32 (a 12-hour project at 60 fps is 2 592 000 frames; times 1001 overflows).
struct WideRational {
    std::int64_t num{0};
    std::int64_t den{1};
};

// Returns nullopt for a non-positive or zero-valued ratio.
std::optional<Rational> makeRational(std::int64_t num, std::int64_t den);

bool isPositive(const Rational& r);
Rational reduced(const Rational& r);
double toDouble(const Rational& r);

bool operator==(const Rational& a, const Rational& b);
bool operator!=(const Rational& a, const Rational& b);

// The presets offered at project creation (spec section 3).
constexpr Rational kFps24{24, 1};
constexpr Rational kFps25{25, 1};
constexpr Rational kFps30{30, 1};
constexpr Rational kFps50{50, 1};
constexpr Rational kFps60{60, 1};
constexpr Rational kFps23976{24000, 1001};
constexpr Rational kFps2997{30000, 1001};
constexpr Rational kFps5994{60000, 1001};

}  // namespace de
