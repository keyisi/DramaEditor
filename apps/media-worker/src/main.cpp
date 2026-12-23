#include <cstdio>

#if defined(_WIN32)
#include <string_view>

#include <windows.h>
#include <shellapi.h>

int exportSmoke(const wchar_t* ffmpeg, const wchar_t* first, const wchar_t* second,
                const wchar_t* output, std::wstring_view encoder);
int exportPlanCommand(int count, wchar_t** args);
int saveProjectCommand(int count, wchar_t** args);
int exportProjectCommand(int count, wchar_t** args, bool playback = false);
int previewFrameCommand(wchar_t** args);
int probeMediaCommand(wchar_t** args);
#endif

int main() {
#if defined(_WIN32)
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (args == nullptr) {
        std::fputs("Cannot read the worker command line.\n", stderr);
        return 70;
    }

    int status = 64;
    try {
        if ((count == 6 || count == 7) && std::wstring_view(args[1]) == L"export-smoke") {
            status = exportSmoke(args[2], args[3], args[4], args[5],
                                 count == 7 ? args[6] : L"h264_mf");
        } else if (count >= 2 && std::wstring_view(args[1]) == L"export-plan") {
            status = exportPlanCommand(count, args);
        } else if (count >= 2 && std::wstring_view(args[1]) == L"save-project") {
            status = saveProjectCommand(count, args);
        } else if ((count == 7 || count == 8) && std::wstring_view(args[1]) == L"export-project") {
            status = exportProjectCommand(count, args);
        } else if (count == 8 && std::wstring_view(args[1]) == L"playback-project") {
            status = exportProjectCommand(count, args, true);
        } else if (count == 6 && std::wstring_view(args[1]) == L"preview-frame") {
            status = previewFrameCommand(args);
        } else if (count == 4 && std::wstring_view(args[1]) == L"probe-media") {
            status = probeMediaCommand(args);
        } else if (count == 2 && std::wstring_view(args[1]).ends_with(L".json")) {
            std::fputs("Project job dispatch is not implemented.\n", stderr);
            status = 69;
        }
    } catch (...) {
        std::fputs("Media worker failed.\n", stderr);
        status = 70;
    }
    LocalFree(args);
    if (status != 64) return status;
#endif
    std::fputs("Usage (Windows): DramaMediaWorker export-smoke <ffmpeg.exe> "
               "<first-input> <second-input> <output.mp4> [h264_mf|libx264]\n"
               "       DramaMediaWorker export-plan <ffmpeg.exe> <output.mp4> "
               "<h264_mf|libx264> <input> <source-in-frame> <length-frames> [...]\n"
               "       DramaMediaWorker save-project <library> <input> <source-in-frame> <length-frames> [...]\n"
               "       DramaMediaWorker export-project <library> <project-id> <ffmpeg.exe> <output.mp4> "
               "<h264_mf|libx264> [expected-revision]\n"
               "       DramaMediaWorker preview-frame <ffmpeg.exe> <input> <source-frame> <output.png>\n"
               "       DramaMediaWorker probe-media <ffmpeg.exe> <input>\n", stderr);
    return 64;
}
