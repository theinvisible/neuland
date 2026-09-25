// Sim-Tests: test_buildings (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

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
    CHECK(b[static_cast<usize>(farm)].production.outputGood == defs.goodIndex("grain"));
    CHECK(b[static_cast<usize>(road)].road);
    CHECK(b[static_cast<usize>(road)].footprint == IVec2{1, 1});
    CHECK(b[static_cast<usize>(pier)].terrainMask == sim::terrainBit(sim::Terrain::Water));
    // Default-Terrain: Gras + Strand, kein Wald
    const u32 house = b[static_cast<usize>(defs.buildingIndex("house"))].terrainMask;
    CHECK((house & sim::terrainBit(sim::Terrain::Grass)) != 0);
    CHECK((house & sim::terrainBit(sim::Terrain::Beach)) != 0);
    CHECK((house & sim::terrainBit(sim::Terrain::Forest)) == 0);
    // Anzeigenamen sind gueltiges UTF-8 (seit M8/M9 mit Umlauten; das HUD-Font rendert sie, ImGui faltet per asciiFold)
    for (const sim::BuildingDef& d : b) {
        usize i = 0;
        while (i < d.name.size()) CHECK(utf8Next(d.name, i) != kReplacementChar);
        CHECK_FALSE(d.name.empty());
    }
    CHECK(b[static_cast<usize>(road)].name == "Straße");
    CHECK(asciiFold(b[static_cast<usize>(road)].name) == "Strasse");
}

TEST_CASE("buildings: canPlace prueft Terrain, Belegung, Inseln, Fruchtbarkeit, Kueste") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(12, 8);
    // Wasser-Streifen ganz oben (y = 0) auf Insel A: Kueste bei y = 1
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    w.at(0, 4).terrain = sim::Terrain::Forest;   // Wald: seit Rodung bebaubar (Footprint wird Gras)
    w.at(0, 6).terrain = sim::Terrain::Mountain; // Berg bleibt gesperrt
    // Bauradius: ohne Hub ist auf Insel A nichts baubar; Kontor (3..5 / 4..6) deckt alle geprueften Plaetze ab
    CHECK(canPlace1(w, defs, 0, {0, 2}) == sim::PlaceError::OutOfReach);
    REQUIRE(place1(w, defs, kKontor, {3, 4}, 1) != 0);

    CHECK(canPlace1(w, defs, 0, {0, 2}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, 0, {7, 2}) == sim::PlaceError::OutOfReach); // Insel B hat keinen Hub
    CHECK(canPlace1(w, defs, 0, {0, 0}) == sim::PlaceError::BadTerrain);   // Wasser
    CHECK(canPlace1(w, defs, 0, {0, 4}) == sim::PlaceError::None);         // Wald: Rodung beim Setzen
    CHECK(canPlace1(w, defs, 0, {0, 6}) == sim::PlaceError::BadTerrain);   // Berg
    CHECK(canPlace1(w, defs, 0, {11, 2}) == sim::PlaceError::OutOfBounds); // ragt ueber den Rand
    CHECK(canPlace1(w, defs, 0, {5, 2}) == sim::PlaceError::MixedIsland);  // x=5 Insel A, x=6 Insel B
    CHECK(canPlace1(w, defs, 99, {0, 2}) == sim::PlaceError::BadDef);
    CHECK(canPlace1(w, defs, 4, {0, 2}) == sim::PlaceError::NotBuildable);
    CHECK(canPlace1(w, defs, 4, {0, 1}, true) == sim::PlaceError::None); // 3x3 an der Kueste

    // Kueste: Fischer bei y=1 hat Wasser-Nachbarn, bei y=3 nicht
    CHECK(canPlace1(w, defs, 1, {0, 1}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, 1, {0, 3}) == sim::PlaceError::NoCoast);

    // Fruchtbarkeit: Farm braucht Good 4 -> nur Insel A
    u8 isl = 0;
    CHECK(canPlace1(w, defs, 2, {0, 2}, false, &isl) == sim::PlaceError::None);
    CHECK(isl == 1);
    CHECK(canPlace1(w, defs, 2, {7, 2}) == sim::PlaceError::NoFertility);

    // Anleger: nur auf Wasser mit Land-Nachbar
    isl = 0;
    CHECK(canPlace1(w, defs, 5, {1, 0}, true, &isl) == sim::PlaceError::None);
    CHECK(isl == 1);
    CHECK(canPlace1(w, defs, 5, {1, 2}, true) == sim::PlaceError::BadTerrain);

    // Belegung
    const sim::BuildingHandle h = place1(w, defs, 0, {0, 2}, 1);
    REQUIRE(h != 0);
    CHECK(canPlace1(w, defs, 0, {1, 3}) == sim::PlaceError::Occupied);
    CHECK(canPlace1(w, defs, 0, {2, 2}) == sim::PlaceError::None);
}

TEST_CASE("buildings: demolish gibt tiles frei, free-list recycelt handles") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }

    const sim::BuildingHandle house = place1(w, defs, 0, {0, 2}, 1);
    const sim::BuildingHandle kontor = place1(w, defs, 4, {2, 1}, 1);
    REQUIRE(house != 0);
    REQUIRE(kontor != 0);
    CHECK(w.islands[0].city(1).kontor == kontor);
    CHECK(w.at(0, 2).building == house);
    CHECK(w.at(1, 3).building == house);
    CHECK(w.at(4, 3).building == kontor);
    CHECK(w.building(house) != nullptr);
    CHECK(w.buildingAt(1, 3) == w.building(house));

    CHECK_FALSE(sim::demolish(w, defs, kontor)); // unzerstoerbar
    CHECK(w.islands[0].city(1).kontor == kontor);

    CHECK(sim::demolish(w, defs, house));
    CHECK(w.at(0, 2).building == 0);
    CHECK(w.at(1, 2).building == 0);
    CHECK(w.at(0, 3).building == 0);
    CHECK(w.at(1, 3).building == 0);
    CHECK(w.building(house) == nullptr);
    CHECK_FALSE(sim::demolish(w, defs, house)); // schon weg
    CHECK(canPlace1(w, defs, 0, {0, 2}) == sim::PlaceError::None);

    const sim::BuildingHandle again = place1(w, defs, 0, {0, 2}, 1);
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

    REQUIRE(sim::placeStartKontor(w, defs.buildingDefs(), static_cast<u16>(kontorDef), static_cast<u16>(pierDef), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    const sim::BuildingHandle h = w.islands[0].city(1).kontor;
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
    CHECK(w.islands[1].city(1).kontor == 0);
    CHECK(sim::terrainHash(w) != sim::worldHash(w));
}

TEST_CASE("commands: replay ist deterministisch, reihenfolge zaehlt, teil-strassen") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    // Ohne Unterhalt: wer frueher baut, zahlt sonst mehr Unterhalt — hier geht es um die Command-Determinismus
    std::vector<sim::BuildingDef> noUpkeep(defs.buildings());
    for (sim::BuildingDef& d : noUpkeep) d.upkeepH = 0;
    const sim::BuildingDefs bd = noUpkeep;
    const u16 house = static_cast<u16>(defs.buildingIndex("house"));
    const u16 road = static_cast<u16>(defs.buildingIndex("road"));
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor"));
    const u16 fisher = static_cast<u16>(defs.buildingIndex("fisher"));

    sim::World base;
    sim::generateWorld(base, defs.mapgen());
    REQUIRE(sim::placeStartKontor(base, bd, kontor, static_cast<u16>(defs.buildingIndex("pier")), 1, kP1)); // Bauradius
    sim::giveStartStock(base, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    // Ein Platz, an dem 4x2 Tiles frei sind (Haus + zwei Strassen-Tiles rechts davon garantiert gueltig)
    IVec2 spot{-1, -1};
    for (i32 y = 0; y < base.size.y && spot.x < 0; ++y)
        for (i32 x = 0; x < base.size.x - 4 && spot.x < 0; ++x) {
            u8 isl = 0;
            // Strassen-Tiles einzeln pruefen: ein 1x1 am selben Ursprung liegt weiter vom Kontor weg als ein 2x2 (Bauradius)
            if (canPlace1(base, bd, house, {x, y}, false, &isl) == sim::PlaceError::None && isl == 1 &&
                canPlace1(base, bd, house, {x + 1, y}) == sim::PlaceError::None &&
                canPlace1(base, bd, road, {x + 2, y}) == sim::PlaceError::None &&
                canPlace1(base, bd, road, {x + 3, y}) == sim::PlaceError::None)
                spot = {x, y};
        }
    REQUIRE(spot.x >= 0);
    sim::World tmp = base;
    place1(tmp, bd, house, spot, 1);
    // placeRoad, nicht place1: placeBuilding lehnt Strassen-Defs ab (M19) — bis Devlog 029 fiel das nicht auf, weil der
    // erste Fischerplatz der Insel nie auf dieser Zeile lag; mit dem Fluss auf Nordland tat er es.
    REQUIRE(placeRoad(tmp, bd, spot + IVec2{2, 0}));
    REQUIRE(placeRoad(tmp, bd, spot + IVec2{3, 0}));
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
    for (usize i = 1; i < cmds.size(); ++i) sim::step(w2, bd, sim::kNoCommands); // gleiche Tick-Zahl
    CHECK(w1.tick == w2.tick);
    CHECK(sim::worldHash(w1) == sim::worldHash(w2));
    CHECK(sim::terrainHash(w1) == sim::terrainHash(base));

    // Ergebnis pruefen: Haus steht, Fischer weg, Strassen nur ausserhalb des Hauses
    REQUIRE(w1.buildingAt(spot.x, spot.y) != nullptr);
    CHECK(w1.buildingAt(spot.x, spot.y)->def == house);
    CHECK(w1.buildingAt(fisherSpot.x, fisherSpot.y) == nullptr);
    int roads = 0;
    for (i32 x = spot.x - 2; x < spot.x + 4; ++x)
        if (sim::isRoadAt(w1, x, spot.y)) ++roads;
    CHECK(roads >= 1);
    CHECK(roads <= 4);
    CHECK_FALSE(sim::isRoadAt(w1, spot.x, spot.y));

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

// ---------------------------------------------------------------------------------------------------
// M4: Produktion, Insellager, Szenario
// ---------------------------------------------------------------------------------------------------

TEST_CASE("defs: production, hub, storage, needsTerrain, startStock, scenario") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const auto& b = defs.buildings();
    const auto def = [&](const char* id) -> const sim::BuildingDef& {
        const int i = defs.buildingIndex(id);
        REQUIRE(i >= 0);
        return b[static_cast<usize>(i)];
    };
    CHECK(def("kontor").hub);
    CHECK(def("kontor").storage == 100);
    CHECK(def("kontor").radius == 12);
    CHECK(def("markthaus").hub);
    CHECK(def("markthaus").radius == 10);
    CHECK_FALSE(def("house").hub);
    CHECK(def("woodcutter").resource.terrainMask == sim::terrainBit(sim::Terrain::Forest));
    CHECK(def("woodcutter").resource.tiles == 20);
    CHECK(def("fisher").resource.terrainMask == (sim::terrainBit(sim::Terrain::Water) | sim::terrainBit(sim::Terrain::DeepWater)));
    CHECK(def("woodcutter").resource.radius == 3);
    CHECK(def("woodcutter").production.active());
    CHECK(def("woodcutter").production.outputGood == defs.goodIndex("wood"));
    CHECK(def("woodcutter").production.cycleTicks == 300);
    CHECK(def("woodcutter").production.inputs.empty());
    // Logistik-Defaults aus dem "logistics"-Block + Overrides
    CHECK(def("kontor").carts == 2);
    CHECK(def("markthaus").carts == 2); // Devlog 044: 1 -> 2, der Abholdurchsatz je Hub war der Engpass
    CHECK(def("mill").carts == 1);
    CHECK(def("woodcutter").carts == 0);
    CHECK(def("house").carts == 1); // Wohnhaus: der Einwohner
    CHECK(def("woodcutter").cartSpeed == 20); // 2 Tiles/s = 20 Hundertstel pro Tick
    CHECK(def("woodcutter").cartCapacity == 4); // M9-Tuning: Karren-Kapazitaet 4
    CHECK(def("woodcutter").buffer == 4);
    CHECK(def("mill").inputBuffer == 4);
    CHECK(def("mill").fetchRadius == 10);
    CHECK(def("mill").retryTicks == 10);
    CHECK(def("mill").production.processor());
    CHECK_FALSE(def("woodcutter").production.processor());
    REQUIRE(def("mill").production.inputs.size() == 1);
    CHECK(def("mill").production.inputs[0].first == defs.goodIndex("grain"));
    CHECK(def("mill").production.inputs[0].second == 1);
    CHECK(def("mill").production.cycleTicks == 150);
    CHECK(def("bakery").production.cycleTicks == 100);
    CHECK(def("farm_grain").production.cycleTicks == 150); // M9-Tuning: Getreidekette war der Nahrungs-Flaschenhals
    // Felder/Weiden: flache 1x1-Defs, an ihren Hof gebunden, zaehlen fuer dessen Effizienz
    CHECK(def("field_grain").field);
    CHECK(def("field_grain").footprint == IVec2{1, 1});
    CHECK(def("field_grain").fieldFor == defs.buildingIndex("farm_grain"));
    CHECK(def("pasture").fieldFor == defs.buildingIndex("farm_sheep"));
    REQUIRE(def("farm_grain").resource.buildingDefs.size() == 1);
    CHECK(def("farm_grain").resource.buildingDefs[0] == static_cast<u16>(defs.buildingIndex("field_grain")));
    CHECK(def("farm_grain").resource.active());
    CHECK(def("farm_grain").resource.radius == 3);
    CHECK(def("farm_grain").resource.tiles == 12);
    CHECK(def("farm_sheep").resource.buildingDefs[0] == static_cast<u16>(defs.buildingIndex("pasture")));
    CHECK_FALSE(def("field_grain").production.active());
    CHECK(def("bakery").production.outputAmount == 2);
    CHECK_FALSE(def("house").production.active());
    CHECK(def("house").cost.money == 50);
    REQUIRE(def("house").cost.materials.size() == 1);
    CHECK(def("house").cost.materials[0].first == defs.goodIndex("wood"));
    CHECK(def("house").cost.materials[0].second == 3);
    // Waren-Namen ASCII (werden im Lager-Panel gezeigt)
    for (const data::GoodDef& g : defs.goods())
        for (const char c : g.name) CHECK(static_cast<unsigned char>(c) < 128);

    // Startpaket je Partei (M20): steht in population.json; die 160er-Karte ueberschreibt es nicht, die Welt startet leer
    REQUIRE(defs.mapgen().islands.size() == 3);
    CHECK(defs.mapgen().startStock.empty());
    REQUIRE(defs.population().startStock.size() == 3);
    CHECK(std::count(defs.population().startStock.begin(), defs.population().startStock.end(), sim::GoodAmount{defs.goodIndex("wood"), 100}) == 1);
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    CHECK(w.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 0);
    CHECK(w.islands[1].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 0);
    sim::giveStartStock(w, 1, 1, defs.population().startStock);
    CHECK(w.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 100);

    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    CHECK(sc.island == 1);
    CHECK(sc.roads);
    CHECK(sc.items.size() >= 5);
}

TEST_CASE("production: woodcutter liefert exakt, ohne wald kein rohstoff") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1); // Wald (5,8) in Radius 6
    placeRoad(w, defs, {4, 3}); // 4er-Nachbar von Kontor (3,3) und Holzfaeller (4,4)
    REQUIRE(wc == 2);
    CHECK(w.buildings[wc].efficiency == 100);
    CHECK(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 100);

    // Holz bei 60/120/180 im Puffer; der Kontor-Karren (Pfad 1 Tile = 10 Ticks je Richtung) bringt es bei 80/140/200
    run(w, defs, 179);
    CHECK(w.islands[0].city(1).stock[gWood] == 2);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    run(w, defs, 1);
    CHECK(w.islands[0].city(1).stock[gWood] == 2);
    CHECK(w.buildings[wc].outStock == 1);
    CHECK(w.buildings[wc].progress == 0);
    CHECK(w.buildings[1].status == sim::WorkStatus::None); // Kontor (Handle 1) produziert nichts
    run(w, defs, 20);
    CHECK(w.islands[0].city(1).stock[gWood] == 3);
    CHECK(w.buildings[wc].outStock == 0);

    // Ohne Wald im Radius: NoResource, nichts produziert
    sim::World w2 = makeFlatWorld(40, 12);
    place1(w2, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc2 = place1(w2, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w2, defs, {4, 3});
    CHECK(w2.buildings[wc2].efficiency == 0);
    run(w2, defs, 120);
    CHECK(w2.buildings[wc2].status == sim::WorkStatus::NoResource);
    CHECK(w2.islands[0].city(1).stock[gWood] == 0);
}

TEST_CASE("logistics: muehle holt direkt bei der farm, baeckerei bei der muehle (exakte fahrten)") {
    // Ohne Kontor-Karren (carts 0): die Kette laeuft nur ueber die Verarbeiter-Karren.
    // farm(80): Getreide bei 80 im Puffer. Muehle {9,1} -> Farm {6,1}: Pfad (9,3),(8,3),(7,3) = 3 Tiles = 400 -> 20 Ticks
    // je Richtung: Dispatch 80, laden 100, zu Hause 120 -> Intake 121, Mehl bei 160 im Muehlen-Puffer.
    // Baeckerei {12,1} -> Muehle: 3 Tiles: Dispatch 160, laden 180, zu Hause 200 -> Intake 201, 2 Nahrung bei 260.
    auto defs = makeTestDefs();
    defs[kKontor].carts = 0;
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); placeFields(w, defs, {6, 1});
    const sim::BuildingHandle mill = place1(w, defs, kMill, {9, 1}, 1);
    const sim::BuildingHandle bakery = place1(w, defs, kBakery, {12, 1}, 1);
    for (i32 x = 4; x <= 13; ++x) placeRoad(w, defs, {x, 3}); // Strasse laengs unter Kontor, Farm, Muehle, Baeckerei
    REQUIRE(w.carts.size() == 2);
    const int mc = cartOf(w, mill), bc = cartOf(w, bakery);
    REQUIRE(mc >= 0);
    REQUIRE(bc >= 0);

    run(w, defs, 79);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::Idle);
    CHECK(w.buildings[mill].status == sim::WorkStatus::MissingInput);
    run(w, defs, 1); // 80
    CHECK(w.buildings[farm].outStock == 1);
    CHECK(w.buildings[farm].outReserved == 1);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
    CHECK(w.carts[static_cast<usize>(mc)].source == farm);
    CHECK(w.carts[static_cast<usize>(mc)].path.size() == 3);
    run(w, defs, 20); // 100
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToHome);
    CHECK(w.carts[static_cast<usize>(mc)].amount == 1);
    CHECK(w.buildings[farm].outStock == 0);
    CHECK(w.buildings[farm].outReserved == 0);
    run(w, defs, 20); // 120
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::Idle);
    CHECK(w.buildings[mill].inStock[0] == 1);
    run(w, defs, 40); // 160
    CHECK(w.buildings[mill].inStock[0] == 0);
    CHECK(w.buildings[mill].outStock == 1);
    CHECK(w.carts[static_cast<usize>(bc)].state == sim::CartState::ToSource);
    CHECK(w.carts[static_cast<usize>(bc)].source == mill);
    run(w, defs, 40); // 200
    CHECK(w.buildings[bakery].inStock[0] == 1);
    CHECK(w.buildings[mill].outStock == 0);
    run(w, defs, 60); // 260
    CHECK(w.buildings[bakery].outStock == 2);
    // Ohne Hub-Karren erreicht nichts das Insel-Lager
    CHECK(w.islands[0].city(1).stock[gGrain] == 0);
    CHECK(w.islands[0].city(1).stock[gFlour] == 0);
    CHECK(w.islands[0].city(1).stock[gFood] == 0);
}

TEST_CASE("logistics: fallback insel-lager, wenn kein produzent liefert") {
    // Muehle {9,1}, Kontor mit 5 Getreide im Lager, keine Farm. Pfad Muehle -> Kontor: (9,3)..(4,3) = 6 Tiles = 700
    // -> 35 Ticks je Richtung: Dispatch 1, laden 36 (2 Stueck), zu Hause 71 -> Intake 72, Mehl bei 111.
    auto defs = makeTestDefs();
    defs[kKontor].carts = 0;
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.islands[0].city(1).stock[gGrain] = 5;
    const sim::BuildingHandle mill = place1(w, defs, kMill, {9, 1}, 1);
    for (i32 x = 4; x <= 10; ++x) placeRoad(w, defs, {x, 3});
    const int mc = cartOf(w, mill);
    REQUIRE(mc >= 0);
    run(w, defs, 1);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
    CHECK(w.carts[static_cast<usize>(mc)].fromStock);
    CHECK(w.carts[static_cast<usize>(mc)].source == 1);
    CHECK(w.carts[static_cast<usize>(mc)].path.size() == 6);
    run(w, defs, 35); // 36
    CHECK(w.carts[static_cast<usize>(mc)].amount == 2);
    CHECK(w.islands[0].city(1).stock[gGrain] == 3);
    run(w, defs, 35); // 71
    CHECK(w.buildings[mill].inStock[0] == 2);
    run(w, defs, 40); // 111
    CHECK(w.buildings[mill].outStock == 1);
    CHECK(w.buildings[mill].inStock[0] == 1);
    CHECK(w.islands[0].city(1).stock[gGrain] == 1); // zweite Fahrt (Dispatch 72) hat bei 107 wieder 2 geladen
}

TEST_CASE("production: nicht verbunden produziert nichts, markthaus bindet an") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12); // Insel A: x 0..19
    w.at(18, 8).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {17, 4}, 1); // Abstand 14 > 12
    placeRoad(w, defs, {17, 6}); placeRoad(w, defs, {16, 6}); placeRoad(w, defs, {16, 7}); // Strasse zum spaeteren Markthaus
    // ... und weiter zum Kontor: ein Markthaus zaehlt nur mit Strassenverbindung zum Kontor
    for (i32 y = 3; y <= 6; ++y) placeRoad(w, defs, {4, y});
    for (i32 x = 5; x <= 15; ++x) placeRoad(w, defs, {x, 6});
    CHECK(sim::footprintDistance({1, 1}, {3, 3}, {17, 4}, {2, 2}) == 14);
    CHECK_FALSE(sim::isConnected(w, defs, w.buildings[wc]));
    run(w, defs, 120);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);

    const sim::BuildingHandle mh = place1(w, defs, kMarkthaus, {14, 7}, 1); // Abstand 2 <= 10
    CHECK(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 100); // Markthaus gibt keine Kapazitaet
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc].outStock == 1);
    // Nur der Markthaus-Karren kann abholen (Kontor-Radius reicht nicht): Pfad (15,6),(16,6),(17,6) = 20 Ticks je Richtung
    const int mc = cartOf(w, mh);
    REQUIRE(mc >= 0);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
    run(w, defs, 40);
    CHECK(w.islands[0].city(1).stock[gWood] == 1);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::Idle);

    REQUIRE(sim::demolish(w, defs, mh));
    CHECK(cartOf(w, mh) == -1); // Karren des Markthauses sind weg
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.islands[0].city(1).stock[gWood] == 1); // kein Recompute noetig: Anbindung wird pro Tick berechnet
}

TEST_CASE("production: lager voll stoppt und ueberschreitet die kapazitaet nie") {
    auto defs = makeTestDefs();
    defs[kKontor].storage = 2;
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    // Lager 2 ist bei 140 voll (Holz 60 -> 80, 120 -> 140); danach holt kein Karren mehr ab, der Puffer (4) fuellt sich
    // bei 180/240/300/360, bei 420 ist er voll -> StorageFull
    for (int t = 1; t <= 480; ++t) {
        sim::step(w, defs, sim::kNoCommands);
        REQUIRE(w.islands[0].city(1).stock[gWood] <= 2);
        REQUIRE(w.buildings[wc].outStock <= 4);
        if (t >= 420) REQUIRE(w.buildings[wc].status == sim::WorkStatus::StorageFull);
        else if (t >= 140) REQUIRE(w.buildings[wc].status == sim::WorkStatus::Working);
    }
    CHECK(w.islands[0].city(1).stock[gWood] == 2);
    CHECK(w.buildings[wc].outStock == 4);
    CHECK(w.buildings[wc].progress == 60 * sim::kProgressScale);
    for (const sim::Cart& c : w.carts) CHECK(c.state == sim::CartState::Idle);
    CHECK(sim::worldHash(w) != 0);
}

TEST_CASE("scenario: buildSettlement liefert gueltige, nicht ueberlappende commands") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")),
                                  static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    const std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);

    int wanted = 0, placedCmds = 0;
    for (const sim::ScenarioItem& it : sc.items) wanted += it.count;
    for (const sim::Command& c : cmds)
        if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && !bd[p->def].road) ++placedCmds;
    CHECK(placedCmds >= wanted / 2); // Platz um das Kontor ist begrenzt, aber der Grossteil muss passen
    CHECK(placedCmds <= wanted);

    const usize before = w.buildings.size();
    sim::step(w, bd, cmds);
    usize alive = 0;
    for (usize i = 1; i < w.buildings.size(); ++i)
        if (w.buildings[i].alive && !bd[w.buildings[i].def].road) ++alive;
    // Kontor + Pier + alle Nicht-Strassen-Commands wurden gesetzt (keine Ueberlappung/Ablehnung)
    CHECK(alive == before - 1 + static_cast<usize>(placedCmds));
}

TEST_CASE("production: deterministisch auf echter karte, 6000 ticks headless < 1 s") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World base;
    sim::generateWorld(base, defs.mapgen());
    REQUIRE(sim::placeStartKontor(base, bd, static_cast<u16>(defs.buildingIndex("kontor")),
                                  static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(base, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    const std::vector<sim::Command> cmds = sim::buildSettlement(base, bd, sc);

    sim::World a = base, b = base;
    sim::step(a, bd, cmds);
    sim::step(b, bd, cmds);
    run(a, bd, 599);
    run(b, bd, 599);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(a.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("food"))] > 30); // Fischer + Startlager 30

    // Nur die Tick-Schleife messen (ohne Defs/Mapgen/Szenario)
    sim::World t = base;
    sim::step(t, bd, cmds);
    const auto t0 = std::chrono::steady_clock::now();
    run(t, bd, 6000 - 1);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    CHECK_MESSAGE(sec < 1.0 * kTimeBudgetScale, "6000 Ticks dauerten ", sec, " s");
    CHECK(t.tick == 6000);
}

// ---------------------------------------------------------------------------------------------------
// M4-Nachschliff: Strassenpflicht, Effizienz, Einheiten-Tiefe
// ---------------------------------------------------------------------------------------------------

TEST_CASE("roads: reach markiert nur hub-verbundene strassen, pfad findet den naechsten hub") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    // Strasse vom Kontor (rechts von (3,3)) nach Osten bis x=9, und eine isolierte Strasse bei (12,8)
    for (i32 x = 4; x <= 9; ++x) placeRoad(w, defs, {x, 3});
    placeRoad(w, defs, {12, 8});

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    REQUIRE(rs.reach.size() == w.tiles.size());
    auto reachAt = [&](i32 x, i32 y) { return rs.reach[static_cast<usize>(y) * w.size.x + x]; };
    CHECK(reachAt(4, 3) == 1);
    CHECK(reachAt(9, 3) == 1);
    CHECK(reachAt(12, 8) == 0); // nicht verbunden
    CHECK(reachAt(5, 5) == 0);  // keine Strasse

    // Holzfaeller bei (8,4): Tile (8,3) grenzt an -> Zugang; bei (12,9): nur die isolierte Strasse -> kein Zugang
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, kP1, {8, 4}, {2, 2}));
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, kP1, {12, 9}, {2, 2}));
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 2, kP1, {8, 4}, {2, 2})); // andere Insel

    std::vector<IVec2> path;
    sim::BuildingHandle hub = 0;
    REQUIRE(sim::roadPathToHub(w, defs, {8, 4}, {2, 2}, 1, kP1, rs, path, &hub));
    CHECK(hub == 1);
    REQUIRE(path.size() == 5); // (8,3) -> (4,3)
    CHECK(path.front() == IVec2{8, 3});
    CHECK(path.back() == IVec2{4, 3});
    CHECK_FALSE(sim::roadPathToHub(w, defs, {12, 9}, {2, 2}, 1, kP1, rs, path, &hub));
}

TEST_CASE("production: ohne strasse keine lieferung, strasse legen und abreissen") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    run(w, defs, 120);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);
    CHECK(w.buildings[wc].progress == 0);

    REQUIRE(placeRoad(w, defs, {4, 3}));
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc].outStock == 1);
    run(w, defs, 20); // Kontor-Karren: 10 Ticks hin, 10 zurueck
    CHECK(w.islands[0].city(1).stock[gWood] == 1);

    REQUIRE(sim::removeRoad(w, {4, 3}));
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    CHECK(w.islands[0].city(1).stock[gWood] == 1);

    // Strasse, die nicht bis zum Kontor reicht, zaehlt nicht
    placeRoad(w, defs, {6, 4}); // grenzt an den Holzfaeller (5,4), aber nicht an den Kontor
    run(w, defs, 10);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    placeRoad(w, defs, {4, 3});
    placeRoad(w, defs, {6, 3}); placeRoad(w, defs, {5, 3});
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
}

TEST_CASE("production: effizienz skaliert den ausstoss") {
    auto defs = makeTestDefs();
    defs[kWoodcutter].resource.tiles = 2; // 2 Waldtiles = 100 %
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest; // genau ein Tile im Radius -> 50 %
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    CHECK(w.buildings[wc].efficiency == 50);
    run(w, defs, 119);
    CHECK(w.buildings[wc].outStock == 0);
    CHECK(w.buildings[wc].progress == 119 * 50);
    run(w, defs, 1); // Tick 120: 6000 erreicht
    CHECK(w.buildings[wc].outStock == 1);
    CHECK(w.buildings[wc].progress == 0);
    run(w, defs, 120); // 240: zweite Einheit im Puffer, erste laengst im Lager (140)
    CHECK(w.islands[0].city(1).stock[gWood] == 1);
    CHECK(w.buildings[wc].outStock == 1);

    // Drei Waldtiles -> 100 % (geclampt); kein Wald -> 0 % und NoResource
    sim::World w3 = makeFlatWorld(40, 12);
    w3.at(5, 8).terrain = w3.at(6, 8).terrain = w3.at(7, 8).terrain = sim::Terrain::Forest;
    place1(w3, defs, kKontor, {1, 1}, 1);
    CHECK(w3.buildings[place1(w3, defs, kWoodcutter, {4, 4}, 1)].efficiency == 100);
    sim::World w0 = makeFlatWorld(40, 12);
    place1(w0, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc0 = place1(w0, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w0, defs, {4, 3});
    CHECK(w0.buildings[wc0].efficiency == 0);
    run(w0, defs, 120);
    CHECK(w0.buildings[wc0].status == sim::WorkStatus::NoResource);
    CHECK(w0.islands[0].city(1).stock[gWood] == 0);
    // Vorschau-Helfer liefert dasselbe wie das gesetzte Gebaeude — fuer den Betrieb selbst gefragt, sonst
    // gilt der Holzfaeller, der dort schon steht, als aelterer Anspruchsteller (Devlog 031).
    CHECK(sim::resourceEfficiencyOf(w, defs, wc) == 50);
    // Und genau das ist die neue Regel: ein *Neubau* daneben bekommt nichts mehr, das Tile ist weg.
    CHECK(sim::resourceEfficiency(w, defs, kWoodcutter, {4, 4}, kP1) == 0);
}

TEST_CASE("buildings: felder nur im radius des hofs, effizienz folgt den feldern pro tick") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    CHECK(canPlace1(w, defs, kField, {6, 0}) == sim::PlaceError::NoResourceOwner); // kein Hof
    const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); // 6..7 x 1..2, Radius 3 -> x 3..10, y 0..5
    placeRoad(w, defs, {4, 3}); placeRoad(w, defs, {5, 3}); placeRoad(w, defs, {6, 3});
    CHECK(canPlace1(w, defs, kField, {6, 0}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kField, {10, 5}) == sim::PlaceError::None);           // Abstand 3
    CHECK(canPlace1(w, defs, kField, {11, 1}) == sim::PlaceError::NoResourceOwner); // Abstand 4
    CHECK(w.buildings[farm].efficiency == 0);
    run(w, defs, 1);
    CHECK(w.buildings[farm].status == sim::WorkStatus::NoResource);

    const sim::Command one[1] = {sim::PlaceBuilding{kField, {6, 0}}};
    sim::step(w, defs, one);
    CHECK(w.buildings[farm].efficiency == 50); // 1/2 Felder, im selben Tick neu berechnet
    CHECK(w.buildings[farm].status == sim::WorkStatus::Working);
    const sim::Command two[1] = {sim::PlaceBuilding{kField, {7, 0}}};
    sim::step(w, defs, two);
    CHECK(w.buildings[farm].efficiency == 100);
    CHECK(sim::countResourceTiles(w, defs, {6, 1}, {2, 2}, defs[kFarm].resource, kP1) == 2);
    const sim::Building* field = w.buildingAt(6, 0);
    REQUIRE(field != nullptr);
    CHECK(field->status == sim::WorkStatus::None);
    const sim::Command gone[1] = {sim::Demolish{{6, 0}}};
    sim::step(w, defs, gone);
    CHECK(w.buildings[farm].efficiency == 50);
    // Feld ausserhalb per Command wird abgelehnt
    const sim::Command outside[1] = {sim::PlaceBuilding{kField, {11, 1}}};
    sim::step(w, defs, outside);
    CHECK(w.buildingAt(11, 1) == nullptr);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::NoResourceOwner)) == "kein passender Betrieb im Radius");
}

TEST_CASE("commands: wald pflanzen nur auf gras im holzfaeller-radius, effizienz steigt") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1); // 4..5 x 4..5, Radius 3
    placeRoad(w, defs, {4, 3});
    CHECK(w.buildings[wc].efficiency == 0);
    CHECK(sim::canPlantForest(w, defs, {5, 8}, kP1) == sim::PlaceError::None);            // Abstand 3
    CHECK(sim::canPlantForest(w, defs, {5, 9}, kP1) == sim::PlaceError::NoResourceOwner);  // Abstand 4
    CHECK(sim::canPlantForest(w, defs, {4, 3}, kP1) == sim::PlaceError::Occupied);         // Strasse
    CHECK(sim::canPlantForest(w, defs, {4, 4}, kP1) == sim::PlaceError::Occupied);         // Holzfaeller selbst
    CHECK(sim::canPlantForest(w, defs, {-1, 0}, kP1) == sim::PlaceError::OutOfBounds);

    const u64 th = sim::terrainHash(w);
    const sim::Command cmds[2] = {sim::PlantForest{{5, 8}}, sim::PlantForest{{5, 9}}};
    sim::step(w, defs, cmds);
    CHECK(w.at(5, 8).terrain == sim::Terrain::Forest);
    CHECK(w.at(5, 9).terrain == sim::Terrain::Grass); // abgelehnt
    CHECK(sim::terrainHash(w) != th);
    CHECK(w.buildings[wc].efficiency == 100); // tiles = 1
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(sim::canPlantForest(w, defs, {5, 8}, kP1) == sim::PlaceError::BadTerrain); // schon Wald
    run(w, defs, 59);
    CHECK(w.buildings[wc].outStock == 1);
}

TEST_CASE("scenario: demo-siedlung ist komplett per strasse angebunden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")),
                                  static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    sim::step(w, bd, sim::buildSettlement(w, bd, sc));
    int producers = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || !bd[b.def].production.active()) continue;
        ++producers;
        CHECK(b.status != sim::WorkStatus::NoRoad);
        CHECK(b.status != sim::WorkStatus::NotConnected);
    }
    CHECK(producers >= 5);

    // Ohne Strassen: alle Produzenten melden "Keine Strasse"
    sim::World w2;
    sim::generateWorld(w2, defs.mapgen());
    sim::placeStartKontor(w2, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1);
    sim::giveStartStock(w2, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sc.roads = false;
    sim::step(w2, bd, sim::buildSettlement(w2, bd, sc));
    for (usize i = 1; i < w2.buildings.size(); ++i)
        if (w2.buildings[i].alive && bd[w2.buildings[i].def].production.active())
            CHECK(w2.buildings[i].status == sim::WorkStatus::NoRoad);
}

TEST_CASE("iso: entityDepth liegt zwischen den nachbar-streifen") {
    // Einheit im Tile (5,5): Tiefe in [10.25, 10.75]
    CHECK(gfx::entityDepth({5.f, 5.f}) == doctest::Approx(10.25f));
    CHECK(gfx::entityDepth({5.999f, 5.999f}) == doctest::Approx(10.75f).epsilon(0.01));
    CHECK(gfx::entityDepth({5.5f, 5.5f}) == doctest::Approx(10.5f));
    // 1x1-Streifen eines Gebaeudes bei (6,5) (Summe 11) hat Tiefe 11.5 -> immer nach der Einheit;
    // bei (4,5) (Summe 9) Tiefe 9.5 -> immer davor; seitlich (6,4) (Summe 10) Tiefe 10.5 -> hinter der
    // Einheit, sobald diese in der vorderen Tile-Haelfte steht
    CHECK(gfx::footprintStripDepth({6, 5}, {1, 1}, 0) > gfx::entityDepth({5.999f, 5.999f}));
    CHECK(gfx::footprintStripDepth({4, 5}, {1, 1}, 0) < gfx::entityDepth({5.f, 5.f}));
    CHECK(gfx::footprintStripDepth({6, 4}, {1, 1}, 0) < gfx::entityDepth({5.75f, 5.75f}));
    CHECK(gfx::footprintStripDepth({6, 4}, {1, 1}, 0) > gfx::entityDepth({5.25f, 5.25f}));
    // Einheit *auf* dem Gebaeude-Tile: exakter Gleichstand (beide s + 0.5). Das ist der Normalfall
    // "Schiff am Anleger" — der Anleger ist 1x1 auf Wasser und blockiert die Navigation nicht, das Schiff
    // haelt auf der Tile-Mitte (tileCenterQ, s.u.). Der Gleichstand gehoert dem Schiff: SpriteBatch::upload
    // sortiert stabil und ships_.draw fuellt den Batch nach prepareBuildings. Genau deshalb prueft der
    // Klickpfad (game_hud.cpp) shipDepth >= buildingDepth und nicht >.
    CHECK(gfx::entityDepth({5.5f, 5.5f}) == doctest::Approx(gfx::footprintStripDepth({5, 5}, {1, 1}, 0)));
    // Die Praemisse dazu: ein angedocktes Schiff steht exakt auf der Tile-Mitte, der Gleichstand ist also
    // deterministisch und nicht dem Zufall der Sub-Tile-Position geschuldet.
    const IVec2 q = sim::tileCenterQ({5, 5});
    CHECK(static_cast<f32>(q.x) / sim::kPosScale == doctest::Approx(5.5f));
    CHECK(static_cast<f32>(q.y) / sim::kPosScale == doctest::Approx(5.5f));
    // Boden-Layer liegt vor allem
    CHECK(gfx::kGroundDepth < gfx::entityDepth({0.f, 0.f}));
    CHECK(gfx::kRoadDepth < gfx::tileDepth({0, 0}));
    // Radius-Overlay liegt auf dem Boden: nach Strassen, vor dem Terrain-Tile gleicher Summe und allen Streifen
    CHECK(gfx::overlayDepth({5, 5}) > gfx::kRoadDepth);
    CHECK(gfx::overlayDepth({5, 5}) < gfx::tileDepth({5, 5}));
    CHECK(gfx::overlayDepth({5, 5}) < gfx::footprintStripDepth({5, 5}, {1, 1}, 0)); // Footprint-Tile unter dem Gebaeude
    CHECK(gfx::overlayDepth({6, 5}) > gfx::footprintStripDepth({5, 5}, {1, 1}, 0)); // vorderer Nachbar: ueberlappt am Bildschirm nicht
}

TEST_CASE("drehung: gespiegelte streifen lesen die quelle rueckwaerts und decken das rechteck luecken los") {
    // 3x2-Werft bei Scale 1.25: 160 * 1.25 = 200 px, 5 Streifen a 40 px. Gespiegelt liest Ziel-Streifen k den
    // Quell-Streifen n-1-k und landet bei w - px1 — die Streifen pflastern das Rechteck weiterhin ohne Luecke.
    for (const bool mirror : {false, true}) {
        const u32 w = 200;
        const int n = 5;
        std::vector<int> covered(w, 0);
        for (int k = 0; k < n; ++k) {
            const gfx::StripSpan s = gfx::footprintStripSpan(w, n, k, mirror);
            CHECK(s.px1 - s.px0 == 40u);
            const u32 dst = gfx::footprintStripDst(w, s, mirror);
            CHECK(dst == static_cast<u32>(k) * 40u); // Ziel laeuft immer von links nach rechts
            CHECK(s.px0 == (mirror ? static_cast<u32>(n - 1 - k) * 40u : static_cast<u32>(k) * 40u));
            for (u32 x = dst; x < dst + (s.px1 - s.px0); ++x) covered[x]++;
        }
        for (const int c : covered) CHECK(c == 1);
    }
    // Restbreite (w nicht durch n teilbar) haengt am letzten *Quell*-Streifen, gespiegelt also am ersten Ziel-Streifen
    const gfx::StripSpan last = gfx::footprintStripSpan(203, 5, 4, false);
    CHECK(last.px1 == 203u);
    const gfx::StripSpan firstMirrored = gfx::footprintStripSpan(203, 5, 0, true);
    CHECK(firstMirrored.px0 == 160u);
    CHECK(firstMirrored.px1 == 203u);
    CHECK(gfx::footprintStripDst(203, firstMirrored, true) == 0u);
    // sliceX + u-Tausch: der gespiegelte Streifen zeigt denselben Atlas-Ausschnitt, nur mit u0 > u1
    gfx::SpriteRegion r;
    r.x = 100; r.y = 0; r.w = 200; r.h = 100;
    r.u0 = 0.25f; r.u1 = 0.75f; r.v0 = 0.f; r.v1 = 1.f;
    gfx::SpriteRegion a = gfx::sliceX(r, 160, 200);
    gfx::SpriteRegion b = a;
    std::swap(b.u0, b.u1);
    CHECK(a.u0 == doctest::Approx(0.25f + 0.5f * 0.8f));
    CHECK(a.u1 == doctest::Approx(0.75f));
    CHECK(b.u0 == a.u1);
    CHECK(b.u1 == a.u0);
    // Der transponierte Footprint hat denselben Streifen-Anker: linker Rand = Anker - fp.x*32, Breite (w+h)*32 bleibt
    const gfx::ViewRot vr{1, {20, 20}};
    const gfx::ViewRot::Rect2 v = vr.toViewRect({4, 6}, {3, 2});
    CHECK(gfx::footprintStrips(v.fp) == gfx::footprintStrips({3, 2}));
    CHECK(gfx::footprintAnchor(v.origin, v.fp).x - gfx::footprintLeft(v.origin, v.fp) == 2 * 32); // Ecke bei h*32 = 64
}

// ---------------------------------------------------------------------------------------------------
// Picking: der Treffertest muss exakt umkehren, was drawFootprint zeichnet (Devlog 038)
// ---------------------------------------------------------------------------------------------------

TEST_CASE("picking: footprintStripAt kehrt die Streifenabbildung exakt um") {
    // Gegenprobe zur Vorwaertsabbildung: erst hinschreiben, welcher Ziel-Pixel zu welchem Streifen und
    // welchem Quell-Pixel gehoert, dann pruefen, dass footprintStripAt genau das zurueckliefert.
    for (const bool mirror : {false, true}) {
        for (int n = 1; n <= 8; ++n) {
            const auto un = static_cast<u32>(n);
            for (const u32 w : {un * 40u, un * 40u + 3u, un * 16u}) { // teilbar, Restbreite, kleinste Zoomstufe
                std::vector<int> owner(w, -1);
                std::vector<u32> srcPx(w, 0u);
                for (int k = 0; k < n; ++k) {
                    const gfx::StripSpan sp = gfx::footprintStripSpan(w, n, k, mirror);
                    const u32 dst = gfx::footprintStripDst(w, sp, mirror);
                    for (u32 i = 0; i < sp.px1 - sp.px0; ++i) {
                        owner[dst + i] = k;
                        srcPx[dst + i] = mirror ? sp.px1 - 1 - i : sp.px0 + i; // gespiegelt liest der Streifen rueckwaerts
                    }
                }
                for (u32 dx = 0; dx < w; ++dx) {
                    const gfx::StripHit h = gfx::footprintStripAt(w, n, dx, mirror);
                    CHECK(h.strip == owner[dx]);
                    CHECK(h.px == srcPx[dx]);
                }
            }
        }
    }
    // Restbreite gespiegelt: sie haengt am letzten *Quell*-Streifen, also am ersten *Ziel*-Streifen — dort ist
    // Ziel 0 um rem breiter und alle folgenden Ziel-Offsets sind um rem verschoben. Der teilbare Fall oben
    // wuerde eine Regression hier nicht sehen.
    const u32 w = 203, stripPx = 40, rem = 3;
    CHECK(gfx::footprintStripDst(w, gfx::footprintStripSpan(w, 5, 0, true), true) == 0u);
    for (int k = 1; k < 5; ++k)
        CHECK(gfx::footprintStripDst(w, gfx::footprintStripSpan(w, 5, k, true), true) == static_cast<u32>(k) * stripPx + rem);
    CHECK(gfx::footprintStripAt(w, 5, 42, true).strip == 0);   // letzter Pixel des breiten ersten Ziel-Streifens
    CHECK(gfx::footprintStripAt(w, 5, 43, true).strip == 1);
}

TEST_CASE("picking: footprintHitTest trifft den Streifen, den drawFootprint zeichnet") {
    gfx::Camera cam;
    cam.zoomLevel = 2; // Scale 1.0
    cam.dpiScale = 1.f;
    const Vec2 org{500.f, 300.f};
    const IVec2 origin{7, 3}, fp{3, 2}; // Werft: viewBox 160x112 bei Scale 1.0
    const int n = gfx::footprintStrips(fp);
    gfx::SpriteRegion r;
    r.w = 160;
    r.h = 112;
    r.u0 = 0.f;
    r.v0 = 0.f;
    r.u1 = 1.f;
    r.v1 = 1.f;
    const Rect rc = gfx::footprintScreenRect(r, cam, org, origin, fp);
    const f32 x0 = std::round(rc.x), y0 = std::round(rc.y);
    for (const bool mirror : {false, true}) {
        for (int k = 0; k < n; ++k) {
            const gfx::StripSpan sp = gfx::footprintStripSpan(r.w, n, k, mirror);
            const u32 dst = gfx::footprintStripDst(r.w, sp, mirror);
            const gfx::FootprintHit h = gfx::footprintHitTest(r, cam, org, origin, fp, mirror,
                                                              {x0 + static_cast<f32>(dst) + 0.5f, y0 + 10.5f});
            CHECK(h.hit);
            CHECK(h.strip == k); // dieselbe Tiefe, mit der der Renderer diesen Streifen sortiert
            CHECK(h.depth == doctest::Approx(gfx::footprintStripDepth(origin, fp, k)));
            CHECK(h.sy == 10u); // y ist 1:1, nie gespiegelt
            CHECK(h.sx >= sp.px0);
            CHECK(h.sx < sp.px1);
        }
        // Ecken: das gerundete Rechteck gehoert dazu, ein Pixel daneben nicht mehr
        CHECK(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0, y0}).hit);
        CHECK(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0 + 159.f, y0 + 111.f}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0 - 1.f, y0}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0 + 160.f, y0}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0, y0 - 1.f}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0, y0 + 112.f}).hit);
    }
}

TEST_CASE("picking: inflate zieht Rand und UV nach allen Seiten mit") {
    gfx::SpriteRegion r;
    r.x = 10;
    r.y = 20;
    r.w = 100;
    r.h = 50;
    const f32 inv = 1.f / 4096.f;
    r.u0 = 10 * inv;
    r.v0 = 20 * inv;
    r.u1 = 110 * inv;
    r.v1 = 70 * inv;
    const gfx::SpriteRegion big = gfx::inflate(r, gfx::kOutlineRadius);
    const auto t = gfx::kOutlineRadius;
    CHECK(big.x == r.x - t);
    CHECK(big.y == r.y - t);
    CHECK(big.w == r.w + 2 * t);
    CHECK(big.h == r.h + 2 * t);
    CHECK(big.u0 == doctest::Approx(static_cast<f32>(10 - t) * inv)); // UV bleibt auf Texelkanten -> Taps auf Texelmitten
    CHECK(big.u1 == doctest::Approx(static_cast<f32>(110 + t) * inv));
    CHECK(big.v0 == doctest::Approx(static_cast<f32>(20 - t) * inv));
    CHECK(big.v1 == doctest::Approx(static_cast<f32>(70 + t) * inv));
    // Zu nah am Seitenrand (Minimap-Atlas hat Padding 0): unveraendert statt Underflow
    gfx::SpriteRegion tight = r;
    tight.x = 1;
    CHECK(gfx::inflate(tight, gfx::kOutlineRadius).x == 1u);
}

// ---------------------------------------------------------------------------------------------------
// Bauradius: Kontor/Markthaus bestimmen, wo gebaut werden darf
// ---------------------------------------------------------------------------------------------------

TEST_CASE("buildings: bauradius von kontor und markthaus, erweiterung nur per markthaus") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(60, 12); // Insel A: x 0..29, Insel B: x 30..59
    for (i32 x = 0; x < 30; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; } // Kueste bei y=1

    // Ohne Hub ist nichts baubar — Kontor und Anleger (buildable=false) sind ausgenommen
    CHECK(canPlace1(w, defs, kHouse, {2, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kRoad, {2, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kMarkthaus, {2, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kKontor, {1, 1}, true) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kPier, {1, 0}, true) == sim::PlaceError::None);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::OutOfReach)) == "außerhalb des Bauradius");

    // reachRect: Chebyshev-Rechteck um den Footprint
    const IRect rr = sim::reachRect({1, 1}, {3, 3}, 12);
    CHECK(rr.x == -11); CHECK(rr.y == -11); CHECK(rr.w == 27); CHECK(rr.h == 27);
    CHECK(rr.right() == 16); CHECK(rr.bottom() == 16);

    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1); // Footprint x 1..3
    CHECK(sim::inHubReach(w, defs, 1, kP1, {15, 2}, {2, 2}));
    CHECK_FALSE(sim::inHubReach(w, defs, 1, kP1, {16, 2}, {2, 2}));
    CHECK_FALSE(sim::inHubReach(w, defs, 2, kP1, {15, 2}, {2, 2})); // andere Insel
    CHECK(canPlace1(w, defs, kHouse, {15, 2}) == sim::PlaceError::None);       // Abstand 12
    CHECK(canPlace1(w, defs, kHouse, {16, 2}) == sim::PlaceError::OutOfReach); // Abstand 13
    CHECK(canPlace1(w, defs, kRoad, {15, 2}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kRoad, {16, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kHouse, {32, 2}) == sim::PlaceError::OutOfReach); // Insel B ohne Hub

    // Markthaus muss selbst im Radius stehen und per Strasse am Kontor haengen, dann erweitert es den Bauradius
    for (i32 x = 4; x <= 14; ++x) placeRoad(w, defs, {x, 2}); // (4,2) neben dem Kontor ... (14,5) neben dem Markthaus
    for (i32 y = 3; y <= 5; ++y) placeRoad(w, defs, {14, y});
    CHECK(canPlace1(w, defs, kMarkthaus, {16, 5}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kMarkthaus, {15, 5}) == sim::PlaceError::None);
    const sim::BuildingHandle mh = place1(w, defs, kMarkthaus, {15, 5}, 1); // Footprint x 15..16, y 5..6
    REQUIRE(mh != 0);
    CHECK(canPlace1(w, defs, kHouse, {16, 2}) == sim::PlaceError::None);       // nur im Markthaus-Radius
    CHECK(canPlace1(w, defs, kHouse, {26, 5}) == sim::PlaceError::None);       // Abstand 10 zum Markthaus
    CHECK(canPlace1(w, defs, kHouse, {27, 5}) == sim::PlaceError::OutOfReach); // Abstand 11

    // Commands: ausserhalb wird abgelehnt (Welt wie ein Leerlauf-Tick), innerhalb gesetzt
    sim::World idle = w;
    const sim::Command rejected[1] = {sim::PlaceBuilding{kHouse, {27, 5}}};
    sim::step(w, defs, rejected);
    sim::step(idle, defs, sim::kNoCommands);
    CHECK(w.buildingAt(27, 5) == nullptr);
    CHECK(sim::worldHash(w) == sim::worldHash(idle));
    const sim::Command accepted[1] = {sim::PlaceBuilding{kFarm, {16, 2}}};
    sim::step(w, defs, accepted);
    const sim::Building* farm = w.buildingAt(16, 2);
    REQUIRE(farm != nullptr);
    CHECK(sim::isConnected(w, defs, *farm)); // Anbindung = derselbe Radius

    // Markthaus weg: Bauradius schrumpft, bestehende Gebaeude bleiben, Anbindung faellt weg
    REQUIRE(sim::demolish(w, defs, mh));
    CHECK(canPlace1(w, defs, kHouse, {26, 5}) == sim::PlaceError::OutOfReach);
    CHECK(w.buildingAt(16, 2) != nullptr);
    CHECK_FALSE(sim::isConnected(w, defs, *w.buildingAt(16, 2)));
    CHECK_FALSE(sim::inHubReach(w, defs, 1, kP1, {16, 2}, {2, 2}));
}

TEST_CASE("roads: markthaus zaehlt nur mit strassenverbindung zum kontor, kette ueber markthaeuser") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(60, 12); // Insel A: x 0..29
    w.at(20, 10).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle mh1 = place1(w, defs, kMarkthaus, {12, 5}, 1); // im Kontor-Radius (Abstand 9), ohne Strasse
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {20, 7}, 1);  // nur im Markthaus-Radius (7), Kontor 17
    // Strassennetz Markthaus <-> Holzfaeller, aber ohne Kontor-Anschluss
    placeRoad(w, defs, {14, 5}); placeRoad(w, defs, {14, 6});
    for (i32 x = 15; x <= 19; ++x) placeRoad(w, defs, {x, 6});
    placeRoad(w, defs, {19, 7});
    const usize road156 = static_cast<usize>(6) * w.size.x + 15;

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[1] == 1);
    CHECK(rs.hubActive[mh1] == 0);
    CHECK(rs.reach[road156] == 0); // Netz ohne Kontor ist nicht erreichbar
    CHECK_FALSE(sim::isConnected(w, defs, w.buildings[mh1]));
    CHECK_FALSE(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(canPlace1(w, defs, kHouse, {23, 5}) == sim::PlaceError::OutOfReach); // nur im Radius des inaktiven Markthauses
    run(w, defs, 120);
    CHECK(w.buildings[mh1].status == sim::WorkStatus::NoRoad);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);

    // Strasse Kontor -> Markthaus: (4,3) neben dem Kontor, (11,5) neben dem Markthaus
    placeRoad(w, defs, {4, 3}); placeRoad(w, defs, {4, 4}); placeRoad(w, defs, {4, 5});
    for (i32 x = 5; x <= 11; ++x) placeRoad(w, defs, {x, 5});
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[mh1] == 1);
    CHECK(rs.reach[road156] == 1); // ueber das Markthaus erreichbar
    CHECK(sim::isConnected(w, defs, w.buildings[mh1]));
    CHECK(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(canPlace1(w, defs, kHouse, {23, 5}) == sim::PlaceError::None);
    run(w, defs, 60);
    CHECK(w.buildings[mh1].status == sim::WorkStatus::None);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc].outStock + w.buildings[wc].outReserved >= 1); // Holz im Puffer, Markthaus-Karren unterwegs

    // Kette: zweites Markthaus haengt nur ueber das erste am Netz
    CHECK(canPlace1(w, defs, kHouse, {28, 7}) == sim::PlaceError::OutOfReach);
    const sim::BuildingHandle mh2 = place1(w, defs, kMarkthaus, {23, 7}, 1); // Abstand 10 zu mh1
    for (i32 x = 20; x <= 22; ++x) placeRoad(w, defs, {x, 6});             // am Holzfaeller vorbei ...
    placeRoad(w, defs, {22, 7});                                            // ... neben mh2 (23,7)
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[mh2] == 1);
    CHECK(canPlace1(w, defs, kHouse, {28, 7}) == sim::PlaceError::None);

    // Netz unterbrechen: alles hinter der Luecke faellt ab, Gebaeude bleiben stehen
    REQUIRE(sim::removeRoad(w, {4, 4}));
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[mh1] == 0);
    CHECK(rs.hubActive[mh2] == 0);
    CHECK(canPlace1(w, defs, kHouse, {28, 7}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kHouse, {23, 5}) == sim::PlaceError::OutOfReach);
    run(w, defs, 1);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.buildings[mh1].status == sim::WorkStatus::NoRoad);
    CHECK(w.buildings[mh2].status == sim::WorkStatus::NoRoad);
    CHECK(w.building(wc) != nullptr);
}

