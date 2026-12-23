#include "drama/Model.h"

#include <algorithm>

namespace de {

std::int64_t ProjectState::primaryDuration() const {
    std::int64_t total = 0;
    for (const auto& s : primary) total += s.lengthFrames;
    return total;
}

std::optional<std::int64_t> ProjectState::primaryStart(const Uuid& segmentId) const {
    std::int64_t cursor = 0;
    for (const auto& s : primary) {
        if (s.id == segmentId) return cursor;
        cursor += s.lengthFrames;
    }
    return std::nullopt;
}

std::size_t ProjectState::primaryIndex(const Uuid& segmentId) const {
    for (std::size_t i = 0; i < primary.size(); ++i) {
        if (primary[i].id == segmentId) return i;
    }
    return npos;
}

const Segment* ProjectState::findPrimary(const Uuid& segmentId) const {
    const std::size_t i = primaryIndex(segmentId);
    return i == npos ? nullptr : &primary[i];
}

Segment* ProjectState::findPrimary(const Uuid& segmentId) {
    const std::size_t i = primaryIndex(segmentId);
    return i == npos ? nullptr : &primary[i];
}

const ConnectedClip* ProjectState::findConnected(const Uuid& clipId) const {
    for (const auto& c : connected) {
        if (c.id == clipId) return &c;
    }
    return nullptr;
}

ConnectedClip* ProjectState::findConnected(const Uuid& clipId) {
    for (auto& c : connected) {
        if (c.id == clipId) return &c;
    }
    return nullptr;
}

std::optional<std::int64_t> ProjectState::connectedStart(
    const ConnectedClip& clip) const {
    const auto hostStart = primaryStart(clip.hostId);
    if (!hostStart) return std::nullopt;
    return *hostStart + clip.hostOffsetFrames - clip.childOffsetFrames;
}

std::vector<const ConnectedClip*> ProjectState::childrenOf(const Uuid& hostId) const {
    std::vector<const ConnectedClip*> out;
    for (const auto& c : connected) {
        if (c.hostId == hostId) out.push_back(&c);
    }
    return out;
}

std::int64_t ProjectState::timelineEnd() const {
    std::int64_t end = primaryDuration();
    for (const auto& c : connected) {
        const auto start = connectedStart(c);
        if (!start) continue;
        end = std::max(end, *start + c.lengthFrames);
    }
    return end;
}

std::optional<std::int64_t> ProjectState::startOf(const Uuid& clipId) const {
    if (auto s = primaryStart(clipId)) return s;
    if (const auto* c = findConnected(clipId)) return connectedStart(*c);
    return std::nullopt;
}

std::optional<std::int64_t> ProjectState::endOf(const Uuid& clipId) const {
    if (const auto* s = findPrimary(clipId)) {
        const auto start = primaryStart(clipId);
        return start ? std::optional<std::int64_t>(*start + s->lengthFrames)
                     : std::nullopt;
    }
    if (const auto* c = findConnected(clipId)) {
        const auto start = connectedStart(*c);
        return start ? std::optional<std::int64_t>(*start + c->lengthFrames)
                     : std::nullopt;
    }
    return std::nullopt;
}

bool ProjectState::hasClip(const Uuid& clipId) const {
    return findPrimary(clipId) != nullptr || findConnected(clipId) != nullptr;
}

}  // namespace de
