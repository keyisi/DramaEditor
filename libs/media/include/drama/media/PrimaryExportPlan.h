#pragma once

#include "drama/media/IRenderBackend.h"

namespace de {

inline constexpr std::size_t kMaxPrimaryExportClips = 8;

// Builds a render snapshot for the first supported export profile.
Result<RenderPlan> buildPrimaryExportPlan(const ProjectState& project, std::int64_t revision);

}  // namespace de
