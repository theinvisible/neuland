// Sim-Tests: test_terrain (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("roden: canClearForest nur auf wald im eigenen baugebiet; command setzt gras, aendert die hashes, holzfaeller verliert wald") {
    const auto defs = makeTestDefs();
    sim::World w = makeRodenWorld(defs);
    w.at(5, 8).terrain = sim::Terrain::Forest;  // eigenes Gebiet (Abstand 5 zum Kontor)
    w.at(18, 8).terrain = sim::Terrain::Forest; // Insel A, aber Abstand 15 > Radius 12: kein Hub
    w.at(32, 8).terrain = sim::Terrain::Forest; // Gebiet von P2
    CHECK(sim::canClearForest(w, defs, {5, 8}, kP1) == sim::PlaceError::None);
    CHECK(sim::canClearForest(w, defs, {5, 9}, kP1) == sim::PlaceError::BadTerrain);      // Gras
    CHECK(sim::canClearForest(w, defs, {18, 8}, kP1) == sim::PlaceError::OutOfReach);
    CHECK(sim::canClearForest(w, defs, {32, 8}, kP1) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canClearForest(w, defs, {32, 8}, 2) == sim::PlaceError::None);
    CHECK(sim::canClearForest(w, defs, {5, 8}, 2) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canClearForest(w, defs, {-1, 0}, kP1) == sim::PlaceError::OutOfBounds);
    CHECK(sim::canClearForest(w, defs, {1, 1}, kP1) == sim::PlaceError::BadTerrain);      // Kontor steht auf Gras
    // Ueberladung mit hubActive (Ghost/KI) liefert dasselbe
    {
        sim::Snapshot snap;
        sim::RoadScratch scratch;
        sim::publish(w, sim::SimDefs{defs, nullptr}, kP1, scratch, snap);
        CHECK(sim::canClearForest(w, defs, {5, 8}, kP1, snap.hubActive) == sim::PlaceError::None);
        CHECK(sim::canClearForest(w, defs, {18, 8}, kP1, snap.hubActive) == sim::PlaceError::OutOfReach);
        CHECK(sim::canClearForest(w, defs, {32, 8}, kP1, snap.hubActive) == sim::PlaceError::ForeignTerritory);
    }
    // Holzfaeller {4,4} (Radius 3) lebt von genau diesem Tile (tiles = 1)
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    run(w, defs, 1);
    CHECK(w.buildings[wc].efficiency == 100);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);

    const u64 th = sim::terrainHash(w), wh = sim::worldHash(w);
    const sim::Command cmds[3] = {sim::ClearForest{{5, 8}}, sim::ClearForest{{18, 8}}, sim::ClearForest{{5, 9}}};
    sim::step(w, defs, cmds); // Partei 1
    CHECK(w.at(5, 8).terrain == sim::Terrain::Grass);
    CHECK(w.at(18, 8).terrain == sim::Terrain::Forest); // abgelehnt: kein Hub
    CHECK(w.at(5, 9).terrain == sim::Terrain::Grass);   // war schon Gras, abgelehnt ohne Wirkung
    CHECK(sim::terrainHash(w) != th);
    CHECK(sim::worldHash(w) != wh);
    CHECK(w.buildings[wc].efficiency == 0);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoResource);
    // Fremder Absender: P1 rodet nicht im Gebiet von P2, P2 selbst schon; Rodung kostet nichts
    const i64 m1 = w.player(1).money, m2 = w.player(2).money;
    const sim::PlayerCommand pcs[2] = {sim::PlayerCommand{1, sim::ClearForest{{32, 8}}}, sim::PlayerCommand{2, sim::ClearForest{{5, 8}}}};
    sim::step(w, defs, pcs);
    CHECK(w.at(32, 8).terrain == sim::Terrain::Forest);
    const sim::PlayerCommand own[1] = {sim::PlayerCommand{2, sim::ClearForest{{32, 8}}}};
    sim::step(w, defs, own);
    CHECK(w.at(32, 8).terrain == sim::Terrain::Grass);
    CHECK(w.player(1).money == m1);
    CHECK(w.player(2).money == m2);
    // Gepflanzt werden kann dort wieder — Rodung und Pflanzen sind Umkehrungen
    CHECK(sim::canPlantForest(w, defs, {5, 8}, kP1) == sim::PlaceError::None);
}

TEST_CASE("roden: bauen auf wald — haus, strasse und feld roden ihren footprint; berg und fremder wald bleiben gesperrt") {
    const auto defs = makeTestDefs();
    sim::World w = makeRodenWorld(defs);
    for (i32 y = 6; y <= 7; ++y)
        for (i32 x = 6; x <= 7; ++x) w.at(x, y).terrain = sim::Terrain::Forest; // Haus 2x2
    w.at(10, 6).terrain = sim::Terrain::Forest;     // Strasse
    w.at(12, 6).terrain = sim::Terrain::Mountain;   // Berg
    w.at(33, 6).terrain = sim::Terrain::Forest;     // Gebiet von P2
    CHECK(sim::canPlace(w, defs, kHouse, {6, 6}, kP1) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kRoad, {10, 6}, kP1) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kHouse, {12, 6}, kP1) == sim::PlaceError::BadTerrain);
    CHECK(sim::canPlace(w, defs, kHouse, {33, 6}, kP1) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canPlace(w, defs, kHouse, {33, 6}, 2) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kPier, {6, 6}, kP1, true) == sim::PlaceError::BadTerrain); // reine Wasser-Def rodet nicht

    const u64 th = sim::terrainHash(w);
    const sim::Command cmds[2] = {sim::PlaceBuilding{kHouse, {6, 6}}, sim::PlaceBuilding{kRoad, {10, 6}}};
    sim::step(w, defs, cmds);
    REQUIRE(w.buildingAt(6, 6) != nullptr);
    for (i32 y = 6; y <= 7; ++y)
        for (i32 x = 6; x <= 7; ++x) CHECK(w.at(x, y).terrain == sim::Terrain::Grass);
    CHECK(w.at(10, 6).roadOwner == kP1);
    CHECK(w.at(10, 6).terrain == sim::Terrain::Grass);
    CHECK(w.at(12, 6).terrain == sim::Terrain::Mountain);
    CHECK(sim::terrainHash(w) != th);

    // Feld auf Wald im Radius des eigenen Hofs
    const sim::BuildingHandle farm = place1(w, defs, kFarm, {3, 10}, 1); // 3..4 x 10..11, Radius 3
    REQUIRE(farm != 0);
    w.at(6, 12).terrain = sim::Terrain::Forest;
    CHECK(sim::canPlace(w, defs, kField, {6, 12}, kP1) == sim::PlaceError::None);
    const sim::Command field[1] = {sim::PlaceBuilding{kField, {6, 12}}};
    sim::step(w, defs, field);
    REQUIRE(w.buildingAt(6, 12) != nullptr);
    CHECK(w.at(6, 12).terrain == sim::Terrain::Grass);

    // Holzfaeller auf Wald: der Footprint zaehlte nie zur Ressource — Effizienz haengt nur am Wald ringsum
    for (i32 y = 12; y <= 13; ++y)
        for (i32 x = 8; x <= 9; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    w.at(8, 15).terrain = sim::Terrain::Forest; // Abstand 2
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {8, 12}, 1);
    REQUIRE(wc != 0);
    CHECK(w.at(8, 12).terrain == sim::Terrain::Grass);
    CHECK(w.at(9, 13).terrain == sim::Terrain::Grass);
    CHECK(w.buildings[wc].efficiency == 100); // tiles = 1: {8,15}
}

TEST_CASE("roden: gerodetes terrain ueberlebt den save-round-trip (v8, terrain-rle, kein format-bump)") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeRodenWorld(bdefs);
    w.at(5, 8).terrain = w.at(6, 8).terrain = sim::Terrain::Forest;
    const sim::Command cmds[1] = {sim::ClearForest{{5, 8}}};
    sim::step(w, bdefs, cmds);
    REQUIRE(w.at(5, 8).terrain == sim::Terrain::Grass);
    REQUIRE(w.at(6, 8).terrain == sim::Terrain::Forest);
    const nlohmann::json doc = data::worldToJson(w, saveDefs, data::SaveMeta{});
    CHECK(doc["version"] == data::kSaveVersion);
    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(sim::terrainHash(r) == sim::terrainHash(w));
    CHECK(r.at(5, 8).terrain == sim::Terrain::Grass);
    CHECK(r.at(6, 8).terrain == sim::Terrain::Forest);
}

TEST_CASE("roden: keepForest — im wald-durchgang nimmt die ki keinen platz, der den wald ihres holzfaellers rodet; ohne keepForest schon") {
    const auto defs = makeAiDefs(); // Kontor-Radius 3: Baugebiet der KI x 19..27, y 11..19
    const auto pop = makeTestPop();
    const IVec2 wcAt{19, 11}; // Holzfaeller der KI, Radius 3 -> Wald x 16..24, y 8..16 ist "sein" Wald
    auto world = [&] {
        sim::World w = makeAiWorld(defs, pop);
        // Die ganze KI-Haelfte der Insel ist Wald: der erste Suchdurchgang (ohne Rodung) scheitert immer
        for (i32 y = 0; y < w.size.y; ++y)
            for (i32 x = 12; x < 30; ++x)
                if (w.at(x, y).building == 0) w.at(x, y).terrain = sim::Terrain::Forest;
        REQUIRE(sim::placeBuilding(w, defs, kWoodcutter, wcAt, 1, 2) == 3);
        w.city(1, 2).stock[gWood] = 2000;
        w.player(2).money = 100000;
        return w;
    };
    auto run = [&](bool keep, int ticks) {
        sim::AiDef a = makeBehaviourAi(false, false, 1);
        for (sim::AiEconomyDef& e : a.economy) {
            e.keepForest = keep;
            // buildRange entfiel mit Devlog 033 — das Fenster ist der Kontorradius (makeSmallRadiusDefs: 3).
        }
        sim::SimDefs sd{defs, &pop};
        sd.ai = &a;
        sim::World w = world();
        sim::resetSimStats();
        for (int t = 0; t < ticks; ++t) sim::step(w, sd, sim::kNoCommands);
        return w;
    };
    auto isNew = [&](const sim::Building& b) { return b.alive && b.owner == 2 && b.def != kKontor && b.origin != wcAt; };
    auto built = [&](const sim::World& w) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) n += isNew(w.buildings[i]);
        return n;
    };
    auto inside = [&](const sim::World& w) { // neue Gebaeude, deren Footprint in den Radius des Holzfaellers ragt
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (isNew(b) && sim::footprintDistance(b.origin, defs[b.def].footprint, wcAt, {2, 2}) <= 3) ++n;
        }
        return n;
    };
    {
        const sim::World w = run(true, 1500);
        CHECK(sim::simStats().ai[1].forestSpared > 0);
        CHECK(built(w) >= 1);      // gebaut wird trotzdem — ausserhalb des Holzfaeller-Radius
        CHECK(inside(w) == 0);
        CHECK(w.buildings[3].efficiency == 100); // sein Wald steht noch (Strassen roden hoechstens einzelne Tiles)
        CHECK(sim::worldHash(run(true, 1500)) == sim::worldHash(w)); // deterministisch
    }
    {
        const sim::World w = run(false, 1500);
        CHECK(sim::simStats().ai[1].forestSpared == 0);
        CHECK(built(w) >= 1);
        CHECK(inside(w) >= 1); // die leichte KI rodet sich den eigenen Wald zu
    }
}

TEST_CASE("roden: ai.json — keepForest je stufe (leicht rodet alles, normal und schwer schonen)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::AiDef& a = defs.ai();
    CHECK_FALSE(a.economy[0].keepForest);
    CHECK(a.economy[1].keepForest);
    CHECK(a.economy[2].keepForest);
    // buildRange ist mit Devlog 033 entfallen: die Baugebietsgroesse haengt an der Insel, nicht an der Stufe.
    // Was von der Bremse aus Devlog 027 bleibt, ist keepForest — leicht rodet, normal und schwer schonen.
}

TEST_CASE("roden: findBuildSpot meidet wald, solange es gras gibt — erst ohne, dann mit rodung; findRoadRoute ebenso") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 20);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0); // Radius 12
    // Fenster x 5..14, y 5..14: links Wald (x 5..9), rechts Gras (x 10..14)
    for (i32 y = 5; y < 15; ++y)
        for (i32 x = 5; x < 10; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    sim::LayoutScratch ls;
    std::vector<IVec2> roads;
    IVec2 origin{};
    const IRect win{5, 5, 10, 10};
    // Start im Wald (Offset 0 = {5,5}): der erste Durchgang ueberspringt den Wald und landet im Gras
    REQUIRE(sim::findBuildSpot(w, defs, kHouse, 1, kP1, win, 0, 0, false, static_cast<u16>(kRoad), ls, origin, roads));
    CHECK(origin.x >= 10);
    // Ganz Wald im Fenster: zweiter Durchgang nimmt Wald
    for (i32 y = 5; y < 15; ++y)
        for (i32 x = 10; x < 15; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::findBuildSpot(w, defs, kHouse, 1, kP1, win, 0, 0, false, static_cast<u16>(kRoad), ls, origin, roads));
    CHECK(origin == IVec2{5, 5});
    CHECK(w.at(5, 5).terrain == sim::Terrain::Forest); // die Suche selbst rodet nichts
    // Strassenweg: Gebaeude {12,5} (2x2), Ziel = Kontor; Gras-Korridor y = 4 oberhalb des Waldes -> der Weg nimmt ihn
    REQUIRE(sim::findRoadRoute(w, defs, static_cast<u16>(kRoad), {12, 5}, {2, 2}, 1, kP1, ls, roads));
    for (const IVec2 t : roads) CHECK(w.at(t.x, t.y).terrain != sim::Terrain::Forest);
    // Ohne Korridor (Wald bis zum Kontor) fuehrt der Weg durch den Wald
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 4; x < 20; ++x) if (w.at(x, y).building == 0) w.at(x, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::findRoadRoute(w, defs, static_cast<u16>(kRoad), {12, 5}, {2, 2}, 1, kP1, ls, roads));
    int forest = 0;
    for (const IVec2 t : roads) forest += w.at(t.x, t.y).terrain == sim::Terrain::Forest;
    CHECK(forest >= 1);
}

TEST_CASE("roden: textmodell — clearLine sagt moeglich/fehler, placeLine nennt die gerodeten wald-tiles") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, true), kontor, pier) == 1);
    const sim::Building& k = w.buildings[w.city(1, 1).kontor];
    // Ein Wald-Tile im eigenen Baugebiet (Kontor-Radius 12) und eines ausserhalb jedes Baugebiets
    IVec2 mine{-1, -1}, away{-1, -1}; // "far" ist ein Windows-Makro
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const sim::Tile& t = w.at(x, y);
            if (t.terrain != sim::Terrain::Forest || t.island != 1) continue;
            const i32 d = sim::footprintDistance({x, y}, {1, 1}, k.origin, {3, 3});
            if (mine.x < 0 && d <= 10 && w.at(x + 1, y).terrain == sim::Terrain::Forest && w.at(x, y + 1).terrain == sim::Terrain::Forest && w.at(x + 1, y + 1).terrain == sim::Terrain::Forest) mine = {x, y};
            if (away.x < 0 && d > 14) away = {x, y};
        }
    REQUIRE(mine.x >= 0);
    REQUIRE(away.x >= 0);
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, 1, scratch, snap);
    CHECK(ui::clearLine(defs, snap, mine, 1).text == "Clear forest: possible");
    CHECK(ui::clearLine(defs, snap, mine, 1).tone == ui::Tone::Ok);
    CHECK(ui::clearLine(defs, snap, away, 1).text == std::string("Clear forest: ") + sim::placeErrorName(sim::PlaceError::OutOfReach));
    CHECK(ui::clearLine(defs, snap, k.origin, 1).text == std::string("Clear forest: ") + sim::placeErrorName(sim::PlaceError::BadTerrain));
    CHECK(ui::clearLine(defs, snap, {-1, 0}, 1).tone == ui::Tone::Dim);
    // Haus (2x2) ganz auf Wald: Bauplatz frei, rodet 4 Tiles
    const u16 house = static_cast<u16>(defs.buildingIndex("house"));
    const std::string place = ui::placeLine(defs, snap, house, mine, 1).text;
    CHECK(place.find("Building site free") != std::string::npos);
    CHECK(place.find("clears 4 forest tiles") != std::string::npos);
}

TEST_CASE("fluss: mapgen — quelle am berg, 4-verbunden, muendung im meer, insel-id, ufer-regel, unterlauf breiter, deterministisch") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::MapGenConfig& cfg = defs.mapgen();
    REQUIRE(cfg.islands.size() == 3);
    CHECK(cfg.twoRiversRadius == 25.f);
    CHECK(cfg.islands[0].rivers == 2); // Nordland, Radius 27 >= 25
    CHECK(cfg.islands[1].rivers == 1); // Suedgold 21
    CHECK(cfg.islands[2].rivers == 1); // Ostwacht 20
    sim::World w;
    sim::generateWorld(w, cfg);
    u32 riverTiles = 0;
    for (usize i = 0; i < cfg.islands.size(); ++i) {
        const u8 id = static_cast<u8>(i + 1);
        const auto comps = riverComponents(w, id);
        INFO("Insel " << cfg.islands[i].name);
        CHECK(comps.size() >= 1);
        CHECK(comps.size() <= static_cast<usize>(cfg.islands[i].rivers)); // Zufluesse duerfen verschmelzen
        bool wide = false;
        for (const auto& c : comps) {
            CHECK(riverTouches(w, c, [](sim::Terrain t) { return t == sim::Terrain::Mountain; })); // Quelle
            CHECK(riverTouches(w, c, [](sim::Terrain t) { return sim::isWater(t); }));            // Muendung
            CHECK(c.size() >= 6);
            for (const IVec2 p : c) {
                CHECK(w.at(p.x, p.y).island == id);
                CHECK(sim::hasBank(w, p, id)); // Breite <= 2: jedes Fluss-Tile ist brueckbar
                int rn = 0;
                for (const IVec2 d : {IVec2{1, 0}, IVec2{-1, 0}, IVec2{0, 1}, IVec2{0, -1}})
                    rn += w.inBounds(p.x + d.x, p.y + d.y) && w.at(p.x + d.x, p.y + d.y).terrain == sim::Terrain::River;
                wide |= rn >= 3; // zwei Tiles breit: Vorgaenger, Nachfolger, Seite
            }
            riverTiles += static_cast<u32>(c.size());
        }
        CHECK(wide);
    }
    CHECK(riverTiles > 30);
    // Deterministisch
    sim::World w2;
    sim::generateWorld(w2, cfg);
    CHECK(sim::terrainHash(w) == sim::terrainHash(w2));
    // Control map without rivers: pins the shape of coasts, forest and mountain ranges (Devlog 076; before 8e32aa899116d68e)
    sim::MapGenConfig dry = cfg;
    for (sim::IslandGenDef& isl : dry.islands) isl.rivers = 0;
    sim::World w0;
    sim::generateWorld(w0, dry);
    CHECK(countTerrain(w0, sim::Terrain::River) == 0);
    CHECK(hex16(sim::terrainHash(w0)) == "cfaa4c15c328f7d9");
    CHECK(sim::terrainHash(w0) != sim::terrainHash(w));
    data::Defs d2;
    REQUIRE(d2.load(kDefsDir));
    d2.disableRivers();
    for (const sim::IslandGenDef& isl : d2.mapgen().islands) CHECK(isl.rivers == 0);
    // Gegentest: ein Fluss weniger auf Nordland -> weniger Fluss-Tiles, anderer Hash
    sim::MapGenConfig one = cfg;
    one.islands[0].rivers = 1;
    sim::World w1;
    sim::generateWorld(w1, one);
    CHECK(countTerrain(w1, sim::Terrain::River) < riverTiles);
    CHECK(riverComponents(w1, 1).size() == 1);
    CHECK(sim::terrainHash(w1) != sim::terrainHash(w));
}

TEST_CASE("fluss: mapgen — insel ohne berg bekommt an der quelle ein kleines massiv") {
    sim::MapGenConfig cfg;
    cfg.seed = 7;
    cfg.size = {96, 96};
    cfg.rangeWidth = 0.f; // no mountain range
    sim::IslandGenDef isl;
    isl.name = "Flach";
    isl.center = {0.5f, 0.5f};
    isl.radius = 24.f;
    isl.rivers = 1;
    cfg.islands.push_back(isl);
    sim::World w;
    sim::generateWorld(w, cfg);
    const u32 mountains = countTerrain(w, sim::Terrain::Mountain);
    CHECK(mountains >= 1);
    CHECK(mountains <= 9);
    const auto comps = riverComponents(w, 1);
    REQUIRE(comps.size() == 1);
    CHECK(riverTouches(w, comps[0], [](sim::Terrain t) { return t == sim::Terrain::Mountain; }));
    CHECK(riverTouches(w, comps[0], [](sim::Terrain t) { return sim::isWater(t); }));
    // Ohne Fluss kein Berg — das Massiv gehoert zum Fluss
    cfg.islands[0].rivers = 0;
    sim::World w0;
    sim::generateWorld(w0, cfg);
    CHECK(countTerrain(w0, sim::Terrain::Mountain) == 0);
    CHECK(countTerrain(w0, sim::Terrain::River) == 0);
    // Struct-Default: handgebaute Configs bleiben flusslos
    CHECK(sim::IslandGenDef{}.rivers == 0);
}

// Devlog 076: one range per island instead of scattered patches. Checked over many seeds: the shape comes from noise.
TEST_CASE("mapgen: every island carries one connected mountain range with room for mines at its foot (Devlog 076)") {
    for (const char* map : {"islands.json", "islands_512.json"}) {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        REQUIRE(defs.loadIslands(std::string(kDefsDir) + "/" + map));
        sim::MapGenConfig cfg = defs.mapgen();
        for (u64 k = 0; k < 24; ++k) {
            cfg.seed = defs.mapgen().seed + k * 7919;
            sim::World w;
            sim::generateWorld(w, cfg);
            for (const sim::Island& isl : w.islands) {
                INFO(map << ", seed " << cfg.seed << ", island " << isl.name);
                std::vector<IVec2> all;
                for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y)
                    for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x)
                        if (w.at(x, y).island == isl.id && w.at(x, y).terrain == sim::Terrain::Mountain) all.push_back({x, y});
                REQUIRE_FALSE(all.empty());
                // Connected: from any of its tiles the whole range can be reached, but for a few specks at its rim.
                std::vector<u8> seen(w.tiles.size(), 0);
                usize largest = 0;
                for (const IVec2 start : all) {
                    std::vector<IVec2> open;
                    auto visit = [&](IVec2 p) {
                        u8& s = seen[static_cast<usize>(p.y) * static_cast<usize>(w.size.x) + static_cast<usize>(p.x)];
                        if (s || w.at(p.x, p.y).terrain != sim::Terrain::Mountain || w.at(p.x, p.y).island != isl.id) return;
                        s = 1;
                        open.push_back(p);
                    };
                    visit(start);
                    for (usize i = 0; i < open.size(); ++i)
                        for (const IVec2 d : {IVec2{1, 0}, IVec2{-1, 0}, IVec2{0, 1}, IVec2{0, -1}}) visit(open[i] + d);
                    largest = std::max(largest, open.size());
                }
                CHECK(largest * 20 >= all.size() * 19);
                // A range, but not the whole island
                const f32 share = static_cast<f32>(all.size()) / static_cast<f32>(isl.landTiles);
                CHECK(share > 0.045f);
                CHECK(share < 0.20f);
                // Room for mines: 2x2 tiles of mountain with two tiles of level ground in front of one side
                int sites = 0;
                auto is = [&](i32 x, i32 y, bool mountain) {
                    const sim::Terrain t = w.at(x, y).terrain;
                    return mountain ? t == sim::Terrain::Mountain : (t == sim::Terrain::Grass || t == sim::Terrain::Forest || t == sim::Terrain::Beach);
                };
                for (const IVec2 p : all) {
                    if (!is(p.x + 1, p.y, true) || !is(p.x, p.y + 1, true) || !is(p.x + 1, p.y + 1, true)) continue;
                    sites += (is(p.x - 1, p.y, false) && is(p.x - 1, p.y + 1, false)) || (is(p.x + 2, p.y, false) && is(p.x + 2, p.y + 1, false)) ||
                             (is(p.x, p.y - 1, false) && is(p.x + 1, p.y - 1, false)) || (is(p.x, p.y + 2, false) && is(p.x + 1, p.y + 2, false));
                }
                CHECK(sites >= 12);
            }
        }
    }
}

TEST_CASE("fluss: schiffe koennen den fluss nicht befahren — isNavigable, findWaterPath, nearestWater") {
    sim::World w = makeFlatWorld(40, 20, sim::Terrain::Water);
    landBlock(w, {10, 4, 20, 12}, 1);
    for (i32 y = 4; y < 16; ++y) w.at(20, y).terrain = sim::Terrain::River; // Fluss quer durch die Insel, muendet oben und unten
    CHECK(sim::isLand(sim::Terrain::River));
    CHECK(!sim::isWater(sim::Terrain::River));
    CHECK(sim::isRiver(sim::Terrain::River));
    CHECK(!sim::isNavigable(w, 20, 8));
    CHECK(sim::isNavigable(w, 20, 2));
    sim::NavScratch ns;
    std::vector<IVec2> out;
    // Vom Fluss aus gibt es keinen Seeweg (Start kein Wasser); zum Fluss hin faehrt das Schiff das naechste Meer-Tile an
    CHECK(!sim::findWaterPath(w, kTestNav, {20, 8}, {2, 2}, ns, out));
    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 2}, {20, 8}, ns, out));
    REQUIRE(!out.empty());
    for (const IVec2 p : out) CHECK(sim::isWater(w.at(p.x, p.y).terrain));
    const IVec2 nw = sim::nearestWater(w, {20, 9}, 10);
    REQUIRE(nw.x >= 0);
    CHECK(sim::isWater(w.at(nw.x, nw.y).terrain));
    // Ufer-Regel: bis zwei Tiles vom Ufer entfernt brueckbar (Breite <= 3); ein 5 Tiles breiter Streifen hat in der Mitte keins
    CHECK(sim::hasBank(w, {20, 8}, 1));
    for (i32 y = 4; y < 16; ++y)
        for (i32 x = 21; x <= 24; ++x) w.at(x, y).terrain = sim::Terrain::River;
    CHECK(sim::hasBank(w, {20, 8}, 1));
    CHECK(sim::hasBank(w, {21, 8}, 1));
    CHECK(!sim::hasBank(w, {22, 8}, 1));
    CHECK(sim::hasBank(w, {23, 8}, 1));
    CHECK(sim::hasBank(w, {24, 8}, 1));
    CHECK(!sim::hasBank(w, {20, 8}, 2)); // fremde Insel zaehlt nicht
}

TEST_CASE("fluss: bruecke — strasse auf fluss kostet bridgeCost, ufer-regel, sonst nichts baubar, abriss laesst den fluss stehen") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    w.player(1).money = 1000;
    w.player(2).kind = sim::PlayerKind::Human;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0); // Footprint x 1..3, y 1..3, Radius 12
    w.city(1, 1).stock[gWood] = 50;
    riverColumn(w, 8, 9, 0, 11); // zwei Tiles breit, quer durch Insel 1
    CHECK(sim::hasBank(w, {8, 2}, 1));
    CHECK(sim::hasBank(w, {9, 2}, 1));
    // Kosten: costAt waehlt nach Terrain
    CHECK(sim::costAt(w, defs[kRoad], {7, 2}).money == 5);
    CHECK(sim::costAt(w, defs[kRoad], {8, 2}).money == 40);
    CHECK(sim::costAt(w, defs[kRoad], {-1, -1}).money == 5);
    CHECK(sim::costAt(w, defs[kHouse], {8, 2}).money == defs[kHouse].cost.money); // kein bridge -> immer cost
    // Strasse auf Gras 5 Gold, auf Fluss 40 Gold + 4 Holz
    CHECK(canPlace1(w, defs, kRoad, {7, 2}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kRoad, {8, 2}) == sim::PlaceError::None);
    const sim::Command cmds[3] = {sim::PlaceBuilding{kRoad, {7, 2}}, sim::PlaceBuilding{kRoad, {8, 2}}, sim::PlaceBuilding{kRoad, {9, 2}}};
    sim::step(w, sd, cmds);
    CHECK(sim::roadOwnerAt(w, 7, 2) == kP1);
    CHECK(sim::roadOwnerAt(w, 8, 2) == kP1);
    CHECK(sim::roadOwnerAt(w, 9, 2) == kP1);
    CHECK(w.player(1).money == 1000 - 5 - 40 - 40);
    CHECK(w.city(1, 1).stock[gWood] == 50 - 8);
    CHECK(sim::isBridgeAt(w, 8, 2));
    CHECK(!sim::isBridgeAt(w, 7, 2));
    CHECK(!sim::isBridgeAt(w, 8, 3));
    CHECK(w.at(8, 2).terrain == sim::Terrain::River); // Terrain bleibt — die Bruecke ist nur das Strassen-Byte
    // Ohne Holz keine Bruecke, Strasse auf Gras weiter moeglich
    w.city(1, 1).stock[gWood] = 3;
    CHECK(canPlace1(w, defs, kRoad, {8, 3}) == sim::PlaceError::NoMaterials);
    CHECK(canPlace1(w, defs, kRoad, {7, 3}) == sim::PlaceError::None);
    w.city(1, 1).stock[gWood] = 50;
    // Nichts anderes steht auf dem Fluss: Haus, Feld, Wald pflanzen, Roden
    CHECK(canPlace1(w, defs, kHouse, {8, 4}) == sim::PlaceError::BadTerrain);
    CHECK(canPlace1(w, defs, kHouse, {7, 4}) == sim::PlaceError::BadTerrain); // Footprint 7..8 reicht auf den Fluss
    CHECK(canPlace1(w, defs, kField, {8, 4}) != sim::PlaceError::None);
    CHECK(sim::canPlantForest(w, defs, {8, 4}, kP1) != sim::PlaceError::None);
    CHECK(sim::canClearForest(w, defs, {8, 4}, kP1) != sim::PlaceError::None);
    // Reach laeuft ueber die Bruecke
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    for (i32 x = 4; x <= 6; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1));
    REQUIRE(sim::placeRoad(w, {10, 2}, kP1));
    sim::roadReach(w, defs, rs);
    CHECK(rs.reach[static_cast<usize>(2) * 40 + 10] == 1);
    // Fremder Abriss der Bruecke: NotOwner; eigener: Byte weg, Fluss bleibt, Netz dahinter faellt ab
    const sim::Command foreign[1] = {sim::Demolish{{8, 2}}};
    sim::step(w, sd, foreign, 2);
    CHECK(sim::isBridgeAt(w, 8, 2));
    const sim::Command own[1] = {sim::Demolish{{8, 2}}};
    sim::step(w, sd, own, kP1);
    CHECK(!sim::isBridgeAt(w, 8, 2));
    CHECK(sim::roadOwnerAt(w, 8, 2) == 0);
    CHECK(w.at(8, 2).terrain == sim::Terrain::River);
    sim::roadReach(w, defs, rs);
    CHECK(rs.reach[static_cast<usize>(2) * 40 + 10] == 0);
    CHECK(rs.reach[static_cast<usize>(2) * 40 + 7] == 1);
    // Ufer-Regel: fuenf Tiles breit -> die Mitte hat kein Ufer, ohne bridge-Def bleibt der Fluss BadTerrain
    riverColumn(w, 10, 12, 0, 11);
    CHECK(canPlace1(w, defs, kRoad, {10, 5}) == sim::PlaceError::NoBank);
    CHECK(canPlace1(w, defs, kRoad, {9, 5}) == sim::PlaceError::None);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::NoBank)) == "a bridge needs a bank");
    const auto plain = makeTestDefs();
    CHECK(canPlace1(w, plain, kRoad, {9, 5}) == sim::PlaceError::BadTerrain);
    // Strassen-Ghost-Kosten fuer den Menschen: hasMaterials mit Ursprung
    CHECK(sim::hasMaterials(w, defs[kRoad], 1, kP1, {8, 5}));
    w.city(1, 1).stock[gWood] = 0;
    CHECK(!sim::hasMaterials(w, defs[kRoad], 1, kP1, {8, 5}));
    CHECK(sim::hasMaterials(w, defs[kRoad], 1, kP1, {7, 5}));
    CHECK(sim::hasMaterials(w, defs[kRoad], 1, kP1));
}

TEST_CASE("fluss: karren fahren ueber die bruecke — ohne bruecke kein weg, status NoRoad") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    riverColumn(w, 8, 9, 0, 11);
    for (i32 x = 12; x <= 14; ++x) for (i32 y = 4; y <= 6; ++y) w.at(x, y).terrain = sim::Terrain::Forest;
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {12, 1}, 1); // Footprint 12..13, 1..2
    REQUIRE(wc != 0);
    for (i32 x = 4; x <= 11; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1)); // 8 und 9 sind Bruecken
    CHECK(sim::isBridgeAt(w, 8, 2));
    CHECK(sim::isBridgeAt(w, 9, 2));
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    std::vector<IVec2> path;
    REQUIRE(sim::roadPath(w, defs, {1, 1}, {3, 3}, {12, 1}, {2, 2}, 1, kP1, rs, path));
    CHECK(std::find(path.begin(), path.end(), IVec2{8, 2}) != path.end());
    CHECK(std::find(path.begin(), path.end(), IVec2{9, 2}) != path.end());
    run(w, sd, 130);
    CHECK(w.buildings[wc].status != sim::WorkStatus::NoRoad);
    CHECK(w.city(1, 1).stock[gWood] + w.buildings[wc].outStock > 0);
    // Bruecke weg: Holzfaeller haengt am Fluss fest
    REQUIRE(sim::removeRoad(w, {9, 2}));
    run(w, sd, 30);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    sim::roadReach(w, defs, rs);
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, kP1, {12, 1}, {2, 2}));
}

TEST_CASE("fluss: wegsuche — umweg statt bruecke, bruecke nur wenn es ohne keinen weg gibt, dann minimal") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    w.city(1, 1).stock[gWood] = 100;
    riverColumn(w, 8, 8, 0, 8); // y 9..11 bleibt Land: Umweg unten herum
    sim::LayoutScratch ls;
    std::vector<IVec2> route;
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    CHECK(ls.hitRiver); // der Fluss stand im Weg ...
    for (const IVec2 t : route) CHECK(w.at(t.x, t.y).terrain != sim::Terrain::River); // ... aber die Strasse macht den Umweg
    CHECK(route.size() > 12);
    // Fluss ueber die ganze Insel: jetzt fuehrt kein Weg vorbei -> genau eine Bruecke
    riverColumn(w, 8, 8, 9, 11);
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    int bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 1);
    CHECK(route.size() <= 9);
    // Zwei Tiles breit -> zwei Brueckentiles, nicht mehr
    riverColumn(w, 9, 9, 0, 11);
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2);
    // Ohne Bruecken-Def bleibt der Fluss unpassierbar
    const auto plain = makeTestDefs();
    CHECK_FALSE(sim::findRoadRoute(w, plain, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    // findBuildSpot: Fenster jenseits des Flusses, mit Strasse -> Route mit Bruecke
    IVec2 origin{};
    REQUIRE(sim::findBuildSpot(w, defs, kHouse, 1, kP1, {11, 0, 6, 12}, 0, 0, true, kRoad, ls, origin, route));
    CHECK(origin.x >= 11);
    bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2);
    CHECK_FALSE(sim::findBuildSpot(w, plain, kHouse, 1, kP1, {11, 0, 6, 12}, 0, 0, true, kRoad, ls, origin, route));
}

TEST_CASE("fluss: die ki baut die bruecke — kontor am einen ufer, bauland nur am anderen; sie zahlt bridgeCost") {
    auto defs = makeBridgeDefs(makeAiDefs());
    defs[kKontor].radius = 12; // makeSmallRadiusDefs stutzt auf 3 — hier muss das Bauland jenseits des Flusses im Radius liegen
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    // Insel 1 (x < 30): westlich x < 10 Gras mit Wald, x 10..11 Fluss, oestlich Berg — bis auf das KI-Kontor (14..16, 14..16)
    // und den Korridor (12,15), (13,15) zum Fluss. Bauen kann die KI nur jenseits der Bruecke.
    sim::World w = makeFlatWorld(60, 20);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(2).money = 1000;
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 12; x < 30; ++x) w.at(x, y).terrain = sim::Terrain::Mountain;
    for (i32 y = 14; y <= 16; ++y)
        for (i32 x = 14; x <= 16; ++x) w.at(x, y).terrain = sim::Terrain::Grass;
    w.at(12, 15).terrain = w.at(13, 15).terrain = sim::Terrain::Grass;
    riverColumn(w, 10, 11, 0, 19);
    for (i32 y = 10; y <= 19; ++y) w.at(3, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {14, 14}, 1, 2) != 0);
    w.city(1, 2).stock[gWood] = 200;
    const i64 money0 = w.player(2).money;
    for (int i = 0; i < 600; ++i) sim::step(w, sd, sim::kNoCommands);
    // The corridor ends at (11,15); from there the bridge goes on straight or one tile to the side, both ways are as long
    // (Devlog 097: where the first building beyond the river stands decides, and that moved with the planning of the AI).
    CHECK(sim::isBridgeAt(w, 11, 15));
    CHECK(sim::roadOwnerAt(w, 11, 15) == 2);
    int west = 0;
    for (i32 y = 14; y <= 16; ++y) west += sim::isBridgeAt(w, 10, y) && sim::roadOwnerAt(w, 10, y) == 2;
    CHECK(west == 1);
    int built = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.owner != 2 || b.def == kKontor) continue;
        ++built;
        CHECK(b.origin.x < 10); // alles Bauland liegt jenseits des Flusses
    }
    CHECK(built >= 1);
    CHECK(w.player(2).money <= money0 - 2 * 40); // zwei Brueckentiles bezahlt
    // Deterministisch: derselbe Lauf noch einmal
    sim::World v = makeFlatWorld(60, 20);
    sim::initEconomy(v, pop);
    v.player(1).kind = sim::PlayerKind::Human;
    v.player(2).kind = sim::PlayerKind::Ai;
    v.player(2).money = 1000;
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 12; x < 30; ++x) v.at(x, y).terrain = sim::Terrain::Mountain;
    for (i32 y = 14; y <= 16; ++y)
        for (i32 x = 14; x <= 16; ++x) v.at(x, y).terrain = sim::Terrain::Grass;
    v.at(12, 15).terrain = v.at(13, 15).terrain = sim::Terrain::Grass;
    riverColumn(v, 10, 11, 0, 19);
    for (i32 y = 10; y <= 19; ++y) v.at(3, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::placeBuilding(v, defs, kKontor, {14, 14}, 1, 2) != 0);
    v.city(1, 2).stock[gWood] = 200;
    for (int i = 0; i < 600; ++i) sim::step(v, sd, sim::kNoCommands);
    CHECK(sim::worldHash(v) == sim::worldHash(w));
}

// Abgehaengte Strassen (rene22, Insel 5): die Wegsuche zielt auf **Anschluss**, nicht auf irgendein eigenes
// Strassen-Byte. Vorher meldete findRoadRoute fuer ein Gebaeude, das an seinem eigenen toten Stummel klebt,
// einen leeren Weg — die KI baute nichts, das Gebaeude blieb fuer immer NoRoad und die Bruecke entstand nie.
TEST_CASE("fluss: eine abgehaengte strasse ist kein anschluss — die wegsuche zielt aufs erreichbare netz") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    w.city(1, 1).stock[gWood] = 100;
    riverColumn(w, 8, 9, 0, 11);                                    // zwei Tiles breit, ueber die ganze Insel
    for (i32 x = 4; x <= 7; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1)); // Netz am Kontor
    REQUIRE(sim::placeRoad(w, {13, 2}, kP1));                       // Stummel jenseits des Flusses: eigen, aber abgehaengt
    REQUIRE(place1(w, defs, kWoodcutter, {14, 1}, 1) != 0);         // klebt am Stummel

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(sim::isRoadOfAt(w, 13, 2, kP1));                                    // die Strasse ist da ...
    CHECK_FALSE(sim::isConnectedRoadAt(w, rs.reach, 1, kP1, {13, 2}));        // ... aber nicht am Kontor
    CHECK(sim::isConnectedRoadAt(w, rs.reach, 1, kP1, {7, 2}));
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, kP1, {14, 1}, {2, 2}));

    sim::LayoutScratch ls;
    std::vector<IVec2> route;
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {14, 1}, {2, 2}, 1, kP1, ls, route));
    CHECK_FALSE(route.empty()); // der tote Stummel ist kein Ziel — sonst waere hier nichts zu tun
    int bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2); // der einzige Weg ans Netz fuehrt ueber den Fluss

    // Dasselbe fuer Hubs: ein Markthaus ohne Strasse zum Kontor ist selbst nicht angeschlossen und taugt
    // deshalb auch nicht als Anschlusspunkt.
    sim::World v = w;
    REQUIRE(place1(v, defs, kMarkthaus, {11, 6}, 1) != 0);
    sim::roadReach(v, defs, rs);
    CHECK(rs.hubActive[static_cast<usize>(v.at(11, 6).building)] == 0);
    REQUIRE(sim::findRoadRoute(v, defs, kRoad, {14, 6}, {2, 2}, 1, kP1, ls, route));
    CHECK_FALSE(route.empty());
    bridges = 0;
    for (const IVec2 t : route) bridges += v.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2);
    // Sobald die Bruecke steht, ist der Stummel Netz — und der Holzfaeller braucht keine neue Strasse mehr.
    REQUIRE(sim::placeRoad(w, {8, 2}, kP1));
    REQUIRE(sim::placeRoad(w, {9, 2}, kP1));
    for (i32 x = 10; x <= 12; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1));
    sim::roadReach(w, defs, rs);
    CHECK(sim::isConnectedRoadAt(w, rs.reach, 1, kP1, {13, 2}));
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, kP1, {14, 1}, {2, 2}));
}

TEST_CASE("fluss: die ki baut die fehlende bruecke nach — der abgehaengte siedlungsteil kommt zurueck ans netz") {
    auto defs = makeBridgeDefs(makeAiDefs());
    defs[kKontor].radius = 12; // das andere Ufer muss im Bauradius liegen
    const auto pop = makeTestPop();
    sim::AiDef aiDef = makeTestAi();
    aiDef.rules = {}; // kein Wohnungsbau, keine Versorgung — sichtbar bleibt allein Phase 1
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;

    StrandedWorld r = makeStrandedWorld(defs, pop, 200);
    sim::World& w = r.w;
    run(w, sd, 5);
    REQUIRE(w.buildings[r.wc].status == sim::WorkStatus::NoRoad); // Ausgangslage: Stummel ja, Anschluss nein
    const i64 money0 = w.player(2).money;

    run(w, sd, 400);
    CHECK(sim::isBridgeAt(w, 10, 8));
    CHECK(sim::isBridgeAt(w, 11, 8));
    CHECK(sim::roadOwnerAt(w, 10, 8) == 2);
    CHECK(w.buildings[r.wc].status != sim::WorkStatus::NoRoad);
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, 2, {14, 8}, {2, 2}));
    CHECK(w.player(2).money <= money0 - 2 * 40); // zwei Brueckentiles bezahlt
    CHECK(w.city(1, 2).stock[gWood] <= 200 - 2 * 4);
    // Deterministisch: derselbe Lauf noch einmal
    StrandedWorld r2 = makeStrandedWorld(defs, pop, 200);
    run(r2.w, sd, 405);
    CHECK(sim::worldHash(r2.w) == sim::worldHash(w));
}

TEST_CASE("fluss: unbezahlbare bruecke — die ki baut lieber gar nichts als eine strasse, die am ufer endet") {
    auto defs = makeBridgeDefs(makeAiDefs());
    defs[kKontor].radius = 12;
    const auto pop = makeTestPop();
    sim::AiDef aiDef = makeTestAi();
    aiDef.rules = {};
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;

    // Holz reicht fuer **ein** Brueckentile (4), nicht fuer beide: frueher baute die Anbindungsphase Tile fuer
    // Tile, bis das Material ausging — und liess die Strasse mitten im Fluss enden.
    StrandedWorld r = makeStrandedWorld(defs, pop, 6);
    sim::World& w = r.w;
    run(w, sd, 400);
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 10; x <= 11; ++x) CHECK_FALSE(sim::isBridgeAt(w, x, y));
    CHECK(w.buildings[r.wc].status == sim::WorkStatus::NoRoad);
    CHECK(w.city(1, 2).stock[gWood] == 6); // nichts angefangen, nichts bezahlt

    // Mit genug Holz laeuft dieselbe Runde durch
    w.city(1, 2).stock[gWood] = 20;
    run(w, sd, 200);
    CHECK(sim::isBridgeAt(w, 10, 8));
    CHECK(sim::isBridgeAt(w, 11, 8));
    CHECK(w.buildings[r.wc].status != sim::WorkStatus::NoRoad);
}

TEST_CASE("fluss: textmodell, minimap und save — 'Fluss', 'Brücke möglich', 'Brücke von', River-Klasse, RLE mit river") {
    // Textmodell mit den echten Defs auf einer flachen Welt
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    const u16 road = static_cast<u16>(defs.buildingIndex("road"));
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor"));
    REQUIRE(bd[road].bridge);
    CHECK(bd[road].bridgeCost.money == 40);
    REQUIRE(bd[road].bridgeCost.materials.size() == 1);
    CHECK(bd[road].bridgeCost.materials[0] == sim::GoodAmount{defs.goodIndex("wood"), 3});
    CHECK((bd[road].terrainMask & sim::terrainBit(sim::Terrain::River)) != 0);
    CHECK((bd[static_cast<usize>(defs.buildingIndex("house"))].terrainMask & sim::terrainBit(sim::Terrain::River)) == 0);
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeBuilding(w, bd, kontor, {1, 1}, 1, kP1) != 0);
    w.city(1, 1).stock[static_cast<usize>(defs.goodIndex("wood"))] = 10;
    riverColumn(w, 8, 9, 0, 11);
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, 1, scratch, snap);
    auto joined = [](const ui::InfoLines& lines) {
        std::string s;
        for (const ui::InfoLine& l : lines) s += l.text + "\n";
        return s;
    };
    CHECK(joined(ui::islandInfoLines(defs, snap, {8, 4}, 1)).find("Tile 8/4: River · island 1") != std::string::npos);
    CHECK(ui::placeLine(defs, snap, road, {8, 4}, 1).text == "Bridge possible · 40 gold, 3 Wood");
    CHECK(ui::placeLine(defs, snap, road, {7, 4}, 1).text == "Building site free");
    w.city(1, 1).stock[static_cast<usize>(defs.goodIndex("wood"))] = 0;
    sim::publish(w, sd, 1, scratch, snap);
    CHECK(ui::placeLine(defs, snap, road, {8, 4}, 1).text == "Building site: materials missing");
    REQUIRE(sim::placeRoad(w, {8, 4}, kP1));
    REQUIRE(sim::placeRoad(w, {7, 4}, kP1));
    sim::publish(w, sd, 1, scratch, snap);
    CHECK(joined(ui::islandInfoLines(defs, snap, {8, 4}, 1)).find("Wooden bridge of party 1") != std::string::npos);
    CHECK(joined(ui::islandInfoLines(defs, snap, {7, 4}, 1)).find("Dirt road of party 1") != std::string::npos);
    // Minimap: eigene Klasse, Farbe, ein Fluss-Tile dominiert den 4x4-Block ohne Gebautes; Bruecke zaehlt als Strasse
    CHECK(ui::minimapTileClass(w, bd, 9, 4) == ui::MinimapClass::River);
    CHECK(ui::minimapTileClass(w, bd, 8, 4) == ui::MinimapClass::Road);
    const ui::MinimapRgb c = ui::minimapColor(ui::MinimapClass::River);
    CHECK((c.r == 70 && c.g == 140 && c.b == 200));
    ui::MinimapImage img;
    ui::minimapClasses(w, bd, 4, img);
    REQUIRE(img.size == IVec2{10, 3});
    CHECK(img.cls[static_cast<usize>(2) * 10 + 2] == ui::MinimapClass::River); // Block x 8..11, y 8..11: 8 Fluss + 8 Gras
    CHECK(img.cls[static_cast<usize>(2) * 10 + 1] == ui::MinimapClass::Grass);
    // Save: Terrain-RLE kennt "river", Bruecke ist ein Strassen-Byte auf dem Fluss — Round-Trip bitgleich
    std::vector<sim::BuildingDef> bdefs = makeBridgeDefs(makeTestDefs());
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World s = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(s, bdefs, kKontor, {1, 1}, 1, kP1) != 0);
    riverColumn(s, 8, 9, 0, 11);
    for (i32 x = 4; x <= 10; ++x) REQUIRE(sim::placeRoad(s, {x, 2}, kP1));
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_fluss.sav";
    REQUIRE(data::saveGame(path, s, saveDefs, data::SaveMeta{}));
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::loadGame(path, saveDefs, r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(s));
    CHECK(sim::terrainHash(r) == sim::terrainHash(s));
    CHECK(r.at(8, 2).terrain == sim::Terrain::River);
    CHECK(sim::isBridgeAt(r, 8, 2));
    CHECK(sim::isBridgeAt(r, 9, 2));
    CHECK(!sim::isBridgeAt(r, 7, 2));
}

// --- Arbeitsradius unteilbar (Devlog 031) --------------------------------------------------------------------
// Ein Ressourcen-Tile zaehlt nur fuer *einen* Betrieb: fuer den, der zuerst gebaut hat. Es konkurrieren nur
// gleiche Defs, und jeder belegt nur so viele Tiles, wie er fuer 100 % braucht.

TEST_CASE("arbeitsradius: gleiche def teilt nicht — wer zuerst gebaut hat, nimmt das tile") {
    auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest; // im Radius 3 beider Holzfaeller, tiles == 1
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc1 = place1(w, defs, kWoodcutter, {4, 4}, 1);
    const sim::BuildingHandle wc2 = place1(w, defs, kWoodcutter, {6, 4}, 1);
    for (i32 x = 4; x <= 7; ++x) placeRoad(w, defs, {x, 3});
    CHECK(w.buildings[wc1].efficiency == 100);
    CHECK(w.buildings[wc2].efficiency == 0);
    run(w, defs, 120);
    CHECK(w.buildings[wc1].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc2].status == sim::WorkStatus::NoResource); // der Juengere steht ohne Rohstoff da
    // Gegenprobe: dreht man das Alter, dreht sich das Ergebnis
    w.buildings[wc2].builtTick = 0;
    w.buildings[wc1].builtTick = 5;
    run(w, defs, 1);
    CHECK(w.buildings[wc1].efficiency == 0);
    CHECK(w.buildings[wc2].efficiency == 100);
}

TEST_CASE("arbeitsradius: es wird nur genommen, was fuer 100 % reicht — der ueberschuss bleibt liegen") {
    auto defs = makeTestDefs();
    defs[kWoodcutter].resource.tiles = 2; // 2 Waldtiles = 100 %
    sim::World w = makeFlatWorld(40, 12);
    // Fuenf Waldtiles in der gemeinsamen Zeile y=8: beide Radien decken x 3..8 ab
    for (i32 x = 3; x <= 7; ++x) w.at(x, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle a = place1(w, defs, kWoodcutter, {4, 4}, 1);
    const sim::BuildingHandle b = place1(w, defs, kWoodcutter, {6, 4}, 1);
    // Der Aeltere nimmt genau 2 und laesst 3 liegen — der Juengere findet also noch seine 2.
    CHECK(w.buildings[a].efficiency == 100);
    CHECK(w.buildings[b].efficiency == 100);
    CHECK(sim::claimedResourceTiles(w, defs, a) == 2);
    CHECK(sim::claimedResourceTiles(w, defs, b) == 2);
    // Ein dritter bekommt nur noch das letzte Tile: 1 von 2 = 50 %
    const sim::BuildingHandle c = place1(w, defs, kWoodcutter, {8, 4}, 1);
    CHECK(w.buildings[c].efficiency == 50);
    CHECK(w.buildings[a].efficiency == 100); // und die Aelteren bleiben unberuehrt
    CHECK(w.buildings[b].efficiency == 100);
}

TEST_CASE("arbeitsradius: ein neubau senkt die effizienz eines aelteren nie") {
    auto defs = makeTestDefs();
    defs[kWoodcutter].resource.tiles = 4;
    sim::World w = makeFlatWorld(40, 12);
    for (i32 x = 3; x <= 8; ++x) w.at(x, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle old = place1(w, defs, kWoodcutter, {4, 4}, 1);
    run(w, defs, 5);
    const u8 before = w.buildings[old].efficiency;
    CHECK(before > 0);
    const sim::BuildingHandle fresh = place1(w, defs, kWoodcutter, {6, 4}, 1); // spaeterer builtTick
    run(w, defs, 1);
    CHECK(w.buildings[old].efficiency == before); // die Strafe trifft den Neubau, nicht den Bestand
    CHECK(w.buildings[fresh].efficiency < before);
    // Faellt der Aeltere, ruecken seine Tiles im naechsten Tick an den Juengeren
    sim::demolish(w, defs, old);
    run(w, defs, 1);
    CHECK(w.buildings[fresh].efficiency == before);
}

TEST_CASE("arbeitsradius: kein mindestabstand — bauen bleibt erlaubt, nur die effizienz sinkt") {
    auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    place1(w, defs, kWoodcutter, {4, 4}, 1);
    // Direkt daneben, mitten im fremden Arbeitsradius: die Bauregel sagt trotzdem ja (Anforderung 3)
    CHECK(canPlace1(w, defs, kWoodcutter, {6, 4}) == sim::PlaceError::None);
    // ... und die Vorschau sagt ehrlich, dass es nichts bringt
    CHECK(sim::resourceEfficiency(w, defs, kWoodcutter, {6, 4}, kP1) == 0);
}

TEST_CASE("arbeitsradius: hoefe teilen ihre felder, aeltester zuerst") {
    auto defs = makeTestDefs();
    defs[kFarm].resource.tiles = 2;
    sim::World w = makeFlatWorld(40, 16);
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle f1 = place1(w, defs, kFarm, {6, 6}, 1);
    const sim::BuildingHandle f2 = place1(w, defs, kFarm, {9, 6}, 1);
    // Drei Felder in der Ueberlappung (Radius 3 um beide Hoefe)
    for (i32 x = 8; x <= 10; ++x) place1(w, defs, kField, {x, 9}, 1);
    run(w, defs, 1);
    CHECK(w.buildings[f1].efficiency == 100); // nimmt 2 von 3
    CHECK(w.buildings[f2].efficiency == 50);  // bekommt das letzte
    // Ein Feld in der Ueberlappung bleibt setzbar — die Regel verbietet nichts
    CHECK(canPlace1(w, defs, kField, {8, 8}) == sim::PlaceError::None);
}

TEST_CASE("arbeitsradius: fremde partei konkurriert um wald und wasser, aber nie um felder") {
    auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    // Zwei Parteien, beide mit Kontor auf derselben Insel (Territorium hier nicht das Thema)
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Human;
    sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1);
    const sim::BuildingHandle mine = sim::placeBuilding(w, defs, kWoodcutter, {4, 4}, 1, 1);
    const sim::BuildingHandle theirs = sim::placeBuilding(w, defs, kWoodcutter, {6, 4}, 1, 2);
    CHECK(w.buildings[mine].efficiency == 100);
    CHECK(w.buildings[theirs].efficiency == 0); // Wald gehoert niemandem: wer zuerst da war, gewinnt
}

TEST_CASE("arbeitsradius: vorschau und gesetzter betrieb sagen dasselbe") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const sim::BuildingDefs bd = defs.buildingDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, false), kontor, pier) == 0); // Startkontore, keine KI
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);
    sim::step(w, sd, cmds);
    for (u64 t = 0; t < 600; ++t) sim::step(w, sd, sim::kNoCommands);
    int checked = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].resource.active()) continue;
        // Was das Panel zeigt, muss zu dem passen, was der Tick-Durchgang geschrieben hat
        CHECK(b.efficiency == sim::resourceEfficiencyOf(w, bd, static_cast<sim::BuildingHandle>(i)));
        ++checked;
    }
    CHECK(checked >= 4); // Devlog 065: zum Start 3 Holzfaeller + 1 Fischer
}

