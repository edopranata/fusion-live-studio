#include "gstreamer/bgra_to_nv12.h"

#include <algorithm>

// This file is built with optimization in debug builds too (see CMakeLists.txt): the loops
// are written so that compilers turn them into SIMD code.

namespace fusion::media {

namespace {

// 8 bit fixed point. Luma weights are positive and sum to 219/255; chroma weights sum to 0.
struct Matrix {
    int yr, yg, yb, ur, ug, ub, vr, vg, vb;
};
constexpr Matrix kBt709{47, 157, 16, -26, -86, 112, 112, -102, -10};
constexpr Matrix kBt601{66, 129, 25, -38, -74, 112, 112, -94, -18};

void lumaRow(const std::uint8_t* __restrict in, std::uint8_t* __restrict out, int width, int r, int g, int b)
{
    for (int x = 0; x < width; ++x) {
        const unsigned sum = static_cast<unsigned>(in[4 * x + 2] * r + in[4 * x + 1] * g + in[4 * x] * b + 128);
        out[x] = static_cast<std::uint8_t>(16u + (sum >> 8));
    }
}

void chromaRow(const std::uint8_t* __restrict top, const std::uint8_t* __restrict bottom, std::uint8_t* __restrict out,
               int pairs, const Matrix& matrix)
{
    const int ur = matrix.ur, ug = matrix.ug, ub = matrix.ub, vr = matrix.vr, vg = matrix.vg, vb = matrix.vb;
    for (int x = 0; x < pairs; ++x) {
        const int b = top[8 * x] + top[8 * x + 4] + bottom[8 * x] + bottom[8 * x + 4];
        const int g = top[8 * x + 1] + top[8 * x + 5] + bottom[8 * x + 1] + bottom[8 * x + 5];
        const int r = top[8 * x + 2] + top[8 * x + 6] + bottom[8 * x + 2] + bottom[8 * x + 6];
        out[2 * x] = static_cast<std::uint8_t>(128 + ((ur * r + ug * g + ub * b + 512) >> 10));
        out[2 * x + 1] = static_cast<std::uint8_t>(128 + ((vr * r + vg * g + vb * b + 512) >> 10));
    }
}

} // namespace

void bgraToNv12(const std::uint8_t* bgra, std::size_t bgraStride, int width, int height, std::uint8_t* luma,
                std::size_t lumaStride, std::uint8_t* chroma, std::size_t chromaStride)
{
    const Matrix matrix = height > 576 ? kBt709 : kBt601;
    for (int y = 0; y < height; ++y) {
        lumaRow(bgra + static_cast<std::size_t>(y) * bgraStride, luma + static_cast<std::size_t>(y) * lumaStride, width,
                matrix.yr, matrix.yg, matrix.yb);
    }
    for (int y = 0; y < height; y += 2) {
        const std::uint8_t* top = bgra + static_cast<std::size_t>(y) * bgraStride;
        const std::uint8_t* bottom = bgra + static_cast<std::size_t>(std::min(y + 1, height - 1)) * bgraStride;
        std::uint8_t* out = chroma + static_cast<std::size_t>(y / 2) * chromaStride;
        chromaRow(top, bottom, out, width / 2, matrix);
        if (width % 2 != 0) { // the last column has no neighbour
            std::uint8_t edgeTop[8];
            std::uint8_t edgeBottom[8];
            for (int i = 0; i < 8; ++i) {
                edgeTop[i] = top[4 * (width - 1) + i % 4];
                edgeBottom[i] = bottom[4 * (width - 1) + i % 4];
            }
            chromaRow(edgeTop, edgeBottom, out + 2 * (width / 2), 1, matrix);
        }
    }
}

} // namespace fusion::media
