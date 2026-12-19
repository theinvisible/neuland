// Sim-Tests: test_players (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("m12: bauradius gilt je partei, fremdes gebiet blockiert beide") {
    const auto defs = makeSmallRadiusDefs();
    sim::World w = makeFlatWorld(40, 12);
    // Beide Kontore auf Insel 1 — mehrere Parteien duerfen dieselbe Insel besiedeln.
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {9, 2}, 1, 2) != 0);
    CHECK(w.city(1, 1).kontor != 0);
    CHECK(w.city(1, 2).kontor != 0);
    CHECK(w.city(1, 1).kontor != w.city(1, 2).kontor);

    // Jede Partei baut nur in ihrem eigenen Gebiet. Wer im *fremden* steht, bekommt ForeignTerritory —
    // die spezifischere Meldung gewinnt gegen "ausserhalb des eigenen Radius".
    CHECK(sim::canPlace(w, defs, kHouse, {2, 6}, 1) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kHouse, {2, 6}, 2) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canPlace(w, defs, kHouse, {12, 6}, 2) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kHouse, {12, 6}, 1) == sim::PlaceError::ForeignTerritory);
    // Ueberlappung der Baugebiete: wer zuerst da war, bekommt sie (M20; bis M19 fuer beide gesperrt). Partei 1 hat
    // ihr Kontor zuerst gesetzt (gleicher Tick -> kleineres Handle).
    CHECK(sim::canPlace(w, defs, kHouse, {6, 6}, 1) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kHouse, {6, 6}, 2) == sim::PlaceError::ForeignTerritory);
    // Ausserhalb beider Radien: kein eigener Hub
    CHECK(sim::canPlace(w, defs, kHouse, {2, 10}, 1) == sim::PlaceError::OutOfReach);
}

TEST_CASE("m12: kontor gruenden — eigenes zweites verboten, fremdes gebiet blockiert") {
    std::vector<sim::BuildingDef> bdefs = makeSmallRadiusDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, 1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1, 1) == 1);
    w.city(1, 1).stock[gWood] = 100;
    w.city(1, 1).stock[gTools] = 20;

    // Ein zweites *eigenes* Kontor auf derselben Insel geht nicht — der Fehler heisst weiterhin IslandSettled.
    IVec2 originA, pierA;
    REQUIRE(sim::kontorSpot(w, bdefs, 1, 1, originA, pierA));
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originA) == sim::PlaceError::IslandSettled);

    // Fremdes Baugebiet blockiert das Gruenden, obwohl Kontore vom eigenen Bauradius ausgenommen sind.
    IVec2 originB, pierB;
    REQUIRE(sim::kontorSpot(w, bdefs, 2, 1, originB, pierB));
    REQUIRE(sim::placeBuilding(w, bdefs, kKontor, originB, 2, 2) != 0); // Partei 2 kommt zuvor
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::Occupied);
    // Direkt daneben: frei, aber im Baugebiet von Partei 2
    const IVec2 next{originB.x + 3, originB.y};
    if (w.inBounds(next.x + 2, next.y + 2) && w.at(next.x, next.y).island == 2)
        CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, next) == sim::PlaceError::ForeignTerritory);
}

TEST_CASE("m12: commands wirken nur auf eigenes eigentum") {
    const auto defs = makeSmallRadiusDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeStartKontor(w, defs, kKontor, kPier, 1, 1));
    REQUIRE(sim::placeStartShip(w, defs, sdefs, 0, 1, 1) == 1);
    const sim::Building* kA = w.building(w.city(1, 1).kontor);
    REQUIRE(kA != nullptr);
    const sim::BuildingHandle houseA = sim::placeBuilding(w, defs, kHouse, {kA->origin.x, kA->origin.y + 4}, 1, 1);
    REQUIRE(houseA != 0);

    // Abriss durch Partei 2 wird verworfen, durch Partei 1 nicht.
    const IVec2 tile = w.buildings[houseA].origin;
    const sim::Command demolish[1] = {sim::Demolish{tile}};
    sim::step(w, sd, demolish, 2);
    CHECK(w.building(houseA) != nullptr);
    sim::step(w, sd, demolish, 1);
    CHECK(w.building(houseA) == nullptr);

    // Schiff von Partei 1: Partei 2 darf es weder bewegen noch beladen noch eine Route setzen.
    w.city(1, 1).stock[gWood] = 50;
    const IVec2 pos0 = w.ships[0].pos;
    const sim::Command foreign[3] = {sim::MoveShip{1, {0, 0}}, sim::Transfer{1, gWood, 10}, sim::ClearRoute{1}};
    sim::step(w, sd, foreign, 2);
    CHECK(w.ships[0].pos == pos0);
    CHECK(sim::holdTotal(w.ships[0], gWood) == 0);
    CHECK(w.city(1, 1).stock[gWood] == 50);
    // Dieselben Commands von Partei 1 greifen (Transfer am eigenen Anleger).
    const sim::Command own[1] = {sim::Transfer{1, gWood, 10}};
    sim::step(w, sd, own, 1);
    CHECK(sim::holdTotal(w.ships[0], gWood) == 10);
    CHECK(w.city(1, 1).stock[gWood] == 40);

    // Steuersatz: jede Partei stellt nur ihre eigene Stadt ein.
    const sim::Command tax[1] = {sim::SetTax{1, 0, 150}};
    sim::step(w, sd, tax, 2);
    CHECK(w.city(1, 1).taxRate[0] == 100);
    CHECK(w.city(1, 2).taxRate[0] == 150);
}

TEST_CASE("m12: lager und geld sind je (insel, partei) getrennt") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    const sim::BuildingHandle wc = sim::placeBuilding(w, defs, kWoodcutter, {4, 4}, 1, 1);
    REQUIRE(wc != 0);
    REQUIRE(sim::placeRoad(w, {4, 3}, 1));
    run(w, defs, 200);
    // Das Holz landet ausschliesslich im Lager von Partei 1 auf dieser Insel.
    CHECK(w.city(1, 1).stock[gWood] > 0);
    CHECK(w.city(1, 2).stock[gWood] == 0);
    CHECK(w.city(2, 1).stock[gWood] == 0);

    // Baukosten belasten nur die bauende Partei (Geld und Material).
    sim::World b = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(b, defs, kKontor, {1, 1}, 1, 1) != 0);
    b.player(1).money = 500;
    b.player(2).money = 500;
    b.city(1, 1).stock[gWood] = 10;
    b.city(1, 2).stock[gWood] = 10;
    auto costDefs = defs;
    costDefs[kHouse].cost.money = 30;
    costDefs[kHouse].cost.materials = {{gWood, 4}};
    const sim::Command build[1] = {sim::PlaceBuilding{kHouse, {4, 4}}};
    sim::step(b, sim::BuildingDefs{costDefs}, build, 1);
    CHECK(b.player(1).money == 470);
    CHECK(b.player(2).money == 500);
    CHECK(b.city(1, 1).stock[gWood] == 6);
    CHECK(b.city(1, 2).stock[gWood] == 10);
}

TEST_CASE("m12: strassennetze verschiedener parteien sind getrennt") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0); // x1..3, y1..3
    const sim::BuildingHandle mhB = sim::placeBuilding(w, defs, kMarkthaus, {6, 1}, 1, 2); // Partei 2
    REQUIRE(mhB != 0);
    // Strasse gehoert Partei 1 und verbindet ihr Kontor mit dem *fremden* Markthaus.
    REQUIRE(sim::placeRoad(w, {4, 1}, 1));
    REQUIRE(sim::placeRoad(w, {5, 1}, 1));

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[w.city(1, 1).kontor] == 1); // Kontor ist immer aktiv
    CHECK(rs.hubActive[mhB] == 0);                 // fremde Strasse aktiviert nichts

    // Dasselbe Markthaus in der Hand von Partei 1 wird aktiv.
    sim::World w2 = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(w2, defs, kKontor, {1, 1}, 1, 1) != 0);
    const sim::BuildingHandle mhA = sim::placeBuilding(w2, defs, kMarkthaus, {6, 1}, 1, 1);
    REQUIRE(sim::placeRoad(w2, {4, 1}, 1));
    REQUIRE(sim::placeRoad(w2, {5, 1}, 1));
    sim::roadReach(w2, defs, rs);
    CHECK(rs.hubActive[mhA] == 1);
}

TEST_CASE("m12: neutrale partei blockiert baugebiet, wirtschaftet aber nicht") {
    auto defs = makeSmallRadiusDefs();
    defs[kKontor].upkeepH = 500; // damit Unterhalt ueberhaupt anfaellt
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop, {}, &kTestNav};
    sim::World w = makeFlatWorld(40, 12);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(3).kind = sim::PlayerKind::Neutral; // Eingeborenendorf
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {9, 2}, 1, 3) != 0);

    // Das Dorf blockiert wie jede andere Partei — im Dorfgebiet; die Ueberlappung gehoert dem Aelteren (M20), hier dem Menschen.
    CHECK(sim::canPlace(w, defs, kHouse, {12, 6}, 1) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canPlace(w, defs, kHouse, {6, 6}, 1) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kHouse, {2, 10}, 1) == sim::PlaceError::OutOfReach); // ausserhalb aller Radien

    // Es zahlt aber keinen Unterhalt: nur Partei 1 rutscht ins Minus.
    run(w, sd, 10);
    CHECK(w.player(1).moneyAcc < 0);
    CHECK(w.player(3).moneyAcc == 0);
    CHECK(w.player(3).money == 0);
}

TEST_CASE("m12: handle-raum ueber 65535, free-list traegt") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(300, 300);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);

    // Mehr 1x1-Gebaeude setzen, als u16 Handles zulassen wuerde. Bis M19 waren das Strassen (Devlog 017: der
    // Handle-Fresser); seit M19 belegen Strassen keinen Slot mehr, also Felder — direkt gesetzt, ohne canPlace
    // (die Hof-Bindung greift nur dort). Die u32-Zusage selbst bleibt damit geprueft.
    constexpr usize kWant = 70000;
    usize placed = 0;
    for (i32 y = 0; y < w.size.y && placed < kWant; ++y)
        for (i32 x = 0; x < w.size.x && placed < kWant; ++x) {
            if (w.at(x, y).building != 0) continue;
            if (sim::placeBuilding(w, defs, kField, {x, y}, w.at(x, y).island, 1) != 0) ++placed;
        }
    REQUIRE(placed == kWant);
    REQUIRE(w.buildings.size() > 0xFFFFu);

    // Ein Handle jenseits der alten Grenze zeigt korrekt auf sein Tile und zurueck.
    const sim::BuildingHandle high = static_cast<sim::BuildingHandle>(w.buildings.size() - 1);
    CHECK(high > 0xFFFFu);
    const sim::Building* hb = w.building(high);
    REQUIRE(hb != nullptr);
    CHECK(w.at(hb->origin.x, hb->origin.y).building == high);
    CHECK(hb->owner == 1);

    // Free-List: abgerissener Slot wird wiederverwendet, das Tile ist danach wieder frei.
    const IVec2 o = hb->origin;
    REQUIRE(sim::demolish(w, defs, high));
    CHECK(w.at(o.x, o.y).building == 0);
    CHECK(w.freeHead == high);
    CHECK(sim::placeBuilding(w, defs, kField, o, w.at(o.x, o.y).island, 1) == high);
}

TEST_CASE("m19: 70 000 strassen belegen keinen building-slot") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(300, 300);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    const usize slots = w.buildings.size();

    constexpr usize kWant = 70000;
    usize placed = 0;
    for (i32 y = 0; y < w.size.y && placed < kWant; ++y)
        for (i32 x = 0; x < w.size.x && placed < kWant; ++x) {
            if (w.at(x, y).building != 0) continue;
            if (sim::placeRoad(w, {x, y}, 1)) ++placed;
        }
    REQUIRE(placed == kWant);
    CHECK(w.buildings.size() == slots); // kein Handle verbraucht
    CHECK(w.freeHead == 0);
    usize roads = 0, onBuilding = 0;
    for (const sim::Tile& t : w.tiles)
        if (t.roadOwner != 0) { ++roads; onBuilding += t.building != 0; }
    CHECK(roads == kWant);
    CHECK(onBuilding == 0); // Strasse und Gebaeude schliessen sich aus

    // Doppelt oder fremd auf ein belegtes Tile: nein. Entfernen gibt frei, dann darf eine andere Partei.
    CHECK_FALSE(sim::placeRoad(w, {5, 5}, 1));
    CHECK_FALSE(sim::placeRoad(w, {5, 5}, 2));
    CHECK(sim::roadOwnerAt(w, 5, 5) == 1);
    CHECK(sim::removeRoad(w, {5, 5}));
    CHECK(sim::roadOwnerAt(w, 5, 5) == 0);
    CHECK_FALSE(sim::removeRoad(w, {5, 5}));
    CHECK(sim::placeRoad(w, {5, 5}, 2));
    CHECK(sim::isRoadOfAt(w, 5, 5, 2));
    CHECK_FALSE(sim::isRoadOfAt(w, 5, 5, 1));
    CHECK(sim::isRoadAt(w, 5, 5));
    // Rand und ungueltige Partei
    CHECK_FALSE(sim::placeRoad(w, {-1, 0}, 1));
    CHECK_FALSE(sim::placeRoad(w, {10, 290}, 0));
    CHECK(w.at(10, 290).roadOwner == 0);
    CHECK_FALSE(sim::isRoadAt(w, -1, -1));
    CHECK(sim::roadOwnerAt(w, 300, 0) == 0);
    // Auf ein Gebaeude geht keine Strasse
    CHECK_FALSE(sim::placeRoad(w, {1, 1}, 1));
}

TEST_CASE("m12/m14: save v5 traegt parteien, staedte und das KI-Gedaechtnis; alte staende werden abgelehnt") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(40, 12);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(3).kind = sim::PlayerKind::Neutral;
    REQUIRE(sim::placeBuilding(w, bdefs, kKontor, {1, 1}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, bdefs, kKontor, {20, 1}, 1, 2) != 0);
    w.player(1).money = 4242;
    w.player(2).money = -17;
    w.city(1, 1).stock[gWood] = 33;
    w.city(1, 2).stock[gWood] = 7;
    w.city(1, 2).taxRate[0] = 140;
    // KI-Gedaechtnis (M14): ohne den RNG-Zustand liesse sich ein Stand nicht deterministisch fortsetzen
    w.aiState(2) = sim::AiState{Rng{99}, 1234, sim::AiGoal::Supply, 7, 2};

    const nlohmann::json doc = data::worldToJson(w, saveDefs, {});
    CHECK(doc["version"] == data::kSaveVersion); // war 5 (M14); seit M18 die Naht-Version 6, Inhalt dieses Tests unveraendert
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK_FALSE(meta.migrated);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.player(1).money == 4242);
    CHECK(r.player(2).money == -17);
    CHECK(r.player(3).kind == sim::PlayerKind::Neutral);
    CHECK(r.city(1, 1).stock[gWood] == 33);
    CHECK(r.city(1, 2).stock[gWood] == 7);
    CHECK(r.city(1, 2).taxRate[0] == 140);
    CHECK(r.building(r.city(1, 2).kontor) != nullptr);
    CHECK(r.aiState(2).rng.state == w.aiState(2).rng.state);
    CHECK(r.aiState(2).nextThink == 1234);
    CHECK(r.aiState(2).goal == sim::AiGoal::Supply);
    CHECK(r.aiState(2).goalDef == 7);
    CHECK(r.aiState(2).fails == 2);
    CHECK(r.aiState(1).goal == sim::AiGoal::None);

    // Spielstaende vor M14 (Version 4) sind nicht migrierbar und werden abgelehnt.
    nlohmann::json old = doc;
    old["version"] = 4;
    sim::World untouched = makeFlatWorld(4, 4);
    const u64 hu = sim::worldHash(untouched);
    CHECK(data::worldFromJson(old, saveDefs, untouched, meta) == data::LoadError::Version);
    CHECK(sim::worldHash(untouched) == hu);
}

TEST_CASE("m12: eine command-liste mit mehreren absendern, in reihenfolge") {
    const auto defs = makeSmallRadiusDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {9, 2}, 1, 2) != 0);
    w.player(1).money = 100;
    w.player(2).money = 100;

    // Gemischte Liste — das Interface, auf dem M16 die Lockstep-Ordnung (tick, slot, seq) aufsetzt.
    // Jeder Eintrag wird gegen *seinen* Absender geprueft, nicht gegen einen globalen Spieler.
    const sim::PlayerCommand cmds[4] = {
        {1, sim::PlaceBuilding{kHouse, {2, 6}}},  // im Gebiet von 1  -> gebaut
        {2, sim::PlaceBuilding{kHouse, {4, 6}}},  // im Gebiet von 1  -> verworfen
        {2, sim::PlaceBuilding{kHouse, {12, 6}}}, // im Gebiet von 2  -> gebaut
        {1, sim::SetTax{1, 0, 130}},              // eigene Stadt von 1
    };
    sim::step(w, sim::BuildingDefs{defs}, cmds);

    const sim::Building* h1 = w.buildingAt(2, 6);
    const sim::Building* h2 = w.buildingAt(12, 6);
    REQUIRE(h1 != nullptr);
    REQUIRE(h2 != nullptr);
    CHECK(h1->owner == 1);
    CHECK(h2->owner == 2);
    CHECK(w.buildingAt(4, 6) == nullptr); // Partei 2 im fremden Gebiet: verworfen
    CHECK(w.city(1, 1).taxRate[0] == 130);
    CHECK(w.city(1, 2).taxRate[0] == 100);

    // Reihenfolge zaehlt, nicht der Absender: dieselben Commands anders sortiert ergeben eine andere Welt.
    sim::World swapped = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(swapped, defs, kKontor, {2, 2}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(swapped, defs, kKontor, {9, 2}, 1, 2) != 0);
    const sim::PlayerCommand collide[2] = {
        {2, sim::PlaceBuilding{kHouse, {12, 6}}},
        {1, sim::PlaceBuilding{kHouse, {12, 6}}}, // dasselbe Tile, jetzt belegt
    };
    sim::step(swapped, sim::BuildingDefs{defs}, collide);
    REQUIRE(swapped.buildingAt(12, 6) != nullptr);
    CHECK(swapped.buildingAt(12, 6)->owner == 2); // der erste in der Liste gewinnt
}

TEST_CASE("mapgen: generateWorld liefert eine frische welt, auch auf einer benutzten") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();

    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const u64 fresh = sim::worldHash(w);

    // Welt benutzen: Kontor + Anleger + Schiff, ein paar Ticks laufen lassen (erzeugt Karren).
    const int kontorDef = defs.buildingIndex("kontor"), pierDef = defs.buildingIndex("pier");
    REQUIRE(kontorDef >= 0);
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(kontorDef),
                                  pierDef >= 0 ? static_cast<u16>(pierDef) : u16{0xFFFF}, 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    REQUIRE(sim::placeStartShip(w, bd, defs.shipDefs(), 0, 1, kP1) == 1);
    run(w, defs.simDefs(), 20);
    REQUIRE(!w.ships.empty());
    REQUIRE(!w.carts.empty());

    // Dieselbe World-Instanz neu erzeugen: kein Rest der alten Welt darf ueberleben — sonst zeigten
    // Cart::home / Ship::dockedAt in die neue buildings-Liste und traefen dort lebende Gebaeude.
    sim::generateWorld(w, defs.mapgen());
    CHECK(w.carts.empty());
    CHECK(w.ships.empty());
    CHECK(w.buildings.size() == 1);
    CHECK(w.freeHead == 0);
    CHECK(w.tick == 0);
    CHECK(sim::worldHash(w) == fresh);
}

TEST_CASE("m13: snapshot ist eine treue kopie — und ein vergessenes publish faellt auf") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    const sim::BuildingHandle house = place1(w, defs, kHouse, {5, 5}, 1);
    REQUIRE(house != 0);
    placeRoad(w, defs, {5, 4});
    w.buildings[house].residents = 8;
    w.city(1, kP1).stock[gFish] = 100;
    run(w, sd, 30); // erzeugt Karren, laesst Produktion/Wirtschaft laufen

    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, kP1, scratch, snap);

    // Treue: derselbe Zustand, bis aufs Bit.
    CHECK(sim::worldHash(snap.world) == sim::worldHash(w));
    CHECK(snap.tick() == w.tick);
    CHECK(snap.viewPlayer == kP1);
    CHECK(snap.world.carts.size() == w.carts.size());

    // Abgeleitetes: identisch zur direkten Berechnung.
    sim::RoadScratch ref;
    sim::roadReach(w, defs, ref);
    CHECK(snap.hubActive == ref.hubActive);
    std::array<sim::TierStats, sim::kMaxTiers> tiers{};
    sim::tierStats(w, sd, tiers, 0, kP1);
    CHECK(snap.tiers[0].houses == tiers[0].houses);
    CHECK(snap.tiers[0].residents == tiers[0].residents);
    CHECK(snap.taxH == sim::taxPerMinuteH(w, sd, kP1));
    CHECK(snap.upkeepH == sim::upkeepPerMinuteH(w, defs, kP1));
    REQUIRE(snap.capacity.size() == w.islands.size() + 1);
    CHECK(snap.islandCapacity(1) == sim::islandCapacity(w, defs, 1, kP1));

    // Gegentest: ohne ihn beweist der Treue-Test nichts — er zeigt nur, dass der Test einen Unterschied
    // ueberhaupt bemerken *wuerde*. Also die Welt aendern und *nicht* veroeffentlichen.
    const u64 before = sim::worldHash(snap.world);
    REQUIRE(sim::placeRoad(w, {5, 3}, kP1));
    CHECK(sim::worldHash(snap.world) != sim::worldHash(w)); // Snapshot ist eine Kopie, kein Alias
    CHECK(sim::worldHash(snap.world) == before);            // und er steht still
    CHECK(sim::isRoadAt(w, 5, 3));
    CHECK_FALSE(sim::isRoadAt(snap.world, 5, 3));

    // Nach dem Veroeffentlichen sind sie wieder gleich.
    sim::publish(w, sd, kP1, scratch, snap);
    CHECK(sim::worldHash(snap.world) == sim::worldHash(w));
    CHECK(sim::isRoadAt(snap.world, 5, 3));

    // Auch ein Abriss (Tiles *und* Free-List) kommt an.
    REQUIRE(sim::demolish(w, defs, house));
    sim::publish(w, sd, kP1, scratch, snap);
    CHECK(sim::worldHash(snap.world) == sim::worldHash(w));
    CHECK(snap.world.buildingAt(5, 5) == nullptr);
    CHECK(snap.world.freeHead == w.freeHead);
}

TEST_CASE("m13: publish recycelt seine puffer (kein realloc im tick)") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);

    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, kP1, scratch, snap);
    const sim::Tile* tiles = snap.world.tiles.data();
    const sim::Building* buildings = snap.world.buildings.data();
    const u8* hubs = snap.hubActive.data();
    const i32* cap = snap.capacity.data();

    // Zweimal in denselben Snapshot: bei gleichen Groessen darf keine Zuweisung neu allozieren. Das ist der
    // Vertrag aus snapshot.h — publish laeuft im Tick und soll dort allokationsfrei sein.
    run(w, sd, 5);
    sim::publish(w, sd, kP1, scratch, snap);
    CHECK(snap.world.tiles.data() == tiles);
    CHECK(snap.world.buildings.data() == buildings);
    CHECK(snap.hubActive.data() == hubs);
    CHECK(snap.capacity.data() == cap);
}

TEST_CASE("m13: snapshot trennt die parteien (viewPlayer)") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeTwoPartyIsland(defs, pop);

    sim::RoadScratch scratch;
    sim::Snapshot a, b;
    sim::publish(w, sd, 1, scratch, a);
    sim::publish(w, sd, 2, scratch, b);

    // Dieselbe Welt in beiden Snapshots — nur die Kennzahlen unterscheiden sich.
    CHECK(sim::worldHash(a.world) == sim::worldHash(b.world));
    CHECK(a.hubActive == b.hubActive);

    // Jede Partei sieht nur ihr eigenes Haus, obwohl beide auf derselben Insel stehen.
    std::array<sim::TierStats, sim::kMaxTiers> all{};
    sim::tierStats(w, sd, all);
    CHECK(all[0].houses == 2);
    CHECK(a.tiers[0].houses == 1);
    CHECK(b.tiers[0].houses == 1);
    CHECK(a.tiers[0].residents == 8);
    CHECK(all[0].residents == 16);

    // Lager und Steuern ebenso: je (Insel, Partei), nie global.
    CHECK(a.islandCapacity(1) == defs[kKontor].storage);
    CHECK(b.islandCapacity(1) == defs[kKontor].storage);
    CHECK(a.taxH == sim::taxPerMinuteH(w, sd, 1));
    CHECK(b.taxH == sim::taxPerMinuteH(w, sd, 2));
    CHECK(a.taxH > 0);
    CHECK(a.taxH + b.taxH == sim::taxPerMinuteH(w, sd));

    // Eine Partei ohne Besitz sieht nichts.
    sim::Snapshot c;
    sim::publish(w, sd, 3, scratch, c);
    CHECK(c.tiers[0].houses == 0);
    CHECK(c.islandCapacity(1) == 0);
    CHECK(c.taxH == 0);
}

TEST_CASE("m13: hubActive-ueberladungen liefern dasselbe wie der eigene BFS") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    // Ein Markthaus *ohne* Strasse zum Kontor bleibt inaktiv — der interessante Fall fuer hubActive.
    REQUIRE(place1(w, defs, kMarkthaus, {16, 8}, 1) != 0);
    w.city(1, kP1).stock[gWood] = 500;
    w.city(1, kP1).stock[gTools] = 500;

    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, kP1, scratch, snap);

    // Kontor aktiv, unverbundenes Markthaus nicht.
    CHECK(snap.hubIsActive(w.city(1, kP1).kontor));
    CHECK_FALSE(snap.hubIsActive(w.at(16, 8).building));

    // Die Ueberladung mit fertiger Spanne muss ueberall dasselbe sagen wie die, die selbst rechnet.
    int checked = 0;
    for (i32 y = 0; y < 12; ++y)
        for (i32 x = 0; x < 20; ++x) {
            CHECK(sim::canPlace(w, defs, kRoad, {x, y}, kP1) == sim::canPlace(w, defs, kRoad, {x, y}, kP1, snap.hubActive));
            ++checked;
        }
    CHECK(checked == 240);
    CHECK(sim::canPlace(w, defs, kHouse, {5, 5}, kP1, snap.hubActive) == sim::canPlace(w, defs, kHouse, {5, 5}, kP1));
    CHECK(sim::islandCapacity(w, defs, 1, kP1, snap.hubActive) == sim::islandCapacity(w, defs, 1, kP1));
    CHECK(snap.islandCapacity(1) == sim::islandCapacity(w, defs, 1, kP1));
}

TEST_CASE("m13: publish auf leerer und unbesiedelter welt") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::RoadScratch scratch;
    sim::Snapshot snap;

    sim::World empty; // keine Tiles, keine Inseln
    sim::publish(empty, sd, kP1, scratch, snap);
    CHECK(snap.world.islands.empty());
    CHECK(snap.capacity.size() == 1); // Index 0 bleibt unbenutzt
    CHECK(snap.islandCapacity(1) == 0);
    CHECK(snap.tiers[0].houses == 0);
    CHECK(snap.taxH == 0);
    CHECK_FALSE(snap.hubIsActive(0));

    sim::World bare = makeFlatWorld(20, 10); // Inseln, aber niemand siedelt
    sim::publish(bare, sd, kP1, scratch, snap);
    CHECK(snap.capacity.size() == 3);
    CHECK(snap.islandCapacity(1) == 0);
    CHECK(snap.islandCapacity(2) == 0);
    CHECK(sim::worldHash(snap.world) == sim::worldHash(bare));
}

