#include "drama/ipc/PipeServer.h"

#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#include <sddl.h>

#include <string>
#endif

namespace de {

PipeServer::~PipeServer() { close(); }

PipeServer::PipeServer(PipeServer&& other) noexcept
    : handle_(other.handle_), maxFrameBytes_(other.maxFrameBytes_) {
    other.handle_ = nullptr;
}

PipeServer& PipeServer::operator=(PipeServer&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = other.handle_;
        maxFrameBytes_ = other.maxFrameBytes_;
        other.handle_ = nullptr;
    }
    return *this;
}

void PipeServer::close() {
#if defined(_WIN32)
    if (handle_ != nullptr) {
        auto* handle = static_cast<HANDLE>(handle_);
        FlushFileBuffers(handle);
        DisconnectNamedPipe(handle);
        CloseHandle(handle);
        handle_ = nullptr;
    }
#else
    handle_ = nullptr;
#endif
}

Result<PipeServer> PipeServer::create(const Options& options) {
#if defined(_WIN32)
    if (options.pipeName.empty()) {
        return Result<PipeServer>::err(ErrorCode::ValidationFailed, "管道名不能为空");
    }
    const std::wstring path = L"\\\\.\\pipe\\" + std::wstring(options.pipeName.begin(),
                                                             options.pipeName.end());

    // DACL: full access to the object owner only. "OW" is the owner-rights SID,
    // which resolves to the current user at creation time.
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;OW)", SDDL_REVISION_1,
                                                             &descriptor, nullptr) != FALSE) {
        attributes.lpSecurityDescriptor = descriptor;
    }

    const HANDLE handle =
        CreateNamedPipeW(path.c_str(), PIPE_ACCESS_DUPLEX,
                         PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT |
                             PIPE_REJECT_REMOTE_CLIENTS,
                         1, static_cast<DWORD>(options.maxFrameBytes),
                         static_cast<DWORD>(options.maxFrameBytes), 0, &attributes);
    if (descriptor != nullptr) LocalFree(descriptor);
    if (handle == INVALID_HANDLE_VALUE) {
        return Result<PipeServer>::err(ErrorCode::Internal, "创建命名管道失败");
    }

    PipeServer server;
    server.handle_ = handle;
    server.maxFrameBytes_ = options.maxFrameBytes;
    return Result<PipeServer>::ok(std::move(server));
#else
    (void)options;
    return Result<PipeServer>::err(ErrorCode::NotImplemented,
                                   "本机 IPC 目前仅实现 Windows 命名管道");
#endif
}

Result<void> PipeServer::acceptClient() {
#if defined(_WIN32)
    if (handle_ == nullptr) {
        return Result<void>::err(ErrorCode::Internal, "管道未创建");
    }
    auto* handle = static_cast<HANDLE>(handle_);
    if (ConnectNamedPipe(handle, nullptr) != FALSE ||
        GetLastError() == ERROR_PIPE_CONNECTED) {
        return Result<void>::ok();
    }
    return Result<void>::err(ErrorCode::Internal, "客户端连接失败");
#else
    return Result<void>::err(ErrorCode::NotImplemented, "本机 IPC 目前仅实现 Windows 命名管道");
#endif
}

Result<std::optional<Frame>> PipeServer::readFrame() {
#if defined(_WIN32)
    if (handle_ == nullptr) {
        return Result<std::optional<Frame>>::err(ErrorCode::Internal, "管道未创建");
    }
    auto* handle = static_cast<HANDLE>(handle_);

    // Read the 8-byte header, then exactly payload-length bytes.
    char header[8] = {};
    DWORD read = 0;
    if (ReadFile(handle, header, sizeof(header), &read, nullptr) == FALSE || read != 8) {
        return Result<std::optional<Frame>>::ok(std::nullopt);  // peer closed
    }
    Frame frame;
    frame.type = static_cast<FrameType>(
        static_cast<std::uint32_t>(static_cast<std::uint8_t>(header[0])) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(header[1])) << 8) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(header[2])) << 16) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(header[3])) << 24));
    const auto length = static_cast<std::uint32_t>(
        static_cast<std::uint8_t>(header[4])) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(header[5])) << 8) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(header[6])) << 16) |
        (static_cast<std::uint32_t>(static_cast<std::uint8_t>(header[7])) << 24);
    if (length > maxFrameBytes_) {
        return Result<std::optional<Frame>>::err(ErrorCode::ValidationFailed,
                                                 "报文超过上限");
    }
    frame.payload.resize(length);
    std::size_t offset = 0;
    while (offset < length) {
        if (ReadFile(handle, frame.payload.data() + offset, length - offset, &read,
                     nullptr) == FALSE ||
            read == 0) {
            return Result<std::optional<Frame>>::ok(std::nullopt);
        }
        offset += read;
    }
    return Result<std::optional<Frame>>::ok(std::optional<Frame>(std::move(frame)));
#else
    return Result<std::optional<Frame>>::err(ErrorCode::NotImplemented,
                                             "本机 IPC 目前仅实现 Windows 命名管道");
#endif
}

Result<void> PipeServer::writeFrame(const Frame& frame) {
#if defined(_WIN32)
    if (handle_ == nullptr) {
        return Result<void>::err(ErrorCode::Internal, "管道未创建");
    }
    const std::string bytes = encodeFrame(frame);
    DWORD written = 0;
    if (WriteFile(static_cast<HANDLE>(handle_), bytes.data(),
                  static_cast<DWORD>(bytes.size()), &written, nullptr) == FALSE ||
        written != bytes.size()) {
        return Result<void>::err(ErrorCode::Internal, "写入管道失败");
    }
    FlushFileBuffers(static_cast<HANDLE>(handle_));
    return Result<void>::ok();
#else
    (void)frame;
    return Result<void>::err(ErrorCode::NotImplemented, "本机 IPC 目前仅实现 Windows 命名管道");
#endif
}

}  // namespace de
