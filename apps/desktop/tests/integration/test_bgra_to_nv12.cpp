#include "gstreamer/bgra_to_nv12.h"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <vector>

using fusion::media::bgraToNv12;

namespace {

struct Nv12 {
    std::vector<std::uint8_t> y;
    std::vector<std::uint8_t> uv;
};

Nv12 solid(int width, int height, std::array<std::uint8_t, 3> rgb)
{
    std::vector<std::uint8_t> bgra(static_cast<std::size_t>(width) * height * 4);
    for (std::size_t i = 0; i < bgra.size(); i += 4) {
        bgra[i] = rgb[2];
        bgra[i + 1] = rgb[1];
        bgra[i + 2] = rgb[0];
        bgra[i + 3] = 255;
    }
    const std::size_t chromaStride = static_cast<std::size_t>((width + 1) / 2) * 2;
    // One guard byte behind each plane.
    Nv12 out{std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height + 1, 77),
             std::vector<std::uint8_t>(chromaStride * static_cast<std::size_t>((height + 1) / 2) + 1, 77)};
    bgraToNv12(bgra.data(), static_cast<std::size_t>(width) * 4, width, height, out.y.data(), static_cast<std::size_t>(width),
               out.uv.data(), chromaStride);
    EXPECT_EQ(out.y.back(), 77);
    EXPECT_EQ(out.uv.back(), 77);
    return out;
}

void expectColor(int width, int height, std::array<std::uint8_t, 3> rgb, int y, int u, int v)
{
    const Nv12 out = solid(width, height, rgb);
    for (std::size_t i = 0; i + 1 < out.y.size(); ++i) {
        ASSERT_NEAR(out.y[i], y, 1) << "luma " << i;
    }
    for (std::size_t i = 0; i + 2 < out.uv.size(); i += 2) {
        ASSERT_NEAR(out.uv[i], u, 1) << "u " << i;
        ASSERT_NEAR(out.uv[i + 1], v, 1) << "v " << i;
    }
}

} // namespace

TEST(BgraToNv12, UsesTheMatrixOfThePictureHeightAndFillsOddSizes)
{
    for (const auto& [w, h] : {std::pair{64, 720}, {65, 721}, {1, 1081}}) { // BT.709
        expectColor(w, h, {255, 255, 255}, 235, 128, 128);
        expectColor(w, h, {0, 0, 0}, 16, 128, 128);
        expectColor(w, h, {255, 0, 0}, 63, 102, 240);
        expectColor(w, h, {0, 255, 0}, 173, 42, 26);
        expectColor(w, h, {0, 0, 255}, 32, 240, 118);
    }
    for (const auto& [w, h] : {std::pair{64, 36}, {33, 17}, {1, 1}}) { // BT.601
        expectColor(w, h, {255, 0, 0}, 81, 90, 240);
        expectColor(w, h, {0, 255, 0}, 145, 54, 34);
        expectColor(w, h, {0, 0, 255}, 41, 240, 110);
    }
}

TEST(BgraToNv12, IsFastEnoughForEveryFrame)
{
    std::vector<std::uint8_t> bgra(1920 * 1080 * 4, 90);
    std::vector<std::uint8_t> nv12(1920 * 1080 * 3 / 2);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 50; ++i) {
        bgraToNv12(bgra.data(), 1920 * 4, 1920, 1080, nv12.data(), 1920, nv12.data() + 1920 * 1080, 1920);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 50;
    std::cout << "[perf] BGRA to NV12, 1080p: " << ms << " ms a frame" << std::endl;
#if defined(_MSC_VER) && !defined(NDEBUG)
    constexpr double kLimitMs = 60.0; // MSVC debug builds check every access (/RTC1); 16 ms on CI
#else
    constexpr double kLimitMs = 15.0; // about 1 ms where it is vectorized; generous for shared CI machines
#endif
    EXPECT_LT(ms, kLimitMs);
}
