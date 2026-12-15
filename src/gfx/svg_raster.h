#pragma once
#include "core/types.h"

#include <string>
#include <vector>

namespace neuland::gfx {

// RGBA8, premultiplied alpha, rows without padding.
struct Bitmap {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> pixels;
};

// SVG file -> bitmap at the given scale (1.0: one viewBox unit is one pixel). false = logged, `out` is undefined.
bool rasterizeSvg(const std::string& file, f32 scale, Bitmap& out);

} // namespace neuland::gfx
