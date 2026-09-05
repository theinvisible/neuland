#include "gfx/atlas.h"

#include "core/log.h"

#include <stb_image_write.h>

#include <algorithm>
#include <cstring>

namespace anno::gfx {

bool SpriteAtlas::init(SDL_GPUDevice* dev, u32 pageSize, u32 padding) {
    dev_ = dev;
    pageSize_ = pageSize;
    padding_ = padding;
    return newPage();
}

void SpriteAtlas::shutdown() {
    for (Page& p : pages_)
        if (p.tex) SDL_ReleaseGPUTexture(dev_, p.tex);
    pages_.clear();
    dev_ = nullptr;
}

bool SpriteAtlas::newPage() {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = pageSize_;
    info.height = pageSize_;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    Page page;
    page.tex = SDL_CreateGPUTexture(dev_, &info);
    if (!page.tex) {
        log::error("atlas: SDL_CreateGPUTexture failed: {}", SDL_GetError());
        return false;
    }
    page.pixels.assign(static_cast<usize>(pageSize_) * pageSize_ * 4, 0);
    pages_.push_back(std::move(page));
    log::debug("atlas: new page #{} ({}x{})", pages_.size() - 1, pageSize_, pageSize_);
    return true;
}

bool SpriteAtlas::packInto(Page& page, u32 w, u32 h, u32& outX, u32& outY) {
    if (w > pageSize_ || h > pageSize_) return false;
    // Passendes Shelf: Hoehe reicht, nicht mehr als 50% Verschnitt, Platz in der Breite
    for (Shelf& s : page.shelves) {
        if (h <= s.h && h * 3 >= s.h * 2 && s.x + w <= pageSize_) {
            outX = s.x;
            outY = s.y;
            s.x += w;
            return true;
        }
    }
    if (page.nextShelfY + h <= pageSize_) {
        page.shelves.push_back({page.nextShelfY, h, w});
        outX = 0;
        outY = page.nextShelfY;
        page.nextShelfY += h;
        return true;
    }
    return false;
}

// Bereich zum Hochladen vormerken (Vereinigungshuelle ueber den Frame).
void SpriteAtlas::markDirty(Page& page, IRect r) {
    if (r.w <= 0 || r.h <= 0) return;
    if (!page.hasDirty) {
        page.dirty = r;
        page.hasDirty = true;
        return;
    }
    const i32 x0 = std::min(page.dirty.x, r.x), y0 = std::min(page.dirty.y, r.y);
    const i32 x1 = std::max(page.dirty.right(), r.right()), y1 = std::max(page.dirty.bottom(), r.bottom());
    page.dirty = {x0, y0, x1 - x0, y1 - y0};
}

void SpriteAtlas::blit(Page& page, const Bitmap& bmp, u32 x, u32 y) {
    for (u32 row = 0; row < bmp.height; ++row) {
        const u8* src = bmp.pixels.data() + static_cast<usize>(row) * bmp.width * 4;
        u8* dst = page.pixels.data() + (static_cast<usize>(y + row) * pageSize_ + x) * 4;
        std::memcpy(dst, src, static_cast<usize>(bmp.width) * 4);
    }
    markDirty(page, {static_cast<i32>(x), static_cast<i32>(y), static_cast<i32>(bmp.width), static_cast<i32>(bmp.height)});
}

bool SpriteAtlas::add(const Bitmap& bmp, SpriteRegion& out) {
    const u32 cellW = bmp.width + 2 * padding_;
    const u32 cellH = bmp.height + 2 * padding_;
    for (u32 attempt = 0; attempt < 2; ++attempt) {
        for (u32 i = 0; i < pages_.size(); ++i) {
            u32 cx = 0, cy = 0;
            if (!packInto(pages_[i], cellW, cellH, cx, cy)) continue;
            const u32 x = cx + padding_, y = cy + padding_;
            blit(pages_[i], bmp, x, y);
            // Die ganze Zelle hochladen, nicht nur das Sprite: die Textur kommt uninitialisiert von der GPU, und
            // der transparente Rand wird gelesen, sobald ein Shader ausserhalb der Region abtastet (Auswahl-Kontur,
            // gfx/sprite_batch.h kFlagOutline). Ohne das staende dort Muell — sichtbar an jedem Sprite, das in
            // seiner Seite ganz links oder oben liegt. Kostet nichts: dirty ist ohnehin eine Bounding-Box.
            markDirty(pages_[i], {static_cast<i32>(cx), static_cast<i32>(cy), static_cast<i32>(cellW), static_cast<i32>(cellH)});
            out.texture = pages_[i].tex;
            out.page = i;
            out.x = x;
            out.y = y;
            out.w = bmp.width;
            out.h = bmp.height;
            const f32 inv = 1.f / static_cast<f32>(pageSize_);
            out.u0 = static_cast<f32>(x) * inv;
            out.v0 = static_cast<f32>(y) * inv;
            out.u1 = static_cast<f32>(x + bmp.width) * inv;
            out.v1 = static_cast<f32>(y + bmp.height) * inv;
            return true;
        }
        if (!newPage()) return false;
    }
    log::error("atlas: sprite {}x{} passt in keine Seite", bmp.width, bmp.height);
    return false;
}

bool SpriteAtlas::update(const SpriteRegion& r, const Bitmap& bmp) {
    if (!r.valid() || r.page >= pages_.size() || r.w != bmp.width || r.h != bmp.height) return false;
    blit(pages_[r.page], bmp, r.x, r.y);
    return true;
}

void SpriteAtlas::flush(SDL_GPUCommandBuffer* cmd) {
    bool any = false;
    for (const Page& p : pages_) any |= p.hasDirty;
    if (!any) return;

    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    for (Page& p : pages_) {
        if (!p.hasDirty) continue;
        const IRect d = p.dirty;
        const u32 dw = static_cast<u32>(d.w), dh = static_cast<u32>(d.h);
        const u32 bytes = dw * dh * 4;

        SDL_GPUTransferBufferCreateInfo tinfo{};
        tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tinfo.size = bytes;
        SDL_GPUTransferBuffer* tbo = SDL_CreateGPUTransferBuffer(dev_, &tinfo);
        if (!tbo) {
            log::error("atlas: transfer buffer failed: {}", SDL_GetError());
            continue;
        }
        auto* dst = static_cast<u8*>(SDL_MapGPUTransferBuffer(dev_, tbo, false));
        for (u32 row = 0; row < dh; ++row) {
            const u8* src = p.pixels.data() +
                            ((static_cast<usize>(d.y) + row) * pageSize_ + static_cast<usize>(d.x)) * 4;
            std::memcpy(dst + static_cast<usize>(row) * dw * 4, src, static_cast<usize>(dw) * 4);
        }
        SDL_UnmapGPUTransferBuffer(dev_, tbo);

        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = tbo;
        src.pixels_per_row = dw;
        src.rows_per_layer = dh;
        SDL_GPUTextureRegion region{};
        region.texture = p.tex;
        region.x = static_cast<u32>(d.x);
        region.y = static_cast<u32>(d.y);
        region.w = dw;
        region.h = dh;
        region.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &region, false);
        SDL_ReleaseGPUTransferBuffer(dev_, tbo); // wird erst nach Ausfuehrung freigegeben

        log::debug("atlas: upload page {} rect {},{} {}x{}", &p - pages_.data(), d.x, d.y, d.w, d.h);
        p.hasDirty = false;
    }
    SDL_EndGPUCopyPass(copy);
}

// Alpha eines Region-Pixels aus der CPU-Kopie (Treffertest gegen die Sprite-Silhouette, Devlog 038).
u8 SpriteAtlas::alphaAt(const SpriteRegion& r, u32 px, u32 py) const {
    if (px >= r.w || py >= r.h || r.page >= pages_.size()) return 0;
    const Page& p = pages_[r.page];
    if (r.texture != p.tex) return 0; // Region aus einem fremden Atlas (Font, Minimap): nicht in unsere Pixel greifen
    return p.pixels[((static_cast<usize>(r.y) + py) * pageSize_ + r.x + px) * 4 + 3];
}

bool SpriteAtlas::dumpPage(u32 page, const std::string& pngPath) const {
    if (page >= pages_.size()) return false;
    const Page& p = pages_[page];
    const int ok = stbi_write_png(pngPath.c_str(), static_cast<int>(pageSize_), static_cast<int>(pageSize_), 4,
                                  p.pixels.data(), static_cast<int>(pageSize_ * 4));
    return ok != 0;
}

} // namespace anno::gfx
