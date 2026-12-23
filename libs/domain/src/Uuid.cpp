#include "drama/Uuid.h"

#include <cstdio>
#include <random>

namespace de {
namespace {

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

std::optional<Uuid> Uuid::parse(std::string_view text) {
    if (text.size() != 36) return std::nullopt;
    Uuid out{};
    std::size_t byteIndex = 0;
    int nibble = 0;
    std::uint8_t current = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '-') {
            if (i != 8 && i != 13 && i != 18 && i != 23) return std::nullopt;
            continue;
        }
        const int v = hexValue(c);
        if (v < 0) return std::nullopt;
        current = static_cast<std::uint8_t>((current << 4) | static_cast<std::uint8_t>(v));
        if (++nibble == 2) {
            if (byteIndex >= 16) return std::nullopt;
            out.bytes[byteIndex++] = current;
            nibble = 0;
            current = 0;
        }
    }
    if (byteIndex != 16) return std::nullopt;
    return out;
}

Uuid Uuid::generate() {
    // Random v4. Reproducibility is not required by the contract; stable
    // ordering comes from operator<, not from creation order.
    static thread_local std::mt19937_64 rng{std::random_device{}()};
    Uuid out{};
    for (std::size_t i = 0; i < 2; ++i) {
        const std::uint64_t v = rng();
        for (std::size_t b = 0; b < 8; ++b) {
            out.bytes[i * 8 + b] = static_cast<std::uint8_t>((v >> (8 * b)) & 0xFFu);
        }
    }
    out.bytes[6] = static_cast<std::uint8_t>((out.bytes[6] & 0x0Fu) | 0x40u);  // version 4
    out.bytes[8] = static_cast<std::uint8_t>((out.bytes[8] & 0x3Fu) | 0x80u);  // variant
    return out;
}

Uuid Uuid::nil() { return Uuid{}; }

bool Uuid::isNil() const {
    for (auto b : bytes) {
        if (b != 0) return false;
    }
    return true;
}

std::string Uuid::str() const {
    static const char* kHex = "0123456789abcdef";
    std::string out;
    out.reserve(36);
    for (std::size_t i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out.push_back('-');
        out.push_back(kHex[bytes[i] >> 4]);
        out.push_back(kHex[bytes[i] & 0x0F]);
    }
    return out;
}

}  // namespace de
