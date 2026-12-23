#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace de {

// Stable application error codes (spec section 7, "错误、作业与通知").
// The wire name is what MCP clients see; keep it in sync with
// contracts/mcp/v1/tools.json.
enum class ErrorCode {
    ValidationFailed,
    NotFound,
    Forbidden,
    RevisionMismatch,
    AnchorConflict,
    ApprovalRequired,
    ApprovalDenied,
    IdempotencyConflict,
    SourceOffline,
    SourceChanged,
    UnsupportedMedia,
    OutputExists,
    Busy,
    Internal,
    NotImplemented,
};

const char* toWireCode(ErrorCode code);

struct Error {
    ErrorCode code{ErrorCode::Internal};
    std::string message;      // Chinese, user facing
    std::string field;        // optional offending field name
    std::int64_t currentRevision{-1};
    bool retryable{false};
    std::string approvalId;
    std::string traceId;
};

// Result<T> mirrors the C++20 shape sketched in spec section 5. It is
// deliberately allocation-free for the success path and carries no exceptions:
// all domain failures must be diagnosable values, never throws.
template <typename T>
class Result {
public:
    static Result ok(T value) {
        Result r;
        r.value_.emplace(std::move(value));
        return r;
    }
    static Result err(ErrorCode code, std::string message, std::string field = {}) {
        Result r;
        r.error_.code = code;
        r.error_.message = std::move(message);
        r.error_.field = std::move(field);
        return r;
    }
    static Result err(Error error) {
        Result r;
        r.error_ = std::move(error);
        return r;
    }

    bool isOk() const noexcept { return value_.has_value(); }
    explicit operator bool() const noexcept { return isOk(); }

    const T& value() const { return *value_; }
    T& value() { return *value_; }
    T take() { return std::move(*value_); }
    const Error& error() const { return error_; }

private:
    std::optional<T> value_{};
    Error error_{};
};

template <>
class Result<void> {
public:
    static Result ok() { return Result{}; }
    static Result err(ErrorCode code, std::string message, std::string field = {}) {
        Result r;
        r.ok_ = false;
        r.error_.code = code;
        r.error_.message = std::move(message);
        r.error_.field = std::move(field);
        return r;
    }
    static Result err(Error error) {
        Result r;
        r.ok_ = false;
        r.error_ = std::move(error);
        return r;
    }

    bool isOk() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok_; }
    const Error& error() const { return error_; }

private:
    bool ok_{true};
    Error error_{};
};

}  // namespace de
