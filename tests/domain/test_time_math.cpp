#include "MicroTest.h"

#include <cmath>

#include "drama/TimeMath.h"

using de::mulDivFloor;
using de::mulDivFloorChecked;
using de::Rational;

namespace {

// Table-driven so that a new project preset is one row, not a new test.
struct FrameCase {
    Rational fps;
    std::int64_t frame;
    std::int64_t expectedSamples;  // floor(frame * den * 48000 / num)
    double expectedSeconds;
};

const FrameCase kFrameCases[] = {
    {de::kFps24, 24, 48000, 1.0},
    {de::kFps25, 25, 48000, 1.0},
    {de::kFps30, 30, 48000, 1.0},
    {de::kFps50, 50, 48000, 1.0},
    {de::kFps60, 60, 48000, 1.0},
    {de::kFps23976, 24, 48048, 24.0 * 1001.0 / 24000.0},
    {de::kFps2997, 30, 48048, 30.0 * 1001.0 / 30000.0},
    {de::kFps5994, 60, 48048, 60.0 * 1001.0 / 60000.0},
    {de::kFps2997, 0, 0, 0.0},
};

}  // namespace

MT_TEST(time_math_frame_to_sample_table) {
    for (const auto& c : kFrameCases) {
        MT_EQ(de::frameToSample(c.frame, c.fps, 48000), c.expectedSamples);
        const auto seconds = de::frameToSeconds(c.frame, c.fps);
        MT_NEAR(static_cast<double>(seconds.num) / static_cast<double>(seconds.den),
                c.expectedSeconds, 1e-12);
    }
}

MT_TEST(time_math_sample_boundaries_are_absolute) {
    // 29.97: a 300-frame segment starting at frame 300 must produce exactly the
    // difference of two absolute boundaries, not 300 * 1601.6 rounded.
    const std::int64_t begin = de::frameToSample(300, de::kFps2997, 48000);
    const std::int64_t end = de::frameToSample(600, de::kFps2997, 48000);
    MT_EQ(de::framesToSamples(300, 600, de::kFps2997, 48000), end - begin);
    MT_EQ(de::framesToSamples(0, 0, de::kFps2997, 48000), 0);
    MT_EQ(de::framesToSamples(600, 300, de::kFps2997, 48000), 0);
}

MT_TEST(time_math_round_trip_2997) {
    // 1001 ticks of 1/1000 s == 1.001 s == exactly 30 frames at 30000/1001.
    const de::WideRational oneSecond{1001, 1000};
    MT_EQ(de::secondsToFrameFloor(oneSecond, de::kFps2997), 30);
    MT_EQ(de::secondsToFrameCeil(oneSecond, de::kFps2997), 30);

    // A hair past: floor stays at 30, ceil moves to 31.
    const de::WideRational pastBoundary{1001001, 1000000};
    MT_EQ(de::secondsToFrameFloor(pastBoundary, de::kFps2997), 30);
    MT_EQ(de::secondsToFrameCeil(pastBoundary, de::kFps2997), 31);
}

MT_TEST(time_math_srt_floor_ceil) {
    // SRT import: begin uses floor, end uses ceil, so a caption never loses its
    // last frame (spec section 3, "字幕与时间码").
    const de::WideRational start{1500, 1000};  // 1.500 s
    MT_EQ(de::secondsToFrameFloor(start, de::kFps25), 37);   // 37.5 -> 37
    MT_EQ(de::secondsToFrameCeil(start, de::kFps25), 38);
    MT_EQ(de::secondsToMsFloor(start), 1500);
    MT_EQ(de::secondsToMsCeil(start), 1500);
}

MT_TEST(time_math_exact_shared_boundary) {
    // Adjacent caption boundary must map to the same millisecond both ways.
    const de::WideRational t{2000, 1000};
    MT_EQ(de::secondsToMsFloor(t), de::secondsToMsCeil(t));
}

MT_TEST(time_math_muldiv_overflow_is_reported) {
    std::int64_t out = 0;
    MT_CHECK(de::mulDivFloorChecked(1, 1, 1, out));
    MT_EQ(out, 1);
    // A product that cannot fit must fail instead of wrapping silently.
    MT_CHECK(!de::mulDivFloorChecked(1LL << 62, 4, 1, out));
    MT_CHECK(!de::mulDivFloorChecked(10, 10, 0, out));
    MT_CHECK(!de::mulDivFloorChecked(-10, 10, 3, out));
}

MT_TEST(time_math_muldiv_matches_reference) {
    // Cross-check the two-step reduction against long double over a spread of
    // values, including non-coprime denominators.
    for (std::int64_t a = 0; a < 400; a += 7) {
        for (std::int64_t b : {1LL, 3LL, 1001LL, 48000LL}) {
            for (std::int64_t c : {1LL, 25LL, 1001LL, 30000LL}) {
                const long double reference =
                    std::floor(static_cast<long double>(a) * static_cast<long double>(b) /
                               static_cast<long double>(c));
                MT_EQ(mulDivFloor(a, b, c), static_cast<std::int64_t>(reference));
            }
        }
    }
}

MT_TEST(time_math_timecode_display) {
    MT_EQ(de::formatTimecode(0, de::kFps25), std::string("00:00:00:00"));
    MT_EQ(de::formatTimecode(24, de::kFps25), std::string("00:00:00:24"));
    MT_EQ(de::formatTimecode(25, de::kFps25), std::string("00:00:01:00"));
    MT_EQ(de::formatTimecode(25 * 60, de::kFps25), std::string("00:01:00:00"));
    // Nominal 30 for 29.97 non-drop display.
    MT_EQ(de::formatTimecode(30, de::kFps2997), std::string("00:00:01:00"));
}

MT_TEST(time_math_frame_limit) {
    MT_CHECK(de::frameToSample(de::kMaxTimelineFrames, de::kFps60, 48000) > 0);
    MT_EQ(de::frameToSample(-5, de::kFps25, 48000), 0);
}
