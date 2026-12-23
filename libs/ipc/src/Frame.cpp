#include "drama/ipc/Frame.h"

#include <array>

namespace de {
namespace {

constexpr std::size_t kHeaderBytes = 8;

void putU32(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>(value & 0xFFu));
    out.push_back(static_cast<char>((value >> 8) & 0xFFu));
    out.push_back(static_cast<char>((value >> 16) & 0xFFu));
    out.push_back(static_cast<char>((value >> 24) & 0xFFu));
}

std::uint32_t getU32(std::string_view buffer, std::size_t offset) {
    return static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer[offset])) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer[offset + 1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer[offset + 2])) << 16) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer[offset + 3])) << 24);
}

}  // namespace

std::string encodeFrame(const Frame& frame) {
    std::string out;
    out.reserve(kHeaderBytes + frame.payload.size());
    putU32(out, static_cast<std::uint32_t>(frame.type));
    putU32(out, static_cast<std::uint32_t>(frame.payload.size()));
    out.append(frame.payload);
    return out;
}

DecodeResult decodeFrame(std::string_view buffer) {
    DecodeResult result;
    if (buffer.size() < kHeaderBytes) {
        result.status = DecodeStatus::NeedMore;
        return result;
    }
    const std::uint32_t rawType = getU32(buffer, 0);
    const std::uint32_t length = getU32(buffer, 4);
    if (rawType < 1 || rawType > 3) {
        result.status = DecodeStatus::Invalid;
        result.error = "未知报文类型";
        return result;
    }
    if (length > kMaxFrameBytes) {
        result.status = DecodeStatus::Invalid;
        result.error = "报文超过 1 MiB 上限";
        return result;
    }
    if (buffer.size() < kHeaderBytes + length) {
        result.status = DecodeStatus::NeedMore;
        return result;
    }
    result.status = DecodeStatus::Ok;
    result.frame.type = static_cast<FrameType>(rawType);
    result.frame.payload.assign(buffer.substr(kHeaderBytes, length));
    result.consumed = kHeaderBytes + length;
    return result;
}

}  // namespace de
