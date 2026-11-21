#include "game/build_mode.h"

#include "data/defs.h"
#include "sim/roads.h"
#include "gfx/footprint_draw.h"


#include <algorithm>
#include <cstdio>
#include <string>

namespace anno {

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

// Manhattan-L: erst entlang x, dann entlang y. Ohne Duplikate.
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
            out.push_back(sim::PlaceBuilding{def_, tile, rot_}); // Sim validiert erneut (Tick-Anfang)
        }
        break;
    case Mode::Demolish: {
        // Gebaeude oder eigene Strasse/Bruecke (Devlog 029 schliesst die Luecke aus Devlog 027: die Sim konnte Strassen seit M19 abreissen).
        // Der Sprite-Treffer geht vor: abgerissen wird, was markiert war — nicht das Tile hinter dem Dach (Devlog 038).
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
    case Mode::Clear: // kein buildingAt-Filter wie beim Abriss: Wald ist Terrain, kein Gebaeude — die Sim prueft (canClearForest)
        if (dragStart_) {
            if (tile.x >= 0) addPaintTile(tile);
            for (const IVec2 t : dragTiles_) out.push_back(sim::ClearForest{t});
        } else if (tile.x >= 0) {
            out.push_back(sim::ClearForest{tile});
        }
        break;
    case Mode::Found:
        if (tile.x >= 0) {
            out.push_back(sim::FoundKontor{ship_, tile, rot_}); // Sim validiert (canFoundKontor)
            mode_ = Mode::None;                            // ein Kontor je Klick
        }
        break;
    }
    dragStart_.reset();
    dragTiles_.clear();
    paint_ = false;
}

// Entscheidet, *was* der Ghost zeigt (Tiles, Gueltigkeit) — gezeichnet wird woanders: drawGhost unten mit Sprites,
// Game::prepareWorld3d mit Netzen. Vorher stand diese Logik in drawGhost; sie zweimal zu fuehren hiesse, dass
// die beiden Renderpfade bei der naechsten Bauregel auseinanderlaufen.
void BuildMode::describeGhost(const sim::Snapshot& snap, const sim::SimDefs& sd, u8 player, std::vector<GhostItem>& out) const {
    out.clear();
    if (mode_ == Mode::None) return;
    const sim::BuildingDefs defs = sd.buildings;
    using Kind = GhostItem::Kind;
    using Tone = GhostItem::Tone;
    auto tone = [](bool ok) { return ok ? Tone::Ok : Tone::Bad; };

    if (mode_ == Mode::Demolish) {
        // Sprite-Treffer vor Boden-Raute: ragt ein Dach ueber ein Nachbar-Tile, markiert es trotzdem sein Gebaeude.
        const sim::Building* b = hoverBuilding_.x >= 0 ? snap.world.buildingAt(hoverBuilding_.x, hoverBuilding_.y)
                                                      : (hover_.x >= 0 ? snap.world.buildingAt(hover_.x, hover_.y) : nullptr);
        if (!b) { // eigene Strasse/Bruecke (Devlog 029)
            if (hover_.x >= 0 && sim::isRoadOfAt(snap.world, hover_.x, hover_.y, player)) out.push_back({Kind::Cursor, Tone::Bad, hover_});
            return;
        }
        const Tone t = defs[b->def].indestructible ? Tone::Blocked : Tone::Bad;
        const IVec2 fp = sim::footprintOf(defs, *b);
        for (i32 dy = 0; dy < fp.y; ++dy)
            for (i32 dx = 0; dx < fp.x; ++dx) out.push_back({Kind::Cursor, t, b->origin + IVec2{dx, dy}});
        return;
    }
    if (hover_.x < 0) return; // alles Weitere setzt eine Boden-Raute unter der Maus voraus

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
    if (d.road || d.field) { // 1x1, richtungslos
        auto add = [&](IVec2 t) {
            const bool ok = sim::canPlace(snap.world, defs, def_, t, player, snap.hubActive) == sim::PlaceError::None;
            out.push_back({Kind::Tile, tone(ok), t});
        };
        if (dragStart_) for (const IVec2 t : dragTiles_) add(t);
        else add(hover_);
        return;
    }
    const bool ok = sim::canPlace(snap.world, defs, def_, hover_, player, snap.hubActive, false, nullptr, rot_) == sim::PlaceError::None;
    out.push_back({Kind::Footprint, tone(ok), hover_});
}

void BuildMode::drawGhost(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, const gfx::Camera& cam, Vec2 org, gfx::ViewRot view,
                          const sim::Snapshot& snap, const sim::SimDefs& sd, const Sprites& sprites, u8 player) const {
    if (mode_ == Mode::None || !sprites.buildings) return;
    const f32 s = cam.scale();
    const sim::BuildingDefs defs = sd.buildings;
    // Footprint-Ghost in der gedrehten Ansicht: Blickvariante = Gebaeude-Drehung + Kartendrehung (M23.5, wie
    // Game::prepareBuildings), Welt-Footprint erst gedreht, dann in View-Tiles, ggf. gespiegelt.
    auto ghostFootprint = [&](IVec2 origin, IVec2 fp, u32 color) {
        const gfx::RotatedSprite& set = (*sprites.buildings)[def_];
        const int k = (rot_ + view.r) & 3;
        const gfx::ViewRot::Rect2 v = view.toViewRect(origin, sim::rotFootprint(fp, rot_));
        gfx::drawFootprint(batch, lib.get(set.id[k], s), cam, org, v.origin, v.fp, color, gfx::kGhostDepth, set.mirror[k]);
        // Anbau (Muehlenfluegel) in Bild 0 mitzeichnen, sonst zeigt die Vorschau eine fluegellose Muehle. Der
        // Ghost animiert nicht — er steht ja auch nicht.
        if (!sprites.overlays || def_ >= sprites.overlays->size()) return;
        const BuildingOverlay& ov = (*sprites.overlays)[def_];
        if (!ov.valid()) return;
        const Vec2 ap = gfx::footprintPointToView(v.origin, defs[def_].footprint, k, set.drawnView(k), set.mirror[k],
                                                  {ov.anchor.fx, ov.anchor.fy});
        gfx::drawAnchored(batch, lib.get(ov.clip.at(0).id[0], s), cam, org, ap, ov.anchor.z, color, gfx::kGhostDepth);
    };

    static thread_local std::vector<GhostItem> items; // je Frame neu gefuellt, ohne Allokation nach dem Aufwaermen
    describeGhost(snap, sd, player, items);
    for (const GhostItem& it : items) {
        const u32 color = it.tone == GhostItem::Tone::Ok ? gfx::kGhostOk
                          : it.tone == GhostItem::Tone::Bad ? gfx::kGhostBad : gfx::rgbaPremul(200, 200, 200, 120);
        switch (it.kind) {
        case GhostItem::Kind::Cursor:
            if (sprites.cursor != gfx::kInvalidSprite)
                gfx::drawTileSprite(batch, lib.get(sprites.cursor, s), cam, org, view.toView(it.tile), color, gfx::kGhostDepth);
            break;
        case GhostItem::Kind::Tile: // 1x1, richtungslos: Basis-Sprite reicht
            if (def_ < sprites.buildings->size())
                gfx::drawTileSprite(batch, lib.get((*sprites.buildings)[def_].base(), s), cam, org, view.toView(it.tile), color, gfx::kGhostDepth);
            break;
        case GhostItem::Kind::Footprint:
            if (def_ < sprites.buildings->size()) ghostFootprint(it.tile, defs[def_].footprint, color);
            break;
        }
    }
}

std::vector<u16> BuildMode::menuOrder(const data::Defs& defs) {
    std::vector<u16> order;
    const auto& b = defs.buildings();
    for (usize c = 0; c < defs.categories().size(); ++c)
        for (usize i = 0; i < b.size(); ++i)
            if (b[i].buildable && b[i].category == c) order.push_back(static_cast<u16>(i));
    return order;
}

} // namespace anno
