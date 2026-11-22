#include "gfx/svg_raster.h"

#include "core/log.h"

#include <plutosvg.h>

#include <cmath>

namespace neuland::gfx {

namespace {

class PlutoSvgRasterizer final : public ISvgRasterizer {
public:
    bool rasterize(const std::string& file, f32 scale, Bitmap& out) override {
        plutosvg_document_t* doc = plutosvg_document_load_from_file(file.c_str(), -1.f, -1.f);
        if (!doc) {
            log::error("svg load failed: {}", file);
            return false;
        }
        const f32 docW = plutosvg_document_get_width(doc);
        const f32 docH = plutosvg_document_get_height(doc);
        const int w = static_cast<int>(std::lround(docW * scale));
        const int h = static_cast<int>(std::lround(docH * scale));
        if (w <= 0 || h <= 0) {
            log::error("svg has no size: {} ({}x{})", file, docW, docH);
            plutosvg_document_destroy(doc);
            return false;
        }

        plutovg_surface_t* surface = plutosvg_document_render_to_surface(doc, nullptr, w, h, nullptr, nullptr, nullptr);
        plutosvg_document_destroy(doc);
        if (!surface) {
            log::error("svg render failed: {}", file);
            return false;
        }

        // plutovg: native-endian 0xAARRGGBB premultiplied -> im Speicher (LE) B,G,R,A. Wir wollen R,G,B,A.
        out.width = static_cast<u32>(w);
        out.height = static_cast<u32>(h);
        out.pixels.resize(static_cast<usize>(w) * static_cast<usize>(h) * 4);
        const u8* src = plutovg_surface_get_data(surface);
        const int stride = plutovg_surface_get_stride(surface);
        for (int y = 0; y < h; ++y) {
            const u8* row = src + static_cast<usize>(y) * static_cast<usize>(stride);
            u8* dst = out.pixels.data() + static_cast<usize>(y) * static_cast<usize>(w) * 4;
            for (int x = 0; x < w; ++x) {
                dst[0] = row[2];
                dst[1] = row[1];
                dst[2] = row[0];
                dst[3] = row[3];
                row += 4;
                dst += 4;
            }
        }
        plutovg_surface_destroy(surface);
        return true;
    }
};

} // namespace

std::unique_ptr<ISvgRasterizer> createPlutoSvgRasterizer() {
    return std::make_unique<PlutoSvgRasterizer>();
}

} // namespace neuland::gfx
