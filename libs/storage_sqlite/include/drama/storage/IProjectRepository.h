#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "drama/Model.h"
#include "drama/Result.h"

namespace de {

struct LibraryManifest {
    std::string formatId;      // "dramalib"
    Uuid libraryId{};
    int formatMajor{1};
    std::string createdWith;
};

// Persistence contract. Deliberately narrow: the repository stores whole
// timeline revisions produced by the domain, it never edits them itself.
class IProjectRepository {
public:
    virtual ~IProjectRepository() = default;

    virtual Result<LibraryManifest> manifest() = 0;

    virtual Result<ProjectState> load(const Uuid& projectId) = 0;

    // Commits a fully validated state plus its history patch in one transaction
    // together with the revision bump.
    virtual Result<void> save(const ProjectState& state, std::int64_t revision,
                              const std::string& commandKind,
                              const std::string& patchForward,
                              const std::string& patchBackward,
                              const std::string& author,
                              std::optional<std::int64_t> expectedRevision = std::nullopt) = 0;

    virtual Result<std::int64_t> currentRevision(const Uuid& projectId) = 0;
};

}  // namespace de
