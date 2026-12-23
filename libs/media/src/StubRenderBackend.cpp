#include "drama/media/StubRenderBackend.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "drama/TimeMath.h"

namespace de {

ExportPreset ExportPreset::projectHdMp4(Rational projectFps, int w, int h) {
    ExportPreset preset;
    preset.kind = ExportKind::ProjectHdMp4;
    preset.fps = projectFps;
    preset.width = w;
    preset.height = h;
    return preset;
}

ExportPreset ExportPreset::srtSidecar() {
    ExportPreset preset;
    preset.kind = ExportKind::SrtSidecar;
    return preset;
}

Result<VideoFrame> StubRenderBackend::frameAt(const RenderPlan& plan,
                                             std::int64_t frame,
                                             std::stop_token stop) {
    if (stop.stop_requested()) {
        return Result<VideoFrame>::err(ErrorCode::Busy, "预览请求已取消");
    }
    if (frame < 0) {
        return Result<VideoFrame>::err(ErrorCode::ValidationFailed, "帧号不能为负");
    }
    VideoFrame out;
    out.width = std::max(2, plan.width);
    out.height = std::max(2, plan.height);
    out.projectFrame = frame;
    out.pixels.resize(static_cast<std::size_t>(out.width) * out.height * 4u);

    // Flat background that shifts with time, plus a moving bar so UI work can
    // see motion without decoding anything.
    const auto phase = static_cast<double>(frame % 300) / 300.0;
    const auto r = static_cast<std::uint8_t>(40 + 120 * std::sin(phase * 6.283));
    const auto g = static_cast<std::uint8_t>(60 + 60 * std::cos(phase * 6.283));
    const auto b = static_cast<std::uint8_t>(90);

    const int barTop = static_cast<int>((1.0 - phase) * (out.height - 8));
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * out.width + x) * 4u;
            const bool inBar = y >= barTop && y < barTop + 8;
            out.pixels[i + 0] = inBar ? 235 : r;
            out.pixels[i + 1] = inBar ? 235 : g;
            out.pixels[i + 2] = inBar ? 210 : b;
            out.pixels[i + 3] = 255;
        }
    }
    return Result<VideoFrame>::ok(std::move(out));
}

Result<AudioBlock> StubRenderBackend::mix(const RenderPlan& plan, SampleRange range,
                                          std::stop_token stop) {
    if (stop.stop_requested()) {
        return Result<AudioBlock>::err(ErrorCode::Busy, "混音请求已取消");
    }
    if (range.end <= range.begin) {
        return Result<AudioBlock>::err(ErrorCode::ValidationFailed, "采样区间为空");
    }
    AudioBlock block;
    block.sampleRate = plan.audioRate > 0 ? plan.audioRate : 48000;
    block.channels = 2;
    block.beginSample = range.begin;
    const auto frames = static_cast<std::size_t>(range.end - range.begin);
    block.interleaved.assign(frames * static_cast<std::size_t>(block.channels), 0.0f);
    return Result<AudioBlock>::ok(std::move(block));
}

Result<RenderReceipt> StubRenderBackend::exportTo(const RenderPlan& plan,
                                                  const ExportPreset& preset,
                                                  OutputSink& sink,
                                                  ProgressSink& progress,
                                                  std::stop_token stop) {
    (void)plan;
    (void)preset;
    (void)sink;
    (void)progress;
    (void)stop;
    // Deliberately fails loudly: an export that silently produced a file from
    // placeholder frames would be worse than no export at all.
    return Result<RenderReceipt>::err(
        ErrorCode::NotImplemented,
        "媒体后端尚未选定（FFmpeg 最小链路或 MLT），导出功能在选定前不可用");
}

Result<std::int64_t> StubRenderBackend::probeDurationFrames(const std::string& mediaHandle,
                                                            Rational projectFps) {
    (void)mediaHandle;
    (void)projectFps;
    return Result<std::int64_t>::err(ErrorCode::NotImplemented, "媒体探测尚未接线");
}

}  // namespace de
