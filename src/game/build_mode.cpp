#include "game/build_mode.h"

#include "data/defs.h"
#include "sim/roads.h"


#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace neuland {

void BuildMode::select(u16 def) {
    mode_ = Mode::Place;
    def_ = def;
    dragStart_.reset();
    dragTiles_.clear();
}

void BuildMode::demolishMode() {
    mode_ = Mode::Demolish;
    dragStart_.reset();
    dragTiles_.clear();
}

void BuildMode::plantMode() {
    mode_ = Mode::Plant;
    dragStart_.reset();
    dragTiles_.clear();
}

void BuildMode::clearMode() {
    mode_ = Mode::Clear;
    dragStart_.reset();
    dragTiles_.clear();
}

void BuildMode::foundMode(u16 kontorDef, u16 ship) {
    mode_ = Mode::Found;
    def_ = kontorDef;
    ship_ = ship;
    dragStart_.reset();
    dragTiles_.clear();
}

void BuildMode::cancel() {
    mode_ = Mode::None;
    abortDrag();
}

void BuildMode::abortDrag() {
    dragStart_.reset();
    dragTiles_.clear();
    paint_ = false;
}

bool BuildMode::paintDrag(sim::BuildingDefs defs) const {
    return mode_ == Mode::Plant || mode_ == Mode::Clear || (mode_ == Mode::Place && def_ < defs.size() && defs[def_].field);
}

void BuildMode::hover(IVec2 tile, IVec2 building) {
    hover_ = tile;
    hoverBuilding_ = building;
    if (!dragStart_ || tile.x < 0) return;
    if (paint_) addPaintTile(tile);
    else updateDragLine(tile);
}

void BuildMode::addPaintTile(IVec2 t) {
    if (std::find(dragTiles_.begin(), dragTiles_.end(), t) == dragTiles_.end()) dragTiles_.push_back(t);
}

// Manhattan L: first along x, then along y. Without duplicates.
void BuildMode::updateDragLine(IVec2 to) {
    dragTiles_.clear();
    const IVec2 from = *dragStart_;
    const i32 sx = to.x >= from.x ? 1 : -1;
    const i32 sy = to.y >= from.y ? 1 : -1;
    for (i32 x = from.x; x != to.x + sx; x += sx) dragTiles_.push_back({x, from.y});
    for (i32 y = from.y + sy; y != to.y + sy; y += sy) dragTiles_.push_back({to.x, y});
}

void BuildMode::leftDown(IVec2 tile, sim::BuildingDefs defs) {
    if (tile.x < 0) return;
    const bool road = mode_ == Mode::Place && def_ < defs.size() && defs[def_].road;
    if (!road && !paintDrag(defs)) return;
    paint_ = !road;
    dragStart_ = tile;
    dragTiles_.assign(1, tile);
}

void BuildMode::leftUp(IVec2 tile, IVec2 building, const sim::Snapshot& snap, sim::BuildingDefs defs, std::vector<sim::Command>& out) {
    switch (mode_) {
    case Mode::None: break;
    case Mode::Place:
        if (def_ >= defs.size()) break;
        if (dragStart_) {
            if (tile.x >= 0) { if (paint_) addPaintTile(tile); else updateDragLine(tile); }
            for (const IVec2 t : dragTiles_) out.push_back(sim::PlaceBuilding{def_, t, rot_});
        } else if (tile.x >= 0) {
            // A farm that fits is followed by its field (Devlog 098): fields are not in the menu, the next drag lays them out.
            // A red spot keeps the farm selected.
            const bool fits = sim::canPlace(snap.world, defs, def_, tile, snap.viewPlayer, snap.hubActive, false, nullptr, rot_) ==
                              sim::PlaceError::None;
            out.push_back(sim::PlaceBuilding{def_, tile, rot_}); // the sim validates again (start of the tick)
            if (fits)
                if (const i32 field = fieldOf(defs, def_); field >= 0) select(static_cast<u16>(field));
        }
        break;
    case Mode::Demolish: {
        // Building or own road/bridge (devlog 029).
        // The hit on the model goes first: what was marked is demolished — not the tile behind the roof (devlog 038).
        const IVec2 t = building.x >= 0 ? building : tile;
        if (t.x >= 0 && (snap.world.buildingAt(t.x, t.y) || sim::isRoadOfAt(snap.world, t.x, t.y, snap.viewPlayer))) out.push_back(sim::Demolish{t});
        break;
    }
    case Mode::Plant:
        if (dragStart_) {
            if (tile.x >= 0) addPaintTile(tile);
            for (const IVec2 t : dragTiles_) out.push_back(sim::PlantForest{t});
        } else if (tile.x >= 0) {
            out.push_back(sim::PlantForest{tile});
        }
        break;
    case Mode::Clear: // no buildingAt filter as for demolishing: forest is terrain, not a building — the sim checks (canClearForest)
        if (dragStart_) {
            if (tile.x >= 0) addPaintTile(tile);
            for (const IVec2 t : dragTiles_) out.push_back(sim::ClearForest{t});
        } else if (tile.x >= 0) {
            out.push_back(sim::ClearForest{tile});
        }
        break;
    case Mode::Found:
        if (tile.x >= 0) {
            out.push_back(sim::FoundKontor{ship_, tile, rot_}); // the sim validates (canFoundKontor)
            mode_ = Mode::None;                            // one trading post per click
        }
        break;
    }
    dragStart_.reset();
    dragTiles_.clear();
    paint_ = false;
}

// Decides *what* the ghost shows (tiles, validity) — it is drawn in Game::prepareWorld3d. The separation keeps the
// building rules in one place and testable without graphics.
void BuildMode::describeGhost(const sim::Snapshot& snap, const sim::SimDefs& sd, u8 player, std::vector<GhostItem>& out) const {
    out.clear();
    if (mode_ == Mode::None) return;
    const sim::BuildingDefs defs = sd.buildings;
    using Kind = GhostItem::Kind;
    using Tone = GhostItem::Tone;
    auto tone = [](bool ok) { return ok ? Tone::Ok : Tone::Bad; };

    if (mode_ == Mode::Demolish) {
        // Hit on a model before the ground tile: if a roof overhangs a neighbouring tile, it still marks its own building.
        const sim::Building* b = hoverBuilding_.x >= 0 ? snap.world.buildingAt(hoverBuilding_.x, hoverBuilding_.y)
                                                      : (hover_.x >= 0 ? snap.world.buildingAt(hover_.x, hover_.y) : nullptr);
        if (!b) { // own road/bridge (devlog 029)
            if (hover_.x >= 0 && sim::isRoadOfAt(snap.world, hover_.x, hover_.y, player)) out.push_back({Kind::Cursor, Tone::Bad, hover_});
            return;
        }
        const Tone t = defs[b->def].indestructible ? Tone::Blocked : Tone::Bad;
        const IVec2 fp = sim::footprintOf(defs, *b);
        for (i32 dy = 0; dy < fp.y; ++dy)
            for (i32 dx = 0; dx < fp.x; ++dx) out.push_back({Kind::Cursor, t, b->origin + IVec2{dx, dy}});
        return;
    }
    if (hover_.x < 0) return; // everything below needs a ground tile under the mouse

    if (mode_ == Mode::Found) {
        if (def_ >= defs.size()) return;
        const bool ok = sim::canFoundKontor(snap.world, defs, sd.ships, sd.navDef(), ship_, hover_, nullptr, rot_) == sim::PlaceError::None;
        out.push_back({Kind::Footprint, tone(ok), hover_});
        return;
    }

    if (mode_ == Mode::Plant || mode_ == Mode::Clear) {
        const bool clear = mode_ == Mode::Clear;
        auto add = [&](IVec2 t) {
            const bool ok = (clear ? sim::canClearForest(snap.world, defs, t, player, snap.hubActive)
                                   : sim::canPlantForest(snap.world, defs, t, player)) == sim::PlaceError::None;
            out.push_back({Kind::Cursor, tone(ok), t});
        };
        if (dragStart_) for (const IVec2 t : dragTiles_) add(t);
        else add(hover_);
        return;
    }

    if (def_ >= defs.size()) return;
    const sim::BuildingDef& d = defs[def_];
    if (d.road || d.field) { // 1x1, without direction
        // canPlace looks at each tile alone, the sim pays tile by tile: what the tiles before this one use up is gone. Without
        // the running sum a line of 20 stone tiles would be all green with bricks for five (Devlog 071).
        std::array<i32, sim::kMaxGoods> used{};
        auto add = [&](IVec2 t) {
            u8 island = 0;
            bool ok = sim::canPlace(snap.world, defs, def_, t, player, snap.hubActive, false, &island) == sim::PlaceError::None;
            if (ok && island != 0) {
                const auto& materials = sim::costAt(snap.world, d, t).materials;
                const auto& stock = snap.world.city(island, player).stock;
                for (const sim::GoodAmount& m : materials)
                    if (m.first >= 0 && used[static_cast<usize>(m.first)] + m.second > stock[static_cast<usize>(m.first)]) ok = false;
                if (ok)
                    for (const sim::GoodAmount& m : materials)
                        if (m.first >= 0) used[static_cast<usize>(m.first)] += m.second;
            }
            out.push_back({Kind::Tile, tone(ok), t});
        };
        if (dragStart_) for (const IVec2 t : dragTiles_) add(t);
        else add(hover_);
        return;
    }
    const bool ok = sim::canPlace(snap.world, defs, def_, hover_, player, snap.hubActive, false, nullptr, rot_) == sim::PlaceError::None;
    out.push_back({Kind::Footprint, tone(ok), hover_});
}

i32 BuildMode::fieldOf(sim::BuildingDefs defs, u16 farm) {
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].field && defs[i].fieldFor == static_cast<i32>(farm)) return static_cast<i32>(i);
    return -1;
}

std::vector<std::vector<u16>> BuildMode::menuGroups(const data::Defs& defs) {
    std::vector<std::vector<u16>> groups;
    const auto& b = defs.buildings();
    for (const std::vector<u8>& cats : defs.menuGroups()) {
        std::vector<u16>& g = groups.emplace_back();
        for (const u8 c : cats)
            for (usize i = 0; i < b.size(); ++i)
                if (b[i].buildable && !b[i].field && b[i].category == c) g.push_back(static_cast<u16>(i));
    }
    return groups;
}

} // namespace neuland
