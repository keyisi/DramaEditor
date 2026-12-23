#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace de {

// Local IPC framing between the desktop app and the MCP bridge.
//
// Wire layout (little endian):
//   [0..3]  uint32 type    1=request 2=response 3=event
//   [4..7]  uint32 length  payload byte count, must be <= kMaxFrameBytes
//   [8..]   UTF-8 JSON payload
//
// A frame is atomic: a reader either has the whole payload or has nothing. This
// is what keeps "half a JSON-RPC message" from ever reaching the app.
constexpr std::uint32_t kMaxFrameBytes = 1u << 20;  // 1 MiB, per spec section 8

enum class FrameType : std::uint32_t { Request = 1, Response = 2, Event = 3 };

struct Frame {
    FrameType type{FrameType::Request};
    std::string payload;  // UTF-8 JSON
};

std::string encodeFrame(const Frame& frame);

enum class DecodeStatus { NeedMore, Invalid, Ok };

struct DecodeResult {
    DecodeStatus status{DecodeStatus::NeedMore};
    Frame frame{};
    std::size_t consumed{0};
    std::string error;
};

// Attempts to decode exactly one frame from the front of `buffer`.
DecodeResult decodeFrame(std::string_view buffer);

}  // namespace de
