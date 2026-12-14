#pragma once

#include <cstddef>
#include <cstdint>

namespace fusion::media {

// Converts opaque BGRA pixels (alpha ignored) to NV12, limited range, with the matrix
// GStreamer assumes for the picture height: BT.709 above 576 lines, else BT.601. Chroma is
// the mean of each 2×2 block. Web pages need this for every frame at 1080p; GStreamer's
// converter has no fast path for it and kept several threads busy.
void bgraToNv12(const std::uint8_t* bgra, std::size_t bgraStride, int width, int height, std::uint8_t* luma,
                std::size_t lumaStride, std::uint8_t* chroma, std::size_t chromaStride);

} // namespace fusion::media
