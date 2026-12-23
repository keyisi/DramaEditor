#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace de {

// 128-bit identifier used for every stable entity (library, event, project,
// segment, clip, job, idempotency key). Rendered as canonical lowercase UUID.
struct Uuid {
    std::array<std::uint8_t, 16> bytes{};

    static std::optional<Uuid> parse(std::string_view text);
    static Uuid generate();  // random v4
    static Uuid nil();

    std::string str() const;
    bool isNil() const;

    friend bool operator==(const Uuid& a, const Uuid& b) { return a.bytes == b.bytes; }
    friend bool operator!=(const Uuid& a, const Uuid& b) { return a.bytes != b.bytes; }
    friend bool operator<(const Uuid& a, const Uuid& b) { return a.bytes < b.bytes; }
};

}  // namespace de
