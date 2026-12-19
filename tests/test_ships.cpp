// Sim-Tests: test_ships (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("defs: ships laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    REQUIRE(defs.ships().size() == 1);
    CHECK(defs.ships()[0].id == "schooner");
    CHECK(defs.shipIndex("schooner") == 0);
    CHECK(defs.ships()[0].speedQ == 300); // 3 Tiles/s
    CHECK(defs.ships()[0].turnTicks == 2);
    CHECK(defs.ships()[0].holdSlots == 4);
    CHECK(defs.nav().coastPenalty == 3);
    CHECK(defs.simDefs().ships.size() == 1);
    const int pier = defs.buildingIndex("pier");
    REQUIRE(pier >= 0);
    CHECK(defs.buildings()[static_cast<usize>(pier)].pier);
}

TEST_CASE("pathfind: geradeaus, diagonal, um eine insel herum, binnensee, ziel auf land") {
    sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
    sim::NavScratch s;
    std::vector<IVec2> path;

    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 15}, {20, 15}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{20, 15});
    CHECK(walkPath(w, {2, 15}, path) == 18);

    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 2}, {12, 12}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{12, 12});

    REQUIRE(sim::findWaterPath(w, kTestNav, {5, 5}, {5, 5}, s, path));
    CHECK(path.empty());

    // Landblock x 10..14, y 8..22 zwischen Start und Ziel
    landBlock(w, {10, 8, 5, 15});
    REQUIRE(sim::findWaterPath(w, kTestNav, {5, 15}, {20, 15}, s, path));
    CHECK(path.size() >= 3); // ausweichen, vorbei, zurueck
    for (const IVec2 p : path) CHECK(sim::isNavigable(w, p.x, p.y));
    const int steps = walkPath(w, {5, 15}, path);
    CHECK(steps > 15);  // laenger als die Luftlinie
    CHECK(steps <= 40); // aber kein Irrweg
    CHECK(path.back() == IVec2{20, 15});

    // Ziel auf Land: naechstes Wasser-Tile wird angefahren
    REQUIRE(sim::findWaterPath(w, kTestNav, {5, 15}, {12, 15}, s, path));
    REQUIRE(!path.empty());
    CHECK(sim::isNavigable(w, path.back().x, path.back().y));
    CHECK(std::max(std::abs(path.back().x - 12), std::abs(path.back().y - 15)) == 3); // Blockrand (x 9 oder 15)

    // Binnensee: Wasser (25,25) rundum von Land umschlossen
    landBlock(w, {24, 24, 3, 3});
    w.at(25, 25).terrain = sim::Terrain::Water; w.at(25, 25).island = 0;
    CHECK_FALSE(sim::findWaterPath(w, kTestNav, {2, 2}, {25, 25}, s, path));
    CHECK_FALSE(sim::findWaterPath(w, kTestNav, {25, 25}, {2, 2}, s, path));
    // Start auf Land ist ungueltig
    CHECK_FALSE(sim::findWaterPath(w, kTestNav, {12, 15}, {2, 2}, s, path));
    CHECK(sim::nearestWater(w, {12, 15}, 4096) == IVec2{9, 15});
}

TEST_CASE("pathfind: kuestenabstand als kosten — offenes wasser bevorzugt, enge kanaele befahrbar") {
    // Kuestenstreifen y 0..1: der direkte Weg entlang y = 2 kostet 3x, der Umweg ueber y = 3 ist billiger
    sim::World w = makeFlatWorld(40, 12, sim::Terrain::Water);
    landBlock(w, {0, 0, 40, 2});
    sim::NavScratch s;
    std::vector<IVec2> path;
    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 2}, {37, 2}, s, path));
    REQUIRE(path.size() == 3);
    CHECK(path[0] == IVec2{3, 3});
    CHECK(path[1] == IVec2{37, 3}); // orthogonal in das Penalty-Tile (30) ist billiger als diagonal (42)
    CHECK(path[2] == IVec2{37, 2});
    // Ohne Penalty: geradeaus
    REQUIRE(sim::findWaterPath(w, sim::NavDef{1}, {2, 2}, {37, 2}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{37, 2});

    // Kanal 3 breit (y 2..4): Mitte ohne Penalty -> gerade Linie in der Mitte
    sim::World c = makeFlatWorld(40, 7, sim::Terrain::Grass);
    for (i32 y = 2; y <= 4; ++y)
        for (i32 x = 0; x < 40; ++x) { c.at(x, y).terrain = sim::Terrain::Water; c.at(x, y).island = 0; }
    REQUIRE(sim::findWaterPath(c, kTestNav, {1, 3}, {38, 3}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{38, 3});
    // Kanal 1 breit: trotz Penalty befahrbar
    for (i32 x = 0; x < 40; ++x) { c.at(x, 2).terrain = sim::Terrain::Grass; c.at(x, 2).island = 1; c.at(x, 4).terrain = sim::Terrain::Grass; c.at(x, 4).island = 1; }
    REQUIRE(sim::findWaterPath(c, kTestNav, {1, 3}, {38, 3}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{38, 3});
}

TEST_CASE("ship: bewegung exakt, ankunft ohne oszillieren, heading dreht schrittweise") {
    const std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
    const u16 ship = sim::spawnShip(w, sdefs, 0, {2, 15}, 0);
    REQUIRE(ship == 1);
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.ships[0].pos == IVec2{2500, 15500});

    // 10 Tiles geradeaus (+x): 10000 / 300 -> 34 Ticks, Position linear
    std::vector<sim::Command> cmds{sim::MoveShip{ship, {12, 15}}};
    sim::step(w, sd, cmds);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    CHECK(w.ships[0].target == IVec2{12, 15});
    CHECK(w.ships[0].pos == IVec2{2800, 15500}); // Tick 1 faehrt schon
    run(w, sd, 9);
    CHECK(w.ships[0].pos == IVec2{5500, 15500});
    run(w, sd, 23);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    CHECK(w.ships[0].pos == IVec2{12400, 15500});
    run(w, sd, 1);
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.ships[0].pos == IVec2{12500, 15500});
    CHECK(w.ships[0].path.empty());
    CHECK(w.ships[0].target == IVec2{-1, -1});
    run(w, sd, 10);
    CHECK(w.ships[0].pos == IVec2{12500, 15500}); // steht

    // Diagonal 10 Tiles: isqrt(2 * 10000^2) = 14142 -> 48 Ticks, bleibt auf der Diagonale
    sim::World d = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(d, sdefs, 0, {2, 2}, 1) == 1);
    cmds = {sim::MoveShip{1, {12, 12}}};
    sim::step(d, sd, cmds);
    run(d, sd, 46);
    CHECK(d.ships[0].state == sim::ShipState::Moving);
    CHECK(d.ships[0].pos.x == d.ships[0].pos.y);
    CHECK(d.ships[0].pos.x < 12500);
    run(d, sd, 1);
    CHECK(d.ships[0].state == sim::ShipState::Idle);
    CHECK(d.ships[0].pos == IVec2{12500, 12500});

    // Heading: 0 -> 4 (Gegenrichtung) in 4 Schritten je 2 Ticks; 1 -> 7 ueber den kuerzeren Weg (2 Schritte)
    sim::World h = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(h, sdefs, 0, {20, 15}, 0) == 1);
    cmds = {sim::MoveShip{1, {5, 15}}};
    sim::step(h, sd, cmds);
    CHECK(h.ships[0].targetHeading == 4);
    CHECK(h.ships[0].heading == 0);
    run(h, sd, 6); // Tick 7
    CHECK(h.ships[0].heading == 3);
    run(h, sd, 1); // Tick 8
    CHECK(h.ships[0].heading == 4);
    sim::World h2 = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(h2, sdefs, 0, {5, 15}, 1) == 1);
    cmds = {sim::MoveShip{1, {15, 5}}}; // +x -y = Richtung 7
    sim::step(h2, sd, cmds);
    CHECK(h2.ships[0].targetHeading == 7);
    run(h2, sd, 1);
    CHECK(h2.ships[0].heading == 0);
    run(h2, sd, 2);
    CHECK(h2.ships[0].heading == 7);
}

TEST_CASE("ship: neues ziel unterwegs, stopp auf eigenem tile, kein weg") {
    const std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(w, sdefs, 0, {2, 15}, 0) == 1);
    std::vector<sim::Command> cmds{sim::MoveShip{1, {22, 15}}};
    sim::step(w, sd, cmds);
    run(w, sd, 14); // Tick 15: x = 2500 + 15 * 300 = 7000, Tile 7 (Mitte 7500)
    CHECK(w.ships[0].pos == IVec2{7000, 15500});

    // Neues Ziel quer zur Fahrt: erst zurueck zur Tile-Mitte (500), dann 10 Tiles -> 10500 / 300 = 35 Ticks
    cmds = {sim::MoveShip{1, {7, 25}}};
    sim::step(w, sd, cmds); // Tick 16
    REQUIRE(w.ships[0].path.size() == 2);
    CHECK(w.ships[0].path[0] == IVec2{7, 15});
    CHECK(w.ships[0].path[1] == IVec2{7, 25});
    CHECK(w.ships[0].pos == IVec2{7300, 15500});
    run(w, sd, 33); // Tick 49
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    run(w, sd, 1); // Tick 50
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.ships[0].pos == IVec2{7500, 25500});

    // Neues Ziel in Fahrtrichtung: kein Zwischenstopp an der Mitte noetig (Schiff liegt auf der Linie)
    sim::World v = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(v, sdefs, 0, {2, 15}, 0) == 1);
    cmds = {sim::MoveShip{1, {22, 15}}};
    sim::step(v, sd, cmds);
    run(v, sd, 15); // Tick 16: x = 2500 + 16 * 300 = 7300 (vor der Mitte 7500, auf der Linie)
    cmds = {sim::MoveShip{1, {25, 15}}};
    sim::step(v, sd, cmds);
    REQUIRE(v.ships[0].path.size() == 1); // auf der Linie -> direkt weiter, kein Zwischenwegpunkt
    run(v, sd, 3); // 7300 + 4*300 = 8500 (Mitte 7500 wurde ohne Halt passiert)
    CHECK(v.ships[0].pos == IVec2{8500, 15500});
    // Gegenrichtung von jenseits der Mitte (8800): Linie stimmt, kein Rueckweg zur Mitte noetig
    run(v, sd, 1); // 8800
    cmds = {sim::MoveShip{1, {2, 15}}};
    sim::step(v, sd, cmds);
    REQUIRE(v.ships[0].path.size() == 1);
    CHECK(v.ships[0].path[0] == IVec2{2, 15});
    CHECK(v.ships[0].pos == IVec2{8500, 15500});

    // Stopp: Ziel = eigenes Tile
    cmds = {sim::MoveShip{1, sim::posTile(v.ships[0].pos)}};
    sim::step(v, sd, cmds);
    CHECK(v.ships[0].state == sim::ShipState::Idle);
    CHECK(v.ships[0].path.empty());
    CHECK(v.ships[0].pos == IVec2{8500, 15500});

    // Kein Weg: Binnensee -> Schiff bleibt, noPath gesetzt; naechster gueltiger Befehl loescht das Flag
    landBlock(v, {24, 24, 3, 3});
    v.at(25, 25).terrain = sim::Terrain::Water; v.at(25, 25).island = 0;
    cmds = {sim::MoveShip{1, {25, 25}}};
    sim::step(v, sd, cmds);
    CHECK(v.ships[0].state == sim::ShipState::Idle);
    CHECK(v.ships[0].noPath);
    cmds = {sim::MoveShip{1, {20, 20}}};
    sim::step(v, sd, cmds);
    CHECK(v.ships[0].state == sim::ShipState::Moving);
    CHECK_FALSE(v.ships[0].noPath);
    // Ungueltige Schiffs-Nr. wird ignoriert
    cmds = {sim::MoveShip{7, {20, 20}}};
    sim::step(v, sd, cmds);
    CHECK(v.ships.size() == 1);
}

TEST_CASE("ship: startschiff am anleger, docking bei ankunft") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    const sim::BuildingHandle kontor = place1(w, bdefs, kKontor, {2, 1}, 1); // 3x3, Kueste bei y = 0
    REQUIRE(kontor != 0);
    const sim::BuildingHandle pier = place1(w, bdefs, kPier, {3, 0}, 1);
    REQUIRE(pier != 0);

    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    const sim::Ship& s = w.ships[0];
    CHECK(s.state == sim::ShipState::Docked);
    CHECK(s.dockedAt == pier);
    CHECK(s.pos == sim::tileCenterQ({3, 0}));
    CHECK(s.heading == 6); // vom Kontor weg = -y
    CHECK(sim::pierNear(w, bdefs, {4, 0}) == pier);
    CHECK(sim::pierNear(w, bdefs, {0, 0}) == 0);

    // Wegfahren (3 Tiles nach -x: 3000 / 300 = 10 Ticks) -> Idle, kein Anleger in der Naehe
    std::vector<sim::Command> cmds{sim::MoveShip{1, {0, 0}}};
    sim::step(w, sd, cmds);
    CHECK(s.state == sim::ShipState::Moving);
    CHECK(s.dockedAt == 0);
    run(w, sd, 9);
    CHECK(s.state == sim::ShipState::Idle);
    CHECK(s.pos == sim::tileCenterQ({0, 0}));
    // Zurueck neben den Anleger -> Docked
    cmds = {sim::MoveShip{1, {2, 0}}};
    sim::step(w, sd, cmds);
    run(w, sd, 6);
    CHECK(s.state == sim::ShipState::Docked);
    CHECK(s.dockedAt == pier);
    // Insel ohne Kontor: kein Startschiff
    CHECK(sim::placeStartShip(w, bdefs, sdefs, 0, 2) == 0);
    // Kontor ohne Anleger: Wasser neben dem Kontor, Idle
    sim::World k = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { k.at(x, 0).terrain = sim::Terrain::Water; k.at(x, 0).island = 0; }
    REQUIRE(place1(k, bdefs, kKontor, {2, 1}, 1) != 0);
    REQUIRE(sim::placeStartShip(k, bdefs, sdefs, 0, 1) == 1);
    CHECK(k.ships[0].state == sim::ShipState::Idle);
    CHECK(sim::isNavigable(k, sim::posTile(k.ships[0].pos).x, sim::posTile(k.ships[0].pos).y));
}

TEST_CASE("ship: strandet nie — zufaellige ziele auf der echten karte (property)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const int kontor = defs.buildingIndex("kontor"), pier = defs.buildingIndex("pier");
    REQUIRE(sim::placeStartKontor(w, sd.buildings, static_cast<u16>(kontor), static_cast<u16>(pier), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    REQUIRE(sim::placeStartShip(w, sd.buildings, sd.ships, 0, 1) == 1);
    CHECK(w.ships[0].state == sim::ShipState::Docked);

    Rng rng(42);
    int trips = 0, unreachable = 0, landTargets = 0;
    u64 totalTicks = 0;
    for (int i = 0; i < 200; ++i) {
        const IVec2 target{rng.range(0, w.size.x), rng.range(0, w.size.y)};
        if (!sim::isNavigable(w, target.x, target.y)) ++landTargets;
        std::vector<sim::Command> cmds{sim::MoveShip{1, target}};
        sim::step(w, sd, cmds);
        const sim::Ship& s = w.ships[0];
        if (s.noPath) { ++unreachable; continue; }
        // Schranke: Pfadlaenge / Geschwindigkeit + Reserve (Ankunft, sonst "haengt")
        i64 lenQ = 0;
        IVec2 prev = sim::posTile(s.pos);
        for (const IVec2 wp : s.path) {
            const i64 dx = static_cast<i64>(wp.x - prev.x) * sim::kPosScale, dy = static_cast<i64>(wp.y - prev.y) * sim::kPosScale;
            lenQ += sim::isqrt(dx * dx + dy * dy);
            prev = wp;
        }
        const u64 bound = static_cast<u64>(lenQ / 300) + 8;
        walkPath(w, sim::posTile(w.ships[0].pos), s.path); // nur Wasser, keine Ecke geschnitten
        u64 t = 0;
        for (; t < bound && s.state == sim::ShipState::Moving; ++t) {
            sim::step(w, sd, sim::kNoCommands);
            const IVec2 tile = sim::posTile(s.pos);
            REQUIRE(sim::isNavigable(w, tile.x, tile.y));
        }
        REQUIRE(s.state != sim::ShipState::Moving); // angekommen innerhalb der Schranke
        CHECK(sim::posTile(s.pos) == sim::nearestWater(w, target, sd.navDef().waterSearchRadius));
        totalTicks += t;
        ++trips;
    }
    CHECK(trips + unreachable == 200);
    CHECK(trips >= 150);       // die Karte ist ueberwiegend offenes Meer
    CHECK(landTargets > 0);    // Land-Ziele kamen vor und wurden umgelenkt
    CHECK(unreachable <= 10);  // hoechstens ein paar eingeschlossene Wasser-Tiles
    CHECK(totalTicks > 0);
}

TEST_CASE("ship: determinismus und hash") {
    const std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    auto make = [&]() {
        sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
        landBlock(w, {12, 10, 4, 10});
        return w;
    };
    sim::World a = make(), b = make();
    const u64 h0 = sim::worldHash(a);
    REQUIRE(sim::spawnShip(a, sdefs, 0, {2, 15}, 0) == 1);
    REQUIRE(sim::spawnShip(b, sdefs, 0, {2, 15}, 0) == 1);
    CHECK(sim::worldHash(a) != h0); // Schiffe sind Sim-Zustand
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    const std::vector<sim::Command> c1{sim::MoveShip{1, {25, 15}}}, c2{sim::MoveShip{1, {5, 5}}};
    sim::step(a, sd, c1); sim::step(b, sd, c1);
    run(a, sd, 20); run(b, sd, 20);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    const u64 mid = sim::worldHash(a);
    sim::step(a, sd, c2); sim::step(b, sd, c2);
    run(a, sd, 100); run(b, sd, 100);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(sim::worldHash(a) != mid);
    CHECK(a.ships[0].state == sim::ShipState::Idle);
    CHECK(a.ships[0].pos == sim::tileCenterQ({5, 5}));
    CHECK(b.ships[0].pos == a.ships[0].pos);
    CHECK(b.ships[0].heading == a.ships[0].heading);
}

TEST_CASE("defs: m7 defs laden (tabak, zucker, brennerei, kontor-kosten, zeitleiste)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const int tf = defs.buildingIndex("farm_tobacco"), tfield = defs.buildingIndex("field_tobacco");
    const int sf = defs.buildingIndex("farm_sugar"), sfield = defs.buildingIndex("field_sugar");
    const int di = defs.buildingIndex("distillery"), k = defs.buildingIndex("kontor");
    REQUIRE(tf >= 0); REQUIRE(tfield >= 0); REQUIRE(sf >= 0); REQUIRE(sfield >= 0); REQUIRE(di >= 0); REQUIRE(k >= 0);
    const auto& b = defs.buildings();
    CHECK(b[static_cast<usize>(tf)].fertilityGood == defs.goodIndex("tobacco"));
    CHECK(b[static_cast<usize>(sf)].fertilityGood == defs.goodIndex("sugar"));
    CHECK(b[static_cast<usize>(tfield)].field);
    CHECK(b[static_cast<usize>(tfield)].fieldFor == tf);
    CHECK(b[static_cast<usize>(sfield)].fieldFor == sf);
    REQUIRE(b[static_cast<usize>(tf)].resource.buildingDefs.size() == 1);
    CHECK(b[static_cast<usize>(tf)].resource.buildingDefs[0] == static_cast<u16>(tfield));
    CHECK(b[static_cast<usize>(tf)].production.outputGood == defs.goodIndex("tobacco"));
    // Devlog 095: the tobacco farm rolls its tobacco in paper, 2 in 600 ticks (2 a minute, enough for 200 residents) ...
    CHECK(b[static_cast<usize>(tf)].production.cycleTicks == 600);
    CHECK(b[static_cast<usize>(tf)].production.outputAmount == 2);
    CHECK(b[static_cast<usize>(tf)].production.inputs == std::vector<sim::GoodAmount>{{defs.goodIndex("paper"), 1}});
    CHECK(b[static_cast<usize>(tf)].carts == 1); // the first farm with a cart of its own
    // ... and the distillery burns coal: 2 sugar cane and 1 coal make 2 alcohol in 480 ticks (2.5 a minute, enough for 250)
    const auto& in = b[static_cast<usize>(di)].production.inputs;
    REQUIRE(in.size() == 2);
    CHECK(std::count(in.begin(), in.end(), sim::GoodAmount{defs.goodIndex("sugar"), 2}) == 1);
    CHECK(std::count(in.begin(), in.end(), sim::GoodAmount{defs.goodIndex("coal"), 1}) == 1);
    CHECK(b[static_cast<usize>(di)].production.outputGood == defs.goodIndex("alcohol"));
    CHECK(b[static_cast<usize>(di)].production.outputAmount == 2);
    CHECK(b[static_cast<usize>(di)].production.cycleTicks == 480);
    CHECK(b[static_cast<usize>(di)].carts == 1);
    CHECK(b[static_cast<usize>(k)].cost.money == 500);
    REQUIRE(b[static_cast<usize>(k)].cost.materials.size() == 2);
    auto hasAmount = [](const std::vector<sim::GoodAmount>& v, sim::GoodAmount g) { return std::find(v.begin(), v.end(), g) != v.end(); }; // JSON-Objekte kommen alphabetisch
    CHECK(hasAmount(b[static_cast<usize>(k)].cost.materials, {defs.goodIndex("wood"), 20}));
    CHECK(hasAmount(b[static_cast<usize>(k)].cost.materials, {defs.goodIndex("tools"), 5}));
    CHECK_FALSE(b[static_cast<usize>(k)].buildable);
    CHECK(defs.nav().foundRadius == 4);
    CHECK(sim::kontorDefIndex(defs.buildingDefs()) == k);
    CHECK(sim::pierDefIndex(defs.buildingDefs()) == defs.buildingIndex("pier"));

    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    REQUIRE(sc.timeline.size() >= 5);
    for (usize i = 1; i < sc.timeline.size(); ++i) CHECK(sc.timeline[i - 1].tick <= sc.timeline[i].tick);
    using K = sim::TimelineStep::Kind;
    // Devlog 065: vorne stehen die build-Etappen der Heimatsiedlung (Start mit 20 Holz), danach die Kolonie
    usize k0 = 0;
    while (k0 < sc.timeline.size() && sc.timeline[k0].kind == K::Build && sc.timeline[k0].island == 1) ++k0;
    CHECK(k0 >= 5);
    REQUIRE(sc.timeline.size() >= k0 + 5);
    const sim::TimelineStep* t = sc.timeline.data() + k0;
    CHECK(t[0].kind == K::Load);
    REQUIRE(t[0].goods.size() == 3);
    CHECK(hasAmount(t[0].goods, {defs.goodIndex("wood"), 40}));
    CHECK(hasAmount(t[0].goods, {defs.goodIndex("tools"), 9}));  // Devlog 095: trading post 5, distillery 2, safflower farm 2
    CHECK(hasAmount(t[0].goods, {defs.goodIndex("bricks"), 8})); // the safflower farm costs 4
    CHECK(t[1].kind == K::Sail);
    CHECK(t[1].island == 2);
    CHECK(t[2].kind == K::Found);
    CHECK(t[2].island == 2);
    CHECK(t[3].kind == K::Unload);
    CHECK(t[4].kind == K::Build);
    CHECK(t[4].island == 2);
    CHECK(t[4].items.size() == 4); // sugar cane farm, fields, distillery and, since Devlog 095, the charcoal burner for its coal
    CHECK(t[4].ensure);
}

TEST_CASE("ship: laderaum transfer round-trip am kontor-anleger") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    REQUIRE(place1(w, bdefs, kKontor, {2, 1}, 1) != 0);
    REQUIRE(place1(w, bdefs, kPier, {3, 0}, 1) != 0);
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    sim::World w2 = w; // Determinismus
    auto& stock = w.islands[0].city(1).stock;
    stock[gWood] = 100; stock[gTools] = 20; stock[gFish] = 30; stock[gGrain] = 20;
    w2.islands[0].city(1).stock = stock;
    const sim::Ship& s = w.ships[0];
    REQUIRE(sim::dockedIsland(w, bdefs, s) == 1);
    CHECK(sim::holdFree(s, sdefs[0], gWood) == 200); // 4 leere Slots x 50

    std::vector<sim::Command> cmds{sim::Transfer{1, gWood, 30}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(s.hold[0].good == gWood); CHECK(s.hold[0].amount == 30); CHECK(stock[gWood] == 70);
    cmds = {sim::Transfer{1, gWood, 30}}; // fuellt Slot 0 auf 50, Rest 10 in Slot 1
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(s.hold[0].amount == 50); CHECK(s.hold[1].good == gWood); CHECK(s.hold[1].amount == 10); CHECK(stock[gWood] == 40);
    CHECK(sim::holdTotal(s, gWood) == 60);
    cmds = {sim::Transfer{1, gTools, 10}, sim::Transfer{1, gFish, 5}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(s.hold[2].good == gTools); CHECK(s.hold[2].amount == 10); CHECK(stock[gTools] == 10);
    CHECK(s.hold[3].good == gFish); CHECK(s.hold[3].amount == 5); CHECK(stock[gFish] == 25);
    cmds = {sim::Transfer{1, gGrain, 5}}; // kein freier Slot
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(sim::holdTotal(s, gGrain) == 0); CHECK(stock[gGrain] == 20);
    cmds = {sim::Transfer{1, gWood, 40}}; // Holz-Slots voll? Slot 1 hat noch 40 Platz
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(sim::holdTotal(s, gWood) == 100); CHECK(stock[gWood] == 0);
    cmds = {sim::Transfer{1, gWood, 10}}; // Lager leer -> nichts
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(sim::holdTotal(s, gWood) == 100);

    // Entladen: alles Holz zurueck, Slots werden frei; Werkzeug ueber Bestand -> nur 10; Fisch ueber Kapazitaet -> geclampt
    cmds = {sim::Transfer{1, gWood, -100}, sim::Transfer{1, gTools, -100}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(stock[gWood] == 100); CHECK(stock[gTools] == 20);
    CHECK(s.hold[0].good == -1); CHECK(s.hold[1].good == -1); CHECK(s.hold[2].good == -1);
    CHECK(sim::holdTotal(s, gTools) == 0);
    stock[gFish] = 98; w2.islands[0].city(1).stock[gFish] = 98;
    cmds = {sim::Transfer{1, gFish, -5}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(stock[gFish] == 100); CHECK(sim::holdTotal(s, gFish) == 3);
    CHECK(sim::worldHash(w) == sim::worldHash(w2));

    // Nicht gedockt: Transfer wird ignoriert
    cmds = {sim::MoveShip{1, {0, 0}}};
    sim::step(w, sd, cmds);
    run(w, sd, 12);
    REQUIRE(s.state == sim::ShipState::Idle);
    cmds = {sim::Transfer{1, gWood, 10}};
    sim::step(w, sd, cmds);
    CHECK(sim::holdTotal(s, gWood) == 0); CHECK(stock[gWood] == 100);
    // Ungueltige Ware / Menge 0 / falsche Schiffs-Nr.: ignoriert, kein Absturz
    cmds = {sim::Transfer{1, -1, 10}, sim::Transfer{1, gWood, 0}, sim::Transfer{9, gWood, 10}};
    sim::step(w, sd, cmds);
    CHECK(stock[gWood] == 100);
}

TEST_CASE("ship: kontor gruenden auf der zweiten insel") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    w.islands[0].city(1).stock[gWood] = 100; w.islands[0].city(1).stock[gTools] = 20;
    const sim::Ship& s = w.ships[0];
    CHECK(s.state == sim::ShipState::Docked);

    IVec2 originB, pierB;
    REQUIRE(sim::kontorSpot(w, bdefs, 2, kP1, originB, pierB));
    CHECK(pierB.x >= 0);
    CHECK(sim::isNavigable(w, pierB.x, pierB.y));
    CHECK(w.at(originB.x, originB.y).island == 2);
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::ShipTooFar); // Schiff liegt an A
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, {0, 0}) == sim::PlaceError::BadTerrain);   // Wasser
    // Auf A (besiedelt) an einem gueltigen Platz: IslandSettled hat Vorrang vor der Distanz
    IVec2 originA, pierA;
    REQUIRE(sim::kontorSpot(w, bdefs, 1, kP1, originA, pierA)); // findet einen anderen Platz (der erste ist belegt)
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originA) == sim::PlaceError::IslandSettled);

    // Hinfahren (Wasserstrasse y = 5 zwischen den Inseln), ohne Material
    std::vector<sim::Command> cmds{sim::MoveShip{1, pierB}};
    sim::step(w, sd, cmds);
    for (int t = 0; t < 300 && s.state == sim::ShipState::Moving; ++t) run(w, sd, 1);
    REQUIRE(s.state == sim::ShipState::Idle);
    CHECK(sim::posTile(s.pos) == pierB);
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::NoMaterials);
    sim::loadHold(w.ships[0], sdefs[0], gWood, 30);
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::NoMaterials); // Werkzeug fehlt
    sim::loadHold(w.ships[0], sdefs[0], gTools, 5);
    u8 isl = 0;
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB, &isl) == sim::PlaceError::None);
    CHECK(isl == 2);
    // Zu weit: Platz am anderen Ende von B waere > foundRadius -> ShipTooFar (falls dort ueberhaupt Kueste ist)
    CHECK(sim::footprintDistance(pierB, {1, 1}, originB, {3, 3}) <= kTestNav.foundRadius);

    const i64 moneyBefore = w.player(1).money;
    cmds = {sim::FoundKontor{1, originB}};
    sim::step(w, sd, cmds);
    const sim::Building* kB = w.building(w.islands[1].city(1).kontor);
    REQUIRE(kB != nullptr);
    CHECK(kB->origin == originB);
    CHECK(kB->def == kKontor);
    CHECK(kB->island == 2);
    CHECK(w.player(1).money == moneyBefore - bdefs[kKontor].cost.money);
    CHECK(sim::holdTotal(s, gWood) == 10);
    CHECK(sim::holdTotal(s, gTools) == 0);
    const sim::BuildingHandle pierHandle = sim::pierNear(w, bdefs, pierB);
    REQUIRE(pierHandle != 0);
    CHECK(w.buildings[pierHandle].origin == pierB);
    CHECK(s.state == sim::ShipState::Docked);
    CHECK(s.dockedAt == pierHandle);
    CHECK(sim::dockedIsland(w, bdefs, s) == 2);
    CHECK(sim::islandCapacity(w, bdefs, 2, kP1) == 100);
    // Nochmal gruenden: Insel schon besiedelt (auch an einem anderen Platz)
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::Occupied);
    cmds = {sim::FoundKontor{1, {originB.x + 4, originB.y}}};
    const u64 hBefore = sim::worldHash(w);
    sim::step(w, sd, cmds);
    CHECK(w.islands[1].city(1).kontor == w.at(originB.x, originB.y).building);
    CHECK(sim::worldHash(w) != hBefore); // ein Tick ist vergangen, aber kein zweites Kontor
    int kontors = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) if (w.buildings[i].alive && w.buildings[i].def == kKontor) ++kontors;
    CHECK(kontors == 2);

    // Bauen auf B: Material muss im B-Lager liegen -> per Transfer entladen
    const IVec2 farmAt{originB.x, originB.y + 4}; // suedlich des Kontors im Landblock
    REQUIRE(w.at(farmAt.x, farmAt.y).island == 2);
    CHECK(canPlace1(w, bdefs, kTobaccoFarm, farmAt) == sim::PlaceError::NoMaterials);
    cmds = {sim::Transfer{1, gWood, -10}};
    sim::step(w, sd, cmds);
    CHECK(w.islands[1].city(1).stock[gWood] == 10);
    CHECK(canPlace1(w, bdefs, kTobaccoFarm, farmAt) == sim::PlaceError::None);
    CHECK(canPlace1(w, bdefs, kSugarFarm, farmAt) == sim::PlaceError::None); // Insel B: Tabak + Zucker
    cmds = {sim::PlaceBuilding{kTobaccoFarm, farmAt}};
    sim::step(w, sd, cmds);
    REQUIRE(w.buildingAt(farmAt.x, farmAt.y) != nullptr);
    CHECK(w.islands[1].city(1).stock[gWood] == 6);
    CHECK(canPlace1(w, bdefs, kTobaccoField, {farmAt.x - 2, farmAt.y}) == sim::PlaceError::None);        // im Radius 3
    CHECK(canPlace1(w, bdefs, kTobaccoField, {farmAt.x + 7, farmAt.y}) == sim::PlaceError::NoResourceOwner); // ausserhalb
    // Fruchtbarkeit: Tabakfarm auf A geht nicht
    CHECK(canPlace1(w, bdefs, kTobaccoFarm, {originA.x, originA.y}) == sim::PlaceError::NoFertility);
}

TEST_CASE("scenario: zeitleiste mit symbolischen zielen") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    IVec2 originB, pierB;
    REQUIRE(sim::kontorSpot(w, bdefs, 2, kP1, originB, pierB));

    using K = sim::TimelineStep::Kind;
    sim::Scenario sc;
    auto step = [&](u64 tick, K kind, u8 island) { sim::TimelineStep st; st.tick = tick; st.kind = kind; st.island = island; sc.timeline.push_back(st); return &sc.timeline.back(); };
    step(5, K::Sail, 2);
    step(7, K::Found, 2);
    step(9, K::Load, 0)->goods = {{gWood, 10}};
    step(11, K::Unload, 0)->goods = {{gWood, 10}, {gTools, 2}};
    step(13, K::Build, 2)->items = {{kTobaccoFarm, 1}};
    step(15, K::Sail, 1);
    sim::TimelineStep tileStep; tileStep.tick = 17; tileStep.kind = K::Sail; tileStep.tile = {20, 3}; sc.timeline.push_back(tileStep);

    std::vector<sim::Command> out;
    sim::timelineCommands(w, sd, sc, 4, 1, out);
    CHECK(out.empty());
    sim::timelineCommands(w, sd, sc, 5, 1, out);
    REQUIRE(out.size() == 1);
    REQUIRE(cmdAs<sim::MoveShip>(out[0]) != nullptr);
    CHECK(cmdAs<sim::MoveShip>(out[0])->target == pierB); // unbesiedelt: prospektiver Anleger
    CHECK(cmdAs<sim::MoveShip>(out[0])->ship == 1);
    out.clear();
    sim::timelineCommands(w, sd, sc, 7, 1, out);
    REQUIRE(out.size() == 1);
    REQUIRE(cmdAs<sim::FoundKontor>(out[0]) != nullptr);
    CHECK(cmdAs<sim::FoundKontor>(out[0])->origin == originB);
    out.clear();
    sim::timelineCommands(w, sd, sc, 9, 1, out);
    REQUIRE(out.size() == 1);
    CHECK(cmdAs<sim::Transfer>(out[0])->good == gWood);
    CHECK(cmdAs<sim::Transfer>(out[0])->amount == 10);
    out.clear();
    sim::timelineCommands(w, sd, sc, 11, 1, out);
    REQUIRE(out.size() == 2);
    CHECK(cmdAs<sim::Transfer>(out[0])->amount == -10);
    CHECK(cmdAs<sim::Transfer>(out[1])->good == gTools);
    CHECK(cmdAs<sim::Transfer>(out[1])->amount == -2);
    out.clear();
    sim::timelineCommands(w, sd, sc, 13, 1, out);
    CHECK(out.empty()); // Insel B hat noch kein Kontor -> buildSettlement liefert nichts
    out.clear();
    sim::timelineCommands(w, sd, sc, 15, 1, out);
    REQUIRE(out.size() == 1);
    IVec2 originA, pierA;
    (void)originA; (void)pierA;
    const sim::Building* kA = w.building(w.islands[0].city(1).kontor);
    REQUIRE(kA != nullptr);
    CHECK(sim::pierNear(w, bdefs, cmdAs<sim::MoveShip>(out[0])->target) != 0); // besiedelt: echter Anleger
    out.clear();
    sim::timelineCommands(w, sd, sc, 17, 1, out);
    REQUIRE(out.size() == 1);
    CHECK(cmdAs<sim::MoveShip>(out[0])->target == IVec2{20, 3});

    // Nach der Gruendung: Sail 2 zielt auf den echten Anleger, Build liefert Bauten (Material im B-Lager)
    REQUIRE(place1(w, bdefs, kKontor, originB, 2) != 0);
    REQUIRE(sim::placePierNextTo(w, bdefs, originB, {3, 3}, 2, kPier, kP1) != 0);
    w.islands[1].city(1).stock[gWood] = 20;
    out.clear();
    sim::timelineCommands(w, sd, sc, 5, 1, out);
    REQUIRE(out.size() == 1);
    CHECK(sim::pierNear(w, bdefs, cmdAs<sim::MoveShip>(out[0])->target) == w.at(cmdAs<sim::MoveShip>(out[0])->target.x, cmdAs<sim::MoveShip>(out[0])->target.y).building);
    out.clear();
    sim::timelineCommands(w, sd, sc, 13, 1, out);
    REQUIRE(!out.empty());
    bool farm = false;
    for (const sim::Command& c : out)
        if (const auto* p = cmdAs<sim::PlaceBuilding>(c); p && p->def == kTobaccoFarm) farm = true;
    CHECK(farm);
}

TEST_CASE("demo: bis zum ersten buerger in <= 40 spielminuten (zeitleiste, deterministisch)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    REQUIRE(!sc.timeline.empty());
    const int safflower = defs.goodIndex("safflower"), alcohol = defs.goodIndex("alcohol");

    auto play = [&](u64 ticks, u64& firstCitizen, i32& maxImport, u64& kontorBTick) {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::placeStartKontor(w, sd.buildings, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
        sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
        REQUIRE(sim::placeStartShip(w, sd.buildings, sd.ships, 0, 1) == 1);
        std::vector<sim::Command> cmds = sim::buildSettlement(w, sd.buildings, sc);
        firstCitizen = 0; maxImport = 0; kontorBTick = 0;
        for (u64 t = 0; t < ticks; ++t) {
            sim::timelineCommands(w, sd, sc, w.tick, 1, cmds);
            sim::step(w, sd, cmds);
            cmds.clear();
            if (!kontorBTick && w.islands[1].city(1).kontor) kontorBTick = w.tick;
            maxImport = std::max(maxImport, w.islands[0].city(1).stock[static_cast<usize>(safflower)] + w.islands[0].city(1).stock[static_cast<usize>(alcohol)]);
            if (!firstCitizen)
                for (usize i = 1; i < w.buildings.size(); ++i)
                    if (w.buildings[i].alive && w.buildings[i].tier >= 2 && w.buildings[i].residents > 0) { firstCitizen = w.tick; break; }
        }
        return w;
    };
    const auto t0 = std::chrono::steady_clock::now();
    u64 first1 = 0, first2 = 0, kb1 = 0, kb2 = 0;
    i32 imp1 = 0, imp2 = 0;
    // Devlog 095: 40 instead of 32 minutes (Devlog 089: 32 instead of 25). Settlers advance with kites now: the chain opens at
    // 100 settlers, the safflower comes from the colony, and in this world without villages the first citizen comes after 37.0 minutes (before: 29.6).
    const sim::World a = play(40 * sim::kTicksPerMinute, first1, imp1, kb1);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    const sim::World b = play(40 * sim::kTicksPerMinute, first2, imp2, kb2);
    INFO("Kontor B bei Tick ", kb1, ", Import max ", imp1, ", erster Buerger bei Tick ", first1, ", Geld ", a.player(1).money);
    CHECK(kb1 > 0);
    CHECK(kb1 < 14500); // Devlog 089: founds at tick 14000 (Devlog 065: 10100), once the home chains stand and the wood is there
    CHECK(imp1 > 0);
    CHECK(first1 > 0);
    CHECK(first1 <= 40 * sim::kTicksPerMinute);
    CHECK(a.player(1).money > 0);
    CHECK(a.ships[0].route.active); // Zeitleiste endet mit einer Handelsroute (M9): das Schiff pendelt weiter
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(first1 == first2);
    CHECK(sec < 5.0 * kTimeBudgetScale);
}

TEST_CASE("route: islandPier findet den anleger, sonst 0") {
    RouteWorld rw;
    const sim::BuildingHandle pA = sim::islandPier(rw.w, rw.bdefs, 1, kP1), pB = sim::islandPier(rw.w, rw.bdefs, 2, kP1);
    REQUIRE(pA != 0);
    REQUIRE(pB != 0);
    CHECK(rw.bdefs[rw.w.buildings[pA].def].pier);
    CHECK(rw.w.buildings[pA].island == 1);
    CHECK(rw.w.buildings[pB].island == 2);
    CHECK(sim::islandPier(rw.w, rw.bdefs, 0, kP1) == 0);
    CHECK(sim::islandPier(rw.w, rw.bdefs, 3, kP1) == 0);
    CHECK(rw.w.ships[0].dockedAt == pA);
}

TEST_CASE("route: holz A->B, tabak B->A ueber zwei umlaeufe, deterministisch") {
    RouteWorld rw;
    sim::World& w = rw.w;
    sim::World w2 = w;
    const sim::Ship& s = w.ships[0];
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    sim::step(w2, rw.sd, cmds);
    // Schiff lag schon an Stop 1 -> Umschlag im selben Tick: 50 Holz an Bord, Liegezeit laeuft
    CHECK(s.route.active);
    CHECK(sim::holdTotal(s, gWood) == 50);
    CHECK(w.islands[0].city(1).stock[gWood] == 50);
    CHECK(s.route.next == 1);
    CHECK(s.route.timer == sim::kRouteDwellTicks);
    // Liegezeit: Schiff bleibt gedockt, dann Abfahrt
    run(w, rw.sd, sim::kRouteDwellTicks);
    CHECK(s.state == sim::ShipState::Docked);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(s.state == sim::ShipState::Moving);
    CHECK(s.target == w.buildings[sim::islandPier(w, rw.bdefs, 2, kP1)].origin);
    // Ankunft an B: Holz entladen, Tabak geladen
    REQUIRE(rw.runUntilDocked(2) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands); // Umschlag-Tick
    CHECK(w.islands[1].city(1).stock[gWood] == 50);
    CHECK(sim::holdTotal(s, gWood) == 0);
    CHECK(sim::holdTotal(s, gTobacco) == 50);
    CHECK(w.islands[1].city(1).stock[gTobacco] == 10);
    CHECK(s.route.next == 0);
    // Zurueck nach A: Tabak entladen, Holz nachgeladen (nur noch 50 im Lager)
    run(w, rw.sd, sim::kRouteDwellTicks + 1);
    REQUIRE(rw.runUntilDocked(1) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(w.islands[0].city(1).stock[gTobacco] == 50);
    CHECK(sim::holdTotal(s, gTobacco) == 0);
    CHECK(sim::holdTotal(s, gWood) == 50);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);
    // Zweiter Umlauf: B bekommt weitere 50 Holz, Tabak reicht nur noch fuer 10
    run(w, rw.sd, sim::kRouteDwellTicks + 1);
    REQUIRE(rw.runUntilDocked(2) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(w.islands[1].city(1).stock[gWood] == 100);
    CHECK(sim::holdTotal(s, gTobacco) == 10);
    CHECK(w.islands[1].city(1).stock[gTobacco] == 0);
    // Determinismus: zweite Welt identisch fahren
    while (w2.tick < w.tick) sim::step(w2, rw.sd, sim::kNoCommands);
    CHECK(sim::worldHash(w) == sim::worldHash(w2));
}

TEST_CASE("route: manueller fahrbefehl stoppt die route, konfiguration bleibt") {
    RouteWorld rw;
    sim::World& w = rw.w;
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    run(w, rw.sd, sim::kRouteDwellTicks + 5);
    REQUIRE(w.ships[0].state == sim::ShipState::Moving);
    cmds = {sim::MoveShip{1, {20, 2}}};
    sim::step(w, rw.sd, cmds);
    CHECK_FALSE(w.ships[0].route.active);
    CHECK(w.ships[0].route.stops[1].island == 2); // Konfiguration erhalten
    const i32 woodA = w.islands[0].city(1).stock[gWood], woodB = w.islands[1].city(1).stock[gWood];
    run(w, rw.sd, 300);
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.islands[0].city(1).stock[gWood] == woodA);
    CHECK(w.islands[1].city(1).stock[gWood] == woodB);
    // Wieder starten: faehrt den naechsten Stop an
    cmds = {sim::SetRoute{1, w.ships[0].route}};
    std::get<sim::SetRoute>(cmds[0]).route.active = true;
    sim::step(w, rw.sd, cmds);
    CHECK(w.ships[0].route.active);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    // ClearRoute loescht alles
    cmds = {sim::ClearRoute{1}};
    sim::step(w, rw.sd, cmds);
    CHECK_FALSE(w.ships[0].route.active);
    CHECK(w.ships[0].route.stops[0].island == 0);
    CHECK(w.ships[0].route.stops[1].goods.empty());
}

TEST_CASE("route: save/load mitten auf der fahrt") {
    RouteWorld rw;
    sim::World& w = rw.w;
    const data::SaveDefs saveDefs = makeTestSaveDefs(rw.bdefs, rw.sdefs, nullptr);
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    run(w, rw.sd, sim::kRouteDwellTicks + 8);
    REQUIRE(w.ships[0].state == sim::ShipState::Moving);
    REQUIRE(w.ships[0].route.active);
    const nlohmann::json doc = data::worldToJson(w, saveDefs, {});
    CHECK(doc["version"] == data::kSaveVersion);
    CHECK(doc["world"]["ships"][0]["route"]["active"] == true);
    CHECK(doc["world"]["ships"][0]["route"]["next"] == 1);
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["island"] == 2);
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["goods"][1]["good"] == "tobacco");
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["goods"][1]["amount"] == 50);
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.ships[0].route.stops[0].goods == w.ships[0].route.stops[0].goods);
    run(w, rw.sd, 400);
    run(r, rw.sd, 400);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.islands[1].city(1).stock[gWood] == w.islands[1].city(1).stock[gWood]);
    CHECK(r.islands[1].city(1).stock[gWood] >= 50); // mindestens eine Lieferung in 400 Ticks (tatsaechlich zwei)
    // Version 1 wird abgelehnt
    nlohmann::json old = doc;
    old["version"] = 1;
    CHECK(data::worldFromJson(old, saveDefs, r, meta) == data::LoadError::Version);
}

TEST_CASE("route: validierung lehnt ungueltige routen ab") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    sim::TradeRoute r;
    r.active = true;
    r.stops[0] = {1, {{gWood, 50}}};
    r.stops[1] = {2, {{gWood, -50}}};
    const char* why = nullptr;
    CHECK_FALSE(sim::validateRoute(w, sd, 1, r, &why)); // B unbesiedelt
    CHECK(std::string(why) == "no trading post of yours there");
    sim::World ref = w;
    std::vector<sim::Command> cmds{sim::SetRoute{1, r}};
    sim::step(w, sd, cmds);
    sim::step(ref, sd, sim::kNoCommands);
    CHECK_FALSE(w.ships[0].route.active);
    CHECK(sim::worldHash(w) == sim::worldHash(ref)); // ignoriert, Welt unveraendert
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 2, kP1));
    CHECK(sim::validateRoute(w, sd, 1, r, &why));
    sim::TradeRoute bad = r;
    bad.stops[1].island = 1;
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    CHECK(std::string(why) == "both stops on the same island");
    bad = r; bad.stops[0].goods = {{-1, 10}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    bad = r; bad.stops[0].goods = {{gWood, 0}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    bad = r; bad.stops[0].goods = {{gWood, 500}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    bad = r; bad.stops[0].goods = {{gWood, 10}, {gWood, 20}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    CHECK_FALSE(sim::validateRoute(w, sd, 9, r, &why));
    CHECK_FALSE(sim::validateRoute(w, sd, 0, r, &why));
}

TEST_CASE("route: kein weg -> retry, laeuft weiter, sobald der kanal frei ist") {
    RouteWorld rw;
    sim::World& w = rw.w;
    // Kanal zwischen den Inseln komplett sperren (Landstreifen ueber die ganze Hoehe)
    landBlock(w, {19, 0, 2, 20}, 1);
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    run(w, rw.sd, sim::kRouteDwellTicks + 1);
    CHECK(w.ships[0].state == sim::ShipState::Docked); // kein Weg: bleibt liegen
    CHECK(w.ships[0].noPath);
    CHECK(w.ships[0].route.active);
    CHECK(w.ships[0].route.timer == sim::kRouteRetryTicks);
    run(w, rw.sd, sim::kRouteRetryTicks);
    CHECK(w.ships[0].route.timer == 0);
    // Kanal oeffnen
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 19; x < 21; ++x) { w.at(x, y).terrain = sim::Terrain::Water; w.at(x, y).island = 0; }
    run(w, rw.sd, 2);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    REQUIRE(rw.runUntilDocked(2) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(w.islands[1].city(1).stock[gWood] == 50);
}

