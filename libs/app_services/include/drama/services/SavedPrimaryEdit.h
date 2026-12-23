#pragma once

#include "drama/services/IEditorService.h"

#include <filesystem>

namespace de {

class IProjectRepository;
class SqliteProjectRepository;

Result<ProjectSnapshot> commitSavedPrimaryEdit(IProjectRepository& repository,
                                               const ProjectState& state, std::int64_t revision,
                                               const EditCommand& command, const Principal& principal);

Result<ProjectSnapshot> appendImportedMedia(SqliteProjectRepository& repository,
                                            const ProjectState& state, std::int64_t revision,
                                            const std::filesystem::path& source, std::int64_t frames,
                                            const Principal& principal);

}  // namespace de
