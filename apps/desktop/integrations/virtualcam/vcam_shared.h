#pragma once

// What the application and its virtual camera component share (Windows). The component is
// a media source that Windows' camera service (Frame Server, its own process and account)
// loads when an application opens the camera "Fusion Live Studio"; the application writes
// the Program picture into shared memory and the component reads it.
//
// Plain C++ and Win32 only: the component must not load Qt or GStreamer into the camera
// service.

#include <cstddef>
#include <cstdint>
#include <memory>

namespace fusion::vcam {

// Class id of the media source (registered by the installer, see fusion_vcam).
inline constexpr wchar_t kSourceClsid[] = L"{3A474CFB-D1F8-4206-BFE4-FEA31FC8358B}";
// Name of the camera in other applications.
inline constexpr wchar_t kCameraName[] = L"Fusion Live Studio";

// Size of the frames in shared memory: the application scales Program to it, and the
// component to the size an application chose.
inline constexpr int kFrameWidth = 1920;
inline constexpr int kFrameHeight = 1080;
inline constexpr std::size_t kFrameBytes = std::size_t(kFrameWidth) * kFrameHeight * 3 / 2;

// A picture not refreshed for this long is not shown (the application stopped sending).
inline constexpr std::uint64_t kStaleMs = 1000;
// A reader that has not read for this long is gone (no application uses the camera).
inline constexpr std::uint64_t kReaderGoneMs = 2000;

// One NV12 picture in memory: a luma plane and an interleaved chroma plane at half size.
struct Nv12Picture {
    std::uint8_t* y = nullptr;
    int yStride = 0;
    std::uint8_t* uv = nullptr;
    int uvStride = 0;
    int width = 0; // even
    int height = 0; // even
};

// Fills the picture with one colour (video range: black is 16, 128, 128).
void fillNv12(const Nv12Picture& picture, std::uint8_t y, std::uint8_t u, std::uint8_t v);

// Scales source into target (bilinear), keeping its aspect ratio; the rest of target is
// black. Equal sizes are copied.
void scaleNv12(const Nv12Picture& source, const Nv12Picture& target);

// Milliseconds since the system started; the same clock in every process.
[[nodiscard]] std::uint64_t nowMs();

// Shared memory with three frames of kFrameWidth × kFrameHeight. The writer fills the
// frame after the newest and then publishes it; a reader copies the newest. Each frame
// has a sequence number that is odd while it is written, so a reader that raced the writer
// sees it and reads again.
class SharedFrames {
public:
    // The component creates the memory (in the camera service, a "Global\" name; in a
    // test process, where that needs a privilege, a "Local\" one). Returns null on failure.
    // Tests may give a name of their own.
    [[nodiscard]] static std::unique_ptr<SharedFrames> create(const wchar_t* name = nullptr);
    // The application opens it, if a component has created it. Returns null otherwise.
    [[nodiscard]] static std::unique_ptr<SharedFrames> open(const wchar_t* name = nullptr);

    ~SharedFrames();
    SharedFrames(const SharedFrames&) = delete;
    SharedFrames& operator=(const SharedFrames&) = delete;

    // Writer: scales the picture into the next frame and publishes it.
    void write(const Nv12Picture& picture);
    // Reader: copies the newest frame into target (scaled to its size). False if there is
    // none or it is older than kStaleMs; target is then unchanged. Also tells the writer
    // that a reader is there.
    bool read(const Nv12Picture& target);

    // Writer: whether a reader has read within kReaderGoneMs.
    [[nodiscard]] bool readerActive() const;
    // Frames written so far.
    [[nodiscard]] std::uint64_t framesWritten() const;

private:
    struct Header;
    SharedFrames(void* mapping, void* view);
    [[nodiscard]] Header* header() const;
    [[nodiscard]] Nv12Picture frame(int slot) const;

    void* m_mapping = nullptr; // HANDLE
    void* m_view = nullptr;
};

} // namespace fusion::vcam
