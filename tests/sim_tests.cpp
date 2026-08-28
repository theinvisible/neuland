#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "data/defs.h"
#include "gfx/iso.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/mapgen.h"
#include "sim/world.h"

#include <cmath>
#include <vector>

using namespace anno;

namespace {
const std::string kDefsDir = std::string(ANNO_SOURCE_DIR) + "/assets/defs";
}

TEST_CASE("world step increments tick") {
    sim::World w;
    CHECK(w.tick == 0);
    for (int i = 0; i < 10; ++i) sim::step(w);
    CHECK(w.tick == 10);
}

TEST_CASE("defs: goods und inseln laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.goods().size() >= 8);
    CHECK(defs.goodIndex("wood") >= 0);
    CHECK(defs.goodIndex("gibtsnicht") == -1);
    REQUIRE(defs.mapgen().islands.size() == 2);
    // Insel A: Getreide+Wolle, Insel B: Tabak+Zuckerrohr — Masken disjunkt
    const u32 a = defs.mapgen().islands[0].fertilityMask;
    const u32 b = defs.mapgen().islands[1].fertilityMask;
    CHECK(a != 0);
    CHECK(b != 0);
    CHECK((a & b) == 0);
    CHECK(defs.fertilityNames(a).find("Getreide") != std::string::npos);
}

TEST_CASE("mapgen: deterministisch, zwei Inseln, konsistente IDs") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));

    sim::World w1, w2;
    sim::generateWorld(w1, defs.mapgen());
    sim::generateWorld(w2, defs.mapgen());
    CHECK(sim::terrainHash(w1) == sim::terrainHash(w2));

    sim::MapGenConfig other = defs.mapgen();
    other.seed += 1;
    sim::World w3;
    sim::generateWorld(w3, other);
    CHECK(sim::terrainHash(w1) != sim::terrainHash(w3));

    REQUIRE(w1.islands.size() == 2);
    CHECK(w1.islands[0].landTiles > 200);
    CHECK(w1.islands[1].landTiles > 200);

    // Jedes Land-Tile gehoert einer Insel, Wasser niemandem
    for (i32 y = 0; y < w1.size.y; ++y) {
        for (i32 x = 0; x < w1.size.x; ++x) {
            const sim::Tile& t = w1.at(x, y);
            if (sim::isLand(t.terrain)) {
                REQUIRE(t.island >= 1);
                REQUIRE(t.island <= w1.islands.size());
            } else {
                REQUIRE(t.island == 0);
            }
        }
    }

    // Inseln beruehren den Kartenrand nicht (Schiffe muessen aussen herum kommen)
    for (const sim::Island& isl : w1.islands) {
        CHECK(isl.bbox.x > 0);
        CHECK(isl.bbox.y > 0);
        CHECK(isl.bbox.right() < w1.size.x);
        CHECK(isl.bbox.bottom() < w1.size.y);
    }
}

TEST_CASE("iso: tile <-> world roundtrip") {
    for (int ty = -3; ty <= 3; ++ty) {
        for (int tx = -3; tx <= 3; ++tx) {
            const Vec2 w = gfx::tileToWorld(static_cast<f32>(tx) + 0.5f, static_cast<f32>(ty) + 0.5f); // Rautenmitte
            const Vec2 t = gfx::worldToTile(w);
            CHECK(static_cast<int>(std::floor(t.x)) == tx);
            CHECK(static_cast<int>(std::floor(t.y)) == ty);
        }
    }
    // Nachbarn: +x geht nach rechts-unten, +y nach links-unten
    const Vec2 o = gfx::tileToWorld(0, 0);
    const Vec2 px = gfx::tileToWorld(1, 0);
    const Vec2 py = gfx::tileToWorld(0, 1);
    CHECK(px.x > o.x);
    CHECK(px.y > o.y);
    CHECK(py.x < o.x);
    CHECK(py.y > o.y);
}

TEST_CASE("iso: tile-groessen und -positionen sind bei allen Zoom x DPI ganzzahlig") {
    const f32 dpis[] = {1.f, 1.25f, 1.5f, 1.75f, 2.f};
    for (const f32 zoom : gfx::kZoomScales) {
        for (const f32 dpi : dpis) {
            const f32 s = zoom * dpi;
            const f32 tw = gfx::kTileW * s, th = gfx::kTileH * s;
            CHECK(tw == std::round(tw));
            CHECK(th == std::round(th));
            for (int ty = 0; ty < 5; ++ty) {
                for (int tx = 0; tx < 5; ++tx) {
                    const Vec2 p = gfx::tileToWorld(static_cast<f32>(tx), static_cast<f32>(ty)) * s;
                    CHECK(p.x == std::round(p.x));
                    CHECK(p.y == std::round(p.y));
                }
            }
        }
    }
}

TEST_CASE("iso: zoomAt haelt den Punkt unter dem Cursor fest") {
    for (int from = 0; from < gfx::kZoomLevels; ++from) {
        for (int to = 0; to < gfx::kZoomLevels; ++to) {
            gfx::Camera cam;
            cam.center = {123.f, 456.f};
            cam.zoomLevel = from;
            cam.dpiScale = 1.25f;
            const Vec2 mouse{300.f, 200.f};
            const Vec2 before = cam.screenToWorld(mouse, cam.origin(1600, 900));
            cam.zoomAt(to, mouse, 1600, 900);
            CHECK(cam.zoomLevel == to);
            const Vec2 after = cam.screenToWorld(mouse, cam.origin(1600, 900));
            // origin() rundet auf ganze Bildschirm-Pixel -> max. 1 px Abweichung in Welt-Einheiten
            CHECK(std::abs(before.x - after.x) <= 1.f / cam.scale() + 1e-3f);
            CHECK(std::abs(before.y - after.y) <= 1.f / cam.scale() + 1e-3f);
        }
    }
}

TEST_CASE("iso: zoomAt ignoriert ungueltige Stufen") {
    gfx::Camera cam;
    cam.zoomLevel = 0;
    cam.zoomAt(-1, {0, 0}, 100, 100);
    CHECK(cam.zoomLevel == 0);
    cam.zoomLevel = gfx::kZoomLevels - 1;
    cam.zoomAt(gfx::kZoomLevels, {0, 0}, 100, 100);
    CHECK(cam.zoomLevel == gfx::kZoomLevels - 1);
}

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
        isl.fertilityMask = id == 1 ? (1u << 4) : (1u << 8); // A: Good 4, B: Good 8
        world.islands.push_back(isl);
    }
    return world;
}

// Minimale Defs ohne JSON: 0 house 2x2, 1 fisher (Kueste), 2 farm (Fruchtbarkeit Good 4), 3 road,
// 4 kontor 3x3 (nicht baubar, unzerstoerbar), 5 pier (Wasser, nicht baubar)
std::vector<sim::BuildingDef> makeTestDefs() {
    const u32 land = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    std::vector<sim::BuildingDef> d(6);
    d[0].id = "house";  d[0].footprint = {2, 2}; d[0].terrainMask = land;
    d[1].id = "fisher"; d[1].footprint = {2, 2}; d[1].terrainMask = land; d[1].coast = true;
    d[2].id = "farm";   d[2].footprint = {2, 2}; d[2].terrainMask = land; d[2].fertilityGood = 4;
    d[3].id = "road";   d[3].footprint = {1, 1}; d[3].terrainMask = land; d[3].road = true;
    d[4].id = "kontor"; d[4].footprint = {3, 3}; d[4].terrainMask = land; d[4].coast = true; d[4].kontor = true;
    d[4].indestructible = true; d[4].buildable = false;
    d[5].id = "pier";   d[5].footprint = {1, 1}; d[5].terrainMask = sim::terrainBit(sim::Terrain::Water);
    d[5].indestructible = true; d[5].buildable = false;
    return d;
}

// Erster Ursprung auf der Insel, an dem Def `def` gesetzt werden kann (Zeilenreihenfolge).
IVec2 findSpot(const sim::World& w, sim::BuildingDefs defs, u16 def, u8 island) {
    const sim::Island& isl = w.islands[island - 1];
    for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y)
        for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x) {
            u8 found = 0;
            if (sim::canPlace(w, defs, def, {x, y}, false, &found) == sim::PlaceError::None && found == island)
                return {x, y};
        }
    return {-1, -1};
}

} // namespace

TEST_CASE("defs: buildings laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.buildings().size() >= 10);
    CHECK(defs.categories().size() == 4);
    const int kontor = defs.buildingIndex("kontor");
    const int fisher = defs.buildingIndex("fisher");
    const int farm = defs.buildingIndex("farm_grain");
    const int road = defs.buildingIndex("road");
    const int pier = defs.buildingIndex("pier");
    REQUIRE(kontor >= 0);
    REQUIRE(fisher >= 0);
    REQUIRE(farm >= 0);
    REQUIRE(road >= 0);
    REQUIRE(pier >= 0);
    CHECK(defs.buildingIndex("gibtsnicht") == -1);
    const auto& b = defs.buildings();
    CHECK(b[static_cast<usize>(kontor)].footprint == IVec2{3, 3});
    CHECK(b[static_cast<usize>(kontor)].kontor);
    CHECK(b[static_cast<usize>(kontor)].coast);
    CHECK_FALSE(b[static_cast<usize>(kontor)].buildable);
    CHECK(b[static_cast<usize>(fisher)].coast);
    CHECK(b[static_cast<usize>(farm)].fertilityGood == defs.goodIndex("grain"));
    CHECK(b[static_cast<usize>(farm)].production.output == defs.goodIndex("grain"));
    CHECK(b[static_cast<usize>(road)].road);
    CHECK(b[static_cast<usize>(road)].footprint == IVec2{1, 1});
    CHECK(b[static_cast<usize>(pier)].terrainMask == sim::terrainBit(sim::Terrain::Water));
    // Default-Terrain: Gras + Strand, kein Wald
    const u32 house = b[static_cast<usize>(defs.buildingIndex("house"))].terrainMask;
    CHECK((house & sim::terrainBit(sim::Terrain::Grass)) != 0);
    CHECK((house & sim::terrainBit(sim::Terrain::Beach)) != 0);
    CHECK((house & sim::terrainBit(sim::Terrain::Forest)) == 0);
    // Anzeigenamen sind ASCII (ImGui-Default-Font)
    for (const sim::BuildingDef& d : b)
        for (const char c : d.name) CHECK(static_cast<unsigned char>(c) < 128);
}

TEST_CASE("buildings: canPlace prueft Terrain, Belegung, Inseln, Fruchtbarkeit, Kueste") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(12, 8);
    // Wasser-Streifen ganz oben (y = 0) auf Insel A: Kueste bei y = 1
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    w.at(2, 4).terrain = sim::Terrain::Forest;

    CHECK(sim::canPlace(w, defs, 0, {0, 2}) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, 0, {0, 0}) == sim::PlaceError::BadTerrain);   // Wasser
    CHECK(sim::canPlace(w, defs, 0, {2, 4}) == sim::PlaceError::BadTerrain);   // Wald
    CHECK(sim::canPlace(w, defs, 0, {11, 2}) == sim::PlaceError::OutOfBounds); // ragt ueber den Rand
    CHECK(sim::canPlace(w, defs, 0, {5, 2}) == sim::PlaceError::MixedIsland);  // x=5 Insel A, x=6 Insel B
    CHECK(sim::canPlace(w, defs, 99, {0, 2}) == sim::PlaceError::BadDef);
    CHECK(sim::canPlace(w, defs, 4, {0, 2}) == sim::PlaceError::NotBuildable);
    CHECK(sim::canPlace(w, defs, 4, {0, 1}, true) == sim::PlaceError::None); // 3x3 an der Kueste

    // Kueste: Fischer bei y=1 hat Wasser-Nachbarn, bei y=3 nicht
    CHECK(sim::canPlace(w, defs, 1, {0, 1}) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, 1, {0, 3}) == sim::PlaceError::NoCoast);

    // Fruchtbarkeit: Farm braucht Good 4 -> nur Insel A
    u8 isl = 0;
    CHECK(sim::canPlace(w, defs, 2, {0, 2}, false, &isl) == sim::PlaceError::None);
    CHECK(isl == 1);
    CHECK(sim::canPlace(w, defs, 2, {7, 2}) == sim::PlaceError::NoFertility);

    // Anleger: nur auf Wasser mit Land-Nachbar
    isl = 0;
    CHECK(sim::canPlace(w, defs, 5, {1, 0}, true, &isl) == sim::PlaceError::None);
    CHECK(isl == 1);
    CHECK(sim::canPlace(w, defs, 5, {1, 2}, true) == sim::PlaceError::BadTerrain);

    // Belegung
    const u16 h = sim::placeBuilding(w, defs, 0, {0, 2}, 1);
    REQUIRE(h != 0);
    CHECK(sim::canPlace(w, defs, 0, {1, 3}) == sim::PlaceError::Occupied);
    CHECK(sim::canPlace(w, defs, 0, {2, 2}) == sim::PlaceError::None);
}

TEST_CASE("buildings: demolish gibt tiles frei, free-list recycelt handles") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }

    const u16 house = sim::placeBuilding(w, defs, 0, {0, 2}, 1);
    const u16 kontor = sim::placeBuilding(w, defs, 4, {2, 1}, 1);
    REQUIRE(house != 0);
    REQUIRE(kontor != 0);
    CHECK(w.islands[0].kontor == kontor);
    CHECK(w.at(0, 2).building == house);
    CHECK(w.at(1, 3).building == house);
    CHECK(w.at(4, 3).building == kontor);
    CHECK(w.building(house) != nullptr);
    CHECK(w.buildingAt(1, 3) == w.building(house));

    CHECK_FALSE(sim::demolish(w, defs, kontor)); // unzerstoerbar
    CHECK(w.islands[0].kontor == kontor);

    CHECK(sim::demolish(w, defs, house));
    CHECK(w.at(0, 2).building == 0);
    CHECK(w.at(1, 2).building == 0);
    CHECK(w.at(0, 3).building == 0);
    CHECK(w.at(1, 3).building == 0);
    CHECK(w.building(house) == nullptr);
    CHECK_FALSE(sim::demolish(w, defs, house)); // schon weg
    CHECK(sim::canPlace(w, defs, 0, {0, 2}) == sim::PlaceError::None);

    const u16 again = sim::placeBuilding(w, defs, 0, {0, 2}, 1);
    CHECK(again == house); // Slot wiederverwendet
    CHECK(w.buildings.size() == 3);
}

TEST_CASE("buildings: startkontor steht an der kueste von nordland, anleger im wasser") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const int kontorDef = defs.buildingIndex("kontor");
    const int pierDef = defs.buildingIndex("pier");
    REQUIRE(kontorDef >= 0);
    REQUIRE(pierDef >= 0);

    REQUIRE(sim::placeStartKontor(w, defs.buildingDefs(), static_cast<u16>(kontorDef), static_cast<u16>(pierDef), 1));
    const u16 h = w.islands[0].kontor;
    REQUIRE(h != 0);
    const sim::Building* k = w.building(h);
    REQUIRE(k != nullptr);
    CHECK(k->island == 1);
    CHECK(k->def == kontorDef);

    bool beachWithWater = false;
    bool pierFound = false;
    for (i32 dy = 0; dy < 3; ++dy)
        for (i32 dx = 0; dx < 3; ++dx) {
            const IVec2 p = k->origin + IVec2{dx, dy};
            const sim::Tile& t = w.at(p.x, p.y);
            REQUIRE(sim::isLand(t.terrain));
            REQUIRE(t.island == 1);
            REQUIRE(t.building == h);
            const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const IVec2 n : n4) {
                const IVec2 q = p + n;
                if (!w.inBounds(q.x, q.y)) continue;
                const sim::Tile& nt = w.at(q.x, q.y);
                if (t.terrain == sim::Terrain::Beach && sim::isWater(nt.terrain)) beachWithWater = true;
                if (const sim::Building* b = w.buildingAt(q.x, q.y); b && b->def == pierDef) {
                    pierFound = true;
                    CHECK(sim::isWater(nt.terrain));
                    CHECK(b->island == 1);
                }
            }
        }
    CHECK(beachWithWater);
    CHECK(pierFound);
    CHECK(w.islands[1].kontor == 0);
    CHECK(sim::terrainHash(w) != sim::worldHash(w));
}

TEST_CASE("commands: replay ist deterministisch, reihenfolge zaehlt, teil-strassen") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const u16 house = static_cast<u16>(defs.buildingIndex("house"));
    const u16 road = static_cast<u16>(defs.buildingIndex("road"));
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor"));
    const u16 fisher = static_cast<u16>(defs.buildingIndex("fisher"));

    sim::World base;
    sim::generateWorld(base, defs.mapgen());
    // Ein Platz, an dem 4x2 Tiles frei sind (Haus + zwei Strassen-Tiles rechts davon garantiert gueltig)
    IVec2 spot{-1, -1};
    for (i32 y = 0; y < base.size.y && spot.x < 0; ++y)
        for (i32 x = 0; x < base.size.x - 4 && spot.x < 0; ++x) {
            u8 isl = 0;
            if (sim::canPlace(base, bd, house, {x, y}, false, &isl) == sim::PlaceError::None && isl == 1 &&
                sim::canPlace(base, bd, house, {x + 1, y}) == sim::PlaceError::None &&
                sim::canPlace(base, bd, house, {x + 2, y}) == sim::PlaceError::None)
                spot = {x, y};
        }
    REQUIRE(spot.x >= 0);
    sim::World tmp = base;
    sim::placeBuilding(tmp, bd, house, spot, 1);
    sim::placeBuilding(tmp, bd, road, spot + IVec2{2, 0}, 1);
    sim::placeBuilding(tmp, bd, road, spot + IVec2{3, 0}, 1);
    const IVec2 fisherSpot = findSpot(tmp, bd, fisher, 1); // ueberlappt weder Haus noch die sicheren Strassen-Tiles
    REQUIRE(fisherSpot.x >= 0);

    // Hausblock + eine Strasse quer darueber (Teil-Strasse: die Haus-Tiles fallen aus) + Ungueltiges + Abriss
    std::vector<sim::Command> cmds;
    cmds.push_back(sim::PlaceBuilding{house, spot});
    cmds.push_back(sim::PlaceBuilding{house, spot});                  // belegt -> ignoriert
    cmds.push_back(sim::PlaceBuilding{kontor, spot + IVec2{4, 4}});   // nicht baubar -> ignoriert
    cmds.push_back(sim::PlaceBuilding{house, {0, 0}});                // Wasser -> ignoriert
    cmds.push_back(sim::PlaceBuilding{fisher, fisherSpot});
    for (i32 x = spot.x - 2; x < spot.x + 4; ++x) cmds.push_back(sim::PlaceBuilding{road, {x, spot.y}});
    cmds.push_back(sim::Demolish{fisherSpot + IVec2{1, 1}});
    cmds.push_back(sim::Demolish{{0, 0}});                            // nichts da -> ignoriert

    sim::World w1 = base, w2 = base;
    for (const sim::Command& c : cmds) {
        const sim::Command one[1] = {c};
        sim::step(w1, bd, one);
    }
    sim::step(w2, bd, cmds);
    for (usize i = 1; i < cmds.size(); ++i) sim::step(w2); // gleiche Tick-Zahl
    CHECK(w1.tick == w2.tick);
    CHECK(sim::worldHash(w1) == sim::worldHash(w2));
    CHECK(sim::terrainHash(w1) == sim::terrainHash(base));

    // Ergebnis pruefen: Haus steht, Fischer weg, Strassen nur ausserhalb des Hauses
    REQUIRE(w1.buildingAt(spot.x, spot.y) != nullptr);
    CHECK(w1.buildingAt(spot.x, spot.y)->def == house);
    CHECK(w1.buildingAt(fisherSpot.x, fisherSpot.y) == nullptr);
    int roads = 0;
    for (i32 x = spot.x - 2; x < spot.x + 4; ++x)
        if (sim::isRoad(w1, bd, x, spot.y)) ++roads;
    CHECK(roads >= 1);
    CHECK(roads <= 4);
    CHECK_FALSE(sim::isRoad(w1, bd, spot.x, spot.y));

    // Reihenfolge: zwei ueberlappende Haeuser — wer zuerst kommt, steht
    sim::World a = base, b = base;
    const sim::Command ab[2] = {sim::PlaceBuilding{house, spot}, sim::PlaceBuilding{house, spot + IVec2{1, 0}}};
    const sim::Command ba[2] = {ab[1], ab[0]};
    sim::step(a, bd, ab);
    sim::step(b, bd, ba);
    CHECK(sim::worldHash(a) != sim::worldHash(b));
    CHECK(a.buildingAt(spot.x, spot.y)->origin == spot);
    CHECK(b.buildingAt(spot.x + 1, spot.y)->origin == spot + IVec2{1, 0});
}

TEST_CASE("iso: footprint-anker und streifen-tiefen") {
    // 1x1 entspricht der Tile-Unterkante
    const Vec2 top = gfx::tileToWorld(7.f, 3.f);
    const Vec2 a11 = gfx::footprintAnchor({7, 3}, {1, 1});
    CHECK(a11.x == top.x);
    CHECK(a11.y == top.y + gfx::kTileH);
    CHECK(gfx::footprintLeft({7, 3}, {1, 1}) == top.x - gfx::kTileW / 2);
    CHECK(gfx::footprintStripDepth({7, 3}, {1, 1}, 0) == doctest::Approx(10.5f));
    CHECK(gfx::footprintStripDepth({7, 3}, {1, 1}, 1) == doctest::Approx(10.5f));

    // 3x3 @ (5,5): Raute 192 breit, untere Ecke = Unterkante von (7,7), linker Rand = linke Ecke von (5,7)
    const IVec2 o{5, 5}, fp{3, 3};
    const Vec2 anchor = gfx::footprintAnchor(o, fp);
    const Vec2 bottomTile = gfx::tileToWorld(7.f, 7.f);
    CHECK(anchor.x == bottomTile.x);
    CHECK(anchor.y == bottomTile.y + gfx::kTileH);
    CHECK(gfx::footprintLeft(o, fp) == gfx::tileToWorld(5.f, 7.f).x - gfx::kTileW / 2);
    CHECK(gfx::footprintStrips(fp) == 6);
    // Streifen 5 (x in [64,96) relativ zum Ursprung) liegt zwischen Spalte 2 = Tile (7,5) und Spalte 3 (leer):
    // Tiefe 12.5 — nach Terrain (7,4) [11] und (7,5) [12], vor Wald (8,5) [13] an der rechten Flanke.
    CHECK(gfx::footprintStripDepth(o, fp, 5) == doctest::Approx(12.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 5) > gfx::tileDepth({7, 5}));
    CHECK(gfx::footprintStripDepth(o, fp, 5) < gfx::tileDepth({8, 5}));
    // Mittlere Streifen: vor dem Boden-Tile (7,7) [14], hinter (8,7) [15]
    CHECK(gfx::footprintStripDepth(o, fp, 2) == doctest::Approx(14.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 3) == doctest::Approx(14.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 0) == doctest::Approx(12.5f)); // linke Flanke: (5,7) [12]
    // Tiefen sind monoton zur Mitte hin
    CHECK(gfx::footprintStripDepth(o, fp, 1) == doctest::Approx(13.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 4) == doctest::Approx(13.5f));

    // Gebaeude gegeneinander: B 2x2 @ (8,4) steht rechts-vorne neben A; im gemeinsamen x-Bereich [64,96)
    // muss B (13.5) nach A (12.5) gezeichnet werden.
    const IVec2 ob{8, 4}, fpb{2, 2};
    CHECK(gfx::footprintLeft(ob, fpb) == 64.f);
    CHECK(gfx::footprintStripDepth(ob, fpb, 0) == doctest::Approx(13.5f));
    CHECK(gfx::footprintStripDepth(ob, fpb, 0) > gfx::footprintStripDepth(o, fp, 5));
}
