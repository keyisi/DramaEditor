#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include "drama/Model.h"
#include "drama/Rational.h"
#include "drama/Result.h"
#include "drama/Uuid.h"

namespace de {

// ---------------------------------------------------------------------------
// RenderPlan: the single immutable description consumed by BOTH preview and
// export (spec section 5: "导出和预览消费同版 RenderPlan，共享裁剪、分层、缩放
// 与混音规则"). A plan is built from one committed revision and is never edited.
// ---------------------------------------------------------------------------

enum class RenderTrack { Primary, Connected };

struct RenderItem {
    Uuid clipId{};
    RenderTrack track{RenderTrack::Primary};
    int layer{0};                  // resolved: connected above primary, then z + id
    std::int64_t timelineStart{0}; // project frames
    std::int64_t lengthFrames{0};
    ClipMedia media{};
    double gainDb{0.0};
    bool muted{false};
    Uuid roleId{};
};

struct RenderPlan {
    Uuid projectId{};
    std::int64_t revision{0};
    Rational fps{30000, 1001};
    int width{1920};
    int height{1080};
    std::string colorSpec{"rec709"};
    int audioRate{48000};
    std::int64_t durationFrames{0};
    std::vector<RenderItem> items{};
    std::vector<Caption> captions{};
    // Media fingerprints locked when the plan was frozen for export; every
    // I/O stage re-validates them and fails with SOURCE_CHANGED on drift.
    std::string mediaFingerprint{};
};

// ---------------------------------------------------------------------------
// Frame / audio payloads. P0 is 8-bit SDR Rec.709 only.
// ---------------------------------------------------------------------------
enum class PixelFormat { RGBA8 };

struct VideoFrame {
    int width{0};
    int height{0};
    PixelFormat format{PixelFormat::RGBA8};
    std::int64_t projectFrame{0};
    std::vector<std::uint8_t> pixels{};
};

struct SampleRange {
    std::int64_t begin{0};
    std::int64_t end{0};
};

struct AudioBlock {
    int sampleRate{48000};
    int channels{2};
    std::int64_t beginSample{0};
    std::vector<float> interleaved{};  // channels * frames
};

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------
enum class ExportKind { ProjectHdMp4, SrtSidecar };

struct ExportPreset {
    ExportKind kind{ExportKind::ProjectHdMp4};
    Rational fps{30000, 1001};
    int width{1920};
    int height{1080};
    std::string videoCodec{"h264"};
    std::string audioCodec{"aac"};
    std::string colorSpec{"rec709"};

    static ExportPreset projectHdMp4(Rational projectFps, int w, int h);
    static ExportPreset srtSidecar();
};

struct RenderReceipt {
    std::string outputHandle;   // opaque; never a path
    std::int64_t framesWritten{0};
    std::int64_t samplesWritten{0};
    std::string checksum;       // container-level digest after verification
};

class OutputSink {
public:
    virtual ~OutputSink() = default;
    virtual Result<void> write(const std::uint8_t* data, std::size_t size) = 0;
    virtual Result<void> commit() = 0;   // atomic publish, same volume
    virtual void abort() = 0;
};

class ProgressSink {
public:
    virtual ~ProgressSink() = default;
    // Monotonically increasing in [0, 1].
    virtual void onProgress(double fraction, const std::string& stage) = 0;
};

// The media seam. Everything platform specific (D3D11, Media Foundation,
// VideoToolbox) stays behind this interface so the domain and services never
// see a Win32 handle.
class IRenderBackend {
public:
    virtual ~IRenderBackend() = default;

    virtual Result<VideoFrame> frameAt(const RenderPlan& plan, std::int64_t frame,
                                       std::stop_token stop) = 0;
    virtual Result<AudioBlock> mix(const RenderPlan& plan, SampleRange range,
                                   std::stop_token stop) = 0;
    virtual Result<RenderReceipt> exportTo(const RenderPlan& plan,
                                           const ExportPreset& preset,
                                           OutputSink& sink, ProgressSink& progress,
                                           std::stop_token stop) = 0;

    // Probes an asset and returns its duration in project frames. Implementation
    // lives in the media worker process for P0.
    virtual Result<std::int64_t> probeDurationFrames(const std::string& mediaHandle,
                                                     Rational projectFps) = 0;
};

}  // namespace de
