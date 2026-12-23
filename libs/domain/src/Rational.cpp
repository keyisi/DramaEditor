#include "drama/Rational.h"

#include <numeric>

namespace de {

std::optional<Rational> makeRational(std::int64_t num, std::int64_t den) {
    if (num <= 0 || den <= 0) return std::nullopt;
    const auto g = std::gcd(num, den);
    const auto n = num / g;
    const auto d = den / g;
    constexpr std::int64_t kMaxI32 = 2147483647LL;
    if (n > kMaxI32 || d > kMaxI32) return std::nullopt;
    return Rational{static_cast<std::int32_t>(n), static_cast<std::int32_t>(d)};
}

bool isPositive(const Rational& r) { return r.num > 0 && r.den > 0; }

Rational reduced(const Rational& r) {
    if (!isPositive(r)) return Rational{1, 1};
    const auto g = std::gcd(static_cast<std::int64_t>(r.num),
                            static_cast<std::int64_t>(r.den));
    return Rational{static_cast<std::int32_t>(r.num / g),
                    static_cast<std::int32_t>(r.den / g)};
}

double toDouble(const Rational& r) {
    return static_cast<double>(r.num) / static_cast<double>(r.den);
}

bool operator==(const Rational& a, const Rational& b) {
    return static_cast<std::int64_t>(a.num) * b.den ==
           static_cast<std::int64_t>(b.num) * a.den;
}

bool operator!=(const Rational& a, const Rational& b) { return !(a == b); }

}  // namespace de
