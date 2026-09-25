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
    page.alpha.assign(static_cast<usize>(pageSize_) * pageSize_, 0);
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

void SpriteAtlas::stage(Page& page, IRect rect, const Bitmap& bmp, u32 x, u32 y) {
    Pending pd;
    pd.rect = rect;
    const usize rw = static_cast<usize>(rect.w);
    pd.rgba.assign(rw * static_cast<usize>(rect.h) * 4, 0);
    const usize ox = x - static_cast<u32>(rect.x), oy = y - static_cast<u32>(rect.y);
    for (u32 row = 0; row < bmp.height; ++row) {
        const u8* src = bmp.pixels.data() + static_cast<usize>(row) * bmp.width * 4;
        std::memcpy(pd.rgba.data() + ((oy + row) * rw + ox) * 4, src, static_cast<usize>(bmp.width) * 4);
        u8* a = page.alpha.data() + static_cast<usize>(y + row) * pageSize_ + x;
        for (u32 col = 0; col < bmp.width; ++col) a[col] = src[col * 4 + 3];
    }
    page.pending.push_back(std::move(pd));
}

bool SpriteAtlas::add(const Bitmap& bmp, SpriteRegion& out) {
    const u32 cellW = bmp.width + 2 * padding_;
    const u32 cellH = bmp.height + 2 * padding_;
    // Groesser als eine Seite passt nie: gleich ablehnen. Vorher legte das zwei leere Seiten an (je 16/64 MB CPU/GPU),
    // bevor es scheiterte.
    if (cellW > pageSize_ || cellH > pageSize_) {
        log::error("atlas: sprite {}x{} groesser als eine Seite ({})", bmp.width, bmp.height, pageSize_);
        return false;
    }
    for (u32 attempt = 0; attempt < 2; ++attempt) {
        for (u32 i = 0; i < pages_.size(); ++i) {
            u32 cx = 0, cy = 0;
            if (!packInto(pages_[i], cellW, cellH, cx, cy)) continue;
            const u32 x = cx + padding_, y = cy + padding_;
            // Die ganze Zelle hochladen, nicht nur das Sprite: die Textur kommt uninitialisiert von der GPU, und
            // der transparente Rand wird gelesen, sobald ein Shader ausserhalb der Region abtastet (Auswahl-Kontur,
            // gfx/sprite_batch.h kFlagOutline). Ohne das staende dort Muell — sichtbar an jedem Sprite, das in
            // seiner Seite ganz links oder oben liegt.
            stage(pages_[i], {static_cast<i32>(cx), static_cast<i32>(cy), static_cast<i32>(cellW), static_cast<i32>(cellH)}, bmp, x, y);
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
        // Eine frische Seite nimmt jede Zelle, die hineinpasst (oben geprueft) — also hoechstens eine neue je Aufruf.
        if (attempt == 0 && !newPage()) return false;
    }
    log::error("atlas: sprite {}x{} passt in keine Seite", bmp.width, bmp.height);
    return false;
}

bool SpriteAtlas::update(const SpriteRegion& r, const Bitmap& bmp) {
    if (!r.valid() || r.page >= pages_.size() || r.w != bmp.width || r.h != bmp.height) return false;
    stage(pages_[r.page], {static_cast<i32>(r.x), static_cast<i32>(r.y), static_cast<i32>(r.w), static_cast<i32>(r.h)}, bmp, r.x, r.y);
    return true;
}

void SpriteAtlas::flush(SDL_GPUCommandBuffer* cmd) {
    usize bytes = 0;
    for (const Page& p : pages_)
        for (const Pending& pd : p.pending) bytes += pd.rgba.size();
    if (bytes == 0) return;

    // Ein Transfer-Buffer fuer alle Bloecke aller Seiten, hintereinander; je Block ein Upload mit Offset.
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = static_cast<u32>(bytes);
    SDL_GPUTransferBuffer* tbo = SDL_CreateGPUTransferBuffer(dev_, &tinfo);
    if (!tbo) {
        log::error("atlas: transfer buffer ({} Bytes) failed: {}", bytes, SDL_GetError());
        return; // Bloecke bleiben stehen, naechster Versuch im naechsten Frame
    }
    auto* dst = static_cast<u8*>(SDL_MapGPUTransferBuffer(dev_, tbo, false));
    if (!dst) {
        log::error("atlas: map transfer buffer failed: {}", SDL_GetError());
        SDL_ReleaseGPUTransferBuffer(dev_, tbo);
        return;
    }
    usize off = 0;
    for (const Page& p : pages_)
        for (const Pending& pd : p.pending) {
            std::memcpy(dst + off, pd.rgba.data(), pd.rgba.size());
            off += pd.rgba.size();
        }
    SDL_UnmapGPUTransferBuffer(dev_, tbo);

    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    if (!copy) {
        log::error("atlas: copy pass failed: {}", SDL_GetError());
        SDL_ReleaseGPUTransferBuffer(dev_, tbo);
        return;
    }
    off = 0;
    usize blocks = 0;
    for (Page& p : pages_) {
        for (const Pending& pd : p.pending) {
            SDL_GPUTextureTransferInfo src{};
            src.transfer_buffer = tbo;
            src.offset = static_cast<u32>(off);
            src.pixels_per_row = static_cast<u32>(pd.rect.w);
            src.rows_per_layer = static_cast<u32>(pd.rect.h);
            SDL_GPUTextureRegion region{};
            region.texture = p.tex;
            region.x = static_cast<u32>(pd.rect.x);
            region.y = static_cast<u32>(pd.rect.y);
            region.w = static_cast<u32>(pd.rect.w);
            region.h = static_cast<u32>(pd.rect.h);
            region.d = 1;
            // cycle=false: Cycling verwuerfe den Rest der Seite — hier wird nur ein Ausschnitt ergaenzt
            SDL_UploadToGPUTexture(copy, &src, &region, false);
            off += pd.rgba.size();
            ++blocks;
        }
        p.pending.clear();
    }
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUTransferBuffer(dev_, tbo); // wird erst nach Ausfuehrung freigegeben
    log::debug("atlas: upload {} Bloecke, {} Bytes", blocks, bytes);
}

// Alpha eines Region-Pixels aus der CPU-Kopie (Treffertest gegen die Sprite-Silhouette, Devlog 038).
u8 SpriteAtlas::alphaAt(const SpriteRegion& r, u32 px, u32 py) const {
    if (px >= r.w || py >= r.h || r.page >= pages_.size()) return 0;
    const Page& p = pages_[r.page];
    if (r.texture != p.tex) return 0; // Region aus einem fremden Atlas (Font, Minimap): nicht in unsere Pixel greifen
    return p.alpha[(static_cast<usize>(r.y) + py) * pageSize_ + r.x + px];
}

// Debug-Dump (F2): die RGBA-Pixel liegen nur noch auf der GPU, also zuruecklesen. Wartet synchron auf die GPU —
// als Entwicklerwerkzeug vertretbar, im Spielfluss nie aufrufen.
bool SpriteAtlas::dumpPage(u32 page, const std::string& pngPath) {
    if (page >= pages_.size() || !dev_) return false;
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(dev_);
    if (!cmd) return false;
    flush(cmd); // noch Ausstehendes zuerst, sonst fehlte es im Bild

    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tinfo.size = static_cast<u32>(gpuBytesPerPage());
    SDL_GPUTransferBuffer* tbo = SDL_CreateGPUTransferBuffer(dev_, &tinfo);
    if (!tbo) {
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    if (!copy) {
        SDL_ReleaseGPUTransferBuffer(dev_, tbo);
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }
    SDL_GPUTextureRegion region{};
    region.texture = pages_[page].tex;
    region.w = pageSize_;
    region.h = pageSize_;
    region.d = 1;
    SDL_GPUTextureTransferInfo dst{};
    dst.transfer_buffer = tbo;
    dst.pixels_per_row = pageSize_;
    dst.rows_per_layer = pageSize_;
    SDL_DownloadFromGPUTexture(copy, &region, &dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    bool ok = false;
    if (fence) {
        SDL_WaitForGPUFences(dev_, true, &fence, 1);
        SDL_ReleaseGPUFence(dev_, fence);
        if (const auto* px = static_cast<const u8*>(SDL_MapGPUTransferBuffer(dev_, tbo, false))) {
            ok = stbi_write_png(pngPath.c_str(), static_cast<int>(pageSize_), static_cast<int>(pageSize_), 4, px,
                                static_cast<int>(pageSize_ * 4)) != 0;
            SDL_UnmapGPUTransferBuffer(dev_, tbo);
        }
    }
    SDL_ReleaseGPUTransferBuffer(dev_, tbo);
    return ok;
}

} // namespace anno::gfx
