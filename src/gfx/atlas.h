#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/svg_raster.h"

#include <SDL3/SDL_gpu.h>

#include <string>
#include <vector>

namespace neuland::gfx {

// Ein Ausschnitt in einer Atlas-Seite. texture-Pointer bleibt fuer die Lebensdauer des Atlas gueltig.
struct SpriteRegion {
    SDL_GPUTexture* texture = nullptr;
    u32 page = 0;
    u32 x = 0, y = 0, w = 0, h = 0; // Pixel
    f32 u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    bool valid() const { return texture != nullptr; }
};

// Teilausschnitt [px0, px1) x [py0, py1) einer Region in Region-Pixeln (9-Slice fuer HUD-Rahmen).
inline SpriteRegion sliceRect(const SpriteRegion& r, u32 px0, u32 py0, u32 px1, u32 py1) {
    SpriteRegion s = r;
    if (r.w == 0 || r.h == 0) return s;
    const f32 du = (r.u1 - r.u0) / static_cast<f32>(r.w), dv = (r.v1 - r.v0) / static_cast<f32>(r.h);
    s.x = r.x + px0;
    s.y = r.y + py0;
    s.w = px1 - px0;
    s.h = py1 - py0;
    s.u0 = r.u0 + du * static_cast<f32>(px0);
    s.u1 = r.u0 + du * static_cast<f32>(px1);
    s.v0 = r.v0 + dv * static_cast<f32>(py0);
    s.v1 = r.v0 + dv * static_cast<f32>(py1);
    return s;
}

// Mehrseitiger Textur-Atlas mit Shelf-Packer. Auf der CPU bleibt nichts liegen: neue Pixel warten als eigene
// Bloecke bis zum naechsten flush() und werden einzeln hochgeladen, der Debug-Dump liest die GPU. (Bis Devlog 054
// hielt jede Seite eine Alpha-Kopie fuer den Treffertest gegen Sprite-Silhouetten — 16 MB je 4096er-Seite.)
class SpriteAtlas {
public:
    bool init(SDL_GPUDevice* dev, u32 pageSize = 4096, u32 padding = 2);
    void shutdown();

    bool add(const Bitmap& bmp, SpriteRegion& out);
    // Pixel einer vorhandenen Region ersetzen (gleiche Groesse); wird beim naechsten flush hochgeladen (Minimap, M9).
    bool update(const SpriteRegion& r, const Bitmap& bmp);

    // Laedt geaenderte Bereiche hoch. Ausserhalb eines Render-Pass aufrufen.
    void flush(SDL_GPUCommandBuffer* cmd);

    u32 pageCount() const { return static_cast<u32>(pages_.size()); }
    u32 pageSize() const { return pageSize_; }
    u32 padding() const { return padding_; }
    // Liest die Seite von der GPU zurueck (wartet auf die GPU — nur fuer den Debug-Dump, F2).
    bool dumpPage(u32 page, const std::string& pngPath);
    // GPU-Speicher je Seite (RGBA-Textur).
    usize gpuBytesPerPage() const { return static_cast<usize>(pageSize_) * pageSize_ * 4; }

private:
    struct Shelf {
        u32 y, h, x; // x = naechste freie Spalte
    };
    // Ein noch nicht hochgeladener Block (RGBA, Zeilen dicht). Einzeln statt als Huellbox: die wuchs bei First-Fit
    // ueber alte Regale schnell zur ganzen Seite, und aus 8 MB Budget wurden bis zu 64 MB Upload.
    struct Pending {
        IRect rect;
        std::vector<u8> rgba;
    };
    struct Page {
        SDL_GPUTexture* tex = nullptr;
        std::vector<Shelf> shelves;
        u32 nextShelfY = 0;
        std::vector<Pending> pending;
    };

    bool newPage();
    bool packInto(Page& page, u32 w, u32 h, u32& outX, u32& outY);
    // bmp nach (x, y) in einen Block `rect` (enthaelt x/y); der Rest des Blocks bleibt transparent.
    void stage(Page& page, IRect rect, const Bitmap& bmp, u32 x, u32 y);

    SDL_GPUDevice* dev_ = nullptr;
    u32 pageSize_ = 4096;
    u32 padding_ = 2;
    std::vector<Page> pages_;
};

} // namespace neuland::gfx
