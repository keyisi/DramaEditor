#include <algorithm>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <windows.h>

#include "drama/TimeMath.h"
#include "drama/media/PrimaryExportPlan.h"

namespace {

namespace fs = std::filesystem;

constexpr DWORD kEncodeTimeoutMs = 120'000;

int fail(int status, const char* message) {
    std::fprintf(stderr, "%s\n", message);
    return status;
}

bool localDrivePath(const fs::path& path) {
    const auto drive = path.root_name().wstring();
    if (!path.is_absolute() || drive.size() != 2 || drive[1] != L':') return false;
    const auto type = GetDriveTypeW(path.root_path().c_str());
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
}

fs::path resolveFile(const fs::path& path) {
    if (!localDrivePath(path)) return {};
    std::error_code error;
    auto resolved = fs::canonical(path, error);
    if (error || !localDrivePath(resolved) || !fs::is_regular_file(resolved, error)) return {};
    return resolved;
}

void addArgument(std::wstring& command, std::wstring_view argument) {
    if (!command.empty()) command += L' ';
    command += L'"';
    std::size_t backslashes = 0;
    for (wchar_t ch : argument) {
        if (ch == L'\\') {
            ++backslashes;
            continue;
        }
        command.append(ch == L'"' ? 2 * backslashes + 1 : backslashes, L'\\');
        backslashes = 0;
        command += ch;
    }
    command.append(2 * backslashes, L'\\');
    command += L'"';
}

struct InputClip {
    fs::path path;
    std::int64_t beginFrame{0};
    std::int64_t lengthFrames{0};  // Whole asset for export-smoke.
};

std::wstring ffmpegCommand(const fs::path& ffmpeg) {
    std::wstring command;
    addArgument(command, ffmpeg.native());
    for (std::wstring_view arg : {L"-nostdin", L"-hide_banner", L"-loglevel", L"error",
                                  L"-xerror", L"-n"}) {
        addArgument(command, arg);
    }
    return command;
}

void addInput(std::wstring& command, const fs::path& input) {
    for (auto arg : std::initializer_list<std::wstring_view>{
             L"-protocol_whitelist", L"file", L"-format_whitelist",
             L"matroska,webm,mov,mp4,m4a,3gp,3g2,mj2", L"-i", input.native()}) {
        addArgument(command, arg);
    }
}

int runFfmpeg(const fs::path& ffmpeg, std::wstring& command, DWORD timeoutMs = kEncodeTimeoutMs,
              bool cancelWithWorker = false) {
    std::unique_ptr<void, decltype(&CloseHandle)> job(nullptr, &CloseHandle);
    if (cancelWithWorker) {
        job.reset(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation,
                                              &limits, sizeof(limits))) {
            return fail(69, "Cannot initialize preview process cleanup.");
        }
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const DWORD flags = CREATE_NO_WINDOW | (job ? CREATE_SUSPENDED : 0);
    if (!CreateProcessW(ffmpeg.c_str(), command.data(), nullptr, nullptr, FALSE, flags,
                        nullptr, nullptr, &startup, &process)) {
        return fail(69, "Cannot start the configured FFmpeg executable.");
    }
    if (job && (!AssignProcessToJobObject(job.get(), process.hProcess) ||
                ResumeThread(process.hThread) == static_cast<DWORD>(-1))) {
        TerminateProcess(process.hProcess, 1);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return fail(69, "Cannot start the preview process safely.");
    }
    CloseHandle(process.hThread);
    const DWORD wait = WaitForSingleObject(process.hProcess, timeoutMs);
    if (wait != WAIT_OBJECT_0) {
        if (TerminateProcess(process.hProcess, 1)) {
            WaitForSingleObject(process.hProcess, 5'000);
        }
        CloseHandle(process.hProcess);
        return fail(74, "FFmpeg did not complete within the worker's execution limit.");
    }
    DWORD exitCode = 1;
    const bool encoded = GetExitCodeProcess(process.hProcess, &exitCode) && exitCode == 0;
    CloseHandle(process.hProcess);
    if (!encoded) return fail(74, "FFmpeg export failed.");
    return 0;
}

std::wstring videoWindow(const InputClip& clip) {
    if (clip.lengthFrames == 0) return L"fps=30";
    return L"fps=30:start_time=0,trim=start_frame=" + std::to_wstring(clip.beginFrame) +
           L":end_frame=" + std::to_wstring(clip.beginFrame + clip.lengthFrames);
}

constexpr std::wstring_view kFitProjectCanvas =
    L",scale=1920:1080:force_original_aspect_ratio=decrease,"
    L"pad=1920:1080:(ow-iw)/2:(oh-ih)/2,setsar=1,format=yuv420p";

std::optional<std::int64_t> progressFrames(const fs::path& progress) {
    std::ifstream report(progress);
    std::string line;
    std::string frames;
    while (std::getline(report, line)) {
        if (line.ends_with('\r')) line.pop_back();
        if (line.starts_with("frame=")) frames = line.substr(6);
        if (line == "progress=end") {
            std::int64_t count = 0;
            const auto end = frames.data() + frames.size();
            const auto [parsed, error] = std::from_chars(frames.data(), end, count);
            if (error == std::errc{} && parsed == end) return count;
            return std::nullopt;
        }
    }
    return std::nullopt;
}

int verifySourceWindow(const fs::path& ffmpeg, const InputClip& clip,
                       const fs::path& progress, bool playback) {
    auto command = ffmpegCommand(ffmpeg);
    addInput(command, clip.path);
    const auto filter = videoWindow(clip);
    const auto length = std::to_wstring(clip.lengthFrames);
    for (auto arg : std::initializer_list<std::wstring_view>{
             L"-map", L"0:v:0", L"-vf", filter, L"-an", L"-vsync", L"0", L"-frames:v", length,
             L"-progress", progress.native(), L"-f", L"null", L"-"}) {
        addArgument(command, arg);
    }
    if (const int status = runFfmpeg(ffmpeg, command, kEncodeTimeoutMs, playback); status != 0) return status;
    if (progressFrames(progress) != clip.lengthFrames) {
        return fail(65, "The requested source frame range exceeds available video.");
    }
    return 0;
}

int encode(const fs::path& ffmpeg, const std::vector<InputClip>& clips,
           const fs::path& output, std::wstring_view encoder, const fs::path& progress, bool playback) {
    auto command = ffmpegCommand(ffmpeg);
    std::wstring filters;
    std::wstring concatInputs;
    for (std::size_t i = 0; i < clips.size(); ++i) {
        const auto& clip = clips[i];
        addInput(command, clip.path);
        const auto index = std::to_wstring(i);
        const auto video = L"[v" + index + L"]";
        const auto audio = L"[a" + index + L"]";
        filters += L"[" + index + L":v:0]" + videoWindow(clip);
        filters += kFitProjectCanvas;
        if (playback) filters += L",scale=640:360";
        filters += L",setpts=PTS-STARTPTS" + video + L";";
        filters += L"[" + index + L":a:0]aformat=sample_rates=48000:channel_layouts=stereo";
        if (clip.lengthFrames != 0) {
            const auto begin = de::frameToSample(clip.beginFrame, {30, 1}, 48000);
            const auto end = de::frameToSample(clip.beginFrame + clip.lengthFrames, {30, 1}, 48000);
            filters += L",apad=whole_len=" + std::to_wstring(end) +
                       L",atrim=start_sample=" + std::to_wstring(begin) +
                       L":end_sample=" + std::to_wstring(end);
        }
        filters += clip.lengthFrames == 0 ? L",asetpts=PTS-STARTPTS" : L",asetpts=N/SR/TB";
        filters += audio + L";";
        concatInputs += video + audio;
    }
    filters += concatInputs + L"concat=n=" + std::to_wstring(clips.size()) + L":v=1:a=1[v][a]";

    const std::wstring_view pixelFormat = encoder == L"h264_mf" ? L"nv12" : L"yuv420p";
    for (auto arg : std::initializer_list<std::wstring_view>{
             L"-filter_complex", filters, L"-map", L"[v]", L"-map", L"[a]",
             L"-map_metadata", L"-1", L"-map_chapters", L"-1", L"-c:v", encoder,
             L"-b:v", playback ? L"1M" : L"8M", L"-r", L"30", L"-pix_fmt", pixelFormat,
             L"-c:a", L"aac", L"-b:a", L"192k", L"-progress", progress.native(),
             L"-movflags", L"+faststart", L"-f", L"mp4", output.native()}) {
        addArgument(command, arg);
    }
    return runFfmpeg(ffmpeg, command, kEncodeTimeoutMs, playback);
}

struct TemporaryOutput {
    fs::path directory;
    fs::path file;
    fs::path progress;

    ~TemporaryOutput() {
        std::error_code error;
        fs::remove(file, error);
        fs::remove(progress, error);
        fs::remove(directory, error);
    }
};

int exportClips(const wchar_t* ffmpegArg, const wchar_t* outputArg, std::wstring_view encoder,
                const std::vector<InputClip>& clips, std::int64_t expectedFrames, bool playback = false) {
    if (encoder != L"h264_mf" && encoder != L"libx264") return fail(64, "Unknown H.264 encoder.");
    const auto ffmpeg = resolveFile(ffmpegArg);
    if (ffmpeg.empty() || ffmpeg.extension() != L".exe") {
        return fail(69, "An absolute local FFmpeg executable path is required.");
    }
    const fs::path output(outputArg);
    if (!localDrivePath(output) || output.extension() != L".mp4" ||
        output.filename().native().find(L':') != std::wstring::npos) {
        return fail(64, "An absolute local .mp4 output path is required.");
    }
    std::error_code error;
    const auto parent = fs::canonical(output.parent_path(), error);
    if (error || !localDrivePath(parent) || !fs::is_directory(parent, error)) {
        return fail(73, "The output directory is unavailable.");
    }
    const auto destination = parent / output.filename();
    const auto attributes = GetFileAttributesW(destination.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) {
        return fail(73, "The output already exists or cannot be checked.");
    }

    const auto directory = parent / (".drama-export-" + de::Uuid::generate().str());
    if (!fs::create_directory(directory, error)) return fail(73, "Cannot reserve temporary output.");
    const TemporaryOutput temp{directory, directory / L"render.mp4", directory / L"progress.txt"};
    std::vector<std::unique_ptr<void, decltype(&CloseHandle)>> lockedSources;
    lockedSources.reserve(clips.size());
    for (const auto& clip : clips) {
        if (clip.lengthFrames == 0) continue;
        const auto handle = CreateFileW(clip.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return fail(66, "The source is unavailable or is being modified.");
        lockedSources.emplace_back(handle, &CloseHandle);
    }
    for (const auto& clip : clips) {
        if (clip.lengthFrames == 0) continue;
        if (const int status = verifySourceWindow(ffmpeg, clip, temp.progress, playback); status != 0) return status;
    }
    if (const int status = encode(ffmpeg, clips, temp.file, encoder, temp.progress, playback); status != 0) {
        return status;
    }
    if (expectedFrames != 0 && progressFrames(temp.progress) != expectedFrames) {
        return fail(74, "The exported frame count differs from the render plan.");
    }
    const auto bytes = fs::file_size(temp.file, error);
    if (error || bytes == 0) return fail(74, "FFmpeg produced no output.");
    if (!MoveFileExW(temp.file.c_str(), destination.c_str(), 0)) {
        return fail(73, "Cannot publish output without overwriting an existing file.");
    }
    std::puts("Export completed.");
    return 0;
}

}  // namespace

int exportSmoke(const wchar_t* ffmpeg, const wchar_t* firstArg, const wchar_t* secondArg,
                const wchar_t* output, std::wstring_view encoder) {
    const auto first = resolveFile(firstArg);
    const auto second = resolveFile(secondArg);
    if (first.empty() || second.empty()) return fail(66, "A local input file is unavailable.");
    return exportClips(ffmpeg, output, encoder, {{first}, {second}}, 0);
}

int exportWindowsPlan(const wchar_t* ffmpeg, const wchar_t* output, std::wstring_view encoder,
                      const de::RenderPlan& plan,
                      const std::vector<std::pair<de::Uuid, fs::path>>& assets, bool playback) {
    std::vector<InputClip> clips;
    for (const auto& item : plan.items) {
        const auto asset = std::ranges::find_if(assets, [&](const auto& entry) {
            return entry.first == item.media.assetId;
        });
        if (asset == assets.end()) return fail(66, "The render plan refers to an unavailable asset.");
        auto path = resolveFile(asset->second);
        if (path.empty()) return fail(66, "A local input file is unavailable.");
        clips.push_back({std::move(path), item.media.sourceIn, item.lengthFrames});
    }
    return exportClips(ffmpeg, output, encoder, clips, plan.durationFrames, playback);
}

int previewWindowsFrame(const wchar_t* ffmpegArg, const wchar_t* inputArg,
                        std::int64_t sourceFrame, const wchar_t* outputArg) {
    const auto ffmpeg = resolveFile(ffmpegArg);
    if (ffmpeg.empty() || ffmpeg.extension() != L".exe") return fail(69, "FFmpeg is unavailable.");
    const auto input = resolveFile(inputArg);
    if (input.empty()) return fail(66, "The source file is unavailable.");
    const fs::path output(outputArg);
    std::error_code error;
    const auto parent = fs::canonical(output.parent_path(), error);
    if (error || !localDrivePath(output) || !localDrivePath(parent) ||
        output.extension() != L".png" || output.filename().native().find(L':') != std::wstring::npos) {
        return fail(73, "Invalid preview output path.");
    }
    const auto destination = parent / output.filename();
    const auto attributes = GetFileAttributesW(destination.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) {
        return fail(73, "The preview output already exists or cannot be checked.");
    }
    auto command = ffmpegCommand(ffmpeg);
    addInput(command, input);
    auto filter = videoWindow({input, sourceFrame, 1});
    filter += kFitProjectCanvas;
    filter += L",scale=640:360,setpts=PTS-STARTPTS";
    for (auto arg : std::initializer_list<std::wstring_view>{
             L"-map", L"0:v:0", L"-vf", filter, L"-frames:v", L"1", L"-an", L"-c:v", L"png",
             L"-threads", L"1", L"-f", L"image2", L"-update", L"1", destination.native()}) {
        addArgument(command, arg);
    }
    if (const int status = runFfmpeg(ffmpeg, command, 8'000, true); status != 0) return status;
    const auto bytes = fs::file_size(destination, error);
    return !error && bytes != 0 ? 0 : fail(65, "The requested frame does not exist.");
}

int probeMediaCommand(wchar_t** args) {
    const auto ffmpeg = resolveFile(args[2]);
    if (ffmpeg.empty() || ffmpeg.extension() != L".exe") return fail(69, "FFmpeg is unavailable.");
    const auto input = resolveFile(args[3]);
    if (input.empty()) return fail(66, "The source file is unavailable.");
    std::error_code error;
    const auto base = fs::temp_directory_path(error);
    if (error || !localDrivePath(base)) return fail(73, "Temporary directory unavailable.");
    const auto directory = base / ("drama-probe-" + de::Uuid::generate().str());
    if (!fs::create_directory(directory, error)) return fail(73, "Cannot prepare media probe.");
    const TemporaryOutput temp{directory, directory / L"unused", directory / L"progress.txt"};
    auto command = ffmpegCommand(ffmpeg);
    addInput(command, input);
    const auto limit = std::to_wstring(de::kMaxTimelineFrames + 1);
    for (auto arg : std::initializer_list<std::wstring_view>{
             L"-map", L"0:v:0", L"-map", L"0:a:0", L"-vf", L"fps=30:start_time=0", L"-vsync", L"0",
             L"-frames:v", limit, L"-progress", temp.progress.native(), L"-f", L"null", L"-"}) {
        addArgument(command, arg);
    }
    if (const int status = runFfmpeg(ffmpeg, command, 120'000, true); status != 0) return status;
    const auto count = progressFrames(temp.progress);
    if (!count || *count <= 0 || *count > de::kMaxTimelineFrames) {
        return fail(65, "Media duration is empty or exceeds the timeline limit.");
    }
    std::printf("%lld\n", static_cast<long long>(*count));
    return 0;
}
