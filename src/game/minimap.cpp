#include "game/minimap.h"

#include "core/log.h"

namespace neuland {

bool Minimap::init(SDL_GPUDevice* dev) {
    dev_ = dev;
    return atlas_.init(dev, kTex, 0);
}

void Minimap::shutdown() {
    atlas_.shutdown();
    region_ = {};
    size_ = {};
}

void Minimap::rebuild(const sim::World& w, sim::BuildingDefs bd, u32 warmGoods) {
    if (w.size.x <= 0 || w.size.y <= 0 || !dev_) return;
    ui::minimapClasses(w, bd, ui::minimapBlock(w.size, static_cast<i32>(kTex)), img_, warmGoods);
    const auto bw = static_cast<u32>(img_.size.x), bh = static_cast<u32>(img_.size.y);
    if (size_ != w.size || bmp_.width != bw || bmp_.height != bh || bmp_.pixels.empty()) {
        // Groessenwechsel (Spielstand einer anderen Karte, Kartenwahl): der Shelf-Packer kennt keine Freigabe, eine
        // zweite Zelle passt nicht mehr auf die 256er-Seite ("minimap: Atlas voll", leere Minimap). Deshalb die
        // Seite neu anlegen. SDL_GPU haelt die alte Textur am Leben, solange ein eingereichter Command-Buffer sie
        // noch liest.
        if (region_.valid()) {
            atlas_.shutdown();
            if (!atlas_.init(dev_, kTex, 0)) {
                log::warn("minimap: Atlas nach Groessenwechsel nicht neu anlegbar");
                region_ = {};
                return;
            }
        }
        region_ = {};
        size_ = w.size;
        bmp_.width = bw;
        bmp_.height = bh;
    }
    ui::minimapPaint(img_, bmp_.pixels);
    if (region_.valid()) atlas_.update(region_, bmp_);
    else if (!atlas_.add(bmp_, region_)) log::warn("minimap: Atlas voll ({}x{} Bildpunkte, Block {})", bw, bh, img_.block);
}

} // namespace neuland
