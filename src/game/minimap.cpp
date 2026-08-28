#include "game/minimap.h"

#include "core/log.h"

namespace anno {

namespace {
struct Rgb { u8 r, g, b; };
constexpr Rgb kTerrain[sim::kTerrainCount] = {{27, 63, 110}, {46, 111, 168}, {217, 197, 138}, {90, 160, 74}, {47, 107, 42}, {138, 138, 138}};
constexpr Rgb kBuilding{122, 74, 43}, kRoad{176, 141, 91}, kKontor{224, 176, 64}, kField{150, 190, 70};

void put(gfx::Bitmap& b, i32 x, i32 y, Rgb c) {
    u8* p = b.pixels.data() + (static_cast<usize>(y) * b.width + static_cast<usize>(x)) * 4;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = 255;
}
} // namespace

bool Minimap::init(SDL_GPUDevice* dev) { return atlas_.init(dev, 256, 0); }

void Minimap::shutdown() { atlas_.shutdown(); }

void Minimap::rebuild(const sim::World& w, sim::BuildingDefs bd) {
    if (w.size.x <= 0 || w.size.y <= 0 || w.size.x > 256 || w.size.y > 256) return;
    if (size_ != w.size || bmp_.pixels.empty()) {
        size_ = w.size;
        bmp_.width = static_cast<u32>(w.size.x);
        bmp_.height = static_cast<u32>(w.size.y);
        bmp_.pixels.assign(static_cast<usize>(bmp_.width) * bmp_.height * 4, 0);
        region_ = {};
    }
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const sim::Tile& t = w.at(x, y);
            Rgb c = kTerrain[static_cast<usize>(t.terrain)];
            if (const sim::Building* b = w.building(t.building); b && b->def < bd.size()) {
                const sim::BuildingDef& d = bd[b->def];
                c = d.kontor ? kKontor : d.road ? kRoad : d.field ? kField : kBuilding;
            }
            put(bmp_, x, y, c);
        }
    if (region_.valid()) atlas_.update(region_, bmp_);
    else if (!atlas_.add(bmp_, region_)) log::warn("minimap: Atlas voll");
}

} // namespace anno
