#pragma once
#include "core/math.h"
#include "core/types.h"
#include "data/model_defs.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <algorithm>
#include <span>

// Fields and pastures that lie side by side look like one (Devlog 105): what a tile shows depends on its neighbours. Presentation
// only — for the sim every tile stays a building of its own, to be selected and demolished alone.
//
// Like game/anim.h without any state: everything here is a function of the snapshot, so nothing has to be updated when a field is
// built, demolished or loaded. Free of SDL, so that the tests can check it.
namespace neuland {

struct FieldLook {
    u8 mask = 0;      // neighbours it grows together with (data::JoinBit), its farm included
    u8 yard = 0;      // sides on which its farm lies (kJoinN .. kJoinW)
    bool rare = true; // shows the parts that stand only here and there (a scarecrow)
    u8 turn = 0;      // quarter turns of the animals (only models with "turn")
};

// Tiles in the order of sim::World, neighbours as offsets in the order of data::JoinBit.
inline constexpr IVec2 kJoinDir[8] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}};

// Look of a field of `def` on `tile`. It joins fields of the same def and owner, no matter which farm harvests them, and the farm it
// belongs to. `planned` (sorted by y, then x): tiles that count as such fields already, the ones being laid out with the mouse.
inline bool plannedBefore(IVec2 a, IVec2 b) { return a.y != b.y ? a.y < b.y : a.x < b.x; }
inline FieldLook fieldLook(const sim::World& w, sim::BuildingDefs defs, u16 def, u8 owner, IVec2 tile, std::span<const IVec2> planned = {}) {
    FieldLook look;
    const i32 farm = def < defs.size() ? defs[def].fieldFor : -1;
    u8 fields = 0;
    for (int k = 0; k < 8; ++k) {
        const IVec2 t = tile + kJoinDir[k];
        const u8 bit = static_cast<u8>(1 << k);
        const sim::Building* b = w.buildingAt(t.x, t.y);
        if (b && b->owner == owner && b->def == def) fields |= bit;
        else if (b && b->owner == owner && farm >= 0 && b->def == static_cast<u16>(farm)) look.mask |= bit;
        else if (!planned.empty() && std::binary_search(planned.begin(), planned.end(), t, plannedBefore)) fields |= bit;
    }
    look.yard = look.mask & 15;
    look.mask |= fields;
    // Here and there: every seventh tile along a row and along a column, never two side by side, and the tiles with no field to
    // the north and west. Every field has at least one of those, its northernmost and there westernmost tile — without searching it.
    const i32 pattern = (tile.x + 3 * tile.y) % 7;
    look.rare = pattern == 0 || (fields & (data::kJoinN | data::kJoinW)) == 0;
    u32 h = static_cast<u32>(tile.x) * 0x9E3779B1u ^ static_cast<u32>(tile.y) * 0x85EBCA77u;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    look.turn = static_cast<u8>((h >> 28) & 3);
    return look;
}

} // namespace neuland
