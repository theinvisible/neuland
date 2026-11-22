#pragma once
#include "core/types.h"

#include <memory>
#include <string>
#include <vector>

namespace neuland::gfx {

// RGBA8, premultiplied Alpha, Zeilen ohne Padding.
struct Bitmap {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> pixels;
};

// SVG -> Bitmap bei gegebenem Scale (1.0 = viewBox-Einheiten == Pixel).
class ISvgRasterizer {
public:
    virtual ~ISvgRasterizer() = default;
    virtual bool rasterize(const std::string& file, f32 scale, Bitmap& out) = 0;
};

std::unique_ptr<ISvgRasterizer> createPlutoSvgRasterizer();

} // namespace neuland::gfx
