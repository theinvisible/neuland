#pragma once
// Gemeinsame Helfer der Sim-Tests (Review 2026-09: aus der einen 12k-Zeilen-Datei sim_tests.cpp aufgeteilt).
// Alles hier steht wie vorher in anonymen Namespaces, in der alten Reihenfolge — jede Test-Datei bekommt ihre eigene
// Kopie. Unbenutzte Helfer sind deshalb normal und werden nicht gewarnt.
#if defined(_MSC_VER)
#pragma warning(disable : 4505) // unreferenzierte Funktion mit interner Bindung entfernt
#else
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#endif
#include <doctest/doctest.h>

#include "data/defs.h"
#include "data/save.h"
#include "gfx/anim.h"
#include "gfx/footprint_draw.h"
#include "gfx/iso.h"
#include "gfx/sprite_library.h"
#include "gfx/raster_worker.h"
#include "gfx/sprite_sort.h"
#include "sim/buildings.h"
#include "sim/layout.h"
#include "sim/trade.h"
#include "sim/commands.h"
#include "sim/economy.h"
#include "sim/logistics.h"
#include "sim/mapgen.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/roads.h"
#include "sim/scenario.h"
#include "sim/ai.h"
#include "sim/snapshot.h"
#include "sim/ship.h"
#include "sim/pathfind.h"
#include "sim/route.h"
#include "sim/stats.h"
#include "sim/world.h"
#include "core/rng.h"
#include "core/utf8.h"
#include "audio/soundscape.h"
#include "ui/info_model.h"
#include "ui/party_colors.h"
#include "ui/minimap_image.h"
#include "game/anim.h"
#include "game/build_mode.h"
#include "game/sim_runner.h"
#include "platform/keymap.h"
#include "platform/settings.h"
#include "ui/ui_layout.h"
#include "ui/text_edit.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iterator>
#include <limits>
#include <nlohmann/json.hpp>
#include <cmath>
#include <vector>

using namespace anno;

namespace {
// Zeitbudgets (CHECK(sec < ...)) sind Regressionswaechter fuer den normalen Build. Unter einem Sanitizer
// laeuft derselbe Code 3-15x langsamer (TSan-Lauf M23: 6000 Ticks 1,24 s statt 0,3 s) — dort wird nur
// noch grob geprueft, damit der Preset `linux-gcc-tsan` gruen bleibt, ohne die Grenze im Normalbuild zu lockern.
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
constexpr f64 kTimeBudgetScale = 10.0;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
constexpr f64 kTimeBudgetScale = 10.0;
#else
constexpr f64 kTimeBudgetScale = 1.0;
#endif
#else
constexpr f64 kTimeBudgetScale = 1.0;
#endif
const std::string kDefsDir = std::string(ANNO_SOURCE_DIR) + "/assets/defs";

// M12: fast alle Tests spielen Partei 1. Diese beiden Helfer halten die alte Aufrufform; Tests, die Besitz
// oder Territorium pruefen, rufen sim::canPlace / sim::placeBuilding direkt mit der gewuenschten Partei auf.
constexpr u8 kP1 = 1;
sim::PlaceError canPlace1(const sim::World& w, sim::BuildingDefs d, u16 def, IVec2 o, bool unbuildable = false,
                          u8* islandOut = nullptr) {
    return sim::canPlace(w, d, def, o, kP1, unbuildable, islandOut);
}
sim::BuildingHandle place1(sim::World& w, sim::BuildingDefs d, u16 def, IVec2 o, u8 island) {
    return sim::placeBuilding(w, d, def, o, island, kP1);
}
} // namespace

// --- M23.3: exaktes Sichtband der Kachelschleife (gfx/iso.h, Devlog 050) ---------------------------------------

namespace {
// Der Kachel-Cull aus Game::prepare, mit dem groessten Terrain-Sprite (maxW x maxH, Anker Rauten-Unterkante).
bool tileVisibleOracle(const gfx::Camera& cam, Vec2 org, f32 vw, f32 vh, f32 maxW, f32 maxH, i32 vx, i32 vy) {
    const f32 A = static_cast<f32>(gfx::kTileH) * cam.scale();
    const Vec2 top = cam.worldToScreen(gfx::tileToWorld(static_cast<f32>(vx), static_cast<f32>(vy)), org);
    const f32 x = top.x - A, y = top.y + A - maxH;
    return !(x + maxW < 0 || x > vw || y + maxH < 0 || y > vh);
}
} // namespace

// ---------------------------------------------------------------------------------------------------
// M3: Gebaeude, Commands, Footprints
// ---------------------------------------------------------------------------------------------------

namespace {

// Kleine synthetische Welt: flaches Terrain, linke Haelfte Insel 1, rechte Haelfte Insel 2 (direkt angrenzend).
sim::World makeFlatWorld(i32 w, i32 h, sim::Terrain t = sim::Terrain::Grass) {
    sim::World world;
    world.size = {w, h};
    world.tiles.assign(static_cast<usize>(w) * h, sim::Tile{});
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) {
            sim::Tile& tile = world.at(x, y);
            tile.terrain = t;
            tile.island = sim::isLand(t) ? static_cast<u8>(x < w / 2 ? 1 : 2) : 0;
        }
    for (u8 id = 1; id <= 2; ++id) {
        sim::Island isl;
        isl.id = id;
        isl.name = id == 1 ? "A" : "B";
        isl.bbox = {id == 1 ? 0 : w / 2, 0, w / 2, h};
        isl.fertilityMask = id == 1 ? (1u << 4) : ((1u << 8) | (1u << 9)); // A: Getreide (4), B: Tabak (8) + Zucker (9)
        world.islands.push_back(isl);
    }
    return world;
}

// Minimale Defs ohne JSON. Good-Indizes wie goods.json: wood 0, food 3, grain 4, flour 5.
//  0 house 2x2 · 1 fisher (Kueste) · 2 farm (Fruchtbarkeit grain, grain/80) · 3 road ·
//  4 kontor 3x3 (hub, radius 12, storage 100; nicht baubar, unzerstoerbar) · 5 pier (Wasser) ·
//  6 woodcutter (resource forest, radius 3, tiles 1, wood/60) · 7 mill (grain -> flour /40) ·
//  8 bakery (flour -> 2 food /60) · 9 markthaus (hub, radius 10, storage 0) · 10 field (1x1, fuer farm: 2 Felder in r3 = 100 %)
//  M7: 11 tobaccoFarm (Fruchtbarkeit tobacco 8, Felder 12) · 12 tobaccoField · 13 sugarFarm (9, Felder 14) · 14 sugarField ·
//  15 distillery (sugar -> alcohol 10 /150). Kontor kostet 100 Gold + 20 Holz + 5 Werkzeug (nur FoundKontor bezahlt).
enum TestDef : u16 { kHouse, kFisher, kFarm, kRoad, kKontor, kPier, kWoodcutter, kMill, kBakery, kMarkthaus, kField,
                     kTobaccoFarm, kTobaccoField, kSugarFarm, kSugarField, kDistillery };
enum TestGood : i32 { gWood = 0, gTools = 1, gFood = 3, gGrain = 4, gFlour = 5, gCloth = 7, gTobacco = 8, gSugar = 9, gAlcohol = 10 };

std::vector<sim::BuildingDef> makeTestDefs() {
    const u32 land = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    std::vector<sim::BuildingDef> d(16);
    for (sim::BuildingDef& b : d) { b.footprint = {2, 2}; b.terrainMask = land; }
    d[kHouse].id = "house"; d[kHouse].residence = true; // Einwohner-Karren: siehe makeTestPop (carts 1 unten)
    d[kFisher].id = "fisher"; d[kFisher].coast = true;
    d[kFarm].id = "farm"; d[kFarm].fertilityGood = gGrain;
    d[kFarm].resource.buildingDefs = {kField}; d[kFarm].resource.radius = 3; d[kFarm].resource.tiles = 2;
    d[kField].id = "field"; d[kField].footprint = {1, 1}; d[kField].field = true; d[kField].fieldFor = kFarm;
    d[kFarm].production.outputGood = gGrain; d[kFarm].production.outputAmount = 1; d[kFarm].production.cycleTicks = 80;
    d[kRoad].id = "road"; d[kRoad].footprint = {1, 1}; d[kRoad].road = true;
    d[kKontor].id = "kontor"; d[kKontor].footprint = {3, 3}; d[kKontor].coast = true; d[kKontor].kontor = true;
    d[kKontor].hub = true; d[kKontor].radius = 12; d[kKontor].storage = 100;
    d[kKontor].indestructible = true; d[kKontor].buildable = false;
    d[kPier].id = "pier"; d[kPier].footprint = {1, 1}; d[kPier].terrainMask = sim::terrainBit(sim::Terrain::Water);
    d[kPier].indestructible = true; d[kPier].buildable = false; d[kPier].pier = true;
    d[kWoodcutter].id = "woodcutter"; d[kWoodcutter].resource.terrainMask = sim::terrainBit(sim::Terrain::Forest);
    d[kWoodcutter].resource.radius = 3; d[kWoodcutter].resource.tiles = 1;
    d[kWoodcutter].production.outputGood = gWood; d[kWoodcutter].production.outputAmount = 1; d[kWoodcutter].production.cycleTicks = 60;
    d[kMill].id = "mill"; d[kMill].production.inputs = {{gGrain, 1}};
    d[kMill].production.outputGood = gFlour; d[kMill].production.outputAmount = 1; d[kMill].production.cycleTicks = 40;
    d[kBakery].id = "bakery"; d[kBakery].production.inputs = {{gFlour, 1}};
    d[kBakery].production.outputGood = gFood; d[kBakery].production.outputAmount = 2; d[kBakery].production.cycleTicks = 60;
    d[kMarkthaus].id = "markthaus"; d[kMarkthaus].hub = true; d[kMarkthaus].radius = 10; d[kMarkthaus].storage = 0;
    d[kKontor].cost.money = 100; d[kKontor].cost.materials = {{gWood, 20}, {gTools, 5}};
    d[kTobaccoFarm].id = "farm_tobacco"; d[kTobaccoFarm].fertilityGood = gTobacco; d[kTobaccoFarm].cost.materials = {{gWood, 4}};
    d[kTobaccoFarm].resource.buildingDefs = {kTobaccoField}; d[kTobaccoFarm].resource.radius = 3; d[kTobaccoFarm].resource.tiles = 2;
    d[kTobaccoFarm].production.outputGood = gTobacco; d[kTobaccoFarm].production.outputAmount = 1; d[kTobaccoFarm].production.cycleTicks = 80;
    d[kTobaccoField].id = "field_tobacco"; d[kTobaccoField].footprint = {1, 1}; d[kTobaccoField].field = true; d[kTobaccoField].fieldFor = kTobaccoFarm;
    d[kSugarFarm].id = "farm_sugar"; d[kSugarFarm].fertilityGood = gSugar; d[kSugarFarm].cost.materials = {{gWood, 4}};
    d[kSugarFarm].resource.buildingDefs = {kSugarField}; d[kSugarFarm].resource.radius = 3; d[kSugarFarm].resource.tiles = 2;
    d[kSugarFarm].production.outputGood = gSugar; d[kSugarFarm].production.outputAmount = 1; d[kSugarFarm].production.cycleTicks = 80;
    d[kSugarField].id = "field_sugar"; d[kSugarField].footprint = {1, 1}; d[kSugarField].field = true; d[kSugarField].fieldFor = kSugarFarm;
    d[kDistillery].id = "distillery"; d[kDistillery].production.inputs = {{gSugar, 1}};
    d[kDistillery].production.outputGood = gAlcohol; d[kDistillery].production.outputAmount = 1; d[kDistillery].production.cycleTicks = 40;
    // Logistik: retryTicks 1 macht die Karren-Zeiten exakt (Dispatch im Tick der Fertigstellung), Speed 20 = 10 Ticks/Tile,
    // Kapazitaet 2, Puffer 4. Kontor 2 Karren, Markthaus 1, Verarbeiter 1.
    for (sim::BuildingDef& b : d) { b.retryTicks = 1; b.cartSpeed = 20; b.cartCapacity = 2; b.buffer = 4; b.inputBuffer = 4; b.fetchRadius = 10; }
    d[kKontor].carts = 2; d[kMarkthaus].carts = 1; d[kMill].carts = 1; d[kBakery].carts = 1; d[kHouse].carts = 1; d[kDistillery].carts = 1;
    return d;
}

// Test-Bevoelkerung: 2 Stufen. Pioniere max 8, Steuer 2 Gold/Einwohner/min, Nahrung 0,25/Einwohner/min (Raten in Tausendsteln)
// (8 Einwohner -> 1 Ware je 300 Ticks), Stoff 0,25 fuer den Aufstieg; Siedler max 12, Steuer 3, Nahrung + Stoff.
sim::PopulationDef makeTestPop() {
    sim::PopulationDef p;
    p.startMoney = 1000; p.moveInTicks = 100; p.moveOutTicks = 200; p.advanceTicks = 900; p.declineTicks = 1200;
    p.houseBuffer = 4; p.growthMaxTax = 120; p.stayMaxTax = 160;
    sim::PopulationDef::Tier t0; t0.id = "pioneer"; t0.name = "Pioniere"; t0.maxResidents = 8; t0.taxH = 200;
    t0.needs.push_back({{gFood}, 250, false});
    t0.needs.push_back({{gCloth}, 250, true});
    sim::PopulationDef::Tier t1; t1.id = "settler"; t1.name = "Siedler"; t1.maxResidents = 12; t1.taxH = 300;
    t1.needs.push_back({{gFood}, 250, false});
    t1.needs.push_back({{gCloth}, 250, false});
    p.tiers = {t0, t1};
    return p;
}

void run(sim::World& w, const sim::SimDefs& sd, int ticks) {
    for (int i = 0; i < ticks; ++i) sim::step(w, sd, sim::kNoCommands);
}

// Karren eines Gebaeudes (Index in w.carts), -1 wenn keiner
int cartOf(const sim::World& w, sim::BuildingHandle home, int nth = 0) {
    for (usize i = 0; i < w.carts.size(); ++i)
        if (w.carts[i].home == home && nth-- == 0) return static_cast<int>(i);
    return -1;
}

// N Ticks ohne Commands
void run(sim::World& w, sim::BuildingDefs defs, int ticks) {
    for (int i = 0; i < ticks; ++i) sim::step(w, defs, sim::kNoCommands);
}

// Strasse direkt setzen (Partei 1). Seit M19 ein Tile-Byte, kein Handle — die Defs bleiben als Parameter, damit die
// ~90 Aufrufer nicht angefasst werden muessen.
bool placeRoad(sim::World& w, sim::BuildingDefs, IVec2 t) { return sim::placeRoad(w, t, kP1); }

// Zwei Felder ueber einer Farm (100 % bei tiles = 2), direkt gesetzt (Insel 1)
void placeFields(sim::World& w, sim::BuildingDefs defs, IVec2 farmOrigin) {
    place1(w, defs, kField, {farmOrigin.x, farmOrigin.y - 1}, 1);
    place1(w, defs, kField, {farmOrigin.x + 1, farmOrigin.y - 1}, 1);
}

// Erster Ursprung auf der Insel, an dem Def `def` gesetzt werden kann (Zeilenreihenfolge).
IVec2 findSpot(const sim::World& w, sim::BuildingDefs defs, u16 def, u8 island) {
    const sim::Island& isl = w.islands[island - 1];
    for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y)
        for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x) {
            u8 found = 0;
            if (canPlace1(w, defs, def, {x, y}, false, &found) == sim::PlaceError::None && found == island)
                return {x, y};
        }
    return {-1, -1};
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// M6: Schiffe — Pfadsuche, Bewegung, Docking, Determinismus
// ---------------------------------------------------------------------------------------------------------------

namespace {

std::vector<sim::ShipDef> makeTestShipDefs() {
    sim::ShipDef s;
    s.id = "schooner"; s.name = "Schoner"; s.sprite = "units/ship";
    s.speedQ = 300; s.turnTicks = 2; // 3 Tiles/s, 45 Grad je 2 Ticks
    return {s};
}
const sim::NavDef kTestNav{3};

// Laeuft den Wegpunktpfad tileweise ab (8er-Schritte) und prueft: nur Wasser, keine Ecke geschnitten. Gibt Schritte zurueck.
int walkPath(const sim::World& w, IVec2 from, const std::vector<IVec2>& path) {
    int steps = 0;
    IVec2 cur = from;
    for (const IVec2 wp : path) {
        const IVec2 d = wp - cur;
        REQUIRE((d.x == 0 || d.y == 0 || std::abs(d.x) == std::abs(d.y))); // 8-Richtungs-Segment
        const i32 sx = (d.x > 0) - (d.x < 0), sy = (d.y > 0) - (d.y < 0);
        while (!(cur == wp)) {
            if (sx && sy) {
                CHECK(sim::isNavigable(w, cur.x + sx, cur.y));
                CHECK(sim::isNavigable(w, cur.x, cur.y + sy));
            }
            cur = {cur.x + sx, cur.y + sy};
            CHECK(sim::isNavigable(w, cur.x, cur.y));
            ++steps;
        }
    }
    return steps;
}

void landBlock(sim::World& w, IRect r, u8 island = 1) {
    for (i32 y = r.y; y < r.bottom(); ++y)
        for (i32 x = r.x; x < r.right(); ++x) { w.at(x, y).terrain = sim::Terrain::Grass; w.at(x, y).island = island; }
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// M7: Laderaum/Transfer, Kontor gruenden, Zeitleiste, Demo bis zum ersten Buerger
// ---------------------------------------------------------------------------------------------------------------

namespace {
const std::string kDemoScenario = std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json";

// Zwei Inseln als Landbloecke in einer Wasserwelt 40x20: A (Insel 1) x 2..12, B (Insel 2, unbesiedelt) x 26..36, y 6..14.
sim::World makeTwoIslands() {
    sim::World w = makeFlatWorld(40, 20, sim::Terrain::Water);
    landBlock(w, {2, 6, 11, 9}, 1);
    landBlock(w, {26, 6, 11, 9}, 2);
    return w;
}

template <class T> const T* cmdAs(const sim::Command& c) { return std::get_if<T>(&c); }
} // namespace

// ---------------------------------------------------------------------------------------------------------------
// M8: Save/Load (data/save.h)
// ---------------------------------------------------------------------------------------------------------------

namespace {
// SaveDefs fuer die synthetischen Test-Defs: Waren-IDs wie goods.json (Index = Good)
data::SaveDefs makeTestSaveDefs(const std::vector<sim::BuildingDef>& bdefs, const std::vector<sim::ShipDef>& sdefs, const sim::PopulationDef* pop) {
    data::SaveDefs sd;
    sd.buildings = bdefs;
    sd.ships = sdefs;
    sd.population = pop;
    sd.goodIds = {"wood", "tools", "bricks", "food", "grain", "flour", "wool", "cloth", "tobacco", "sugar", "alcohol"};
    return sd;
}

// Tile::building beider Welten vergleichen (nicht gehasht, aber spielrelevant)
bool sameTileBuildings(const sim::World& a, const sim::World& b) {
    if (a.tiles.size() != b.tiles.size()) return false;
    for (usize i = 0; i < a.tiles.size(); ++i)
        if (a.tiles[i].building != b.tiles[i].building) return false;
    return true;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------
// M9: Handelsroute, islandPier
// ---------------------------------------------------------------------------------------------------------------

namespace {
// Zwei besiedelte Inseln mit Anleger, Startschiff an A (gedockt), A hat Holz, B Tabak.
struct RouteWorld {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    RouteWorld() {
        REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
        REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 2, kP1));
        REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
        w.islands[0].city(1).stock[gWood] = 100;
        w.islands[1].city(1).stock[gTobacco] = 60;
    }
    sim::TradeRoute route(bool active = true) const {
        sim::TradeRoute r;
        r.active = active;
        r.stops[0] = {1, {{gWood, 50}, {gTobacco, -50}}};
        r.stops[1] = {2, {{gWood, -50}, {gTobacco, 50}}};
        return r;
    }
    // laeuft, bis das Schiff an `island` gedockt liegt (oder maxTicks), liefert die Tickzahl
    int runUntilDocked(u8 island, int maxTicks = 800) {
        for (int t = 0; t < maxTicks; ++t) {
            if (sim::dockedIsland(w, bdefs, w.ships[0]) == island && w.ships[0].state == sim::ShipState::Docked) return t;
            sim::step(w, sd, sim::kNoCommands);
        }
        return -1;
    }
};
} // namespace


// ---------------------------------------------------------------------------
// M10: Ambiente. Die Soundscape ist SDL-frei und wird hier headless geprueft —
// sie liest die Welt nur, deshalb darf kein Test den worldHash veraendern.
// ---------------------------------------------------------------------------
namespace {

// Blick auf die ganze Karte, Hoerer in der Mitte. zoom hoch genug fuer Gebaeude-Layer.
// Vorgabe-Zoom 2.0: dort ist der Zoom-Pegel des Ambientes voll (audio.json zoomVolume.maxZoom),
// die Tests unten pruefen also die Layer-Auswahl ohne Zoom-Daempfung im Weg.
audio::ListenerView viewAll(const sim::World& w, f32 zoom = 2.f) {
    audio::ListenerView v;
    v.tiles = {0, 0, w.size.x, w.size.y};
    v.center = {static_cast<f32>(w.size.x) * 0.5f, static_cast<f32>(w.size.y) * 0.5f};
    v.zoom = zoom;
    v.halfWidthIso = 40.f;
    return v;
}

// Blick auf ein Kachelfenster um (cx, cy).
audio::ListenerView viewAt(i32 cx, i32 cy, i32 half, f32 zoom = 2.f) {
    audio::ListenerView v;
    v.tiles = {cx - half, cy - half, half * 2 + 1, half * 2 + 1};
    v.center = {static_cast<f32>(cx) + 0.5f, static_cast<f32>(cy) + 0.5f};
    v.zoom = zoom;
    v.halfWidthIso = static_cast<f32>(half) * 2.f;
    return v;
}

f32 layerGain(const data::AudioDefs& ad, const audio::Mix& m, const char* id) {
    const int i = ad.layerIndex(id);
    return i < 0 || static_cast<u32>(i) >= m.count ? -1.f : m.gain[static_cast<usize>(i)];
}

// Hoechstpegel, den ein Layer erreichen kann: die Kurve laeuft auf 1, wird aber noch
// mit dem gain-Faktor aus audio.json multipliziert (Wald 0.85, Stadt 0.9 ...).
f32 layerCeiling(const data::AudioDefs& ad, const char* id) {
    const int i = ad.layerIndex(id);
    return i < 0 ? -1.f : ad.layers[static_cast<usize>(i)].gain;
}

// Layer steht am Anschlag?
bool atCeiling(const data::AudioDefs& ad, const audio::Mix& m, const char* id) {
    return layerGain(ad, m, id) >= layerCeiling(ad, id) - 0.001f;
}

} // namespace

// ---------------------------------------------------------------------------------------------------
// M12: Spieler-/Besitzmodell und u32-Handles
// ---------------------------------------------------------------------------------------------------

namespace {
// Zwei Parteien auf *einer* Insel (Grundsatz 4 gilt seit M12 je (Insel, Spieler)). Kontor-Radius auf 3
// gestutzt, damit sich zwei Baugebiete auf der kleinen Testkarte gezielt beruehren.
std::vector<sim::BuildingDef> makeSmallRadiusDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    d[kKontor].radius = 3;
    return d;
}
} // namespace

// ---------------------------------------------------------------------------------------------------
// M13: Snapshot-Layer
// ---------------------------------------------------------------------------------------------------

namespace {
// Zwei Parteien auf *einer* Insel, jede mit Kontor und einem bewohnten Haus. Beide Kontore liegen in der
// linken Haelfte (= Insel 1) von makeFlatWorld. Gesetzt wird direkt, ohne canPlace — die Baugebiete
// ueberlappen bei radius 12 absichtlich, geprueft wird hier die Trennung der *Kennzahlen*.
sim::World makeTwoPartyIsland(sim::BuildingDefs defs, const sim::PopulationDef& pop) {
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    for (u8 p = 1; p <= 2; ++p) {
        const i32 x = p == 1 ? 1 : 12;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {x, 1}, 1, p) != 0);
        const sim::BuildingHandle house = sim::placeBuilding(w, defs, kHouse, {x, 5}, 1, p);
        REQUIRE(house != 0);
        w.buildings[house].residents = 8;
        w.buildings[house].inStock[0] = 4;
        w.city(1, p).stock[gFood] = 100;
    }
    return w;
}
} // namespace

// ---------------------------------------------------------------------------------------------------
// M14: Gegner-KI
// ---------------------------------------------------------------------------------------------------

namespace {
// Kleine KI-Def auf den Test-Defs: Holzfaeller, Fischer, Haeuser. Bewusst knappe Grenzen, damit die
// Arbeitsgrenzen sichtbar werden.
sim::AiDef makeTestAi() {
    sim::AiDef a;
    for (sim::AiEconomyDef& e : a.economy) { // M20: alle drei Stufen gleich, das Profil spielt in diesen Tests keine Rolle
        e.thinkTicks = 10;
        e.maxPlaceTries = 400;
        e.maxCommands = 8;
        e.reserveMoney = 0;
        e.failsBeforeGiveUp = 3;
        // Fenster = Baugebiet der eigenen Hubs (Devlog 033); makeSmallRadiusDefs stutzt den Kontorradius auf 3.
    }
    a.rules = {{kWoodcutter, 1, 0, 2}, {kFisher, 1, 0, 2}, {kHouse, 1, 1, 6}};
    return a;
}

// Test-Defs mit echten Baukosten — sonst waere payCost ein No-Op und "die KI zahlt selbst" nicht pruefbar.
std::vector<sim::BuildingDef> makeAiDefs() {
    std::vector<sim::BuildingDef> d = makeSmallRadiusDefs();
    d[kHouse].cost.money = 30;      d[kHouse].cost.materials = {{gWood, 4}};
    d[kWoodcutter].cost.money = 20; d[kWoodcutter].cost.materials = {{gWood, 2}};
    d[kFisher].cost.money = 25;     d[kFisher].cost.materials = {{gWood, 3}};
    d[kRoad].cost.money = 5;
    return d;
}

// Eine Insel, zwei Parteien: Mensch (Partei 1) mit Kontor, KI (Partei 2) mit Kontor am anderen Ende.
// Die Kontor-Radien der Test-Defs sind gestutzt, damit sich die Baugebiete nicht ueberlappen.
sim::World makeAiWorld(sim::BuildingDefs defs, const sim::PopulationDef& pop) {
    sim::World w = makeFlatWorld(60, 20);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(2).money = pop.startMoney;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {22, 14}, 1, 2) != 0);
    w.city(1, 1).stock[gWood] = 200;
    w.city(1, 2).stock[gWood] = 200;
    return w;
}
} // namespace

// ===================================================================================================
// M15 — Sim-Thread
//
// Die Zusage ist: der Thread aendert nichts. Bewiesen wird sie nach dem Muster aus THREADING.md §9 —
// gleicher Lauf mehrfach, mit und ohne Thread, mit kuenstlichem Jitter, **und** mit einem Gegentest,
// der zeigt, dass die Tests einen Unterschied ueberhaupt bemerken wuerden.
//
// Alle Faelle steuern den Takt von Hand (`timeScale 0` + `runTicks`): keine Zusicherung haengt an einer
// Wanduhr, sonst waeren die Tests genau das, was R5 der Sim verbietet.
// ===================================================================================================
namespace {

struct RunnerRun {
    u64 hash = 0;
    u64 tick = 0;
};

// Ein Lauf ueber den Runner: Welt neu, Demo-Szenario, `ticks` Ticks. `cmdTick` >= 0 schiebt eine
// Command-Liste genau vor dem angegebenen Tick ein.
RunnerRun runViaRunner(const data::Defs& defs, const sim::Scenario& sc, bool threaded, u32 jitter, u64 ticks,
                       i64 cmdTick = -1, std::span<const sim::Command> cmds = sim::kNoCommands,
                       bool syncAi = false) {
    SimRunner r;
    r.init(&defs, 1, true, threaded, syncAi);
    r.setTimeScale(0.f); // die eigene Uhr steht still: nur runTicks bewegt die Sim, also exakt `ticks` Ticks
    r.setJitter(jitter);
    r.start();
    r.requestReset();
    r.requestScenario(sc, true, true);
    if (cmdTick >= 0 && static_cast<u64>(cmdTick) < ticks) {
        r.runTicks(static_cast<u64>(cmdTick));
        r.post(cmds);
        r.runTicks(ticks - static_cast<u64>(cmdTick));
    } else {
        r.runTicks(ticks);
    }
    r.waitIdle();
    RunnerRun out;
    {
        const SnapshotLease l = r.acquire();
        REQUIRE(l.valid());
        out.hash = sim::worldHash(l->world);
        out.tick = l->world.tick;
    }
    r.stop();
    return out;
}

} // namespace

// ===================================================================================================
// M16 — KI-Threads mit Slots und Barriere
//
// Die KI plant seit M16 auf **eigenen Threads**, auf dem Snapshot des Vorticks — also auf genau der
// Welt, die `aiThink` am Tickanfang laese. Gleiche Eingabe, gleicher Anwendungspunkt, nur ein anderer
// Rechenzeitpunkt. Deshalb ist die Abnahme **Bitgleichheit** gegen den einthreadigen Pfad, und der
// Gegentest zeigt, dass eine verdrehte Slot-Reihenfolge sehr wohl auffiele.
// ===================================================================================================
namespace {

// Flache Welt mit `n` KI-Parteien (Slots 2..n+1) plus dem Menschen. Die Kontore stehen weit genug
// auseinander, dass sich die Baugebiete nicht ueberlappen (Test-Defs haben gestutzte Radien).
sim::World makeMultiAiWorld(sim::BuildingDefs defs, const sim::PopulationDef& pop, int n) {
    sim::World w = makeFlatWorld(24 * (n + 1), 20);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    w.city(1, 1).stock[gWood] = 200;
    for (int i = 0; i < n; ++i) {
        const u8 p = static_cast<u8>(2 + i);
        w.player(p).kind = sim::PlayerKind::Ai;
        w.player(p).money = pop.startMoney;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {22 + 24 * i, 14}, 1, p) != 0);
        w.city(1, p).stock[gWood] = 200;
        // Die Parteien gegeneinander versetzen, damit nicht alle im selben Tick denken — sonst waere
        // die Barriere nie mit mehr als einem Slot besetzt.
        w.aiState(p).nextThink = static_cast<u64>(i % 3);
    }
    return w;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------
// M18: Grosse Karte — 18.1 Messbarkeit (Referenz-Hashes, Sim-Zaehler, Szenario-Fenster, --map / --map-size)
// ---------------------------------------------------------------------------------------------------------------

namespace {
const std::string kIslands512 = std::string(ANNO_SOURCE_DIR) + "/assets/defs/islands_512.json";
const std::string kDemo512 = std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo_512.json";

std::string hex16(u64 h) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

// Derselbe Aufbau wie sim_headless (src/tools/sim_headless.cpp): Karte, Startkontor Partei 1, Gegner aus ai.json,
// Startschiff, Szenario-Siedlung im ersten Tick, Zeitleiste im Tick. `midTick` liefert zusaetzlich den Hash bei
// einem Zwischentick (0 = keiner) — so deckt ein Lauf `--minutes 15` und `--minutes 30` zugleich ab.
struct HeadlessRun {
    u64 hashMid = 0, hashEnd = 0;
    u64 firstCitizenTick = 0;
    sim::World world;
};
HeadlessRun playHeadless(const data::Defs& defs, const sim::MapGenConfig& mapgen, const std::string& scenarioFile, bool ai,
                         u64 ticks, u64 midTick) {
    HeadlessRun r;
    sim::World& w = r.world;
    const sim::SimDefs sd = ai ? defs.simDefs() : defs.simDefsNoAi();
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::generateWorld(w, mapgen);
    sim::initEconomy(w, defs.population());
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, ai, mapgen), kontor, pier) >= 0); // M20: eine Startsequenz fuer alle; M21: inkl. Doerfer der Karte
    REQUIRE(!w.ships.empty());
    REQUIRE(w.ships[0].owner == 1); // Schiff 1 ist immer das des Menschen (setupMatch), die KI-Schiffe folgen
    const u16 ship = 1;
    (void)bd;
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(scenarioFile, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);
    for (u64 t = 0; t < ticks; ++t) {
        if (t) cmds.clear();
        sim::timelineCommands(w, sd, sc, w.tick, ship, cmds);
        sim::step(w, sd, cmds);
        if (!r.firstCitizenTick)
            for (usize i = 1; i < w.buildings.size(); ++i)
                if (w.buildings[i].alive && w.buildings[i].tier >= 2 && w.buildings[i].residents > 0) { r.firstCitizenTick = w.tick; break; }
        if (w.tick == midTick) r.hashMid = sim::worldHash(w);
    }
    r.hashEnd = sim::worldHash(w);
    return r;
}
} // namespace

// --- 18.3 consumerMemo (sim/logistics.cpp) ---------------------------------------------------------------------------

namespace {
// Welt A: Farm {6,1} und Muehle {9,1} an einer Strasse — der Verarbeiter ist erreichbar, der Kontor holt **nicht**.
// Welt B: dieselbe Reihenfolge (=> derselbe Farm-Handle 2), aber keine Muehle und Strasse nur bis x 7 — der Kontor holt.
sim::World memoWorldA(sim::BuildingDefs defs) {
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    REQUIRE(place1(w, defs, kFarm, {6, 1}, 1) == 2);
    placeFields(w, defs, {6, 1});
    place1(w, defs, kMill, {9, 1}, 1);
    for (i32 x = 4; x <= 10; ++x) placeRoad(w, defs, {x, 3});
    return w;
}
sim::World memoWorldB(sim::BuildingDefs defs) {
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    REQUIRE(place1(w, defs, kFarm, {6, 1}, 1) == 2);
    placeFields(w, defs, {6, 1});
    for (i32 x = 4; x <= 7; ++x) placeRoad(w, defs, {x, 3});
    return w;
}
} // namespace

// --- 18.4 Spatial Index (production.h: Hub-Listen + Gitter) ------------------------------------------------------------

namespace {
// Orakel: die linearen Vollscans von vor M18.4, unveraendert aus logistics.cpp kopiert (erster Extremwert bei
// aufsteigenden Handles gewinnt). Weichen Gitter und Hub-Liste davon ab, ist die Ersparnis erkauft.
bool oracleHasReachableConsumer(const sim::World& w, sim::BuildingDefs defs, sim::ProduceScratch& s, const sim::Building& b,
                                const sim::BuildingDef& d) {
    const i32 good = d.production.outputGood;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& p = w.buildings[i];
        if (!p.alive || p.island != b.island || p.owner != b.owner || p.def >= defs.size() || &p == &b) continue;
        const sim::BuildingDef& pd = defs[p.def];
        if (!pd.production.processor() || pd.carts <= 0) continue;
        bool wants = false;
        for (const sim::GoodAmount& in : pd.production.inputs) wants = wants || in.first == good;
        if (!wants) continue;
        if (sim::footprintDistance(p.origin, pd.footprint, b.origin, d.footprint) > pd.fetchRadius) continue;
        if (!sim::hasRoadAccess(w, s.roads.reach, p.island, p.owner, p.origin, pd.footprint)) continue;
        if (sim::roadPath(w, defs, p.origin, pd.footprint, b.origin, d.footprint, b.island, b.owner, s.roads, s.tmpPath)) return true;
    }
    return false;
}
sim::BuildingHandle oraclePickProducer(const sim::World& w, sim::BuildingDefs defs, sim::ProduceScratch& s, const sim::Building& home,
                                       const sim::BuildingDef& hd, i32 radius, i32 wantGood, bool forHub) {
    sim::BuildingHandle best = 0;
    i32 bestAvail = 0;
    const sim::IslandCity& city = w.city(home.island, home.owner);
    const i32 cap = s.cap(home.island, home.owner);
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.island != home.island || b.owner != home.owner || b.def >= defs.size() || &b == &home) continue;
        const sim::BuildingDef& d = defs[b.def];
        if (!d.production.active()) continue;
        if (wantGood >= 0 && d.production.outputGood != wantGood) continue;
        const i32 av = b.outStock - b.outReserved;
        if (av <= 0) continue;
        if (forHub && city.stock[static_cast<usize>(d.production.outputGood)] >= cap) continue;
        if (sim::footprintDistance(home.origin, hd.footprint, b.origin, d.footprint) > radius) continue;
        if (!sim::hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, d.footprint)) continue;
        if (forHub && b.outStock < d.buffer && oracleHasReachableConsumer(w, defs, s, b, d)) continue;
        if (av > bestAvail) {
            bestAvail = av;
            best = static_cast<sim::BuildingHandle>(i);
        }
    }
    return best;
}
sim::BuildingHandle oraclePickHub(const sim::World& w, sim::BuildingDefs defs, const sim::ProduceScratch& s, const sim::Building& home,
                                  const sim::BuildingDef& hd) {
    sim::BuildingHandle best = 0;
    i32 bestDist = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& h = w.buildings[i];
        if (!h.alive || h.island != home.island || h.owner != home.owner || h.def >= defs.size() || !defs[h.def].hub) continue;
        if (i >= s.roads.hubActive.size() || !s.roads.hubActive[i]) continue;
        const i32 dist = sim::footprintDistance(home.origin, hd.footprint, h.origin, defs[h.def].footprint);
        if (dist > defs[h.def].radius) continue;
        if (best == 0 || dist < bestDist) {
            best = static_cast<sim::BuildingHandle>(i);
            bestDist = dist;
        }
    }
    return best;
}

// Zufallswelt fuer den Index: 96x64 Gras (Insel 1 links, 2 rechts), je Insel ein Kontor mit Strassenachse, Markthaeuser
// an der Achse (aktiv) und abseits (inaktiv), ~N Betriebe (2x2) und Felder verstreut, ein Teil davon Partei 2.
sim::World indexWorld(sim::BuildingDefs defs, Rng& rng, int wanted) {
    sim::World w = makeFlatWorld(96, 64);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, 1));
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {50, 2}, 2, 1));
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 40}, 1, 2)); // Partei 2 auf Insel 1
    for (i32 x = 2; x < 46; ++x) placeRoad(w, defs, {x, 5});
    for (i32 x = 50; x < 94; ++x) placeRoad(w, defs, {x, 5});
    for (i32 y = 6; y < 60; y += 9) placeRoad(w, defs, {20, y});
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {30, 6}, 1, 1));  // an der Achse: aktiv
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {70, 6}, 2, 1));
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {40, 30}, 1, 1)); // ohne Strasse: inaktiv
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {6, 44}, 1, 2));  // Partei 2, ohne Strasse zum eigenen Kontor? (Kontor 2/40 grenzt nicht an)
    const u16 kinds[] = {kFarm, kWoodcutter, kMill, kBakery, kDistillery, kTobaccoFarm, kSugarFarm, kField, kHouse};
    int placed = 0;
    for (int tries = 0; tries < wanted * 40 && placed < wanted; ++tries) {
        const u16 def = kinds[static_cast<usize>(rng.range(0, 9))];
        const IVec2 fp = defs[def].footprint;
        const IVec2 o{rng.range(0, 96 - fp.x), rng.range(0, 64 - fp.y)};
        bool free = true;
        for (i32 dy = 0; dy < fp.y && free; ++dy)
            for (i32 dx = 0; dx < fp.x && free; ++dx)
                if (w.buildingAt(o.x + dx, o.y + dy)) free = false;
        if (!free) continue;
        const u8 island = w.at(o.x, o.y).island;
        const u8 owner = static_cast<u8>(rng.range(0, 5) == 0 ? 2 : 1);
        if (!sim::placeBuilding(w, defs, def, o, island, owner)) continue;
        ++placed;
    }
    REQUIRE(placed == wanted);
    return w;
}
} // namespace

// --- 18.8 Save v6: Migrationsnaht, Kartenname, Kartenwahl ----------------------------------------------------------

namespace {
const std::string kV5Fixture = std::string(ANNO_SOURCE_DIR) + "/tests/fixtures/v5_demo.sav";
}

// --- M23.2: Rasterizer-Thread (gfx/raster_worker.*) — SDL-frei, mit einem Fake-Rasterizer ---------------------------
namespace {
// Deterministische Bitmap aus (Datei, Scale): Breite = Dateinamenlaenge, Hoehe = round(scale*4), Pixel aus einem Hash
// der Position. Protokolliert die Reihenfolge der Aufrufe (fuer "dringend vor Hintergrund").
struct FakeRasterizer final : gfx::ISvgRasterizer {
    std::vector<std::string>* order = nullptr;
    std::mutex mx;
    std::chrono::microseconds delay{0};
    bool rasterize(const std::string& file, f32 scale, gfx::Bitmap& out) override {
        if (file == "kaputt") return false;
        if (delay.count() > 0) std::this_thread::sleep_for(delay);
        {
            std::lock_guard<std::mutex> lk(mx);
            if (order) order->push_back(file);
        }
        out.width = static_cast<u32>(file.size());
        out.height = static_cast<u32>(std::lround(scale * 4.f));
        out.pixels.resize(static_cast<usize>(out.width) * out.height * 4);
        for (usize i = 0; i < out.pixels.size(); ++i) out.pixels[i] = static_cast<u8>((i * 31u + file.size() * 7u) & 0xFF);
        return true;
    }
};

// Fabrik fuer den Pool: jeder Thread bekommt seine eigene Instanz, alle protokollieren aber in dasselbe
// `order` (FakeRasterizer sperrt das selbst) — sonst saehe man mit N Threads nur einen Bruchteil.
std::function<std::unique_ptr<gfx::ISvgRasterizer>()> makeFake(std::vector<std::string>* order,
                                                              std::chrono::microseconds delay = {}) {
    return [order, delay] {
        auto f = std::make_unique<FakeRasterizer>();
        f->order = order;
        f->delay = delay;
        return std::unique_ptr<gfx::ISvgRasterizer>(std::move(f));
    };
}

gfx::RasterJob job(u16 id, u32 key, const char* file, bool urgent = false, std::string cache = {}) {
    return gfx::RasterJob{id, key, static_cast<f32>(key) / 256.f, file, std::move(cache), urgent};
}
} // namespace

// --- 20.3: Verhalten -------------------------------------------------------------------------------------------

namespace {
// KI-Def fuer die Verhaltenstests: alle drei Stufen gleich, Abriss/Ressourcenpruefung schaltbar.
sim::AiDef makeBehaviourAi(bool demolish, bool resourceCheck, u8 spotSamples) {
    sim::AiDef a = makeTestAi();
    for (sim::AiEconomyDef& e : a.economy) {
        e.demolish = demolish;
        e.demolishAfterTicks = 50;
        e.demolishCooldown = 500;
        e.resourceCheck = resourceCheck;
        e.spotSamples = spotSamples;
    }
    return a;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Rodung (Devlog 027): Wald -> Gras per Command ClearForest im eigenen Baugebiet; Bauen auf Wald rodet den Footprint.
// ---------------------------------------------------------------------------------------------------------------------

namespace {
// Zwei Parteien, zwei Inseln (A: x 0..19, B: x 20..39): Kontor P1 {1,1} deckt A bis x/y 15, Kontor P2 {30,1} deckt B.
sim::World makeRodenWorld(sim::BuildingDefs defs) {
    sim::World w = makeFlatWorld(40, 20);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {30, 1}, 2, 2) != 0);
    return w;
}
} // namespace

namespace {
// Drei besiedelbare Inseln fuer Routen mit drei Stops (A x 2..12, B x 24..34, C x 46..56).
sim::World makeThreeIslands() {
    sim::World w = makeFlatWorld(60, 20, sim::Terrain::Water);
    landBlock(w, {2, 6, 11, 9}, 1);
    landBlock(w, {24, 6, 11, 9}, 2);
    sim::Island c;
    c.id = 3;
    c.name = "C";
    c.bbox = {46, 6, 11, 9};
    w.islands.push_back(c);
    landBlock(w, {46, 6, 11, 9}, 3);
    return w;
}
} // namespace

namespace {
// Test-Dorf (M21): 3x3, Hub mit Radius 3, vier Arme der Laenge 4; verkauft Tabak (Limit 30), kauft Holz (Limit 20).
constexpr u16 kVillageDef = 16;
std::vector<sim::BuildingDef> makeTradeDefs(i32 sellCycle = 0, i32 buyCycle = 0) {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    sim::BuildingDef v;
    v.id = "village";
    v.name = "Dorf";
    v.footprint = {3, 3};
    v.terrainMask = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    v.hub = true;
    v.radius = 3;
    v.indestructible = true;
    v.buildable = false;
    v.storage = 30;
    v.village.active = true;
    v.village.roads = 4;
    v.village.goods.push_back({gTobacco, 30, sellCycle, true});
    v.village.goods.push_back({gWood, 20, buyCycle, false});
    v.carts = 1;
    v.cartSpeed = d[0].cartSpeed;
    v.cartCapacity = d[0].cartCapacity;
    v.retryTicks = d[0].retryTicks;
    d.push_back(v);
    REQUIRE(d.size() == kVillageDef + 1);
    return d;
}
sim::TradeDef makeTestTrade() {
    sim::TradeDef t;
    t.price[gTobacco] = 10;
    t.price[gWood] = 4;
    t.sellPercent = 50;
    return t;
}
// Insel 1 (x 0..19): Dorf in der Mitte (Arme N/O/S/W je 4), Kontor P1 oben links, Strasse vom Kontor bis vor den Westarm.
struct TradeWorld {
    std::vector<sim::BuildingDef> defs;
    sim::TradeDef trade = makeTestTrade();
    sim::SimDefs sd;
    sim::World w = makeFlatWorld(40, 20);
    u8 natives = 0;
    sim::BuildingHandle village = 0, kontor = 0;
    explicit TradeWorld(bool link = true, i32 sellCycle = 0, i32 buyCycle = 0) : defs(makeTradeDefs(sellCycle, buyCycle)), sd{defs, nullptr, {}, nullptr, nullptr, &trade} {
        w.player(1).kind = sim::PlayerKind::Human;
        w.player(1).money = 1000;
        natives = sim::setupVillage(w, sd, 1, kVillageDef);
        REQUIRE(natives == sim::kMaxPlayers);
        village = sim::villageOf(w, defs, 1);
        REQUIRE(village != 0);
        kontor = sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1);
        REQUIRE(kontor != 0);
        // Kontor-Strasse: (4,2) neben dem Kontor, dann suedlich bis (4, mid.y) — grenzt an das Ende des Westarms
        const IVec2 o = w.buildings[village].origin;
        const i32 midY = o.y + 1;
        for (i32 y = 2; y <= midY; ++y) REQUIRE(sim::placeRoad(w, {4, y}, kP1));
        if (!link) sim::removeRoad(w, {4, midY}); // Luecke: kein Anschluss
    }
    void run(int ticks) { for (int t = 0; t < ticks; ++t) sim::step(w, sd, sim::kNoCommands); }
    void cmd(const sim::Command& c) { const sim::Command cs[1] = {c}; sim::step(w, sd, cs); }
    const sim::IslandCity& mine() const { return w.city(1, 1); }
    const sim::IslandCity& shop() const { return w.city(1, natives); }
};
} // namespace

namespace {
// Test-Werft (M21): 2x2 an der Kueste, baut aus 4 Holz + 2 Stoff in 100 Ticks einen Schoner.
constexpr u16 kYardDef = 16;
std::vector<sim::BuildingDef> makeYardDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    sim::BuildingDef y;
    y.id = "shipyard";
    y.name = "Werft";
    y.footprint = {2, 2};
    y.terrainMask = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    y.coast = true;
    y.production.inputs = {{gWood, 4}, {gCloth, 2}};
    y.production.ship = 0;
    y.production.cycleTicks = 100;
    y.inputBuffer = 4;
    y.carts = 1;
    y.cartSpeed = d[0].cartSpeed;
    y.cartCapacity = d[0].cartCapacity;
    y.retryTicks = d[0].retryTicks;
    y.fetchRadius = d[0].fetchRadius;
    d.push_back(y);
    REQUIRE(d.size() == kYardDef + 1);
    return d;
}
} // namespace

namespace {
// Dorf-Def fuer den KI-Test: verkauft Stoff (den die Getreideinsel nicht herstellen kann), kauft Holz.
std::vector<sim::BuildingDef> makeAiTradeDefs() {
    std::vector<sim::BuildingDef> d = makeAiDefs(); // Kontor-Radius 3, echte Baukosten
    d[kKontor].radius = 8;
    sim::BuildingDef v;
    v.id = "village";
    v.name = "Dorf";
    v.footprint = {3, 3};
    v.terrainMask = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    v.hub = true;
    v.radius = 2;
    v.indestructible = true;
    v.buildable = false;
    v.storage = 40;
    v.village.active = true;
    v.village.roads = 3;
    v.village.goods.push_back({gCloth, 40, 0, true});
    v.village.goods.push_back({gWood, 20, 0, false});
    v.carts = 1;
    v.cartSpeed = d[0].cartSpeed;
    v.cartCapacity = d[0].cartCapacity;
    v.retryTicks = d[0].retryTicks;
    d.push_back(v);
    return d;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Fluesse & Bruecken (Devlog 029)
// ---------------------------------------------------------------------------------------------------------------------

namespace {
// 4-verbundene Komponenten der River-Tiles einer Insel (Zeilenordnung, deterministisch)
std::vector<std::vector<IVec2>> riverComponents(const sim::World& w, u8 island) {
    std::vector<std::vector<IVec2>> comps;
    std::vector<u8> seen(w.tiles.size(), 0);
    const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const usize i = static_cast<usize>(y) * w.size.x + x;
            if (seen[i] || w.at(x, y).terrain != sim::Terrain::River || w.at(x, y).island != island) continue;
            std::vector<IVec2> comp, stack{IVec2{x, y}};
            seen[i] = 1;
            while (!stack.empty()) {
                const IVec2 p = stack.back();
                stack.pop_back();
                comp.push_back(p);
                for (const IVec2 d : n4) {
                    const IVec2 q = p + d;
                    if (!w.inBounds(q.x, q.y)) continue;
                    const usize j = static_cast<usize>(q.y) * w.size.x + q.x;
                    if (seen[j] || w.at(q.x, q.y).terrain != sim::Terrain::River || w.at(q.x, q.y).island != island) continue;
                    seen[j] = 1;
                    stack.push_back(q);
                }
            }
            comps.push_back(std::move(comp));
        }
    return comps;
}

// Hat ein Tile der Komponente einen 4-Nachbarn, dessen Terrain `pred` erfuellt?
template <class F>
bool riverTouches(const sim::World& w, const std::vector<IVec2>& comp, F pred) {
    const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const IVec2 p : comp)
        for (const IVec2 d : n4) {
            const IVec2 q = p + d;
            if (w.inBounds(q.x, q.y) && pred(w.at(q.x, q.y).terrain)) return true;
        }
    return false;
}

u32 countTerrain(const sim::World& w, sim::Terrain t) {
    u32 n = 0;
    for (const sim::Tile& tile : w.tiles) n += tile.terrain == t;
    return n;
}
} // namespace

namespace {
// Test-Defs mit Bruecke an der Strasse (Devlog 029): 40 Gold + 4 Holz je Fluss-Tile, Strasse sonst 5 Gold.
std::vector<sim::BuildingDef> makeBridgeDefs(std::vector<sim::BuildingDef> d) {
    d[kRoad].cost.money = 5;
    d[kRoad].bridge = true;
    d[kRoad].bridgeCost.money = 40;
    d[kRoad].bridgeCost.materials = {{gWood, 4}};
    d[kRoad].terrainMask |= sim::terrainBit(sim::Terrain::River);
    return d;
}

// Fluss als Spaltenband x0..x1 ueber y0..y1 (Insel-ID bleibt)
void riverColumn(sim::World& w, i32 x0, i32 x1, i32 y0, i32 y1) {
    for (i32 y = y0; y <= y1; ++y)
        for (i32 x = x0; x <= x1; ++x) w.at(x, y).terrain = sim::Terrain::River;
}
} // namespace

namespace {
// Die Lage aus rene22 im Kleinen: KI-Kontor am einen Ufer, ein Betrieb samt abgehaengtem Strassenstummel am
// anderen. Ohne Bruecke bleibt er ohne Anschluss; die Anbindungsphase muss sie bauen.
struct StrandedWorld {
    sim::World w;
    sim::BuildingHandle wc = 0;
};
StrandedWorld makeStrandedWorld(sim::BuildingDefs defs, const sim::PopulationDef& pop, i32 wood) {
    StrandedWorld r;
    r.w = makeFlatWorld(40, 20);
    sim::initEconomy(r.w, pop);
    r.w.player(1).kind = sim::PlayerKind::Human;
    r.w.player(2).kind = sim::PlayerKind::Ai;
    r.w.player(2).money = 1000;
    REQUIRE(sim::placeBuilding(r.w, defs, kKontor, {1, 8}, 1, 2) != 0);
    r.w.city(1, 2).stock[gWood] = wood;
    riverColumn(r.w, 10, 11, 0, 19);
    for (i32 x = 4; x <= 9; ++x) REQUIRE(sim::placeRoad(r.w, {x, 8}, 2));
    REQUIRE(sim::placeRoad(r.w, {13, 8}, 2)); // Stummel, an dem nichts haengt
    r.wc = sim::placeBuilding(r.w, defs, kWoodcutter, {14, 8}, 1, 2);
    REQUIRE(r.wc != 0);
    return r;
}
} // namespace

// ---------------------------------------------------------------------------------------------------
// Zwischenschritt KI-Markthaeuser (Devlog 033): hubGain, Suchfenster je Hub, Erweiterungsphase,
// Lager-Rueckfall der Verarbeiter
// ---------------------------------------------------------------------------------------------------

namespace {
// KI-Def fuer die Erweiterungstests: eine einzige Regel, und die erweitert. Kein Wohnungsbau, keine
// Versorgung — so bleibt sichtbar, was allein Phase 2c tut.
sim::AiDef makeExpandAi(i32 minGain, i32 perHouses = 0, i32 atLeast = 1, i32 minRelief = 0, i32 reliefWeight = 0) {
    sim::AiDef a;
    for (sim::AiEconomyDef& e : a.economy) {
        e.thinkTicks = 10;
        e.maxPlaceTries = 4000;
        e.maxCommands = 40;
        e.reserveMoney = 0;
        e.spotSamples = 1;
    }
    sim::AiRule r;
    r.def = kMarkthaus;
    r.atLeast = atLeast;
    r.perHouses = perHouses;
    r.expand = true;
    r.minGain = minGain;
    r.minRelief = minRelief;
    r.reliefWeight = reliefWeight;
    a.rules = {r};
    return a;
}
} // namespace

// --- Produktionsketten (Devlog 037): Kettengebaeude nah beieinander, Stufe = Qualitaet ---------------------------

namespace {
// KI-Def fuer die Kettentests: eine einzige Regel (der Verarbeiter), alle drei Stufen gleich, Kettenradien schaltbar.
sim::AiDef makeChainAi(std::vector<i32> radii, u8 spotSamples = 2, u16 def = kMill, i32 atLeast = 1) {
    sim::AiDef a = makeBehaviourAi(false, false, spotSamples);
    for (sim::AiEconomyDef& e : a.economy) e.chainRadii = radii;
    sim::AiRule r;
    r.def = def;
    r.atLeast = atLeast;
    r.atMost = atLeast;
    r.needsInputOnIsland = true;
    a.rules = {r};
    return a;
}

// Erstes lebendes Gebaeude der Def von Partei 2, das nicht an `except` steht; nullptr wenn keins.
const sim::Building* ownBuilding(const sim::World& w, u16 def, IVec2 except = {-1, -1}) {
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (b.alive && b.owner == 2 && b.def == def && b.origin != except) return &b;
    }
    return nullptr;
}
} // namespace


// --- Devlog 041: Ressourcenfelder der KI ------------------------------------------------------------------------
namespace {
// Test-Defs mit einem echten Hof: resource.tiles 12 wie in buildings.json (die Basis-Test-Defs haben 2, damit
// sieht man den Unterschied zwischen "ein Feld je Runde" und "der ganze Kranz" nicht).
std::vector<sim::BuildingDef> makeFieldDefs() {
    std::vector<sim::BuildingDef> d = makeAiDefs();
    d[kKontor].radius = 10;       // Baugebiet gross genug fuer Hof samt Kranz
    d[kFarm].resource.tiles = 12; // Ring 1 um einen 2x2-Hof sind genau zwoelf Tiles
    d[kFarm].cost.money = 80;
    d[kFarm].cost.materials = {{gWood, 4}};
    d[kField].cost.money = 5;
    return d;
}

// KI, die **nur** Hoefe baut: so gehoert jedes Feld im Ergebnis eindeutig zu dieser einen Regel.
sim::AiDef makeFieldAi(u8 fieldsPerRound, u8 fieldTarget, bool fieldRoom = false) {
    sim::AiDef a = makeTestAi();
    a.rules = {{kFarm, 1, 0, 1}};
    for (sim::AiEconomyDef& e : a.economy) {
        e.fieldsPerRound = fieldsPerRound;
        e.fieldTarget = fieldTarget;
        e.fieldRoom = fieldRoom;
    }
    return a;
}

// Eine Denkrunde der KI (Partei 2), die Commands roh zurueck.
std::vector<sim::Command> aiRound(const sim::World& w, const sim::SimDefs& sd, sim::AiState& st) {
    std::vector<sim::Command> out;
    st = sim::aiCommands(w, sd, 2, st, out);
    return out;
}

int countDef(const std::vector<sim::Command>& cmds, u16 def) {
    int n = 0;
    for (const sim::Command& c : cmds)
        if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && p->def == def) ++n;
    return n;
}
} // namespace
// --- M23.5: Gebaeude-Drehung ------------------------------------------------------------------------------------

namespace {
// makeTestDefs kennt nur quadratische Footprints — die Transposition zeigt sich erst an einem nicht-quadratischen.
// kHouse wird hier zur "Werft": 3x2, damit rot 1/3 wirklich ein anderes Rechteck belegen.
std::vector<sim::BuildingDef> makeRotDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    d[kHouse].residence = false; // sonst zieht die Bevoelkerung ein und der Test misst Nebensachen
    d[kHouse].footprint = {3, 2};
    return d;
}
// Tiles, die `h` belegt — direkt aus World::tiles gelesen, nicht aus der Def gerechnet.
std::vector<IVec2> occupiedTiles(const sim::World& w, sim::BuildingHandle h) {
    std::vector<IVec2> out;
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x)
            if (w.at(x, y).building == h) out.push_back({x, y});
    return out;
}
} // namespace
