// Sim-Tests: test_save (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("save: round-trip auf der echten karte (demo, abriss, karren, schiff unterwegs)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    const data::SaveDefs saveDefs = defs.saveDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    REQUIRE(sim::placeStartShip(w, bd, defs.shipDefs(), 0, 1) == 1);
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);
    auto stepTimeline = [&](sim::World& world, std::vector<sim::Command>& c) {
        sim::timelineCommands(world, sd, sc, world.tick, 1, c);
        sim::step(world, sd, c);
        c.clear();
    };
    const auto t0 = std::chrono::steady_clock::now();
    stepTimeline(w, cmds);
    // Until shortly after setting sail for Suedgold (timeline since Devlog 089: load 13200, sail 13300): ship under way, carts moving
    while (w.tick < 13400) stepTimeline(w, cmds);
    REQUIRE(w.ships[0].state == sim::ShipState::Moving);
    // Einen Betrieb abreissen -> Free-List nicht leer, tote Slots im Vektor
    u16 victim = 0;
    for (usize h = 1; h < w.buildings.size() && !victim; ++h)
        if (w.buildings[h].alive && bd[w.buildings[h].def].production.active() && !bd[w.buildings[h].def].indestructible) victim = static_cast<u16>(h);
    REQUIRE(victim != 0);
    cmds.push_back(sim::Demolish{w.buildings[victim].origin});
    stepTimeline(w, cmds);
    REQUIRE(w.freeHead == victim);
    bool cartsMoving = false;
    for (const sim::Cart& c : w.carts) cartsMoving |= c.state != sim::CartState::Idle;
    CHECK(cartsMoving);

    const u64 h0 = sim::worldHash(w);
    const data::SaveMeta metaIn{true, 2, 123.5f, -40.f, 3, 2.f};
    const nlohmann::json doc = data::worldToJson(w, saveDefs, metaIn);
    CHECK(doc["magic"] == data::kSaveMagic);
    CHECK(doc["version"] == data::kSaveVersion);
    CHECK(doc["world"]["buildings"].size() == w.buildings.size());
    CHECK(doc["world"]["buildings"][victim].contains("next")); // toter Slot bleibt Platzhalter
    CHECK_FALSE(doc["world"]["buildings"][victim].contains("def"));
    CHECK(doc["world"]["buildings"][w.islands[0].city(1).kontor]["def"] == "kontor");

    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(sim::worldHash(r) == h0);
    CHECK(r.freeHead == w.freeHead);
    CHECK(r.buildings.size() == w.buildings.size());
    CHECK(r.carts.size() == w.carts.size());
    CHECK(sameTileBuildings(w, r));
    CHECK(r.islands[0].name == w.islands[0].name);
    CHECK(r.islands[1].fertilityMask == w.islands[1].fertilityMask);
    CHECK(r.islands[1].bbox.x == w.islands[1].bbox.x);
    CHECK(r.islands[0].landTiles == w.islands[0].landTiles);
    CHECK(metaOut.demoActive == true);
    CHECK(metaOut.stockIsland == 2);
    CHECK(metaOut.camX == doctest::Approx(123.5f));
    CHECK(metaOut.camY == doctest::Approx(-40.f));
    CHECK(metaOut.zoomLevel == 3);
    CHECK(metaOut.timeScale == doctest::Approx(2.f));

    // Beide Welten 600 Ticks weiter (mit Zeitleiste: Kontor B wird gegruendet) -> Hash bleibt gleich,
    // ein neues Gebaeude bekommt in beiden denselben (recycelten) Handle
    std::vector<sim::Command> c2;
    for (int i = 0; i < 600; ++i) { stepTimeline(w, cmds); stepTimeline(r, c2); }
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(w.islands[1].city(1).kontor != 0);
    CHECK(r.islands[1].city(1).kontor == w.islands[1].city(1).kontor);
    CHECK(sameTileBuildings(w, r));
    // Binaer-Container: encode/decode liefert dasselbe Dokument, Manipulation faellt auf
    const std::vector<u8> bytes = data::encodeSave(doc);
    CHECK(bytes.size() > 28);
    CHECK(std::string(bytes.begin(), bytes.begin() + 8) == "NEULANDS");
    nlohmann::json back;
    REQUIRE(data::decodeSave(bytes, back) == data::LoadError::None);
    CHECK(back == doc);
    std::vector<u8> tampered = bytes;
    tampered[tampered.size() / 2] ^= 0x55;
    CHECK(data::decodeSave(tampered, back) == data::LoadError::Checksum);
    std::vector<u8> badMagic = bytes;
    badMagic[0] = 'X';
    CHECK(data::decodeSave(badMagic, back) == data::LoadError::BadMagic);
    std::vector<u8> badVersion = bytes;
    badVersion[8] = static_cast<u8>(data::kSaveVersion + 1);
    CHECK(data::decodeSave(badVersion, back) == data::LoadError::Version);
    badVersion[8] = static_cast<u8>(data::kMinReadableVersion - 1);
    CHECK(data::decodeSave(badVersion, back) == data::LoadError::Version);
    int ver = 0; // M18: die Container-Version wird durchgereicht; im lesbaren Bereich entscheidet erst worldFromJson/loadGame
    badVersion[8] = static_cast<u8>(data::kMinReadableVersion);
    CHECK(data::decodeSave(badVersion, back, &ver) == data::LoadError::None);
    CHECK(ver == data::kMinReadableVersion);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    CHECK(sec < 3.0 * kTimeBudgetScale);
}

TEST_CASE("save: schiff auf halbem pfad, geladene welt faehrt identisch weiter") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    w.islands[0].city(1).stock[gWood] = 30;
    std::vector<sim::Command> cmds{sim::Transfer{1, gWood, 25}, sim::MoveShip{1, {34, 10}}};
    sim::step(w, sd, cmds);
    run(w, sd, 15);
    const sim::Ship& s = w.ships[0];
    REQUIRE(s.state == sim::ShipState::Moving);
    REQUIRE(s.path.size() >= 2);
    CHECK(s.pos != sim::tileCenterQ(sim::posTile(s.pos))); // zwischen zwei Tile-Mitten
    CHECK(s.hold[0].amount == 25);

    const u64 h0 = sim::worldHash(w);
    const nlohmann::json doc = data::worldToJson(w, saveDefs, {});
    CHECK(doc["world"]["ships"][0]["def"] == sdefs[0].id);
    CHECK(doc["world"]["ships"][0]["hold"][0]["good"] == "wood");
    CHECK(doc["world"]["ships"][0]["hold"][1].is_null());
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == h0);
    CHECK(r.ships[0].pathIdx == s.pathIdx);
    CHECK(r.ships[0].path == s.path);
    run(w, sd, 200);
    run(r, sd, 200);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(r.ships[0].state == w.ships[0].state);
    CHECK(r.ships[0].pos == w.ships[0].pos);
    CHECK(r.ships[0].heading == w.ships[0].heading);
}

TEST_CASE("save: version, magic, unbekannte ids und manipulation werden abgelehnt") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{bdefs, &pop, sdefs, &kTestNav};
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(20, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, bdefs, kKontor, {2, 2}, 1) != 0);
    REQUIRE(place1(w, bdefs, kHouse, {6, 2}, 1) != 0);
    w.islands[0].city(1).taxRate[0] = 130;
    w.player(1).money = -250;
    run(w, sd, 50);
    const u64 h0 = sim::worldHash(w);
    const nlohmann::json good = data::worldToJson(w, saveDefs, {});

    sim::World target = makeFlatWorld(4, 4); // darf bei Fehlern unveraendert bleiben
    const u64 ht = sim::worldHash(target);
    data::SaveMeta meta;
    auto expectError = [&](nlohmann::json j, data::LoadError e) {
        CHECK(data::worldFromJson(j, saveDefs, target, meta) == e);
        CHECK(sim::worldHash(target) == ht);
    };
    nlohmann::json j = good; j["version"] = data::kSaveVersion + 1; expectError(j, data::LoadError::Version);
    j = good; j["magic"] = "other-game"; expectError(j, data::LoadError::BadMagic);
    j = good; j.erase("magic"); expectError(j, data::LoadError::BadMagic);
    expectError(nlohmann::json::array(), data::LoadError::Parse);
    j = good; j["world"]["buildings"][1]["def"] = "burgtor"; expectError(j, data::LoadError::UnknownId);
    j = good; j["world"]["islands"][0]["cities"][0]["stock"]["gold"] = 5; expectError(j, data::LoadError::UnknownId);
    j = good; j["world"]["buildings"][2]["tier"] = "adel"; expectError(j, data::LoadError::UnknownId);
    j = good; j["world"]["players"][0]["money"] = 999999; expectError(j, data::LoadError::HashMismatch);   // Wert manipuliert
    j = good; j["world"]["islands"][0]["cities"][0]["taxRate"][0] = 100; expectError(j, data::LoadError::HashMismatch);
    j = good; j["world"]["buildings"][2]["residents"] = 99; expectError(j, data::LoadError::HashMismatch);
    j = good; j["world"]["tiles"] = nlohmann::json::array({"grass", 1, 5}); expectError(j, data::LoadError::Corrupt); // Karte unvollstaendig
    j = good; j["world"]["freeHead"] = 4000; expectError(j, data::LoadError::Corrupt);
    j = good; j["world"].erase("carts"); expectError(j, data::LoadError::Corrupt);
    j = good; j["world"]["buildings"][1]["origin"] = nlohmann::json::array({19, 11}); expectError(j, data::LoadError::Corrupt); // Footprint ausserhalb
    j = good; j["worldHash"] = "0000000000000000"; expectError(j, data::LoadError::HashMismatch);

    // Das unveraenderte Dokument laedt: Steuer, negatives Geld, Stufen-ID, Bewohner kommen zurueck
    REQUIRE(data::worldFromJson(good, saveDefs, target, meta) == data::LoadError::None);
    CHECK(sim::worldHash(target) == h0);
    CHECK(target.islands[0].city(1).taxRate[0] == 130);
    CHECK(target.player(1).money == w.player(1).money);
    CHECK(good["world"]["buildings"][2]["tier"] == "pioneer");
    CHECK(target.buildings[2].residents == w.buildings[2].residents);
    CHECK(target.carts.size() == w.carts.size());
    run(w, sd, 300);
    run(target, sd, 300);
    CHECK(sim::worldHash(target) == sim::worldHash(w));
}

TEST_CASE("save: datei schreiben und lesen (binaer, kein klartext)") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    w.islands[0].city(1).stock[gWood] = 77;
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_quick.sav";
    data::SaveMeta metaIn;
    metaIn.stockIsland = 1;
    metaIn.zoomLevel = 5;
    REQUIRE(data::saveGame(path, w, saveDefs, metaIn));
    {
        std::ifstream f(path, std::ios::binary);
        REQUIRE(f.good());
        const std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        CHECK(bytes.substr(0, 8) == "NEULANDS");
        CHECK(bytes.find("\"stock\"") == std::string::npos); // kein JSON-Klartext in der Datei
        CHECK(bytes.find("worldHash\":") == std::string::npos);
    }
    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::loadGame(path, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.islands[0].city(1).stock[gWood] == 77);
    CHECK(metaOut.zoomLevel == 5);
    CHECK(data::loadGame(path + ".gibtsnicht", saveDefs, r, metaOut) == data::LoadError::FileNotFound);
    std::remove(path.c_str());
}

TEST_CASE("save: querbezuege werden geprueft - kein index oder handle hinter dem array") {
    // readWorld prueft Form und Typen, validateLoaded die Werte, die die Sim spaeter blind als Index nimmt. Jeder Fall
    // unten waere ohne die Pruefung ein Zugriff ausserhalb (w.city(0, ..), pop.tiers[9], buildings[next] ...) oder
    // eine Free-List-Schleife. Migrierte Staende ueberspringen den Hash-Vergleich, deshalb zaehlt hier Corrupt.
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{bdefs, &pop, sdefs, &kTestNav};
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);

    sim::World target = makeFlatWorld(4, 4); // darf bei Fehlern unveraendert bleiben
    const u64 ht = sim::worldHash(target);
    data::SaveMeta meta;
    auto expectCorrupt = [&](const nlohmann::json& j) {
        CHECK(data::worldFromJson(j, saveDefs, target, meta) == data::LoadError::Corrupt);
        CHECK(sim::worldHash(target) == ht);
    };

    // Teil 1: Gebaeude, Free-List, Karren, Staedte, KI
    sim::World w = makeFlatWorld(24, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, bdefs, kKontor, {2, 2}, 1) == 1);
    REQUIRE(place1(w, bdefs, kHouse, {6, 2}, 1) == 2);
    const sim::BuildingHandle h3 = place1(w, bdefs, kHouse, {10, 2}, 1), h4 = place1(w, bdefs, kHouse, {14, 2}, 1);
    REQUIRE((h3 != 0 && h4 != 0));
    run(w, sd, 30);
    REQUIRE(sim::demolish(w, bdefs, h3));
    REQUIRE(sim::demolish(w, bdefs, h4));
    REQUIRE(w.freeHead != 0); // zwei tote Slots in der Free-List
    REQUIRE(!w.carts.empty());
    const nlohmann::json good = data::worldToJson(w, saveDefs, {});
    REQUIRE(data::worldFromJson(good, saveDefs, target, meta) == data::LoadError::None); // Gegenprobe: laedt
    target = makeFlatWorld(4, 4);

    nlohmann::json j = good;
    const u32 head = good["world"]["freeHead"].get<u32>();
    j["world"]["freeHead"] = 1; expectCorrupt(j);                                        // zeigt auf das lebende Kontor
    j = good; j["world"]["buildings"][head]["next"] = head; expectCorrupt(j);            // Schleife
    j = good; j["world"]["buildings"][head]["next"] = 4000; expectCorrupt(j);            // hinter dem Vektorende
    j = good; j["world"]["buildings"][1]["island"] = 0; expectCorrupt(j);                // w.city(0, ..)
    j = good; j["world"]["buildings"][1]["island"] = 7; expectCorrupt(j);
    j = good; j["world"]["buildings"][1]["owner"] = 0; expectCorrupt(j);
    j = good; j["world"]["buildings"][1]["owner"] = 257; expectCorrupt(j);              // frueher still zu 1 abgeschnitten
    j = good; j["world"]["buildings"][1]["rot"] = 4; expectCorrupt(j);
    j = good; j["world"]["buildings"][2]["tier"] = 9; expectCorrupt(j);                 // pop.tiers[9]
    j = good; j["world"]["buildings"][2]["residents"] = 70000; expectCorrupt(j);        // passt nicht in u16
    j = good; j["world"]["buildings"][2]["inStock"][0] = 1.5; expectCorrupt(j);         // Bruch statt Ganzzahl
    j = good; j["world"]["islands"][0]["cities"][0]["taxRate"][0] = 300; expectCorrupt(j);
    j = good; j["world"]["islands"][0]["cities"][0]["trade"]["wood"] = std::numeric_limits<i32>::min(); expectCorrupt(j);
    j = good; j["world"]["islands"][0]["bbox"] = nlohmann::json::array({20, 0, 10, 5}); expectCorrupt(j);
    j = good; j["world"]["carts"][0]["good"] = 40; expectCorrupt(j);                    // stock[40]
    j = good; j["world"]["carts"][0]["inputSlot"] = 3; expectCorrupt(j);                // inStock[3]
    j = good; j["world"]["carts"][0]["home"] = 99999; expectCorrupt(j);
    j = good; j["world"]["carts"][0]["path"] = nlohmann::json::array({50, 50}); expectCorrupt(j);
    j = good; j["world"]["ai"][0]["sea"]["island"] = 9; expectCorrupt(j);
    j = good; j["world"]["ai"][1]["sea"]["phase"] = "sailing"; expectCorrupt(j);         // Phase ohne Zielinsel
    j = good; j["world"]["ai"][0]["goalDef"] = 60000; expectCorrupt(j);
    j = good; j["world"]["ai"][0]["profile"][0] = 7; expectCorrupt(j);

    // Teil 2: Schiffe
    sim::World ws = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(ws, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(ws, bdefs, sdefs, 0, 1) == 1);
    const nlohmann::json goodShip = data::worldToJson(ws, saveDefs, {});
    REQUIRE(data::worldFromJson(goodShip, saveDefs, target, meta) == data::LoadError::None);
    target = makeFlatWorld(4, 4);
    j = goodShip; j["world"]["ships"][0]["heading"] = 8; expectCorrupt(j);             // Sprite-/kDir8-Index
    j = goodShip; j["world"]["ships"][0]["owner"] = 0; expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["pos"] = nlohmann::json::array({-5, 0}); expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["path"] = nlohmann::json::array({999, 999}); expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["target"] = nlohmann::json::array({999, 3}); expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["hold"][0] = nlohmann::json{{"good", 50}, {"amount", 1}}; expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["route"]["stops"][0]["island"] = 9; expectCorrupt(j);
}

TEST_CASE("save: speichern ist atomar - temp-datei, dann umbenennen") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_atomic.sav";
    const std::string tmp = path + ".tmp";
    {
        std::ofstream stale(tmp, std::ios::binary); // Rest eines abgebrochenen Laufs: stoert nicht
        stale << "halb";
    }
    REQUIRE(data::saveGame(path, w, saveDefs, {}));
    CHECK(!std::filesystem::exists(tmp));
    w.islands[0].city(1).stock[gWood] = 42;
    REQUIRE(data::saveGame(path, w, saveDefs, {})); // ueberschreibt den vorhandenen Stand
    CHECK(!std::filesystem::exists(tmp));
    sim::World r;
    data::SaveMeta m;
    REQUIRE(data::loadGame(path, saveDefs, r, m) == data::LoadError::None);
    CHECK(r.islands[0].city(1).stock[gWood] == 42);
    // Verzeichnis gibt es nicht: false, und nichts bleibt liegen
    const std::string nowhere = std::string(NEULAND_SOURCE_DIR) + "/build/gibtsnicht/x.sav";
    CHECK(!data::saveGame(nowhere, w, saveDefs, {}));
    CHECK(!std::filesystem::exists(nowhere + ".tmp"));
    std::remove(path.c_str());
}

TEST_CASE("save: szenario samt zeitleiste reist im spielstand mit (meta.scenario)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    REQUIRE(!sc.timeline.empty());
    const auto hasRoute = std::any_of(sc.timeline.begin(), sc.timeline.end(),
                                      [](const sim::TimelineStep& s) { return s.kind == sim::TimelineStep::Kind::Route; });
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const data::SaveDefs saveDefs = defs.saveDefs();
    data::SaveMeta m;
    m.scenario = sc;
    const nlohmann::json doc = data::worldToJson(w, saveDefs, m);
    REQUIRE(doc["meta"].contains("scenario"));
    CHECK(sim::worldHash(w) == std::stoull(doc["worldHash"].get<std::string>(), nullptr, 16)); // nicht im Hash

    sim::World r;
    data::SaveMeta back;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, back) == data::LoadError::None);
    REQUIRE(back.scenario.has_value());
    const sim::Scenario& b = *back.scenario;
    CHECK(b.player == sc.player);
    CHECK(b.island == sc.island);
    CHECK(b.roads == sc.roads);
    CHECK(b.window == sc.window);
    REQUIRE(b.items.size() == sc.items.size());
    for (usize i = 0; i < sc.items.size(); ++i) CHECK((b.items[i].def == sc.items[i].def && b.items[i].count == sc.items[i].count));
    REQUIRE(b.timeline.size() == sc.timeline.size());
    for (usize i = 0; i < sc.timeline.size(); ++i) {
        const sim::TimelineStep &x = b.timeline[i], &y = sc.timeline[i];
        CHECK(x.kind == y.kind);
        CHECK(x.tick == y.tick);
        CHECK(x.island == y.island);
        CHECK(x.tile == y.tile);
        CHECK(x.goods == y.goods);
        CHECK(x.items.size() == y.items.size());
        CHECK(x.roads == y.roads);
        CHECK(x.window == y.window);
        if (y.kind == sim::TimelineStep::Kind::Route) {
            REQUIRE(x.route.stops.size() == y.route.stops.size());
            CHECK(x.route.active == y.route.active);
            for (usize k = 0; k < y.route.stops.size(); ++k) {
                CHECK(x.route.stops[k].island == y.route.stops[k].island);
                CHECK(x.route.stops[k].goods == y.route.stops[k].goods);
            }
        }
    }
    MESSAGE("Demo-Zeitleiste mit Route-Schritt: " << hasRoute);

    // Alte Staende haben keins: nullopt, nicht "leer"
    nlohmann::json old = doc;
    old["meta"].erase("scenario");
    REQUIRE(data::worldFromJson(old, saveDefs, r, back) == data::LoadError::None);
    CHECK(!back.scenario.has_value());
    // Kaputt ist kaputt: ein Def-Index hinter der Liste waere in buildSettlement ein Zugriff ausserhalb
    nlohmann::json badDoc = doc;
    badDoc["meta"]["scenario"]["items"] = nlohmann::json::array({nlohmann::json{{"def", 9999}, {"count", 1}}});
    CHECK(data::worldFromJson(badDoc, saveDefs, r, back) == data::LoadError::Corrupt);
    badDoc = doc;
    badDoc["meta"]["scenario"]["timeline"][0]["kind"] = "teleport";
    CHECK(data::worldFromJson(badDoc, saveDefs, r, back) == data::LoadError::Corrupt);
}

TEST_CASE("defs: ein typfehler im json ist eine logzeile, kein absturz") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(NEULAND_SOURCE_DIR) / "build" / "test_defs_typo";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    for (const fs::directory_entry& e : fs::directory_iterator(kDefsDir))
        if (e.is_regular_file()) fs::copy_file(e.path(), dir / e.path().filename(), fs::copy_options::overwrite_existing);
    const auto readJson = [&](const char* name) {
        std::ifstream f(dir / name);
        return nlohmann::json::parse(f);
    };
    const auto writeJson = [&](const fs::path& p, const nlohmann::json& j) {
        std::ofstream f(p);
        f << j.dump(2);
    };
    const nlohmann::json buildings = readJson("buildings.json"), ai = readJson("ai.json");

    // Pflichtdatei: load() meldet false statt std::terminate
    nlohmann::json j = buildings;
    j["logistics"]["cartCapacity"] = "vier";
    writeJson(dir / "buildings.json", j);
    {
        data::Defs d;
        CHECK(!d.load(dir.string()));
    }
    writeJson(dir / "buildings.json", buildings);

    // Optionale Datei: wirkt wie eine fehlende — das Spiel laeuft, nur ohne Gegner
    j = ai;
    j["thinkTicks"] = "40";
    writeJson(dir / "ai.json", j);
    data::Defs d;
    REQUIRE(d.load(dir.string()));
    CHECK(!d.hasAi());
    CHECK(d.buildings().size() > 0);

    // Laufzeit-Einstiege (Menue, --map, Szenario): false, und der vorige Stand bleibt
    const std::string mapName = d.mapgen().name;
    const u64 seed = d.mapgen().seed;
    const usize islands = d.mapgen().islands.size();
    writeJson(dir / "bad_map.json", nlohmann::json{{"name", "kaputt"}, {"seed", "abc"}, {"islands", nlohmann::json::array()}});
    CHECK(!d.loadIslands((dir / "bad_map.json").string()));
    CHECK(d.mapgen().name == mapName);
    CHECK(d.mapgen().seed == seed);
    CHECK(d.mapgen().islands.size() == islands);
    writeJson(dir / "bad_map2.json", nlohmann::json{{"map", {{"width", "breit"}}}, {"islands", nlohmann::json::array({nlohmann::json::object()})}});
    data::Defs::MapInfo info;
    CHECK(!data::Defs::peekMap((dir / "bad_map2.json").string(), info));
    writeJson(dir / "bad_scenario.json", nlohmann::json{{"island", "eins"}});
    sim::Scenario sc;
    sc.island = 3;
    CHECK(!d.loadScenario((dir / "bad_scenario.json").string(), sc));
    CHECK(sc.island == 3); // unveraendert
    fs::remove_all(dir, ec);
}

TEST_CASE("save: the stock of a house — every slot survives, short arrays load, v10 moves it out of the input buffers") {
    auto bdefs = makeTestDefs();
    const auto sdefs = makeTestShipDefs();
    const auto pop = makeTestPop();
    const data::SaveDefs sd = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, bdefs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle house = place1(w, bdefs, kHouse, {6, 4}, 1), mill = place1(w, bdefs, kMill, {10, 4}, 1);
    REQUIRE(house != 0);
    REQUIRE(mill != 0);
    w.buildings[house].residents = 5;
    w.player(1).peakResidents[0] = 5; // what v10 gets on loading (Devlog 081)
    w.buildings[house].needStock[0] = 4;
    w.buildings[house].needStock[1] = 2;
    w.buildings[house].needAcc[1] = 77;
    w.buildings[mill].inStock[0] = 3;
    const u64 shared = sim::worldHash(w);

    sim::World back;
    data::SaveMeta meta;
    const nlohmann::json doc = data::worldToJson(w, sd, data::SaveMeta{});
    // Only the slots in use are written: raising kMaxNeeds later needs no new version.
    CHECK(doc["world"]["buildings"][house]["needStock"].size() == 2);
    CHECK(doc["world"]["buildings"][mill]["needStock"].empty());
    REQUIRE(data::worldFromJson(doc, sd, back, meta) == data::LoadError::None);
    CHECK_FALSE(meta.migrated);
    CHECK(sim::worldHash(back) == shared);

    // v10 kept both in one array; the hash of the world stays the same
    nlohmann::json v10 = doc;
    v10["version"] = 10;
    buildingsAsV10(v10);
    CHECK(v10["world"]["buildings"][house]["inStock"] == nlohmann::json::array({4, 2, 0}));
    CHECK(v10["world"]["buildings"][house]["needAcc"] == nlohmann::json::array({0, 77, 0}));
    REQUIRE(data::worldFromJson(v10, sd, back, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(back.buildings[house].needStock[0] == 4);
    CHECK(back.buildings[house].needStock[1] == 2);
    CHECK(back.buildings[house].inStock[0] == 0);
    CHECK(back.buildings[mill].inStock[0] == 3);
    CHECK(back.buildings[mill].needStock[0] == 0);
    CHECK(sim::worldHash(back) == shared);

    // The last slot counts as well: in the hash and in the savegame
    w.buildings[house].needStock[sim::kMaxNeeds - 1] = 6;
    CHECK(sim::worldHash(w) != shared);
    nlohmann::json full = data::worldToJson(w, sd, data::SaveMeta{});
    CHECK(full["world"]["buildings"][house]["needStock"].size() == sim::kMaxNeeds);
    REQUIRE(data::worldFromJson(full, sd, back, meta) == data::LoadError::None);
    CHECK(back.buildings[house].needStock[sim::kMaxNeeds - 1] == 6);
    CHECK(sim::worldHash(back) == sim::worldHash(w));

    full["world"]["buildings"][house]["needStock"].push_back(1); // more than this build knows
    full["world"]["buildings"][house]["needAcc"].push_back(0);
    CHECK(data::worldFromJson(full, sd, back, meta) == data::LoadError::Corrupt);
}
