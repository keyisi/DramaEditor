#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "drama/Result.h"
#include "drama/ipc/Frame.h"

namespace de {

// Server side of the app <-> bridge pipe.
//
// Only a client running as the same user may connect: the pipe is created with a
// DACL that grants access to the owner only, and the pairing credential is
// verified *after* the connection as a second factor (spec section 7,
// "传输与身份"). Malicious code already running as this user is inside the host
// threat boundary and explicitly out of scope.
class PipeServer {
public:
    struct Options {
        std::string pipeName;  // e.g. "drama-editor-<libraryUuid>"
        std::size_t maxFrameBytes{kMaxFrameBytes};
    };

    PipeServer() = default;
    ~PipeServer();

    PipeServer(PipeServer&& other) noexcept;
    PipeServer& operator=(PipeServer&& other) noexcept;
    PipeServer(const PipeServer&) = delete;
    PipeServer& operator=(const PipeServer&) = delete;

    static Result<PipeServer> create(const Options& options);

    // Blocks until a client connects or the pipe is closed.
    Result<void> acceptClient();

    Result<std::optional<Frame>> readFrame();
    Result<void> writeFrame(const Frame& frame);

    void close();

private:
    void* handle_{nullptr};  // HANDLE on Windows, nullptr elsewhere
    std::size_t maxFrameBytes_{kMaxFrameBytes};
};

}  // namespace de
