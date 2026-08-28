#include "game/build_mode.h"

#include "data/defs.h"
#include "gfx/footprint_draw.h"

#include <imgui.h>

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

void BuildMode::foundMode(u16 kontorDef, u16 ship) {
    mode_ = Mode::Found;
    def_ = kontorDef;
    ship_ = ship;
    dragStart_.reset();
    dragTiles_.clear();
}

void BuildMode::cancel() {
    mode_ = Mode::None;
    dragStart_.reset();
    dragTiles_.clear();
}

bool BuildMode::paintDrag(sim::BuildingDefs defs) const {
    return mode_ == Mode::Plant || (mode_ == Mode::Place && def_ < defs.size() && defs[def_].field);
}

void BuildMode::hover(IVec2 tile) {
    hover_ = tile;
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

void BuildMode::leftUp(IVec2 tile, const sim::World& w, sim::BuildingDefs defs, std::vector<sim::Command>& out) {
    switch (mode_) {
    case Mode::None: break;
    case Mode::Place:
        if (def_ >= defs.size()) break;
        if (dragStart_) {
            if (tile.x >= 0) { if (paint_) addPaintTile(tile); else updateDragLine(tile); }
            for (const IVec2 t : dragTiles_) out.push_back(sim::PlaceBuilding{def_, t});
        } else if (tile.x >= 0) {
            out.push_back(sim::PlaceBuilding{def_, tile}); // Sim validiert erneut (Tick-Anfang)
        }
        break;
    case Mode::Demolish:
        if (tile.x >= 0 && w.buildingAt(tile.x, tile.y)) out.push_back(sim::Demolish{tile});
        break;
    case Mode::Plant:
        if (dragStart_) {
            if (tile.x >= 0) addPaintTile(tile);
            for (const IVec2 t : dragTiles_) out.push_back(sim::PlantForest{t});
        } else if (tile.x >= 0) {
            out.push_back(sim::PlantForest{tile});
        }
        break;
    case Mode::Found:
        if (tile.x >= 0) {
            out.push_back(sim::FoundKontor{ship_, tile}); // Sim validiert (canFoundKontor)
            mode_ = Mode::None;                            // ein Kontor je Klick
        }
        break;
    }
    dragStart_.reset();
    dragTiles_.clear();
    paint_ = false;
}

void BuildMode::drawGhost(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, const gfx::Camera& cam, Vec2 org,
                          const sim::World& w, const sim::SimDefs& sd, const Sprites& sprites) const {
    if (mode_ == Mode::None || hover_.x < 0 || !sprites.buildings) return;
    const f32 s = cam.scale();
    const sim::BuildingDefs defs = sd.buildings;

    if (mode_ == Mode::Found) {
        if (def_ >= defs.size() || def_ >= sprites.buildings->size()) return;
        const sim::BuildingDef& d = defs[def_];
        const bool ok = sim::canFoundKontor(w, defs, sd.ships, sd.navDef(), ship_, hover_) == sim::PlaceError::None;
        gfx::drawFootprint(batch, lib.get((*sprites.buildings)[def_], s), cam, org, hover_, d.footprint, ok ? gfx::kGhostOk : gfx::kGhostBad, gfx::kGhostDepth);
        return;
    }

    if (mode_ == Mode::Demolish) {
        const sim::Building* b = w.buildingAt(hover_.x, hover_.y);
        if (!b || sprites.cursor == gfx::kInvalidSprite) return;
        const sim::BuildingDef& d = defs[b->def];
        const u32 color = d.indestructible ? gfx::rgbaPremul(200, 200, 200, 120) : gfx::kGhostBad;
        const gfx::SpriteRegion& r = lib.get(sprites.cursor, s);
        for (i32 dy = 0; dy < d.footprint.y; ++dy)
            for (i32 dx = 0; dx < d.footprint.x; ++dx)
                gfx::drawTileSprite(batch, r, cam, org, b->origin + IVec2{dx, dy}, color, gfx::kGhostDepth);
        return;
    }

    if (mode_ == Mode::Plant) {
        if (sprites.cursor == gfx::kInvalidSprite) return;
        const gfx::SpriteRegion& r = lib.get(sprites.cursor, s);
        auto drawAt = [&](IVec2 t) {
            const bool ok = sim::canPlantForest(w, defs, t) == sim::PlaceError::None;
            gfx::drawTileSprite(batch, r, cam, org, t, ok ? gfx::kGhostOk : gfx::kGhostBad, gfx::kGhostDepth);
        };
        if (dragStart_) for (const IVec2 t : dragTiles_) drawAt(t);
        else drawAt(hover_);
        return;
    }

    if (def_ >= defs.size() || def_ >= sprites.buildings->size()) return;
    const sim::BuildingDef& d = defs[def_];
    const gfx::SpriteRegion& r = lib.get((*sprites.buildings)[def_], s);
    if (d.road || d.field) {
        auto drawAt = [&](IVec2 t) {
            const bool ok = sim::canPlace(w, defs, def_, t) == sim::PlaceError::None;
            gfx::drawTileSprite(batch, r, cam, org, t, ok ? gfx::kGhostOk : gfx::kGhostBad, gfx::kGhostDepth);
        };
        if (dragStart_) for (const IVec2 t : dragTiles_) drawAt(t);
        else drawAt(hover_);
        return;
    }
    const bool ok = sim::canPlace(w, defs, def_, hover_) == sim::PlaceError::None;
    gfx::drawFootprint(batch, r, cam, org, hover_, d.footprint, ok ? gfx::kGhostOk : gfx::kGhostBad, gfx::kGhostDepth);
}

std::vector<u16> BuildMode::menuOrder(const data::Defs& defs) {
    std::vector<u16> order;
    const auto& b = defs.buildings();
    for (usize c = 0; c < defs.categories().size(); ++c)
        for (usize i = 0; i < b.size(); ++i)
            if (b[i].buildable && b[i].category == c) order.push_back(static_cast<u16>(i));
    return order;
}

void BuildMode::drawMenu(const data::Defs& defs) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 10.f, 10.f), ImGuiCond_FirstUseEver, ImVec2(1.f, 0.f));
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("Bauen", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        const auto& b = defs.buildings();
        int hotkey = 1;
        for (usize c = 0; c < defs.categories().size(); ++c) {
            bool any = false;
            for (const sim::BuildingDef& d : b) any = any || (d.buildable && d.category == c);
            if (!any) continue;
            ImGui::SeparatorText(defs.categories()[c].c_str());
            for (usize i = 0; i < b.size(); ++i) {
                const sim::BuildingDef& d = b[i];
                if (!d.buildable || d.category != c) continue;
                const bool selected = mode_ == Mode::Place && def_ == i;
                char label[96];
                if (hotkey <= 9) std::snprintf(label, sizeof label, "%d  %s", hotkey, d.name.c_str());
                else std::snprintf(label, sizeof label, "   %s", d.name.c_str());
                ++hotkey;
                if (ImGui::Selectable(label, selected)) select(static_cast<u16>(i));
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::Text("%dx%d Tiles", d.footprint.x, d.footprint.y);
                    ImGui::Text("Kosten: %d Gold", d.cost.money);
                    for (const sim::GoodAmount& m : d.cost.materials) ImGui::Text("  %d %s", m.second, defs.goodName(m.first));
                    if (d.upkeepH > 0) ImGui::Text("Unterhalt: %.1f Gold / min", static_cast<f64>(d.upkeepH) / 100.0);
                    if (d.residence && !defs.population().tiers.empty())
                        ImGui::TextDisabled("Wohnhaus: %s, bis %d Einwohner; Einwohner holen beim Kontor/Markthaus ab",
                                            defs.population().tiers[0].name.c_str(), defs.population().tiers[0].maxResidents);
                    if (d.production.active()) {
                        std::string in;
                        for (const sim::GoodAmount& g : d.production.inputs) {
                            if (!in.empty()) in += " + ";
                            in += std::to_string(g.second) + " " + defs.goodName(g.first);
                        }
                        ImGui::Text("Produktion: %s -> %d %s / %.1f s", in.empty() ? "-" : in.c_str(), d.production.outputAmount,
                                    defs.goodName(d.production.outputGood), static_cast<f64>(d.production.cycleTicks) * sim::kTickSeconds);
                    }
                    if (d.hub) ImGui::TextDisabled("Hub: Bauradius/Reichweite %d, Lager +%d%s", d.radius, d.storage,
                                                   d.kontor ? "" : " - braucht Strasse zum Kontor");
                    if (d.production.active()) ImGui::TextDisabled("Puffer: %d, wird von Karren abgeholt", d.buffer);
                    if (d.carts > 0) ImGui::TextDisabled("Karren: %d (Kapazitaet %d)%s", d.carts, d.cartCapacity,
                                                         d.production.processor() ? " - holt Inputs beim Produzenten" : "");
                    if (d.resource.active()) {
                        std::string what;
                        if (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) what = "Wald-Tiles";
                        else if (d.resource.terrainMask) what = "Wasser-Tiles";
                        for (const u16 fd : d.resource.buildingDefs) {
                            if (!what.empty()) what += "/";
                            what += b[fd].name;
                        }
                        ImGui::TextDisabled("Effizienz: %d %s im Radius %d = 100 %%", d.resource.tiles, what.c_str(), d.resource.radius);
                    }
                    if (d.field && d.fieldFor >= 0)
                        ImGui::TextDisabled("nur im Radius: %s (Ziehen = mehrere Tiles)", b[static_cast<usize>(d.fieldFor)].name.c_str());
                    if (d.coast) ImGui::TextDisabled("braucht Kueste");
                    if (d.fertilityGood >= 0) ImGui::TextDisabled("braucht Fruchtbarkeit: %s", defs.goods()[static_cast<usize>(d.fertilityGood)].name.c_str());
                    if (d.production.active() && !d.hub) ImGui::TextDisabled("braucht Strasse zu Kontor/Markthaus");
                    ImGui::EndTooltip();
                }
            }
        }
        ImGui::SeparatorText("Aktion");
        if (ImGui::Selectable("   Wald pflanzen", mode_ == Mode::Plant)) plantMode();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Gras -> Wald im Radius eines Holzfaellers (Ziehen = mehrere Tiles)");
        if (ImGui::Selectable("X  Abreissen", mode_ == Mode::Demolish)) demolishMode();
        if (ImGui::Selectable("Esc  Abbrechen", mode_ == Mode::None)) cancel();
        ImGui::Separator();
        switch (mode_) {
        case Mode::None: ImGui::TextDisabled("Modus: -"); break;
        case Mode::Place: ImGui::Text("Modus: %s setzen", def_ < b.size() ? b[def_].name.c_str() : "?"); break;
        case Mode::Demolish: ImGui::Text("Modus: Abreissen"); break;
        case Mode::Plant: ImGui::Text("Modus: Wald pflanzen"); break;
        case Mode::Found: ImGui::Text("Modus: Kontor gruenden (Schiff %u)", ship_); break;
        }
        ImGui::TextDisabled("LMB: setzen  Ziehen: Strasse/Felder/Wald  RMB/Esc: abbrechen");
        ImGui::TextDisabled("Bauen nur im Bauradius von Kontor/Markthaus");
    }
    ImGui::End();
}

} // namespace anno
