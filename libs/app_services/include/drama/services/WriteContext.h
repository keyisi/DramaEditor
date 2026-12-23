#pragma once

#include <cstdint>
#include <string>

#include "drama/Uuid.h"

namespace de {

// Who is asking. Always constructed by a trusted entry point (the Qt adaptor or
// the IPC pipe server), never from client-supplied metadata: the name a client
// puts in its MCP metadata is display-only (spec section 7, "配对").
struct Principal {
    std::string id;
    std::string displayName;
    std::string channel;  // "ui" | "mcp" | "worker"
};

struct ScopeId {
    enum class Type { Library, Event, Project };
    Type type{Type::Project};
    Uuid id{};

    static ScopeId project(const Uuid& id) { return ScopeId{Type::Project, id}; }
};

using IdempotencyKey = Uuid;

// The single write envelope. Every mutation carries the revision it was based
// on, a deduplication key, and optionally an approval id for high-impact calls.
struct WriteContext {
    Principal principal{};
    ScopeId scope{};
    std::int64_t expectedRevision{0};
    IdempotencyKey requestKey{};
    std::string approvalId;  // empty when no approval is required
};

}  // namespace de
