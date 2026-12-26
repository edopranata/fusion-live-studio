#include "virtualcam/vcam_shared.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sddl.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace fusion::vcam {

namespace {

constexpr wchar_t kGlobalName[] = L"Global\\FusionLiveStudioVirtualCamera1";
constexpr wchar_t kLocalName[] = L"Local\\FusionLiveStudioVirtualCamera1";
constexpr std::uint32_t kMagic = 0x43564c46; // "FLVC"
constexpr std::uint32_t kVersion = 1;
constexpr int kSlots = 3;
constexpr std::size_t kHeaderBytes = 4096;
constexpr std::size_t kTotalBytes = kHeaderBytes + kSlots * kFrameBytes;

// The camera service's account creates the memory; the user's applications (interactive
// and authenticated users) read and write it. Administrators and the system have all rights.
constexpr wchar_t kSecurity[] = L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)(A;;GRGW;;;IU)(A;;GRGW;;;AU)";

struct Line {
    int x0;
    int x1;
    int weight; // of x1, 0..256
};

// Sample positions of a bilinear scale from sourceSize to targetSize (pixel centres).
std::vector<Line> linesFor(int sourceSize, int targetSize)
{
    std::vector<Line> lines(static_cast<std::size_t>(targetSize));
    for (int i = 0; i < targetSize; ++i) {
        const double position = (i + 0.5) * sourceSize / targetSize - 0.5;
        const double clamped = std::clamp(position, 0.0, static_cast<double>(sourceSize - 1));
        const int x0 = static_cast<int>(clamped);
        const int x1 = std::min(x0 + 1, sourceSize - 1);
        lines[static_cast<std::size_t>(i)] = {x0, x1, static_cast<int>((clamped - x0) * 256.0 + 0.5)};
    }
    return lines;
}

// Bilinear scale of a plane with channels bytes per pixel (1: luma, 2: chroma pairs).
void scalePlane(const std::uint8_t* source, int sourceStride, int sourceWidth, int sourceHeight,
                std::uint8_t* target, int targetStride, int targetWidth, int targetHeight, int channels)
{
    const std::vector<Line> columns = linesFor(sourceWidth, targetWidth);
    const std::vector<Line> rows = linesFor(sourceHeight, targetHeight);
    for (int y = 0; y < targetHeight; ++y) {
        const Line& row = rows[static_cast<std::size_t>(y)];
        const std::uint8_t* top = source + static_cast<std::ptrdiff_t>(row.x0) * sourceStride;
        const std::uint8_t* bottom = source + static_cast<std::ptrdiff_t>(row.x1) * sourceStride;
        std::uint8_t* out = target + static_cast<std::ptrdiff_t>(y) * targetStride;
        const int wy = row.weight;
        for (int x = 0; x < targetWidth; ++x) {
            const Line& column = columns[static_cast<std::size_t>(x)];
            const int wx = column.weight;
            for (int c = 0; c < channels; ++c) {
                const int a = top[column.x0 * channels + c];
                const int b = top[column.x1 * channels + c];
                const int d = bottom[column.x0 * channels + c];
                const int e = bottom[column.x1 * channels + c];
                const int upper = a * (256 - wx) + b * wx;
                const int lower = d * (256 - wx) + e * wx;
                out[x * channels + c] = static_cast<std::uint8_t>((upper * (256 - wy) + lower * wy + 32768) >> 16);
            }
        }
    }
}

void copyPlane(const std::uint8_t* source, int sourceStride, std::uint8_t* target, int targetStride, int rowBytes,
               int rows)
{
    for (int y = 0; y < rows; ++y) {
        std::memcpy(target + static_cast<std::ptrdiff_t>(y) * targetStride,
                    source + static_cast<std::ptrdiff_t>(y) * sourceStride, static_cast<std::size_t>(rowBytes));
    }
}

int even(int value)
{
    return value & ~1;
}

} // namespace

struct SharedFrames::Header {
    std::uint32_t magic;
    std::uint32_t version;
    std::uint32_t width;
    std::uint32_t height;
    volatile LONG latest; // newest complete frame, -1 before the first
    LONG reserved;
    volatile LONG64 sequence[kSlots]; // odd while the frame is written
    volatile LONG64 writtenMs;        // nowMs() of the newest frame
    volatile LONG64 readMs;           // nowMs() of the newest read
    volatile LONG64 frames;           // frames written
};

void fillNv12(const Nv12Picture& picture, std::uint8_t y, std::uint8_t u, std::uint8_t v)
{
    for (int row = 0; row < picture.height; ++row) {
        std::memset(picture.y + static_cast<std::ptrdiff_t>(row) * picture.yStride, y,
                    static_cast<std::size_t>(picture.width));
    }
    for (int row = 0; row < picture.height / 2; ++row) {
        std::uint8_t* line = picture.uv + static_cast<std::ptrdiff_t>(row) * picture.uvStride;
        for (int x = 0; x < picture.width / 2; ++x) {
            line[2 * x] = u;
            line[2 * x + 1] = v;
        }
    }
}

void scaleNv12(const Nv12Picture& source, const Nv12Picture& target)
{
    if (source.width < 2 || source.height < 2 || target.width < 2 || target.height < 2) {
        return;
    }
    if (source.width == target.width && source.height == target.height) {
        copyPlane(source.y, source.yStride, target.y, target.yStride, target.width, target.height);
        copyPlane(source.uv, source.uvStride, target.uv, target.uvStride, target.width, target.height / 2);
        return;
    }
    // The largest rectangle of the source's shape in the target, centred.
    int width = target.width;
    int height = target.height;
    if (static_cast<std::int64_t>(source.width) * target.height > static_cast<std::int64_t>(source.height) * target.width) {
        height = std::max(2, even(static_cast<int>(static_cast<std::int64_t>(target.width) * source.height / source.width)));
    } else {
        width = std::max(2, even(static_cast<int>(static_cast<std::int64_t>(target.height) * source.width / source.height)));
    }
    const int left = even((target.width - width) / 2);
    const int top = even((target.height - height) / 2);
    if (width != target.width || height != target.height) {
        fillNv12(target, 16, 128, 128);
    }
    scalePlane(source.y, source.yStride, source.width, source.height,
               target.y + static_cast<std::ptrdiff_t>(top) * target.yStride + left, target.yStride, width, height, 1);
    scalePlane(source.uv, source.uvStride, source.width / 2, source.height / 2,
               target.uv + static_cast<std::ptrdiff_t>(top / 2) * target.uvStride + left, target.uvStride, width / 2,
               height / 2, 2);
}

std::uint64_t nowMs()
{
    return GetTickCount64();
}

static const wchar_t* testName()
{
    // Tests of the component name their own memory (the component in the test process
    // reads it too), so a camera in use on the computer is left alone.
    static wchar_t name[128] = {};
    static const bool found = GetEnvironmentVariableW(L"FUSION_VCAM_TEST_NAME", name, 128) > 0;
    return found ? name : nullptr;
}

std::unique_ptr<SharedFrames> SharedFrames::create(const wchar_t* name)
{
    if (!name) {
        name = testName();
    }
    const wchar_t* names[] = {name ? name : kGlobalName, name ? nullptr : kLocalName};
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kSecurity, SDDL_REVISION_1, &descriptor, nullptr)) {
        return nullptr;
    }
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor, FALSE};
    const auto size = static_cast<std::uint64_t>(kTotalBytes);
    HANDLE mapping = nullptr;
    bool existed = false;
    for (const wchar_t* candidate : names) {
        if (!candidate) {
            continue;
        }
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &attributes, PAGE_READWRITE,
                                     static_cast<DWORD>(size >> 32), static_cast<DWORD>(size & 0xffffffffu), candidate);
        if (mapping) {
            existed = GetLastError() == ERROR_ALREADY_EXISTS;
            break;
        }
    }
    LocalFree(descriptor);
    if (!mapping) {
        return nullptr;
    }
    void* view = MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kTotalBytes);
    if (!view) {
        CloseHandle(mapping);
        return nullptr;
    }
    std::unique_ptr<SharedFrames> frames(new SharedFrames(mapping, view));
    Header* header = frames->header();
    if (!existed || header->magic != kMagic || header->version != kVersion) {
        header->width = kFrameWidth;
        header->height = kFrameHeight;
        header->latest = -1;
        header->version = kVersion;
        MemoryBarrier();
        header->magic = kMagic;
    }
    return frames;
}

std::unique_ptr<SharedFrames> SharedFrames::open(const wchar_t* name)
{
    if (!name) {
        name = testName();
    }
    const wchar_t* names[] = {name ? name : kGlobalName, name ? nullptr : kLocalName};
    for (const wchar_t* candidate : names) {
        if (!candidate) {
            continue;
        }
        HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, candidate);
        if (!mapping) {
            continue;
        }
        void* view = MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kTotalBytes);
        if (!view) {
            CloseHandle(mapping);
            continue;
        }
        std::unique_ptr<SharedFrames> frames(new SharedFrames(mapping, view));
        const Header* header = frames->header();
        if (header->magic == kMagic && header->version == kVersion &&
            header->width == static_cast<std::uint32_t>(kFrameWidth) &&
            header->height == static_cast<std::uint32_t>(kFrameHeight)) {
            return frames;
        }
    }
    return nullptr;
}

SharedFrames::SharedFrames(void* mapping, void* view) : m_mapping(mapping), m_view(view) {}

SharedFrames::~SharedFrames()
{
    if (m_view) {
        UnmapViewOfFile(m_view);
    }
    if (m_mapping) {
        CloseHandle(m_mapping);
    }
}

SharedFrames::Header* SharedFrames::header() const
{
    static_assert(sizeof(Header) <= kHeaderBytes);
    return static_cast<Header*>(m_view);
}

Nv12Picture SharedFrames::frame(int slot) const
{
    auto* base = static_cast<std::uint8_t*>(m_view) + kHeaderBytes + static_cast<std::size_t>(slot) * kFrameBytes;
    return {base, kFrameWidth, base + std::size_t(kFrameWidth) * kFrameHeight, kFrameWidth, kFrameWidth, kFrameHeight};
}

void SharedFrames::write(const Nv12Picture& picture)
{
    Header* h = header();
    const LONG latest = h->latest;
    const int slot = latest < 0 ? 0 : (latest + 1) % kSlots;
    InterlockedIncrement64(&h->sequence[slot]); // odd: being written
    scaleNv12(picture, frame(slot));
    InterlockedIncrement64(&h->sequence[slot]); // even: complete
    InterlockedExchange(&h->latest, slot);
    InterlockedExchange64(&h->writtenMs, static_cast<LONG64>(nowMs()));
    InterlockedIncrement64(&h->frames);
}

bool SharedFrames::read(const Nv12Picture& target)
{
    Header* h = header();
    const std::uint64_t now = nowMs();
    InterlockedExchange64(&h->readMs, static_cast<LONG64>(now));
    const LONG64 written = InterlockedCompareExchange64(&h->writtenMs, 0, 0);
    if (written <= 0 || now - static_cast<std::uint64_t>(written) > kStaleMs) {
        return false;
    }
    for (int attempt = 0; attempt < 3; ++attempt) {
        const LONG slot = InterlockedCompareExchange(&h->latest, 0, 0);
        if (slot < 0 || slot >= kSlots) {
            return false;
        }
        const LONG64 before = InterlockedCompareExchange64(&h->sequence[slot], 0, 0);
        if (before & 1) {
            continue;
        }
        scaleNv12(frame(slot), target);
        MemoryBarrier();
        if (InterlockedCompareExchange64(&h->sequence[slot], 0, 0) == before) {
            return true;
        }
    }
    return false;
}

bool SharedFrames::readerActive() const
{
    const LONG64 read = InterlockedCompareExchange64(&header()->readMs, 0, 0);
    return read > 0 && nowMs() - static_cast<std::uint64_t>(read) <= kReaderGoneMs;
}

std::uint64_t SharedFrames::framesWritten() const
{
    return static_cast<std::uint64_t>(InterlockedCompareExchange64(&header()->frames, 0, 0));
}

} // namespace fusion::vcam
