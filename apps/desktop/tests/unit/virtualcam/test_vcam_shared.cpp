#include "virtualcam/vcam_shared.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

using fusion::vcam::Nv12Picture;

// An NV12 picture with its own memory.
struct OwnedPicture {
    OwnedPicture(int w, int h) : data(std::size_t(w) * h * 3 / 2)
    {
        picture = {data.data(), w, data.data() + std::size_t(w) * h, w, w, h};
    }
    [[nodiscard]] std::uint8_t y(int x, int row) const { return data[std::size_t(row) * picture.width + x]; }
    [[nodiscard]] std::uint8_t u(int x, int row) const
    {
        return picture.uv[std::size_t(row / 2) * picture.uvStride + (x / 2) * 2];
    }
    [[nodiscard]] std::uint8_t v(int x, int row) const
    {
        return picture.uv[std::size_t(row / 2) * picture.uvStride + (x / 2) * 2 + 1];
    }
    std::vector<std::uint8_t> data;
    Nv12Picture picture;
};

TEST(VirtualCameraFrames, EqualSizesAreCopied)
{
    OwnedPicture source(64, 32);
    for (std::size_t i = 0; i < source.data.size(); ++i) {
        source.data[i] = static_cast<std::uint8_t>(i * 7);
    }
    OwnedPicture target(64, 32);
    fusion::vcam::scaleNv12(source.picture, target.picture);
    EXPECT_EQ(source.data, target.data);
}

TEST(VirtualCameraFrames, ScalingKeepsTheColourAndTheShapeWithBlackBorders)
{
    // 4:3 into 16:9: black bars left and right.
    OwnedPicture source(640, 480);
    fusion::vcam::fillNv12(source.picture, 200, 60, 180);
    OwnedPicture target(1280, 720);
    fusion::vcam::fillNv12(target.picture, 0, 0, 0);
    fusion::vcam::scaleNv12(source.picture, target.picture);

    EXPECT_EQ(target.y(640, 360), 200);
    EXPECT_EQ(target.u(640, 360), 60);
    EXPECT_EQ(target.v(640, 360), 180);
    // 960 wide at 720 high, centred: columns 160..1119.
    EXPECT_EQ(target.y(100, 360), 16);
    EXPECT_EQ(target.u(100, 360), 128);
    EXPECT_EQ(target.y(1200, 360), 16);
    EXPECT_EQ(target.y(170, 360), 200);
    EXPECT_EQ(target.y(1110, 360), 200);
    EXPECT_EQ(target.y(640, 0), 200);
    EXPECT_EQ(target.y(640, 719), 200);
}

TEST(VirtualCameraFrames, ScalingDownAveragesNeighbours)
{
    // Columns alternating 0 and 200, halved: every pixel lands between two of them.
    OwnedPicture source(8, 4);
    for (int row = 0; row < 4; ++row) {
        for (int x = 0; x < 8; ++x) {
            source.data[std::size_t(row) * 8 + x] = x % 2 ? 200 : 0;
        }
    }
    std::fill(source.data.begin() + 8 * 4, source.data.end(), std::uint8_t{128});
    OwnedPicture target(4, 2);
    fusion::vcam::scaleNv12(source.picture, target.picture);
    for (int x = 0; x < 4; ++x) {
        EXPECT_NEAR(target.y(x, 0), 100, 1);
    }
}

TEST(VirtualCameraFrames, AWrittenFrameIsReadAtTheReadersSize)
{
    // The component creates the memory, the application opens it (a name of this test, so a
    // camera in use on this computer is left alone).
    constexpr wchar_t kName[] = L"Local\\FusionLiveStudioVirtualCameraUnitTest";
    auto camera = fusion::vcam::SharedFrames::create(kName);
    ASSERT_TRUE(camera);
    auto application = fusion::vcam::SharedFrames::open(kName);
    ASSERT_TRUE(application);

    OwnedPicture read(1280, 720);
    EXPECT_FALSE(camera->read(read.picture)) << "nothing written yet";
    EXPECT_TRUE(application->readerActive()) << "the camera has asked for a frame";

    OwnedPicture program(1920, 1080);
    fusion::vcam::fillNv12(program.picture, 81, 90, 240);
    application->write(program.picture);
    application->write(program.picture);
    EXPECT_EQ(application->framesWritten(), 2u);

    ASSERT_TRUE(camera->read(read.picture));
    EXPECT_EQ(read.y(640, 360), 81);
    EXPECT_EQ(read.u(640, 360), 90);
    EXPECT_EQ(read.v(640, 360), 240);
}

} // namespace
