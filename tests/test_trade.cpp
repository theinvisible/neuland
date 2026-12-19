// Sim-Tests: test_trade (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

// ---------------------------------------------------------------------------------------------------------------------
// M21 — Handel & Preise: Eingeborenendoerfer, Karrenhandel, Routen mit N Stops, kleine Werft.
// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("m21: defs — preise, dorf-profile als gebaeude-defs hinten, werft mit schiffstyp, schiffskosten") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.trade().price[static_cast<usize>(defs.goodIndex("cigars"))] == 40); // Devlog 096: the village sells cigars, tobacco is a raw material
    CHECK(defs.trade().price[static_cast<usize>(defs.goodIndex("wood"))] == 8);
    CHECK(defs.trade().sellPercent == 50);
    const int v = defs.villageIndex("village_south");
    REQUIRE(v >= 0);
    const sim::BuildingDef& vd = defs.buildings()[static_cast<usize>(v)];
    CHECK(vd.village.active);
    CHECK(vd.hub);
    CHECK_FALSE(vd.kontor);
    CHECK(vd.indestructible);
    CHECK_FALSE(vd.buildable);
    CHECK(vd.footprint == IVec2{3, 3});
    CHECK(vd.radius == 5);
    CHECK(vd.village.roads >= vd.radius + 1);
    CHECK(vd.carts == 2);
    const sim::BuildingDef::Village::Good* tob = vd.village.find(defs.goodIndex("cigars"), true);
    REQUIRE(tob != nullptr);
    CHECK(tob->limit == 60);
    CHECK(tob->cycleTicks == 300); // 2 je Minute
    const sim::BuildingDef::Village::Good* tools = vd.village.find(defs.goodIndex("tools"), false);
    REQUIRE(tools != nullptr);
    CHECK(tools->limit == 40);
    CHECK(tools->cycleTicks == 600);
    CHECK(vd.village.find(defs.goodIndex("tobacco"), false) == nullptr);
    CHECK(vd.storage == 60);
    // Dorf-Defs haengen hinten: die Indizes der normalen Gebaeude bleiben (Save-IDs, KI-Regeln)
    const int sy = defs.buildingIndex("shipyard");
    REQUIRE(sy >= 0);
    CHECK(defs.buildingIndex("distillery") < sy);
    CHECK(sy < v);
    const sim::BuildingDef& yd = defs.buildings()[static_cast<usize>(sy)];
    CHECK(yd.production.ship == defs.shipIndex("schooner"));
    CHECK(yd.production.active());
    CHECK(yd.production.processor());
    CHECK(yd.production.outputGood == -1);
    CHECK(yd.coast);
    REQUIRE(yd.production.inputs.size() == 2);
    CHECK(yd.carts == 1);
    CHECK(defs.ships()[0].costMoney == 200);
    REQUIRE(defs.mapgen().islands.size() == 3);
    CHECK(defs.mapgen().islands[0].villageDef == -1);
    CHECK(defs.mapgen().islands[1].villageDef == v); // Suedgold traegt das Kuestendorf
    CHECK(defs.mapgen().islands[1].village == "village_south");
    CHECK(defs.mapgen().islands[2].villageDef == -1);
    CHECK(sim::tradePrice(defs.simDefs(), defs.goodIndex("cloth")) == 30);
    CHECK(sim::tradePrice(defs.simDefsNoAi(), defs.goodIndex("bricks")) == 20);
    CHECK(sim::tradePrice(sim::SimDefs{defs.buildingDefs(), nullptr}, 0) == 0);
    CHECK(sim::buyTargetOf(30) == 30);
    CHECK(sim::buyTargetOf(-3) == 0);
    CHECK(sim::sellKeepOf(0) == -1);
    CHECK(sim::sellKeepOf(sim::encodeSell(0)) == 0);
    CHECK(sim::sellKeepOf(sim::encodeSell(10)) == 10);
}

TEST_CASE("m21: SetTrade schreibt den auftrag der eigenen stadt — nur mit kontor auf der insel, hash-relevant, 0 loescht") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 20);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {30, 1}, 2, 2) != 0);
    const u64 h0 = sim::worldHash(w);
    const sim::PlayerCommand cmds[3] = {sim::PlayerCommand{1, sim::SetTrade{1, gWood, 20}},
                                        sim::PlayerCommand{1, sim::SetTrade{2, gWood, 5}}, // kein Kontor von P1 auf Insel 2
                                        sim::PlayerCommand{2, sim::SetTrade{2, gTobacco, sim::encodeSell(3)}}};
    sim::step(w, defs, cmds);
    CHECK(w.city(1, 1).trade[gWood] == 20);
    CHECK(w.city(2, 1).trade[gWood] == 0);
    CHECK(w.city(2, 2).trade[gTobacco] == sim::encodeSell(3));
    CHECK(sim::sellKeepOf(w.city(2, 2).trade[gTobacco]) == 3);
    CHECK(sim::worldHash(w) != h0);
    const sim::Command clear[1] = {sim::SetTrade{1, gWood, 0}};
    sim::step(w, defs, clear);
    CHECK(w.city(1, 1).trade[gWood] == 0);
    const sim::Command bad[2] = {sim::SetTrade{9, gWood, 1}, sim::SetTrade{1, 99, 1}};
    sim::step(w, defs, bad); // ignoriert
    // INT_MIN ist kein Auftrag: sellKeepOf rechnete -t - 1 mit signed Ueberlauf (UB). Eins darueber ist der groesste
    // gueltige Verkaufsauftrag ("behalte INT_MAX - 1") und kommt durch.
    constexpr i32 kMin = std::numeric_limits<i32>::min();
    CHECK(!sim::validTrade(kMin));
    const sim::Command overflow[1] = {sim::SetTrade{1, gWood, kMin}};
    sim::step(w, defs, overflow);
    CHECK(w.city(1, 1).trade[gWood] == 0);
    const sim::Command edge[1] = {sim::SetTrade{1, gWood, kMin + 1}};
    sim::step(w, defs, edge);
    CHECK(w.city(1, 1).trade[gWood] == kMin + 1);
    CHECK(sim::sellKeepOf(w.city(1, 1).trade[gWood]) == std::numeric_limits<i32>::max() - 1);
}

TEST_CASE("m21: route mit drei stops und wartebedingung — das schiff bleibt liegen, bis genug an bord ist, deterministisch") {
    const std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    auto make = [&] {
        sim::World w = makeThreeIslands();
        REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
        REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 2, kP1));
        REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 3, kP1));
        REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
        w.city(1, 1).stock[gWood] = 100;
        w.city(2, 1).stock[gTobacco] = 5;
        return w;
    };
    sim::TradeRoute r;
    r.active = true;
    r.stops.assign(3, sim::RouteStop{});
    r.stops[0] = {1, {{gWood, 20}}, -1, 0};
    r.stops[1] = {2, {{gWood, -20}, {gTobacco, 20}}, gTobacco, 20}; // liegen bleiben, bis 20 Tabak an Bord
    r.stops[2] = {3, {{gTobacco, -20}}, -1, 0};
    const char* why = nullptr;
    auto run = [&](int injectTick) {
        sim::World w = make();
        REQUIRE(sim::validateRoute(w, sd, 1, r, &why));
        const sim::Command c[1] = {sim::SetRoute{1, r}};
        sim::step(w, sd, c);
        CHECK(w.ships[0].route.stops.size() == 3);
        CHECK(w.ships[0].route.next == 1); // lag an A und hat Stop A im selben Tick abgefertigt
        CHECK(sim::holdTotal(w.ships[0], gWood) == 20);
        int atB = -1, leftB = -1, atC = -1;
        for (int t = 1; t < 3000; ++t) {
            if (t == injectTick) w.city(2, 1).stock[gTobacco] += 40; // Nachschub trifft ein
            sim::step(w, sd, sim::kNoCommands);
            const bool dockedB = w.ships[0].state == sim::ShipState::Docked && sim::dockedIsland(w, bdefs, w.ships[0]) == 2;
            if (dockedB && atB < 0) atB = t;
            if (atB >= 0 && leftB < 0 && w.ships[0].state == sim::ShipState::Moving) leftB = t;
            if (leftB >= 0 && w.ships[0].state == sim::ShipState::Docked && sim::dockedIsland(w, bdefs, w.ships[0]) == 3) { atC = t; break; }
        }
        REQUIRE(atB > 0);
        REQUIRE(leftB > injectTick); // vor dem Nachschub ging es nicht weiter ...
        CHECK(leftB - atB > 200);    // ... obwohl das Schiff laengst umgeschlagen hatte
        REQUIRE(atC > leftB);
        CHECK(w.city(2, 1).stock[gWood] == 20);
        for (int t = 0; t < sim::kRouteDwellTicks + 2; ++t) sim::step(w, sd, sim::kNoCommands); // Umschlag an C
        CHECK(w.city(3, 1).stock[gTobacco] == 20);
        CHECK(sim::holdTotal(w.ships[0], gTobacco) == 0);
        CHECK(w.ships[0].route.next == 0); // weiter nach A
        return sim::worldHash(w);
    };
    const u64 h1 = run(600), h2 = run(600);
    CHECK(h1 == h2);
    CHECK(run(900) != h1); // Gegentest: anderer Zeitpunkt -> anderer Verlauf
}

TEST_CASE("m21: validateRoute mit n stops — 2..8, aufeinanderfolgende inseln verschieden, wartebedingung geprueft") {
    RouteWorld rw;
    const char* why = nullptr;
    sim::TradeRoute r = rw.route();
    r.stops.assign(1, sim::RouteStop{1, {{gWood, 10}}, -1, 0});
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "2 to 8 stops");
    r.stops.assign(9, sim::RouteStop{1, {}, -1, 0});
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "2 to 8 stops");
    r = rw.route();
    r.stops.push_back(sim::RouteStop{1, {{gWood, 10}}, -1, 0}); // [1, 2, 1]: letzter und erster Stop gleich
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "two consecutive stops on the same island");
    r = rw.route();
    r.stops[1].waitGood = gTobacco;
    r.stops[1].waitAmount = 0;
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "invalid amount to wait for");
    r.stops[1].waitAmount = 999;
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    r.stops[1].waitAmount = 20;
    CHECK(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    r.stops[1].waitGood = 99;
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "unknown good to wait for");
    // Alte Zwei-Stop-Route unveraendert gueltig, Default-Laenge ist 2
    CHECK(sim::TradeRoute{}.stops.size() == 2);
    CHECK(sim::validateRoute(rw.w, rw.sd, 1, rw.route(), &why));
}

TEST_CASE("m21: save v9 — handelsauftraege und wartebedingung im round-trip, v8 -> v9 setzt defaults") {
    RouteWorld rw;
    const data::SaveDefs saveDefs = makeTestSaveDefs(rw.bdefs, rw.sdefs, nullptr);
    rw.w.city(1, 1).trade[gWood] = 20;
    rw.w.city(2, 1).trade[gTobacco] = sim::encodeSell(4);
    sim::TradeRoute r = rw.route();
    r.stops[1].waitGood = gTobacco;
    r.stops[1].waitAmount = 20;
    const sim::Command c[1] = {sim::SetRoute{1, r}};
    sim::step(rw.w, rw.sd, c);
    REQUIRE(rw.w.ships[0].route.active);
    const nlohmann::json doc = data::worldToJson(rw.w, saveDefs, data::SaveMeta{});
    CHECK(doc["version"] == data::kSaveVersion);
    CHECK(doc["world"]["islands"][0]["cities"][0]["trade"]["wood"] == 20);
    CHECK(doc["world"]["islands"][1]["cities"][0]["trade"]["tobacco"] == sim::encodeSell(4));
    CHECK(doc["world"]["islands"][0]["cities"][1]["trade"].empty());
    CHECK(doc["world"]["ships"][0]["route"]["stops"].size() == 2);
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["wait"]["good"] == "tobacco");
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["wait"]["amount"] == 20);
    CHECK(doc["world"]["ships"][0]["route"]["stops"][0]["wait"]["good"].is_null());
    sim::World back;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, back, meta) == data::LoadError::None);
    CHECK_FALSE(meta.migrated);
    CHECK(sim::worldHash(back) == sim::worldHash(rw.w));
    CHECK(back.ships[0].route.stops[1].waitGood == gTobacco);
    CHECK(back.city(1, 1).trade[gWood] == 20);
    // v8-Dokument von Hand: ohne trade/wait, Version 8 -> Migration liefert leere Auftraege, keine Wartebedingung
    nlohmann::json v8 = doc;
    v8["version"] = 8;
    buildingsAsV10(v8);
    for (auto& isl : v8["world"]["islands"])
        for (auto& city : isl["cities"]) city.erase("trade");
    for (auto& s : v8["world"]["ships"])
        for (auto& st : s["route"]["stops"]) st.erase("wait");
    sim::World m;
    data::SaveMeta mm;
    REQUIRE(data::worldFromJson(v8, saveDefs, m, mm) == data::LoadError::None);
    CHECK(mm.migrated);
    CHECK(m.city(1, 1).trade[gWood] == 0);
    CHECK(m.ships[0].route.stops.size() == 2);
    CHECK(m.ships[0].route.stops[1].waitGood == -1);
    CHECK(m.ships[0].route.active);
    // Kaputte Stop-Zahl wird abgelehnt
    nlohmann::json one = doc;
    one["world"]["ships"][0]["route"]["stops"].erase(1);
    sim::World untouched;
    CHECK(data::worldFromJson(one, saveDefs, untouched, meta) == data::LoadError::Corrupt);
}

TEST_CASE("m21: echter v8-spielstand (tests/fixtures/v8_demo.sav) laedt migriert — keine auftraege, zwei stops, laeuft weiter") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const std::string kV8Fixture = std::string(NEULAND_SOURCE_DIR) + "/tests/fixtures/v8_demo.sav";
    const data::SaveInfo info = data::saveInfo(kV8Fixture);
    REQUIRE(info.exists);
    CHECK(info.version == 8);
    CHECK(info.tick == 1800);
    sim::World w;
    data::SaveMeta meta;
    REQUIRE(data::loadGame(kV8Fixture, defs.saveDefs(), w, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(w.tick == 1800);
    for (const sim::Island& isl : w.islands)
        for (const sim::IslandCity& c : isl.cities)
            for (const i32 t : c.trade) CHECK(t == 0);
    for (const sim::Ship& s : w.ships) {
        CHECK(s.route.stops.size() == 2);
        for (const sim::RouteStop& st : s.route.stops) CHECK(st.waitGood == -1);
    }
    CHECK(hex16(sim::worldHash(w)) == "52daa142e88e3531"); // Devlog 089: the houses of the old savegame follow the new rule for residents (every good raises the limit, more walkers). Before: 92fdb2bcaa75b107 · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: 62d8822771d75420 · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: facb9920214bed2e · Devlog 071: the def of the stone road moved the def indices; behaviour unchanged. Before: 034ebae1bca52d95 · M21 (trade/wait im Hash) ; Devlog 044: zweiter Markthaus-Karren: ed5a79ae74411384
    // Devlog 044: markthaus.carts ging 1 -> 2. Karren entstehen nur beim Bauen, ein laufender Spielstand
    // behielte seine alte Zahl also fuer immer — der Abgleich beim Laden gibt bestehenden Hubs den zweiten.
    auto cartsOfDef = [&](const sim::World& world, const char* id) {
        const u16 want = static_cast<u16>(defs.buildingIndex(id));
        int hubs = 0, carts = 0;
        for (usize i = 1; i < world.buildings.size(); ++i)
            if (world.buildings[i].alive && world.buildings[i].def == want) ++hubs;
        for (const sim::Cart& c : world.carts)
            if (c.home < world.buildings.size() && world.buildings[c.home].def == want) ++carts;
        return std::pair<int, int>{hubs, carts};
    };
    {
        const auto [hubs, carts] = cartsOfDef(w, "markthaus");
        REQUIRE(hubs > 0);
        CHECK(carts == hubs * 2);
    }
    const sim::SimDefs sd = defs.simDefs();
    for (int t = 0; t < 100; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.tick == 1900);
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_m21_resave.sav";
    REQUIRE(data::saveGame(path, w, defs.saveDefs(), meta));
    CHECK(data::saveInfo(path).version == data::kSaveVersion);
    sim::World w2;
    data::SaveMeta m2;
    REQUIRE(data::loadGame(path, defs.saveDefs(), w2, m2) == data::LoadError::None);
    CHECK_FALSE(m2.migrated);
    // Zugleich die Idempotenz des Karren-Abgleichs (Devlog 044): beim zweiten Laden darf nichts hinzukommen.
    CHECK(sim::worldHash(w2) == sim::worldHash(w));
    std::remove(path.c_str());
}

TEST_CASE("m21: setupVillage — neutrale partei von oben, dorf mit vier armen, startvorrat, kein kontor, territorium") {
    TradeWorld tw;
    const sim::Building& v = tw.w.buildings[tw.village];
    CHECK(tw.w.player(sim::kMaxPlayers).kind == sim::PlayerKind::Neutral);
    CHECK_FALSE(tw.w.player(sim::kMaxPlayers).economic());
    CHECK(v.owner == sim::kMaxPlayers);
    CHECK(v.def == kVillageDef);
    CHECK(v.builtTick == 0);
    CHECK(tw.w.city(1, tw.natives).kontor == 0);      // Dorf ist kein Kontor
    CHECK(tw.shop().stock[gTobacco] == 30);
    CHECK(tw.shop().stock[gWood] == 0);
    // Vier Arme der Laenge 4, alle mit dem Dorf als Besitzer, alle vom Dorf erreichbar
    int arms = 0;
    for (i32 y = 0; y < tw.w.size.y; ++y)
        for (i32 x = 0; x < tw.w.size.x; ++x) arms += tw.w.at(x, y).roadOwner == tw.natives;
    CHECK(arms == 16);
    const IVec2 o = v.origin;
    CHECK(tw.w.at(o.x + 1, o.y - 1).roadOwner == tw.natives);
    CHECK(tw.w.at(o.x + 1, o.y - 4).roadOwner == tw.natives);
    CHECK(tw.w.at(o.x - 4, o.y + 1).roadOwner == tw.natives);
    CHECK(tw.w.at(o.x + 3, o.y + 1).roadOwner == tw.natives);
    // Dorfgebiet blockiert fremdes Bauen (aeltester Hub), ausserhalb geht es
    CHECK(sim::canPlace(tw.w, tw.defs, kHouse, {o.x - 2, o.y - 2}, kP1) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canPlace(tw.w, tw.defs, kHouse, {1, 5}, kP1) == sim::PlaceError::None);
    // Ein zweites Dorf auf derselben Insel gibt es nicht; ein Dorf auf Insel 2 teilt die Partei
    CHECK(sim::setupVillage(tw.w, tw.sd, 1, kVillageDef) == 0);
    CHECK(sim::setupVillage(tw.w, tw.sd, 2, kVillageDef) == tw.natives);
    CHECK(sim::villageOf(tw.w, tw.defs, 2) != 0);
    CHECK(sim::nativePlayer(tw.w) == tw.natives);
    // Anschluss: Strasse bis an den Westarm -> verbunden (Referenz neu holen: das zweite Dorf hat w.buildings wachsen lassen)
    CHECK(sim::villageLinked(tw.w, tw.defs, tw.w.buildings[tw.village], kP1));
    CHECK_FALSE(sim::villageLinked(tw.w, tw.defs, tw.w.buildings[tw.village], 2));
    TradeWorld gap(false);
    CHECK_FALSE(sim::villageLinked(gap.w, gap.defs, gap.w.buildings[gap.village], kP1));
}

TEST_CASE("m21: kauf — hub-karren holen die ware am dorf ueber die dorfstrasse, geld beim aufladen, kein kredit, kein anschluss = nichts") {
    TradeWorld tw;
    tw.cmd(sim::SetTrade{1, gTobacco, 20});
    tw.run(1200);
    const i32 bought = tw.mine().stock[gTobacco];
    CHECK(bought >= 20);
    CHECK(bought <= 20 + 2 * tw.defs[kKontor].cartCapacity); // zwei Karren koennen ueberschiessen
    CHECK(tw.shop().stock[gTobacco] == 30 - bought);          // Erhaltung
    CHECK(tw.w.player(1).money == 1000 - static_cast<i64>(bought) * 10);
    CHECK(tw.w.player(tw.natives).money == 0);                // Dorfgeld wird nie gebucht
    CHECK(sim::simStats().tradeBought >= 20);
    // Karrenweg fuehrt ueber Dorfstrassen-Tiles
    bool viaVillageRoad = false;
    for (const sim::Cart& c : tw.w.carts)
        for (const IVec2 t : c.path) viaVillageRoad = viaVillageRoad || tw.w.at(t.x, t.y).roadOwner == tw.natives;
    // (nach dem Ziel sind die Karren idle und ihr Pfad geloescht — deshalb waehrend der Fahrt pruefen)
    TradeWorld live;
    live.cmd(sim::SetTrade{1, gTobacco, 20});
    for (int t = 0; t < 200 && !viaVillageRoad; ++t) {
        sim::step(live.w, live.sd, sim::kNoCommands);
        for (const sim::Cart& c : live.w.carts)
            if (c.state == sim::CartState::ToSource && c.source == live.village)
                for (const IVec2 p : c.path) viaVillageRoad = viaVillageRoad || live.w.at(p.x, p.y).roadOwner == live.natives;
    }
    CHECK(viaVillageRoad);
    // Auftrag loeschen: nichts mehr
    tw.cmd(sim::SetTrade{1, gTobacco, 0});
    tw.run(300);
    CHECK(tw.mine().stock[gTobacco] == bought);
    // Ohne Geld kein Kauf
    TradeWorld poor;
    poor.w.player(1).money = 5;
    poor.cmd(sim::SetTrade{1, gTobacco, 20});
    poor.run(400);
    CHECK(poor.mine().stock[gTobacco] == 0);
    CHECK(poor.shop().stock[gTobacco] == 30);
    CHECK(poor.w.player(1).money == 5);
    // Ohne Anschluss kein Kauf
    TradeWorld gap(false);
    gap.cmd(sim::SetTrade{1, gTobacco, 20});
    gap.run(400);
    CHECK(gap.mine().stock[gTobacco] == 0);
    CHECK(gap.w.player(1).money == 1000);
}

TEST_CASE("m21: verkauf — dorf-karren holen beim kontor des verkaeufers, geld an ihn, dorf nimmt nur bis zum limit") {
    TradeWorld tw;
    tw.w.city(1, 1).stock[gWood] = 50;
    tw.cmd(sim::SetTrade{1, gWood, sim::encodeSell(10)}); // verkaufen, 10 bleiben
    tw.run(1800);
    const i32 sold = tw.shop().stock[gWood];
    CHECK(sold == 20);                                     // Limit des Dorfs
    CHECK(tw.mine().stock[gWood] == 50 - sold);
    CHECK(tw.w.player(1).money == 1000 + static_cast<i64>(sold) * 4 * 50 / 100);
    CHECK(sim::simStats().tradeSold >= 20);
    // Der Verkaufsauftrag haelt den Rest zurueck: Limit voll -> Karren fahren nicht mehr
    for (const sim::Cart& c : tw.w.carts)
        if (tw.w.buildings[c.home].owner == tw.natives) CHECK(c.state == sim::CartState::Idle);
    // Verbrauch im Dorf schafft Platz, dann wird bis zum Behalten-Rest weiterverkauft
    TradeWorld eat(true, 0, 10); // Dorf verbraucht alle 10 Ticks ein Holz
    eat.w.city(1, 1).stock[gWood] = 50;
    eat.cmd(sim::SetTrade{1, gWood, sim::encodeSell(10)});
    eat.run(3600);
    CHECK(eat.mine().stock[gWood] == 10);
    CHECK(eat.w.player(1).money == 1000 + 40 * 4 * 50 / 100);
}

TEST_CASE("m21: dorfvorrat — nachwuchs je cycleTicks bis zum limit, verbrauch bis null; save/load mitten im zyklus bitgleich") {
    TradeWorld tw(true, 5, 5);
    tw.w.city(1, tw.natives).stock[gTobacco] = 0;
    tw.w.city(1, tw.natives).stock[gWood] = 20;
    tw.run(5 * 12);
    CHECK(tw.shop().stock[gTobacco] == 12);
    CHECK(tw.shop().stock[gWood] == 8);
    tw.run(5 * 40);
    CHECK(tw.shop().stock[gTobacco] == 30); // Limit
    CHECK(tw.shop().stock[gWood] == 0);
    // Save/Load in der Mitte eines Zyklus: der Nachwuchs haengt nur an World::tick
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(tw.defs, sdefs, nullptr);
    TradeWorld a(true, 5, 5);
    a.w.city(1, a.natives).stock[gTobacco] = 0;
    a.run(7);
    const nlohmann::json doc = data::worldToJson(a.w, saveDefs, data::SaveMeta{});
    sim::World b;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, b, meta) == data::LoadError::None);
    CHECK(b.player(a.natives).kind == sim::PlayerKind::Neutral);
    for (int t = 0; t < 23; ++t) { sim::step(a.w, a.sd, sim::kNoCommands); sim::step(b, a.sd, sim::kNoCommands); }
    CHECK(sim::worldHash(a.w) == sim::worldHash(b));
    CHECK(b.city(1, a.natives).stock[gTobacco] == 6);
}

TEST_CASE("m21: handel ist deterministisch — gleicher lauf, gleicher hash; ein fehlendes arm-tile aendert alles") {
    auto run = [](bool cutArm) {
        TradeWorld tw;
        if (cutArm) {
            const IVec2 o = tw.w.buildings[tw.village].origin;
            sim::removeRoad(tw.w, {o.x - 2, o.y + 1}); // Westarm unterbrochen: der Anschluss endet ins Leere
        }
        tw.w.city(1, 1).stock[gWood] = 50;
        tw.cmd(sim::SetTrade{1, gTobacco, 20});
        tw.cmd(sim::SetTrade{1, gWood, sim::encodeSell(10)});
        tw.run(1200);
        return std::pair{sim::worldHash(tw.w), tw.mine().stock[gTobacco]};
    };
    const auto a = run(false), b = run(false), c = run(true);
    CHECK(a.first == b.first);
    CHECK(a.second >= 20);
    CHECK(c.second == 0);
    CHECK(c.first != a.first);
}

TEST_CASE("m21: setupMatch mit doerfern — dorf auf suedgold vor mensch und gegner, kontore weichen aus, demo gruendet trotzdem") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    const sim::MatchSetup m = sim::defaultMatch(sd, true, defs.mapgen());
    REQUIRE(m.villages.size() == 1);
    CHECK(m.villages[0].island == 2);
    CHECK(m.villages[0].def == static_cast<u16>(defs.villageIndex("village_south")));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
    const u8 natives = sim::nativePlayer(w);
    CHECK(natives == sim::kMaxPlayers);
    const sim::BuildingHandle v = sim::villageOf(w, defs.buildingDefs(), 2);
    REQUIRE(v != 0);
    CHECK(v < w.city(1, 1).kontor);                                   // Dorf zuerst gesetzt
    CHECK(w.buildings[v].owner == natives);
    CHECK(w.city(2, natives).stock[defs.goodIndex("cigars")] == 60);
    CHECK(w.city(2, natives).kontor == 0);
    CHECK_FALSE(w.islands[1].settled());                              // fuer Kontore bleibt Suedgold frei
    CHECK(w.player(2).kind == sim::PlayerKind::Ai);                   // Gegner auf Ostwacht wie zuvor
    CHECK(w.player(1).money == defs.population().startMoney);
    // Der Mensch darf auf Suedgold gruenden — ausserhalb des Dorfgebiets
    IVec2 origin{}, pierAt{};
    REQUIRE(sim::kontorSpot(w, defs.buildingDefs(), 2, 1, origin, pierAt));
    const sim::BuildingDef& vd = defs.buildings()[w.buildings[v].def];
    CHECK(sim::footprintDistance(origin, defs.buildings()[kontor].footprint, w.buildings[v].origin, vd.footprint) > vd.radius);
    // Ohne Doerfer: dieselbe Karte, kein Dorf, keine neutrale Partei
    sim::World plain;
    sim::generateWorld(plain, defs.mapgen());
    sim::initEconomy(plain, defs.population());
    sim::MatchSetup none = m;
    none.villages.clear();
    REQUIRE(sim::setupMatch(plain, sd, none, kontor, pier) == 1);
    CHECK(sim::nativePlayer(plain) == 0);
    CHECK(sim::villageOf(plain, defs.buildingDefs(), 2) == 0);
}

TEST_CASE("m21: werft — auftrag per command, karren holen material, stapellauf am wasser, ohne auftrag kein verbrauch") {
    const std::vector<sim::BuildingDef> defs = makeYardDefs();
    std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    sdefs[0].costMoney = 100;
    const sim::SimDefs sd{defs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(1).money = 1000;
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeStartKontor(w, defs, kKontor, kPier, 1, kP1));
    w.city(1, 1).stock[gWood] = 20;
    w.city(1, 1).stock[gCloth] = 10;
    // Werft an der Westkueste von Insel A (x 2, Wasser bei x 1) und Strasse zum Kontor
    const IVec2 yardAt{2, 10};
    REQUIRE(sim::canPlace(w, defs, kYardDef, yardAt, kP1) == sim::PlaceError::None);
    const sim::BuildingHandle yard = sim::placeBuilding(w, defs, kYardDef, yardAt, 1, kP1);
    REQUIRE(yard != 0);
    sim::LayoutScratch ls;
    std::vector<IVec2> roads;
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, yardAt, {2, 2}, 1, kP1, ls, roads));
    for (const IVec2 t : roads) REQUIRE(sim::placeRoad(w, t, kP1));
    sim::step(w, sd, sim::kNoCommands);
    CHECK(w.buildings[yard].status == sim::WorkStatus::NoOrder);
    run(w, sd, 200);
    CHECK(w.buildings[yard].inStock[0] == 0); // ohne Auftrag holt die Werft nichts
    CHECK(w.city(1, 1).stock[gWood] == 20);
    // Fremder Auftrag wird abgelehnt, eigener gebucht
    const sim::PlayerCommand foreign[1] = {sim::PlayerCommand{2, sim::BuildShip{yardAt}}};
    sim::step(w, sd, foreign);
    CHECK(w.buildings[yard].residents == 0);
    const sim::Command order[1] = {sim::BuildShip{{yardAt.x + 1, yardAt.y + 1}}};
    sim::step(w, sd, order);
    CHECK(w.buildings[yard].residents == 1);
    CHECK(w.player(1).money == 900);
    REQUIRE(w.ships.size() == 0);
    int launched = -1;
    for (int t = 0; t < 1500 && launched < 0; ++t) {
        sim::step(w, sd, sim::kNoCommands);
        if (w.ships.size() == 1) launched = t;
    }
    REQUIRE(launched > 0);
    const sim::Ship& s = w.ships[0];
    CHECK(s.owner == kP1);
    CHECK(s.def == 0);
    CHECK(s.state == sim::ShipState::Idle);
    const IVec2 st = sim::posTile(s.pos);
    CHECK(sim::isNavigable(w, st.x, st.y));
    CHECK(sim::footprintDistance(st, {1, 1}, yardAt, {2, 2}) == 1);
    CHECK(w.buildings[yard].residents == 0);
    CHECK(w.buildings[yard].progress == 0);
    // Verbraucht: 4 Holz, 2 Stoff; was die Werft schon fuer den naechsten Zyklus geholt hat, liegt in ihrem Eingang (Erhaltung)
    CHECK(w.city(1, 1).stock[gWood] + w.buildings[yard].inStock[0] == 16);
    CHECK(w.city(1, 1).stock[gCloth] + w.buildings[yard].inStock[1] == 8);
    run(w, sd, 300);
    CHECK(w.ships.size() == 1); // kein zweiter Stapellauf ohne Auftrag
    CHECK(w.buildings[yard].status == sim::WorkStatus::NoOrder);
    // Zwei Auftraege hintereinander, Save mit offenem Auftrag
    const sim::Command two[2] = {sim::BuildShip{yardAt}, sim::BuildShip{yardAt}};
    sim::step(w, sd, two);
    CHECK(w.buildings[yard].residents == 2);
    CHECK(w.player(1).money == 700);
    const data::SaveDefs saveDefs = makeTestSaveDefs(defs, sdefs, nullptr);
    const nlohmann::json doc = data::worldToJson(w, saveDefs, data::SaveMeta{});
    CHECK(doc["world"]["buildings"][yard]["residents"] == 2);
    sim::World back;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, back, meta) == data::LoadError::None);
    CHECK(sim::worldHash(back) == sim::worldHash(w));
    for (int t = 0; t < 3000 && w.ships.size() < 3; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.ships.size() == 3);
    CHECK(w.buildings[yard].residents == 0);
}

TEST_CASE("m21: ki kauft beim dorf — anschlussstrasse und kaufauftrag per command, stoff kommt per karren, leicht handelt nicht") {
    const std::vector<sim::BuildingDef> defs = makeAiTradeDefs();
    const u16 villageDef = static_cast<u16>(defs.size() - 1);
    const sim::PopulationDef pop = makeTestPop();
    sim::TradeDef trade;
    trade.price[gCloth] = 5;
    trade.price[gWood] = 2;
    auto run = [&](bool tradeOn, int ticks) {
        sim::AiDef a = makeTestAi();
        for (sim::AiEconomyDef& e : a.economy) { e.reserveMoney = 0; }
        for (sim::AiExpansionDef& x : a.expansion) { x.trade = tradeOn; x.tradeTarget = 20; }
        a.rules = {{kHouse, 1, 1, 3}};
        sim::SimDefs sd{defs, &pop};
        sd.ai = &a;
        sd.trade = &trade;
        sim::World w = makeFlatWorld(60, 20);
        sim::initEconomy(w, pop);
        w.player(1).kind = sim::PlayerKind::Human;
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 1000;
        REQUIRE(sim::setupVillage(w, sd, 1, villageDef) == sim::kMaxPlayers);         // Dorf in der Inselmitte (~15,10)
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {22, 12}, 1, 2) != 0);          // KI, Radius 8: bis x 14 / y 4
        w.city(1, 2).stock[gWood] = 200;
        sim::resetSimStats();
        for (int t = 0; t < ticks; ++t) sim::step(w, sd, sim::kNoCommands);
        return w;
    };
    {
        const sim::World w = run(true, 2500);
        const sim::BuildingHandle vh = sim::villageOf(w, defs, 1);
        REQUIRE(vh != 0);
        CHECK(sim::villageLinked(w, defs, w.buildings[vh], 2));                       // Anschlussstrasse steht
        CHECK(w.city(1, 2).trade[gCloth] == 20);                                       // Kaufauftrag gesetzt ...
        CHECK(w.city(1, 2).trade[gWood] == 0);                                         // ... nur fuer die Kaufware
        CHECK(w.city(1, 2).stock[gCloth] >= 20);                                       // ... und die Karren haben geliefert
        CHECK(w.player(2).money < 1000 - 20 * 5 + 100);                                // bezahlt (plus Baukosten)
        CHECK(w.city(1, sim::kMaxPlayers).stock[gCloth] <= 40 - 20);
        CHECK(w.player(sim::kMaxPlayers).money == 0);
        CHECK(sim::worldHash(run(true, 2500)) == sim::worldHash(w));                  // deterministisch
    }
    {
        const sim::World w = run(false, 2500);
        CHECK(w.city(1, 2).trade[gCloth] == 0);
        CHECK(w.city(1, 2).stock[gCloth] == 0);
        CHECK_FALSE(sim::villageLinked(w, defs, w.buildings[sim::villageOf(w, defs, 1)], 2));
    }
}

TEST_CASE("m21: textmodell — dorf-infozeilen, route mit drei stops und wartebedingung, werft-zeilen") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    sim::MatchSetup m = sim::defaultMatch(sd, false, defs.mapgen());
    m.humanIsland = 2; // Mensch auf der Dorfinsel Suedgold
    REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 0);
    const sim::BuildingHandle vh = sim::villageOf(w, defs.buildingDefs(), 2);
    REQUIRE(vh != 0);
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, 1, scratch, snap);
    auto joined = [](const ui::InfoLines& lines) {
        std::string s;
        for (const ui::InfoLine& l : lines) s += l.text + "\n";
        return s;
    };
    std::string v = joined(ui::buildingInfoLines(defs, snap, w.buildings[vh], vh));
    CHECK(v.find("Coastal village") != std::string::npos);
    CHECK(v.find("Native village") != std::string::npos);
    CHECK(v.find("Belongs to natives") != std::string::npos);
    CHECK(v.find("Cigars  40 gold · in stock 60/60") != std::string::npos);
    CHECK(v.find("Tools  20 gold · room for 40/40") != std::string::npos); // 40 * 50 %
    CHECK(v.find("No road to the village road") != std::string::npos);      // Kontor da, Strasse nicht
    CHECK(v.find("Bauradius") == std::string::npos);                         // kein Hub-Text fuer Doerfer
    w.city(2, 1).trade[static_cast<usize>(defs.goodIndex("tobacco"))] = 30;
    sim::publish(w, sd, 1, scratch, snap);
    v = joined(ui::buildingInfoLines(defs, snap, w.buildings[vh], vh));
    CHECK(v.find("Order: buy Tobacco up to a stock of 30") != std::string::npos);
    // Aus Sicht einer Partei ohne Kontor auf der Insel
    sim::publish(w, sd, 2, scratch, snap);
    CHECK(joined(ui::buildingInfoLines(defs, snap, w.buildings[vh], vh)).find("You have no trading post") != std::string::npos);
    // Werft-Zeilen
    const u16 yard = static_cast<u16>(defs.buildingIndex("shipyard"));
    const sim::Building& k = w.buildings[w.city(2, 1).kontor];
    sim::World y = w;
    IVec2 at{-1, -1};
    for (i32 dy = -6; dy <= 6 && at.x < 0; ++dy)
        for (i32 dx = -6; dx <= 6 && at.x < 0; ++dx)
            if (sim::canPlace(y, defs.buildingDefs(), yard, {k.origin.x + dx, k.origin.y + dy}, 1) == sim::PlaceError::None) at = {k.origin.x + dx, k.origin.y + dy};
    REQUIRE(at.x >= 0);
    const sim::BuildingHandle yh = sim::placeBuilding(y, defs.buildingDefs(), yard, at, 2, 1);
    REQUIRE(yh != 0);
    y.buildings[yh].residents = 2;
    sim::publish(y, sd, 1, scratch, snap);
    const std::string yt = joined(ui::buildingInfoLines(defs, snap, y.buildings[yh], yh));
    CHECK(yt.find("Builds: Schooner from") != std::string::npos);
    CHECK(yt.find("Orders: 2") != std::string::npos);
    CHECK(yt.find("200 gold per order") != std::string::npos);
    CHECK(yt.find("Buffer:") == std::string::npos);
    // Route mit drei Stops im Schiffstext
    sim::TradeRoute r;
    r.active = true;
    r.stops.assign(3, sim::RouteStop{});
    r.stops[0] = {2, {}, -1, 0};
    r.stops[1] = {1, {{defs.goodIndex("wood"), 20}}, defs.goodIndex("wood"), 20};
    r.stops[2] = {3, {}, -1, 0};
    w.ships[0].route = r;
    w.ships[0].route.next = 1;
    sim::publish(w, sd, 1, scratch, snap);
    const std::string st = joined(ui::shipInfoLines(defs, snap, 1));
    CHECK(st.find("Route: Suedgold → Nordland → Ostwacht · next stop Nordland") != std::string::npos);
}

TEST_CASE("m21: abnahme — handelslauf mit karren und dreistopp-route, geldbilanz vorgerechnet, dreimal identisch") {
    // A (Heimat, Holz) — B (Dorf verkauft Tabak / kauft Holz; eigenes Kontor + Anschluss) — C (Kolonie).
    // Route A -> B -> C -> A: an A Holz laden, an B Holz entladen und Tabak laden (warten bis 20), an C Tabak entladen.
    // Kaufauftrag B: Tabak bis 20 im Lager; Verkaufsauftrag B: alles Holz. Testdefs ohne Steuer/Unterhalt: die Geldbilanz
    // ist genau der Handel.
    const std::vector<sim::BuildingDef> defs = makeTradeDefs();
    const sim::TradeDef trade = makeTestTrade(); // Tabak 10, Holz 4, Verkauf 50 %
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{defs, nullptr, sdefs, &kTestNav, nullptr, &trade};
    // Drei Inseln, B gross genug fuer Dorfgebiet (Radius 3) und ein Kontor an der Kueste
    auto makeIslands = [] {
        sim::World w = makeFlatWorld(90, 24, sim::Terrain::Water);
        landBlock(w, {2, 5, 11, 13}, 1);
        landBlock(w, {26, 2, 21, 19}, 2);
        sim::Island c;
        c.id = 3;
        c.name = "C";
        c.bbox = {60, 5, 11, 13};
        w.islands.push_back(c);
        landBlock(w, {60, 5, 11, 13}, 3);
        w.islands[0].bbox = {2, 5, 11, 13};
        w.islands[1].bbox = {26, 2, 21, 19};
        return w;
    };
    auto run = [&]() {
        sim::World w = makeIslands();
        w.player(1).kind = sim::PlayerKind::Human;
        w.player(1).money = 1000;
        REQUIRE(sim::setupVillage(w, sd, 2, kVillageDef) == sim::kMaxPlayers); // Dorf in der Mitte von B (um 36/11)
        REQUIRE(sim::placeStartKontor(w, defs, kKontor, kPier, 1, kP1));
        REQUIRE(sim::placeStartKontor(w, defs, kKontor, kPier, 2, kP1));
        REQUIRE(sim::placeStartKontor(w, defs, kKontor, kPier, 3, kP1));
        REQUIRE(sim::placeStartShip(w, defs, sdefs, 0, 1) == 1);
        w.city(1, 1).stock[gWood] = 100;
        // Anschluss auf B: Strasse vom Kontor bis an einen Dorfarm (Route ueber die Dorfstrassen erlaubt, nicht bebaubar)
        const sim::BuildingHandle vh = sim::villageOf(w, defs, 2);
        REQUIRE(vh != 0);
        sim::LayoutScratch ls;
        std::vector<IVec2> roads;
        REQUIRE(sim::findRoadRoute(w, defs, kRoad, w.buildings[vh].origin, {3, 3}, 2, kP1, ls, roads, sim::kMaxPlayers));
        for (const IVec2 t : roads) REQUIRE(sim::placeRoad(w, t, kP1));
        REQUIRE(sim::villageLinked(w, defs, w.buildings[vh], kP1));
        sim::TradeRoute r;
        r.active = true;
        r.stops.assign(3, sim::RouteStop{});
        r.stops[0] = {1, {{gWood, 20}}, -1, 0};
        r.stops[1] = {2, {{gWood, -20}, {gTobacco, 20}}, gTobacco, 20};
        r.stops[2] = {3, {{gTobacco, -20}}, -1, 0};
        const sim::Command cmds[3] = {sim::SetTrade{2, gTobacco, 20}, sim::SetTrade{2, gWood, sim::encodeSell(0)}, sim::SetRoute{1, r}};
        sim::step(w, sd, cmds);
        REQUIRE(w.ships[0].route.active);
        for (int t = 0; t < 4000; ++t) sim::step(w, sd, sim::kNoCommands);
        return w;
    };
    const sim::World a = run();
    const u64 bought = sim::simStats().tradeBought, sold = sim::simStats().tradeSold;
    const sim::World b = run(), c = run();
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(sim::worldHash(b) == sim::worldHash(c));
    // Erhaltung und Bilanz: alles Tabak stammt vom Dorf, alles Holz beim Dorf vom Spieler
    const i32 tabakDorf = a.city(2, sim::kMaxPlayers).stock[gTobacco], holzDorf = a.city(2, sim::kMaxPlayers).stock[gWood];
    const i32 tabakA = a.city(1, 1).stock[gTobacco], tabakB = a.city(2, 1).stock[gTobacco], tabakC = a.city(3, 1).stock[gTobacco];
    const i32 tabakShip = sim::holdTotal(a.ships[0], gTobacco);
    CHECK(tabakDorf + tabakA + tabakB + tabakC + tabakShip == 30);
    CHECK(static_cast<i32>(bought) == 30 - tabakDorf);
    CHECK(tabakC > 0);                                                         // die Route hat Tabak nach C gebracht
    CHECK(holzDorf == 20);                                                     // Limit des Dorfs erreicht
    CHECK(static_cast<i32>(sold) == holzDorf);
    const i64 expected = 1000 - static_cast<i64>(bought) * 10 + static_cast<i64>(sold) * 4 * 50 / 100;
    CHECK(a.player(1).money == expected);
    CHECK(a.player(sim::kMaxPlayers).money == 0);
    // Wartebedingung hat gegriffen: der Tabak lag in Portionen von 20 am Stueck an Bord, C hat Vielfache von 20
    CHECK(tabakC % 20 == 0);
}

