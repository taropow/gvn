#pragma once
#include "gvn/core.h"

namespace gvn {
// Place one decoded source row in the EXIF-oriented destination.
inline void copy_exif_row(const Pixel *row, Pixel *output, uint32_t width, uint32_t height,
                          uint32_t y, unsigned orientation) {
    const uint32_t output_width = orientation >= 5 ? height : width;
    for (uint32_t x = 0; x < width; ++x) {
        uint32_t dx = x, dy = y;
        switch (orientation) {
        case 2: dx = width - 1 - x; break;
        case 3: dx = width - 1 - x; dy = height - 1 - y; break;
        case 4: dy = height - 1 - y; break;
        case 5: dx = y; dy = x; break;
        case 6: dx = height - 1 - y; dy = x; break;
        case 7: dx = height - 1 - y; dy = width - 1 - x; break;
        case 8: dx = y; dy = width - 1 - x; break;
        }
        output[size_t(dy) * output_width + dx] = row[x];
    }
}
} // namespace gvn
