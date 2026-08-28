#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/world.h"

#include <vector>

namespace anno {

// Marktkarren: rein kosmetisch (kein Sim-Zustand, kein Hash). Wenn ein Gebaeude einen Produktionszyklus
// abschliesst (progress springt zurueck), faehrt ein Karren ueber die Strassen (sim::roadPathToHub) zum
// naechsten Hub der Insel und zurueck. Max. ein Karren pro Gebaeude.
class CartSystem {
public:
    void onTick(const sim::World& w, sim::BuildingDefs defs); // nach sim::step aufrufen
    void update(f32 dt);                                       // pro Frame
    void draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, gfx::SpriteId sprite, const gfx::Camera& cam,
              Vec2 org) const;
    usize count() const { return carts_.size(); }
    void clear() { carts_.clear(); prev_.clear(); }

private:
    struct Track {
        u32 progress = 0;
        IVec2 origin{};
        bool valid = false;
    };
    struct Cart {
        u16 building;
        std::vector<Vec2> pts; // Gebaeudemitte, Strassen-Mitten, Hubmitte (Tile-Koordinaten)
        std::vector<f32> cum;  // kumulierte Laenge bis pts[i]
        f32 dist;              // zurueckgelegte Strecke auf der aktuellen Richtung
        bool back;             // Rueckweg
    };
    bool hasCart(u16 building) const;
    Vec2 position(const Cart& c) const;

    std::vector<Track> prev_; // Index = Handle
    std::vector<Cart> carts_;
    sim::RoadScratch roads_;
    std::vector<IVec2> path_;
};

} // namespace anno
