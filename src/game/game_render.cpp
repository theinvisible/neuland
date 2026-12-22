// Game: der Frame vor dem Zeichnen — Overlay-Maske, prepare() (Weltbild, Minimap, Ton, HUD, Uploads, Szene-Pass)
// und der Umgebungston. Das Weltbild selbst baut game_render3d.cpp; der Sprite-Renderer, der bis Devlog 054 hier
// stand (Kachelschleife, Streifen-Sprites, Silhouetten-Treffertest), ist entfallen.
#include "game/game.h"

#include "core/log.h"
#include "platform/paths.h"
#include "sim/buildings.h"
#include "sim/layout.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/roads.h"
#include "sim/route.h"
#include "sim/scenario.h"
#include "ui/debug_panel.h"
#include "ui/info_model.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstdio>

namespace neuland {

namespace {

// Overlay-Bits pro Tile: Game::kOvReach / kOvArea / kOvHit (game.h)
// Misst CPU-Abschnitte fuer das F1-Panel und mittelt exponentiell: Einzelframes schwanken zu stark zum Ablesen.
// addMs fuer Abschnitte ohne eigenen Block (spart das Einruecken langer Schleifen), ScopeMs sonst.
void addMs(f64& out, std::chrono::steady_clock::time_point t0) {
    out = out * 0.9 + std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count() * 0.1;
}

struct ScopeMs {
    f64& out;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~ScopeMs() {
        const f64 ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
        out = out * 0.9 + ms * 0.1;
    }
};

} // namespace

// Ursprungs-Tile eines Handles ({-1,-1} = keins) — sim::Demolish adressiert ueber ein Tile, nicht ueber ein Handle.
IVec2 Game::pickedOrigin(sim::BuildingHandle h) const {
    const sim::Building* b = world().building(h);
    return b ? b->origin : IVec2{-1, -1};
}

// Radius-Flaechen: Auswahl (Hub -> Bauradius, Betrieb -> Rohstoff-Radius + gezaehlte Tiles) und im Baumodus der
// Bauradius aller Hubs plus der Radius des Ghosts. Nur Anzeige, wird jeden Frame neu berechnet.
void Game::buildOverlayMask() {
    // Overlays kosten das Loeschen der ganzen Karte plus den Strassen-BFS. Beides lohnt nur, wenn ueberhaupt
    // etwas zu markieren ist (Auswahl mit Radius, Bau- oder Pflanzmodus) — sonst waere das bei 1024x1024 rund
    // 1 MB memset je Frame fuer eine leere Maske. Ist nichts aktiv, bleibt overlay_ unberuehrt und die Leser
    // (prepare/prepareBuildings) ueberspringen ihn ueber overlayActive_.
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const sim::Building* selB = selectedBuilding();
    const BuildMode::Mode mode = buildMode_.mode();
    const bool selMarks = selB && selB->def < bd.size() && (bd[selB->def].hub || bd[selB->def].resource.active());
    overlayActive_ = selMarks || mode == BuildMode::Mode::Place || mode == BuildMode::Mode::Plant || mode == BuildMode::Mode::Clear;
    if (!overlayActive_) return;
    overlay_.assign(world().tiles.size(), 0);
    auto forRect = [&](IRect r, auto&& fn) {
        const i32 x0 = std::max(0, r.x), x1 = std::min(world().size.x, r.right());
        const i32 y0 = std::max(0, r.y), y1 = std::min(world().size.y, r.bottom());
        for (i32 y = y0; y < y1; ++y)
            for (i32 x = x0; x < x1; ++x) fn(x, y, overlay_[static_cast<usize>(y) * world().size.x + x]);
    };
    auto markReach = [&](IVec2 origin, IVec2 fp, i32 radius, u8 island) {
        if (island == 0) return;
        forRect(sim::reachRect(origin, fp, radius), [&](i32 x, i32 y, u8& o) {
            if (world().at(x, y).island == island) o |= kOvReach;
        });
    };
    auto markResource = [&](IVec2 origin, IVec2 fp, const sim::BuildingDef::Resource& res) {
        forRect(sim::reachRect(origin, fp, res.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
            const sim::Tile& t = world().at(x, y);
            if (res.terrainMask & sim::terrainBit(t.terrain)) o |= kOvHit;
            if (const sim::Building* fb = world().building(t.building); fb && !res.buildingDefs.empty() &&
                std::find(res.buildingDefs.begin(), res.buildingDefs.end(), fb->def) != res.buildingDefs.end())
                o |= kOvHit;
        });
    };
    // Wie markResource, aber gruen nur, was dieser Betrieb wirklich **beansprucht**: der Arbeitsradius ist
    // unteilbar, aeltere Betriebe derselben Art haben ihren Teil schon weg (sim/buildings.h). `self` 0 = Neubau,
    // also die Ghost-Vorschau. Ohne das zeigte das Overlay Tiles als gezaehlt, die dem Nachbarn gehoeren.
    std::vector<IVec2> claimed;
    auto markClaimed = [&](IVec2 origin, u16 def, u8 owner, sim::BuildingHandle self, u8 rot) {
        const sim::BuildingDef& d = bd[def];
        const IVec2 fp = sim::rotFootprint(d.footprint, rot); // Ghost wie Gebaeude: gedrehter Footprint (M23.5)
        forRect(sim::reachRect(origin, fp, d.resource.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
        });
        sim::claimedResourceTileList(world(), bd, def, origin, owner, self, claimed, rot);
        for (const IVec2 t : claimed)
            if (world().inBounds(t.x, t.y)) overlay_[static_cast<usize>(t.y) * world().size.x + t.x] |= kOvHit;
    };
    // Alle Betriebe, die `pred` erfuellen, mit ihrem Rohstoff-Radius markieren (Felder/Wald: wo darf ich hin?)
    auto markOwners = [&](auto&& pred) {
        for (usize i = 1; i < world().buildings.size(); ++i) {
            const sim::Building& h = world().buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].resource.active() && pred(bd[h.def], h.def))
                markResource(h.origin, sim::footprintOf(bd, h), bd[h.def].resource);
        }
    };

    // snap().hubActive gilt fuer den veroeffentlichten Tick — nur aktive Hubs (Markthaus mit Strasse zum
    // eigenen Kontor) haben einen Bauradius.
    if (selMarks) {
        const sim::BuildingDef& d = bd[selB->def];
        if (d.hub && snap().hubIsActive(selected_)) markReach(selB->origin, sim::footprintOf(bd, *selB), d.radius, selB->island);
        if (d.resource.active()) markClaimed(selB->origin, selB->def, selB->owner, selected_, selB->rot);
    }
    if (buildMode_.mode() == BuildMode::Mode::Place && buildMode_.selectedDef() < bd.size()) {
        for (usize i = 1; i < world().buildings.size(); ++i) {
            const sim::Building& h = world().buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].hub && snap().hubIsActive(static_cast<sim::BuildingHandle>(i)))
                markReach(h.origin, sim::footprintOf(bd, h), bd[h.def].radius, h.island);
        }
        const sim::BuildingDef& sel = bd[buildMode_.selectedDef()];
        if (sel.field && sel.fieldFor >= 0) // Felder: Radien aller passenden Hoefe
            markOwners([&](const sim::BuildingDef&, u16 def) { return static_cast<i32>(def) == sel.fieldFor; });
        const IVec2 hv = mouseOnUi() ? IVec2{-1, -1} : hoveredTile();
        if (hv.x >= 0) {
            const u8 grot = buildMode_.rot();
            if (sel.hub) markReach(hv, sim::rotFootprint(sel.footprint, grot), sel.radius, world().at(hv.x, hv.y).island);
            if (sel.depositGood >= 0) // where a mine can dig (Devlog 082)
                for (const sim::Deposit& o : world().deposits)
                    if (o.good == sel.depositGood && o.amount > 0) forRect({o.tile.x - 1, o.tile.y - 1, 3, 3}, [](i32, i32, u8& m) { m |= kOvArea | kOvHit; });
            if (sel.resource.active()) markClaimed(hv, buildMode_.selectedDef(), snap().viewPlayer, 0, grot);
        }
    }
    if (buildMode_.mode() == BuildMode::Mode::Plant || buildMode_.mode() == BuildMode::Mode::Clear) // Wald pflanzen/Roden: Radien aller Holzfaeller und Koehlereien (welcher Wald ernaehrt wen?)
        markOwners([](const sim::BuildingDef& d, u16) { return (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) != 0; });
}

void Game::prepare(gfx::Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    // A new HUD size (setting, or the window moved to another display) takes effect here and nowhere else: from
    // begin() on the batch refers to textures of the current atlas.
    sprites_.setScale(uiScale());
    batch_.begin();
    {
        const ScopeMs tmr{timings_.overlay};
        buildOverlayMask();
    }
    // Weltbild: Netze und Instanzen fuer den Szene-Pass (game_render3d.cpp); liefert den sichtbaren Kachelbereich.
    const IRect visibleWorld = prepareWorld3d(f);

    // Minimap-Basisbild alle 2 s neu (Terrain aendert sich durch Wald pflanzen/roden und Bauen auf Wald, Gebaeude kommen dazu)
    if (realTime_ >= minimapNext_) {
        minimap_.rebuild(world(), defs_.buildingDefs(), defs_.warmGoods());
        minimapNext_ = realTime_ + 2.0;
    }

    // Ton (M10): der sichtbare Kachelbereich von oben (in Welt-Tiles) — genau die Region,
    // aus der sich das Ambiente speist.
    updateAudio(visibleWorld, static_cast<f32>(frameDt_));

    { const ScopeMs tmr{timings_.hud}; buildHud(f); } // Top-Bar + Seitenleiste (game_hud.cpp), Tiefenband ueber der Welt

    sprites_.flush(f.cmd);
    font_.flush(f.cmd);
    minimap_.flush(f.cmd);
    batch_.upload(f.cmd);
    // Die Szene bekommt ihren eigenen Pass mit Tiefenpuffer, bevor App den Haupt-Pass fuer HUD und ImGui
    // oeffnet — der laedt dann das Bild, statt es zu loeschen (gfx::Frame::sceneDrawn). Davor, falls die Modelle
    // neu gebaut wurden, einmal ihre Vorschaubilder fuers Bau-Menue.
    drawIcons3d(f);
    drawScene3d(f);
    addMs(prepareMs_, t0); // wie die Unter-Timer geglaettet — sonst sind die beiden Panel-Zeilen nicht vergleichbar
}


// Was der Spieler sieht, an das Ambiente weiterreichen. Der Hoerer sitzt in der Mitte des
// freien Viewports (ohne HUD), damit die Seitenleiste das Panorama nicht verzieht.
void Game::updateAudio(IRect visible, f32 dt) {
    if (!audio_.ready()) return;
    const ScopeMs tmr{timings_.audio};
    audio::ListenerView view;
    view.tiles = visible;
    view.center = tileUnderPx(viewCenterPx()); // Hoerer in Welt-Tiles
    // Der Ton kennt nur Viertel und einen Zoomfaktor: naechste Vierteldrehung, Zoom aus dem Abstand (der
    // Vorgabe-Abstand entspricht Zoom 1), Breite aus dem Bodenpunkt am rechten Viewport-Rand. Ein Tile quer
    // zum Blick sind sqrt(2) Schritte auf der Achse (tx - ty), entlang derer der Ton panoramiert.
    view.rot = s3_.cam.quarter();
    view.zoom = audioZoom();
    const Rect& v = hud_.layout().viewport;
    view.halfWidthIso = std::max(1.f, length(tileUnderPx({v.right(), v.y + v.h * 0.5f}) - view.center) * 1.41421356f);
    audio_.update(world(), defs_.buildingDefs(), view, dt);
}

} // namespace neuland
