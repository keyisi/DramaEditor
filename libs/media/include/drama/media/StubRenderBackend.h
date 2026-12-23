#pragma once

#include "drama/media/IRenderBackend.h"

namespace de {

// Placeholder backend used until the FFmpeg/MLT decision is recorded (spec
// section 6 and 10, week 1). It synthesises deterministic frames so the QML
// timeline, skimming and the export queue can all be developed and tested
// without any media dependency:
//
//   * frame n is a flat colour derived from n, with a 2-digit frame counter
//   * audio is silence at the project sample rate
//   * exportTo() reports NOT_IMPLEMENTED (no file is ever produced)
class StubRenderBackend final : public IRenderBackend {
public:
    Result<VideoFrame> frameAt(const RenderPlan& plan, std::int64_t frame,
                               std::stop_token stop) override;
    Result<AudioBlock> mix(const RenderPlan& plan, SampleRange range,
                           std::stop_token stop) override;
    Result<RenderReceipt> exportTo(const RenderPlan& plan, const ExportPreset& preset,
                                   OutputSink& sink, ProgressSink& progress,
                                   std::stop_token stop) override;
    Result<std::int64_t> probeDurationFrames(const std::string& mediaHandle,
                                             Rational projectFps) override;
};

}  // namespace de
