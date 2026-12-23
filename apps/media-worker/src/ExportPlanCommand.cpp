#include <cstdio>
#include <filesystem>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "drama/TimeMath.h"
#include "drama/media/PrimaryExportPlan.h"
#include "drama/services/EditorService.h"
#include "drama/storage/SqliteProjectRepository.h"

using AssetPaths = std::vector<std::pair<de::Uuid, std::filesystem::path>>;

int exportWindowsPlan(const wchar_t* ffmpeg, const wchar_t* output, std::wstring_view encoder,
                      const de::RenderPlan& plan, const AssetPaths& assets, bool playback);
int previewWindowsFrame(const wchar_t* ffmpeg, const wchar_t* input, std::int64_t sourceFrame,
                        const wchar_t* output);

namespace {

std::optional<std::int64_t> parseFrame(std::wstring_view value) {
    if (value.empty() || value.size() > 7) return std::nullopt;
    std::int64_t frame = 0;
    for (const auto digit : value) {
        if (digit < L'0' || digit > L'9') return std::nullopt;
        frame = frame * 10 + (digit - L'0');
    }
    if (frame > de::kMaxTimelineFrames) return std::nullopt;
    return frame;
}

std::optional<std::int64_t> parseRevision(std::wstring_view value) {
    if (value.empty() || value.size() > 19) return std::nullopt;
    std::int64_t revision = 0;
    for (const auto ch : value) {
        if (ch < L'0' || ch > L'9') return std::nullopt;
        const auto digit = ch - L'0';
        if (revision > (std::numeric_limits<std::int64_t>::max() - digit) / 10) return std::nullopt;
        revision = revision * 10 + digit;
    }
    return revision;
}

int report(const de::Error& error) {
    std::fprintf(stderr, "Project job failed (%s).\n", de::toWireCode(error.code));
    return 65;
}

bool validClipArgs(int count, int firstInput) {
    return count >= firstInput + 3 && (count - firstInput) % 3 == 0 &&
           (count - firstInput) / 3 <= static_cast<int>(de::kMaxPrimaryExportClips);
}

de::Result<de::StoredProject> makeProject(int count, wchar_t** args, int firstInput) {
    using ProjectResult = de::Result<de::StoredProject>;
    de::EditorService editor;
    const auto project = editor.createProject(de::Uuid::generate(), "Local plan export",
                                               {30, 1}, 1920, 1080);
    if (!project) return ProjectResult::err(project.error());

    de::WriteContext context;
    context.scope = de::ScopeId::project(project.value());
    context.principal = {"media-worker", "Local plan export", "local"};
    de::StoredProject stored;
    for (int i = firstInput; i < count; i += 3) {
        const auto begin = parseFrame(args[i + 1]);
        const auto length = parseFrame(args[i + 2]);
        if (!begin || !length || *length == 0 || *begin > de::kMaxTimelineFrames - *length) {
            return ProjectResult::err(de::ErrorCode::ValidationFailed, "素材源帧区间无效");
        }
        const std::filesystem::path path(args[i]);
        std::error_code error;
        if (!path.is_absolute() || !std::filesystem::is_regular_file(path, error)) {
            return ProjectResult::err(de::ErrorCode::SourceOffline, "素材文件不可用");
        }
        de::AddClipCommand clip;
        clip.assetId = de::Uuid::generate();
        clip.sourceIn = *begin;
        clip.sourceLength = *length;
        context.requestKey = de::Uuid::generate();
        const auto edit = editor.execute(clip, context);
        if (!edit) return ProjectResult::err(edit.error());
        context.expectedRevision = edit.value().revision;
        stored.assets.push_back({clip.assetId, path});
    }
    auto snapshot = editor.read({project.value()}, context.principal);
    if (!snapshot) return ProjectResult::err(snapshot.error());
    stored.revision = snapshot.value().revision;
    stored.state = std::move(snapshot.value().state);
    return ProjectResult::ok(std::move(stored));
}

int renderProject(const de::StoredProject& project, const wchar_t* ffmpeg,
                  const wchar_t* output, std::wstring_view encoder, bool playback = false) {
    const auto plan = de::buildPrimaryExportPlan(project.state, project.revision);
    if (!plan) return report(plan.error());
    AssetPaths assets;
    assets.reserve(project.assets.size());
    for (const auto& asset : project.assets) assets.emplace_back(asset.id, asset.path);
    return exportWindowsPlan(ffmpeg, output, encoder, plan.value(), assets, playback);
}

}  // namespace

int exportPlanCommand(int count, wchar_t** args) {
    if (!validClipArgs(count, 5)) return 64;
    auto project = makeProject(count, args, 5);
    if (!project) return report(project.error());
    return renderProject(project.value(), args[2], args[3], args[4]);
}

int saveProjectCommand(int count, wchar_t** args) {
    if (!validClipArgs(count, 3)) return 64;
    auto project = makeProject(count, args, 3);
    if (!project) return report(project.error());
    auto repository = de::SqliteProjectRepository::open({args[2], true, false});
    if (!repository) return report(repository.error());
    const auto saved = repository.value().saveSnapshot(project.value(), "create_primary_project", "{}", "{}", "local");
    if (!saved) return report(saved.error());
    std::puts(project.value().state.profile.projectId.str().c_str());
    return 0;
}

int exportProjectCommand(int count, wchar_t** args, bool playback) {
    const std::wstring_view idArg(args[3]);
    if (idArg.size() != 36 || idArg.find_first_not_of(L"-0123456789abcdefABCDEF") != idArg.npos) return 64;
    const auto projectId = de::Uuid::parse(std::string(idArg.begin(), idArg.end()));
    if (!projectId || projectId->isNil()) return 64;
    const auto expected = count == 8 ? parseRevision(args[7]) : std::nullopt;
    if (count == 8 && !expected) return 64;
    auto repository = de::SqliteProjectRepository::open({args[2], false, true});
    if (!repository) return report(repository.error());
    const auto project = repository.value().loadSnapshot(*projectId);
    if (!project) return report(project.error());
    if (expected && *expected != project.value().revision) {
        std::fputs("The saved project revision has changed. Reopen it before exporting.\n", stderr);
        return 75;
    }
    return renderProject(project.value(), args[4], args[5], args[6], playback);
}

int previewFrameCommand(wchar_t** args) {
    const auto number = parseFrame(args[4]);
    if (!number || *number >= de::kMaxTimelineFrames) return 64;
    return previewWindowsFrame(args[2], args[3], *number, args[5]);
}
