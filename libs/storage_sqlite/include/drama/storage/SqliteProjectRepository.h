#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "drama/storage/IProjectRepository.h"

namespace de {

struct StoredAssetPath {
    Uuid id;
    std::filesystem::path path;
};

struct StoredProject {
    ProjectState state;
    std::int64_t revision{0};
    std::vector<StoredAssetPath> assets;
    // Latest desktop presentation settings, stored in the same history row
    // and transaction as the timeline. Empty for legacy projects.
    std::string workspaceData{};
};

struct StoredProjectSummary {
    Uuid id;
    std::string name;
    std::int64_t revision{0};
};

// SQLite-backed library.
//
// Builds without SQLite are allowed (the headless-domain preset does exactly
// that): every method then returns NOT_IMPLEMENTED with an explanatory message,
// so the rest of the app still links and the vertical slice can run against
// EditorService's in-memory store.
class SqliteProjectRepository final : public IProjectRepository {
public:
    struct OpenOptions {
        std::filesystem::path libraryDirectory;
        bool createIfMissing{false};
        bool readOnly{false};
    };

    static Result<SqliteProjectRepository> open(const OpenOptions& options);

    SqliteProjectRepository(SqliteProjectRepository&&) noexcept;
    SqliteProjectRepository& operator=(SqliteProjectRepository&&) noexcept;
    ~SqliteProjectRepository() override;

    SqliteProjectRepository(const SqliteProjectRepository&) = delete;
    SqliteProjectRepository& operator=(const SqliteProjectRepository&) = delete;

    Result<LibraryManifest> manifest() override;
    Result<ProjectState> load(const Uuid& projectId) override;
    Result<void> save(const ProjectState& state, std::int64_t revision,
                      const std::string& commandKind,
                      const std::string& patchForward,
                      const std::string& patchBackward,
                      const std::string& author,
                      std::optional<std::int64_t> expectedRevision = std::nullopt) override;
    Result<std::int64_t> currentRevision(const Uuid& projectId) override;
    Result<std::vector<StoredProjectSummary>> listProjects();
    Result<StoredProject> loadSnapshot(const Uuid& projectId);
    Result<void> saveSnapshot(const StoredProject& project, const std::string& commandKind,
                              const std::string& patchForward, const std::string& patchBackward,
                              const std::string& author,
                              std::optional<std::int64_t> expectedRevision = std::nullopt);

    // Applies pending migrations and checks the supported schema version.
    Result<int> migrate();

    struct Impl;

private:
    explicit SqliteProjectRepository(Impl* impl);
    Impl* impl_{nullptr};
};

}  // namespace de
