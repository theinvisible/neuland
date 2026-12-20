// Sim-Tests: test_economy (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

// ---------------------------------------------------------------------------------------------------
// Pull-Logistik: Karren holen ab (sim/logistics.h)
// ---------------------------------------------------------------------------------------------------

TEST_CASE("logistics: hub-karren holt beim holzfaeller, exakte fahrt, reservierung verhindert doppelabholung") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    REQUIRE(w.carts.size() == 2); // Kontor: 2 Karren
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3}); // Pfad Kontor -> Holzfaeller = genau dieses Tile => total 200 = 10 Ticks je Richtung
    CHECK(w.carts.size() == 2); // Produzenten haben keine Karren

    run(w, defs, 59);
    CHECK(w.carts[0].state == sim::CartState::Idle);
    run(w, defs, 1); // 60: Holz im Puffer, Karren 0 faehrt los (Dispatch im selben Tick), Karren 1 findet nichts mehr
    CHECK(w.buildings[wc].outStock == 1);
    CHECK(w.buildings[wc].outReserved == 1);
    CHECK(w.carts[0].state == sim::CartState::ToSource);
    CHECK(w.carts[0].source == wc);
    CHECK(w.carts[0].reserved == 1);
    CHECK(w.carts[0].good == gWood);
    REQUIRE(w.carts[0].path.size() == 1);
    CHECK(w.carts[0].path[0] == IVec2{4, 3});
    CHECK(w.carts[0].total() == 200);
    CHECK(w.carts[1].state == sim::CartState::Idle);
    run(w, defs, 9); // 69
    CHECK(w.carts[0].state == sim::CartState::ToSource);
    CHECK(w.carts[0].progress == 180);
    run(w, defs, 1); // 70: geladen
    CHECK(w.carts[0].state == sim::CartState::ToHome);
    CHECK(w.carts[0].amount == 1);
    CHECK(w.buildings[wc].outStock == 0);
    CHECK(w.buildings[wc].outReserved == 0);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);
    run(w, defs, 10); // 80: abgeladen
    CHECK(w.islands[0].city(1).stock[gWood] == 1);
    CHECK(w.carts[0].state == sim::CartState::Idle);
    CHECK(w.carts[0].amount == 0);
    CHECK(w.carts[1].state == sim::CartState::Idle);
}

TEST_CASE("logistics: bei gleich vollem puffer holt der hub zuerst beim naechstgelegenen betrieb") {
    // Devlog 059, Spielstand test123: eine spaeter gebaute Muehle direkt am KI-Kontor blieb voll, weil bei
    // Gleichstand der kleinere Handle gewann — und volle Puffer sind immer gleich voll. Jetzt zaehlt der Weg.
    auto defs = makeTestDefs();
    defs[kKontor].carts = 1; // ein Karren: die Reihenfolge seiner Fahrten ist die Auswahlordnung
    defs[kKontor].cartCapacity = defs[kWoodcutter].buffer; // ... und er leert einen Betrieb in einer Fahrt
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    for (i32 x = 1; x <= 14; ++x) placeRoad(w, defs, {x, 4});
    const sim::BuildingHandle far = place1(w, defs, kWoodcutter, {12, 5}, 1); // zuerst gebaut: der kleinere Handle
    const sim::BuildingHandle near = place1(w, defs, kWoodcutter, {5, 5}, 1);
    REQUIRE(far != 0);
    REQUIRE(near > far);
    w.buildings[far].outStock = w.buildings[near].outStock = defs[kWoodcutter].buffer; // beide voll (kein Wald: es kommt nichts nach)

    auto runUntil = [&](sim::CartState st) {
        for (int t = 0; t < 400 && w.carts[0].state != st; ++t) run(w, defs, 1);
        REQUIRE(w.carts[0].state == st);
    };
    runUntil(sim::CartState::ToSource);
    CHECK(w.carts[0].source == near); // nicht der aeltere Betrieb am Ende der Strasse
    runUntil(sim::CartState::Idle);
    CHECK(w.buildings[near].outStock == 0);
    CHECK(w.buildings[far].outStock == defs[kWoodcutter].buffer);
    // Der entfernte verhungert deshalb nicht: sobald der nahe leer ist, ist er der vollste.
    runUntil(sim::CartState::ToSource);
    CHECK(w.carts[0].source == far);
    runUntil(sim::CartState::Idle);
    CHECK(w.islands[0].city(1).stock[gWood] == 2 * defs[kWoodcutter].buffer);

    // Der Cursor laeuft in derselben Ordnung: groesster Puffer, dann Abstand, dann Handle. (Ohne forHub — die
    // Ordnung ist dieselbe, und der Hub-Zweig braucht die Lagerkapazitaet aus produce().)
    w.buildings[far].outStock = w.buildings[near].outStock = 3;
    const sim::BuildingHandle mid = place1(w, defs, kWoodcutter, {8, 5}, 1), twin = place1(w, defs, kWoodcutter, {8, 2}, 1);
    REQUIRE(mid != 0);
    REQUIRE(twin > mid);
    w.buildings[mid].outStock = w.buildings[twin].outStock = 3;
    placeRoad(w, defs, {9, 3}); // der Zwilling haengt ueber ein eigenes Tile an der Strasse
    sim::ProduceScratch s;
    sim::roadReach(w, defs, s.roads);
    sim::buildIndex(w, defs, s);
    const sim::Building& home = w.buildings[1];
    const IVec2 kfp = defs[kKontor].footprint, wfp = defs[kWoodcutter].footprint;
    auto dist = [&](sim::BuildingHandle h) { return sim::footprintDistance(home.origin, kfp, w.buildings[h].origin, wfp); };
    REQUIRE(dist(mid) == dist(twin)); // gleich weit: hier entscheidet der Handle
    REQUIRE(dist(near) < dist(mid));
    REQUIRE(dist(mid) < dist(far));
    std::vector<sim::BuildingHandle> order;
    i32 av = sim::kNoCursor, d = 0;
    sim::BuildingHandle h = 0;
    for (int k = 0; k < 8; ++k) {
        h = sim::logistics_detail::pickProducer(w, defs, s, home, defs[kKontor].radius, -1, false, av, d, h);
        if (h == 0) break;
        order.push_back(h);
        av = w.buildings[h].outStock - w.buildings[h].outReserved;
        d = dist(h);
    }
    CHECK(order == std::vector<sim::BuildingHandle>{near, mid, twin, far});
    // Ein vollerer Betrieb geht jedem naeheren vor.
    w.buildings[far].outStock = 4;
    CHECK(sim::logistics_detail::pickProducer(w, defs, s, home, defs[kKontor].radius, -1, false) == far);
}

TEST_CASE("logistics: die auslastung der hub-karren wird mitgemessen — steigt mit der arbeit, faellt ohne") {
    // Devlog 059: Anteil der Karren eines Hubs, die unterwegs sind, als gleitendes Mittel (world.h: hubCartLoad).
    auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    for (i32 y = 6; y <= 9; ++y)
        for (i32 x = 10; x <= 16; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    const sim::BuildingHandle kontor = place1(w, defs, kKontor, {1, 1}, 1);
    REQUIRE(kontor == 1);
    CHECK(sim::hubCartLoad(w.buildings[kontor]) == 0u);
    run(w, defs, 600);
    CHECK(sim::hubCartLoad(w.buildings[kontor]) == 0u); // nichts zu holen: die Karren stehen
    CHECK(sim::hubCartLoadPercent(w.buildings[kontor]) == 0);

    // Zwei Holzfaeller am Ende einer langen Strasse: jede Fahrt dauert, die Karren sind die meiste Zeit unterwegs.
    for (i32 x = 1; x <= 14; ++x) placeRoad(w, defs, {x, 4});
    const sim::BuildingHandle a = place1(w, defs, kWoodcutter, {11, 5}, 1), b = place1(w, defs, kWoodcutter, {13, 5}, 1);
    REQUIRE(a != 0);
    REQUIRE(b != 0);
    u32 prev = 0;
    bool rose = false;
    for (int k = 0; k < 30; ++k) {
        run(w, defs, 100);
        const u32 load = sim::hubCartLoad(w.buildings[kontor]);
        CHECK(load <= sim::kCartLoadOne);
        rose = rose || load > prev;
        prev = load;
    }
    CHECK(rose);
    const i32 busy = sim::hubCartLoadPercent(w.buildings[kontor]);
    CHECK(busy > 30);
    CHECK(busy <= 100);
    // Ein Betrieb ist kein Hub: sein Feld bleibt, was es war (bei ihm ist es der Verbrauchs-Akkumulator eines Wohnhauses).
    CHECK(w.buildings[a].needAcc[0] == 0u);

    // Ohne Arbeit faellt der Wert wieder — bis auf null, nicht nur bis kurz davor.
    sim::demolish(w, defs, a);
    sim::demolish(w, defs, b);
    run(w, defs, 500);
    CHECK(sim::hubCartLoadPercent(w.buildings[kontor]) < busy);
    run(w, defs, 12000);
    CHECK(sim::hubCartLoad(w.buildings[kontor]) == 0u);
    // Prozent und Rohwert passen zusammen.
    CHECK(sim::cartLoadFromPercent(100) == sim::kCartLoadOne);
    CHECK(sim::cartLoadFromPercent(0) == 0u);
    CHECK(sim::cartLoadFromPercent(85) < sim::kCartLoadOne);
}

TEST_CASE("logistics: ohne abholung fuellt sich der puffer und stoppt die produktion") {
    auto defs = makeTestDefs();
    defs[kKontor].carts = 0;
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    CHECK(w.carts.empty());
    run(w, defs, 240);
    CHECK(w.buildings[wc].outStock == 4);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    run(w, defs, 60); // 300: fuenfte Einheit passt nicht
    CHECK(w.buildings[wc].outStock == 4);
    CHECK(w.buildings[wc].status == sim::WorkStatus::StorageFull);
    CHECK(w.buildings[wc].progress == 60 * sim::kProgressScale);
    run(w, defs, 300);
    CHECK(w.buildings[wc].outStock == 4);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);
}

TEST_CASE("logistics: lager voll -> ueberschuss verfaellt, lager laeuft nie ueber, karren blockieren nicht") {
    // Zwei Holzfaeller, Kapazitaet 3. Karren A (Pfad 1 Tile) bringt bei 80 und 140, Karren B (Pfad 3 Tiles) bei 100
    // und 160 -> bei 160 ist das Lager voll (3), Karren B laedt 1 Holz ab, das verfaellt, und ist wieder frei.
    auto defs = makeTestDefs();
    defs[kKontor].storage = 3;
    sim::World w = makeFlatWorld(40, 12);
    // Je ein eigenes Waldtile: (5,8) liegt im Radius beider, (9,8) nur im Radius von wc2 (x 3..10 gegen x 1..8).
    // Seit Devlog 031 ist der Arbeitsradius unteilbar — mit nur einem Tile bekaeme wc2 nichts, und dieser Test
    // handelt vom vollen Lager, nicht von der Effizienz. Beide sollen also produzieren.
    w.at(5, 8).terrain = sim::Terrain::Forest;
    w.at(9, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc1 = place1(w, defs, kWoodcutter, {4, 4}, 1);
    const sim::BuildingHandle wc2 = place1(w, defs, kWoodcutter, {6, 4}, 1);
    for (i32 x = 4; x <= 7; ++x) placeRoad(w, defs, {x, 3});
    CHECK(w.buildings[wc1].efficiency == 100);
    CHECK(w.buildings[wc2].efficiency == 100);
    for (int t = 1; t <= 160; ++t) {
        sim::step(w, defs, sim::kNoCommands);
        REQUIRE(w.islands[0].city(1).stock[gWood] <= 3);
    }
    CHECK(w.islands[0].city(1).stock[gWood] == 3);
    for (const sim::Cart& c : w.carts) {
        CHECK(c.state == sim::CartState::Idle);
        CHECK(c.amount == 0);
    }
    for (int t = 1; t <= 300; ++t) {
        sim::step(w, defs, sim::kNoCommands);
        REQUIRE(w.islands[0].city(1).stock[gWood] <= 3);
    }
    CHECK(w.islands[0].city(1).stock[gWood] == 3);
    // Kein Platz im Lager -> kein Dispatch mehr; die Puffer fuellen sich (4 + 4) und die Holzfaeller stoppen
    CHECK(w.buildings[wc1].outStock == 4);
    CHECK(w.buildings[wc2].outStock == 4);
    CHECK(w.buildings[wc1].status == sim::WorkStatus::StorageFull);
}

TEST_CASE("logistics: kein direkter weg durch den kontor -> hub holt ab, verarbeiter nimmt aus dem lager") {
    // Farm links vom Kontor, Muehle rechts: beide Strassen enden am Kontor-Footprint, sind aber nicht direkt verbunden.
    auto build = [](const std::vector<sim::BuildingDef>& defs, sim::BuildingHandle& farm, sim::BuildingHandle& mill) {
        sim::World w = makeFlatWorld(40, 12);
        REQUIRE(place1(w, defs, kKontor, {4, 4}, 1) == 1); // Footprint 4..6 x 4..6
        farm = place1(w, defs, kFarm, {0, 4}, 1);           // 0..1 x 4..5, Strasse (2,4),(3,4) bis zum Kontor
        placeFields(w, defs, {0, 4});                                    // Felder (0,3),(1,3)
        mill = place1(w, defs, kMill, {9, 4}, 1);           // 9..10 x 4..5, Strasse (7,4),(8,4)
        placeRoad(w, defs, {2, 4}); placeRoad(w, defs, {3, 4});
        placeRoad(w, defs, {7, 4}); placeRoad(w, defs, {8, 4});
        return w;
    };
    sim::BuildingHandle farm = 0, mill = 0;

    // Ohne Hub-Karren: die Muehle findet keinen Strassenweg zur Farm (kein Durchfahren des Kontors) und bleibt stehen
    auto defs0 = makeTestDefs();
    defs0[kKontor].carts = 0;
    sim::World w0 = build(defs0, farm, mill);
    sim::RoadScratch rs;
    sim::roadReach(w0, defs0, rs);
    std::vector<IVec2> path;
    CHECK_FALSE(sim::roadPath(w0, defs0, {9, 4}, {2, 2}, {0, 4}, {2, 2}, 1, kP1, rs, path));
    run(w0, defs0, 200);
    CHECK(w0.buildings[farm].outStock == 2);
    CHECK(w0.buildings[farm].outReserved == 0);
    CHECK(w0.carts[static_cast<usize>(cartOf(w0, mill))].state == sim::CartState::Idle);
    CHECK(w0.buildings[mill].status == sim::WorkStatus::MissingInput);

    // Mit Kontor-Karren: Kontor holt bei der Farm ab (Pfad (3,4),(2,4) = 15 Ticks je Richtung, Lager bei 110), die
    // Muehle holt im selben Tick per Fallback beim Kontor (Pfad (8,4),(7,4)): laden 125, zu Hause 140.
    const auto defs = makeTestDefs();
    sim::World w = build(defs, farm, mill);
    const int mc = cartOf(w, mill);
    REQUIRE(mc >= 0);
    run(w, defs, 80);
    CHECK(w.carts[0].state == sim::CartState::ToSource);
    CHECK(w.carts[0].source == farm);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::Idle);
    run(w, defs, 30); // 110
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
    CHECK(w.carts[static_cast<usize>(mc)].fromStock);
    CHECK(w.carts[static_cast<usize>(mc)].source == 1);
    CHECK(w.carts[static_cast<usize>(mc)].path.size() == 2);
    run(w, defs, 15); // 125
    CHECK(w.islands[0].city(1).stock[gGrain] == 0);
    CHECK(w.carts[static_cast<usize>(mc)].amount == 1);
    run(w, defs, 15); // 140
    CHECK(w.buildings[mill].inStock[0] == 1);
}

TEST_CASE("logistics: abriss der quelle waehrend der fahrt, abriss des heimatgebaeudes") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    run(w, defs, 65); // Karren 0 unterwegs zum Holzfaeller
    REQUIRE(w.carts[0].state == sim::CartState::ToSource);
    REQUIRE(sim::demolish(w, defs, wc));
    // Gleicher Slot, gleicher Ursprung, gleiche Def: der neue Holzfaeller hat leeren Puffer -> Karren laedt 0
    const sim::BuildingHandle wc2 = place1(w, defs, kWoodcutter, {4, 4}, 1);
    CHECK(wc2 == wc);
    CHECK(w.buildings[wc2].outStock == 0);
    run(w, defs, 5); // 70
    CHECK(w.carts[0].state == sim::CartState::ToHome);
    CHECK(w.carts[0].amount == 0);
    CHECK(w.buildings[wc2].outStock == 0);
    CHECK(w.buildings[wc2].outReserved == 0);
    run(w, defs, 10); // 80
    CHECK(w.carts[0].state == sim::CartState::Idle);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);

    // Heimatgebaeude abreissen: Muehle mit Karren auf dem Hinweg zur Farm
    auto defs2 = makeTestDefs();
    defs2[kKontor].carts = 0;
    sim::World w2 = makeFlatWorld(40, 12);
    place1(w2, defs2, kKontor, {1, 1}, 1);
    const sim::BuildingHandle farm = place1(w2, defs2, kFarm, {6, 1}, 1); placeFields(w2, defs2, {6, 1});
    const sim::BuildingHandle mill = place1(w2, defs2, kMill, {9, 1}, 1);
    for (i32 x = 4; x <= 10; ++x) placeRoad(w2, defs2, {x, 3});
    run(w2, defs2, 90);
    REQUIRE(w2.carts.size() == 1);
    REQUIRE(w2.carts[0].state == sim::CartState::ToSource);
    CHECK(w2.buildings[farm].outReserved == 1);
    REQUIRE(sim::demolish(w2, defs2, mill));
    CHECK(w2.carts.empty());
    CHECK(w2.buildings[farm].outReserved == 0); // Reservierung freigegeben
    run(w2, defs2, 10);
    CHECK(w2.buildings[farm].outStock == 1);
}

TEST_CASE("logistics: hub laesst dem verarbeiter den vortritt, bis der puffer voll ist") {
    // Farm {6,1} und Muehle {9,1} an derselben Strasse: der Kontor holt Getreide nicht ab, solange die Muehle es direkt
    // holen kann und der Farm-Puffer nicht voll ist.
    {
        const auto defs = makeTestDefs();
        sim::World w = makeFlatWorld(40, 12);
        REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
        const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); placeFields(w, defs, {6, 1});
        const sim::BuildingHandle mill = place1(w, defs, kMill, {9, 1}, 1);
        for (i32 x = 4; x <= 10; ++x) placeRoad(w, defs, {x, 3});
        const int mc = cartOf(w, mill);
        run(w, defs, 80); // Getreide im Puffer: nur der Muehlen-Karren faehrt
        CHECK(w.buildings[farm].outReserved == 1);
        CHECK(w.carts[0].state == sim::CartState::Idle);
        CHECK(w.carts[1].state == sim::CartState::Idle);
        CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
        run(w, defs, 400);
        CHECK(w.islands[0].city(1).stock[gGrain] == 0); // alles ging direkt an die Muehle
        CHECK(w.buildings[mill].inStock[0] + w.buildings[mill].outStock > 0);
    }
    // Muehle mit vollem Eingangspuffer, die nie verbraucht (braucht 100 Getreide je Zyklus): sie zaehlt als erreichbarer
    // Verarbeiter, holt aber nichts -> Farm-Puffer laeuft voll (4 bei 320), dann holt der Kontor ab (Pfad 3 Tiles, 20 Ticks)
    {
        auto defs = makeTestDefs();
        defs[kMill].production.inputs = {{gGrain, 100}};
        sim::World w = makeFlatWorld(40, 12);
        REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
        const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); placeFields(w, defs, {6, 1});
        const sim::BuildingHandle mill = place1(w, defs, kMill, {9, 1}, 1);
        w.buildings[mill].inStock[0] = 4;
        for (i32 x = 4; x <= 10; ++x) placeRoad(w, defs, {x, 3});
        run(w, defs, 319);
        CHECK(w.buildings[farm].outStock == 3);
        CHECK(w.buildings[farm].outReserved == 0);
        CHECK(w.carts[0].state == sim::CartState::Idle);
        run(w, defs, 1); // 320: Puffer voll -> beide Kontor-Karren fahren (je 2 reserviert)
        CHECK(w.buildings[farm].outStock == 4);
        CHECK(w.buildings[farm].outReserved == 4);
        CHECK(w.carts[0].state == sim::CartState::ToSource);
        CHECK(w.carts[1].state == sim::CartState::ToSource);
        run(w, defs, 40); // 360: 4 Getreide im Lager, Puffer leer
        CHECK(w.islands[0].city(1).stock[gGrain] == 4);
        CHECK(w.buildings[farm].outStock == 0);
    }
    // Ohne erreichbaren Verarbeiter holt der Kontor sofort
    {
        const auto defs = makeTestDefs();
        sim::World w = makeFlatWorld(40, 12);
        REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
        const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); placeFields(w, defs, {6, 1});
        for (i32 x = 4; x <= 7; ++x) placeRoad(w, defs, {x, 3});
        run(w, defs, 80);
        CHECK(w.buildings[farm].outReserved == 1);
        CHECK(w.carts[0].state == sim::CartState::ToSource);
    }
}

TEST_CASE("logistics: kette bis brot im lager mit kontor-karren, puffer-grenzen") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); placeFields(w, defs, {6, 1});
    const sim::BuildingHandle mill = place1(w, defs, kMill, {9, 1}, 1);
    const sim::BuildingHandle bakery = place1(w, defs, kBakery, {12, 1}, 1);
    for (i32 x = 4; x <= 13; ++x) placeRoad(w, defs, {x, 3});
    REQUIRE(w.carts.size() == 4);
    for (int t = 1; t <= 3000; ++t) {
        sim::step(w, defs, sim::kNoCommands);
        for (const sim::BuildingHandle h : {farm, mill, bakery}) {
            REQUIRE(w.buildings[h].outStock <= 4);
            REQUIRE(w.buildings[h].outReserved <= w.buildings[h].outStock);
            REQUIRE(w.buildings[h].inStock[0] <= 4); // der Eingangspuffer ist eine echte Obergrenze, keine Schwelle
                                                     // (bis Devlog 040 stand hier 4 + 2: "Nachholen unter 4 plus eine Ladung")
        }
        REQUIRE(w.islands[0].city(1).stock[gBread] <= 100);
    }
    CHECK(w.islands[0].city(1).stock[gBread] > 0);
    CHECK(w.buildings[bakery].progress + w.buildings[bakery].outStock + w.islands[0].city(1).stock[gBread] > 0);
    // Kontor-Karren konkurrieren um Getreide/Mehl: was sie holen, landet im Lager und dient der Muehle als Fallback
    CHECK(w.islands[0].city(1).stock[gBread] >= 4);
}

// ---------------------------------------------------------------------------------------------------
// M5: Bevoelkerung, Beduerfnisse, Geld, Aufstieg
// ---------------------------------------------------------------------------------------------------

// Devlog 040: `inputBuffer` ist eine echte Obergrenze, keine blosse Nachbestellschwelle. Disponiert wird
// unterhalb der Schwelle, geladen wurde aber immer `cartCapacity` — der freie Platz zu Hause kam in der
// Rechnung nicht vor. Die Test-Defs haben cartCapacity 2 bei inputBuffer 4; 2 teilt 4, deshalb war der
// Ueberlauf hier nie zu sehen. Mit 3 geht es nicht auf, und genau das prueft dieser Fall.
TEST_CASE("logistics: der eingangspuffer laeuft nicht ueber — geladen wird nur, was passt") {
    auto defs = makeTestDefs();
    defs[kMill].cartCapacity = 3;
    defs[kMill].inputBuffer = 4;
    defs[kMill].production.inputs = {{gGrain, 99}}; // startet nie einen Zyklus: der Puffer wird nur gefuellt, nie geleert
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    w.islands[0].city(1).stock[gGrain] = 20;
    const sim::BuildingHandle mill = place1(w, defs, kMill, {4, 4}, 1); // Pfad (4,3) = 1 Tile = 10 Ticks je Richtung
    REQUIRE(mill != 0);
    placeRoad(w, defs, {4, 3});

    run(w, sd, 21);
    CHECK(w.buildings[mill].inStock[0] == 3);              // erste Fahrt: volle Ladung
    CHECK(w.islands[0].city(1).stock[gGrain] == 17);
    run(w, sd, 21);
    CHECK(w.buildings[mill].inStock[0] == 4);              // zweite Fahrt: nur noch 1 — vorher waeren es 6
    CHECK(w.islands[0].city(1).stock[gGrain] == 16);       // und nur 1 aus dem Lager genommen, nicht 3
    for (int t = 0; t < 300; ++t) {
        sim::step(w, sd, sim::kNoCommands);
        REQUIRE(w.buildings[mill].inStock[0] <= defs[kMill].inputBuffer);
        REQUIRE(w.islands[0].city(1).stock[gGrain] + w.buildings[mill].inStock[0] == 20); // nichts vernichtet
    }
    CHECK(w.buildings[mill].inStock[0] == 4);
}

TEST_CASE("defs: population laden — stufen, alternativen, hundertstel, wohnhaus-karren, unterhalt") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::PopulationDef& p = defs.population();
    REQUIRE(p.tiers.size() == 3);
    CHECK(p.startMoney == 5000);
    CHECK(p.houseBuffer == 6);
    CHECK(p.tiers[0].id == "pioneer");
    CHECK(p.tiers[0].maxResidents == 8);
    CHECK(p.tiers[0].taxH == 200);
    // One list for all tiers (Devlog 089): the old slots stay where they were (fish, cloth, alcohol, bread), then smoked fish and
    // felt hats, then kites and what was tobacco (Devlog 095) and is cigars since Devlog 096
    REQUIRE(p.needs.size() == 8);
    const char* order[] = {"fish", "cloth", "alcohol", "bread", "smoked_fish", "felt_hat", "kite", "cigars"};
    for (usize k = 0; k < 8; ++k) CHECK(p.needs[k].goods == std::vector<i32>{defs.goodIndex(order[k])}); // no alternatives any more
    CHECK(p.needs[0].rateM == 40);
    CHECK(p.needs[3].rateM == 20);
    CHECK(p.role(0, 0) == sim::NeedRole::Basic);
    CHECK(p.role(4, 0) == sim::NeedRole::Advance); // smoked fish: the advance good of the pioneers ...
    CHECK(p.role(4, 1) == sim::NeedRole::Basic);   // ... and an ordinary good of the settlers
    CHECK(p.role(6, 1) == sim::NeedRole::Advance); // kites: the advance good of the settlers (Devlog 095) ...
    CHECK(p.role(6, 2) == sim::NeedRole::Basic);   // ... and the citizens live on them
    CHECK(p.needs[6].residents == 10);             // until stage 4 brings sorbet and mushrooms
    CHECK(p.needs[6].rateM == 12);
    for (const usize k : {usize{2}, usize{7}}) {   // alcohol and cigars: extras from the settlers on
        CHECK(p.role(k, 0) == sim::NeedRole::None);
        CHECK(p.role(k, 1) == sim::NeedRole::Extra);
        CHECK(p.role(k, 2) == sim::NeedRole::Extra);
        CHECK(p.needs[k].residents == 2);
        CHECK(p.needs[k].rateM == 10);
    }
    CHECK(p.role(3, 0) == sim::NeedRole::None);    // no bread for pioneers
    CHECK(p.residentsPerWalker == 10);
    // The basic goods of each tier add up to its maxResidents
    for (usize t = 0; t < 3; ++t) {
        i32 sum = 0;
        for (usize k = 0; k < p.slots(); ++k)
            if (p.role(k, t) == sim::NeedRole::Basic) sum += p.needs[k].residents;
        CHECK(sum == p.tiers[t].maxResidents);
    }
    CHECK(p.tiers[1].maxResidents == 15);
    CHECK(p.tiers[2].maxResidents == 25);
    for (const sim::GoodAmount& g : p.startStock) CHECK(g.first != defs.goodIndex("bread"));
    CHECK(std::count(p.startStock.begin(), p.startStock.end(), sim::GoodAmount{defs.goodIndex("fish"), 30}) == 1);
    const sim::BuildingDef& house = defs.buildings()[static_cast<usize>(defs.buildingIndex("house"))];
    CHECK(house.residence);
    CHECK(house.carts == 1);
    CHECK(house.cartSpeed == 10); // walkerSpeed 1 Tile/s
    CHECK(house.cartCapacity == 4);
    CHECK(house.upkeepH == 0);
    CHECK(defs.buildings()[static_cast<usize>(defs.buildingIndex("mill"))].upkeepH == 800);
    CHECK(defs.buildings()[static_cast<usize>(defs.buildingIndex("woodcutter"))].upkeepH == 500);
    const sim::SimDefs sd = defs.simDefs();
    CHECK(sd.population == &p);
    CHECK(sd.pop().active());
    CHECK_FALSE(sim::SimDefs{defs.buildingDefs(), nullptr}.pop().active());
}

TEST_CASE("population: einwohner holt beim kontor ab (exakte laufzeit), zuzug alle moveInTicks") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    CHECK(w.player(1).money == 1000);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.islands[0].city(1).stock[gFish] = 10;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1); // Pfad (4,3) = 1 Tile = 10 Ticks je Richtung
    placeRoad(w, defs, {4, 3});
    const int hc = cartOf(w, house);
    REQUIRE(hc >= 0);
    const sim::Cart& c = w.carts[static_cast<usize>(hc)];
    run(w, sd, 1);
    CHECK(c.state == sim::CartState::ToSource);
    CHECK(c.fromStock);
    CHECK(c.source == 1);
    CHECK(c.good == gFish);
    CHECK(c.inputSlot == 0);
    CHECK(c.path.size() == 1);
    run(w, sd, 10); // 11: geladen
    CHECK(c.amount == 2);
    CHECK(w.islands[0].city(1).stock[gFish] == 8);
    run(w, sd, 10); // 21: zu Hause
    CHECK(w.buildings[house].needStock[0] == 2);
    run(w, sd, 21); // 42: zweiter Gang, Vorrat voll
    CHECK(w.buildings[house].needStock[0] == 4);
    CHECK(w.islands[0].city(1).stock[gFish] == 6);
    run(w, sd, 1); // 43: nichts mehr zu holen
    CHECK(c.state == sim::CartState::Idle);
    CHECK(w.buildings[house].status == sim::WorkStatus::Working);
    // Moving in: +1 every 100 ticks from the moment the first fish lies in the house (tick 21; Devlog 089: an empty house fills
    // with its first good), 8 residents at 820
    run(w, sd, 76); // 119
    CHECK(w.buildings[house].residents == 0);
    run(w, sd, 1); // 120
    CHECK(w.buildings[house].residents == 1);
    run(w, sd, 700); // 820
    CHECK(w.buildings[house].residents == 8);
    CHECK(w.buildings[house].tier == 0);
    CHECK(w.player(1).money > 1000); // Steuern sind geflossen
}

TEST_CASE("population: der hausvorrat laeuft nicht ueber — 6 sind 6, nicht 9") {
    // Die Kombination aus den echten Defs: walkerCapacity 4 bei houseBuffer 6. 4 teilt 6 nicht, also blieb bis
    // Devlog 040 aus 5 + 4 ein Vorrat von 9 stehen — das Panel zeigte "Vorrat 9/6", README sagte "max houseBuffer".
    auto defs = makeTestDefs();
    defs[kHouse].cartCapacity = 4;
    auto pop = makeTestPop();
    pop.houseBuffer = 6;
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    w.islands[0].city(1).stock[gFish] = 20;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
    REQUIRE(house != 0);
    placeRoad(w, defs, {4, 3});

    run(w, sd, 21);
    CHECK(w.buildings[house].needStock[0] == 4);        // erste Ladung voll
    run(w, sd, 21);
    CHECK(w.buildings[house].needStock[0] == 6);        // zweite nur noch 2 — vorher 8, mit der dritten 9
    CHECK(w.islands[0].city(1).stock[gFish] == 14);   // exakt 6 aus dem Lager, kein Schwund
    // Ueber die ganze Zuzugs- und Verbrauchsphase: der Vorrat bleibt unter der Grenze, und er wird auch erreicht.
    i32 seenMax = 0;
    for (int t = 0; t < 3000; ++t) {
        sim::step(w, sd, sim::kNoCommands);
        for (usize k = 0; k < 2; ++k) REQUIRE(w.buildings[house].needStock[k] <= pop.houseBuffer);
        seenMax = std::max<i32>(seenMax, w.buildings[house].needStock[0]);
    }
    CHECK(seenMax == pop.houseBuffer);
}

// Devlog 043: Vier Wohnhaeuser am selben Kontor, Weg 1 / 5 / 9 / 11 Tiles. Die Rundfahrt ist (L+1)*20 Ticks, das
// naechste Haus holt also sechsmal so oft aus demselben Insel-Lager wie das fernste. Vorher entschied die Naehe:
// auf der Demokarte stand ein Haus auf 6/6 und eines nebenan auf 1/0, und wer zu spaet kam, fuhr leer heim.
// Es gab bis hierher keinen einzigen Test mit mehr als einem Haus am selben Hub — genau deshalb fiel es nie auf.
TEST_CASE("logistics: knappe ware verteilt sich auf nahe und ferne haeuser (stufenplan je insel)") {
    auto defs = makeTestDefs();
    defs[kHouse].cartCapacity = 2;
    auto pop = makeTestPop();
    pop.houseBuffer = 6;
    pop.houseShareStep = 2;      // Stufe = eine Karrenladung
    pop.moveInTicks = 1000000;   // kein Zuzug: die Einwohnerzahl bleibt, wie der Test sie setzt
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0); // 3x3 ab 1/1, Radius 12 — deckt alle vier Haeuser
    for (i32 x = 4; x <= 15; ++x) placeRoad(w, defs, {x, 3});
    const i32 hx[4] = {4, 8, 12, 14}; // Weg zum Kontor: 1 / 5 / 9 / 11 Strassen-Tiles
    sim::BuildingHandle h[4] = {};
    for (usize i = 0; i < 4; ++i) {
        h[i] = place1(w, defs, kHouse, {hx[i], 4}, 1);
        REQUIRE(h[i] != 0);
        w.buildings[h[i]].residents = 1; // anspruchsberechtigt, verbraucht in 600 Ticks aber nichts (1*250 < kNeedScale)
    }

    // Block 1: fester, knapper Bestand. Vier Haeuser wollen zusammen 24, da sind 9.
    w.islands[0].city(1).stock[gFish] = 9;
    run(w, sd, 600);
    i32 lo = 1000, hi = 0, sum = 0;
    for (const sim::BuildingHandle hh : h) {
        const i32 v = w.buildings[hh].needStock[0];
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        sum += v;
    }
    CHECK(sum + w.islands[0].city(1).stock[gFish] == 9); // Erhaltung: nichts entsteht, nichts verfaellt
    CHECK(hi - lo <= pop.houseShareStep);                // die Spanne ist die Aussage (vorher: 6 gegen 0)
    CHECK(lo >= 2);                                      // auch das fernste Haus wurde bedient

    // Block 2: Dauerbetrieb mit Verbrauch und knappem Zufluss — niemand darf abrutschen.
    for (const sim::BuildingHandle hh : h) w.buildings[hh].residents = 8; // 1 Fisch je 300 Ticks je Haus
    for (int t = 0; t < 3000; ++t) {
        if (t % 80 == 0) w.islands[0].city(1).stock[gFish] += 1; // ~94 % Deckung: knapp, aber tragbar
        sim::step(w, sd, sim::kNoCommands);
        for (const sim::BuildingHandle hh : h) REQUIRE(w.buildings[hh].needStock[0] <= pop.houseBuffer);
    }
    for (const sim::BuildingHandle hh : h) {
        CHECK(w.buildings[hh].residents == 8); // vorher zog das ferne Haus leer, waehrend das nahe voll sass
        CHECK(w.buildings[hh].unmet < static_cast<u16>(pop.declineTicks));
    }
}

TEST_CASE("population: verbrauch exakt, ohne nachschub fehlt der bedarf und einwohner ziehen aus") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    w.buildings[house].residents = 8;
    w.buildings[house].needStock[0] = 4; // Lager leer -> kein Nachschub
    // 8 Einwohner * 25 Hundertstel = 200 je Tick -> 1 Ware je 300 Ticks
    run(w, sd, 299);
    CHECK(w.buildings[house].needStock[0] == 4);
    CHECK(w.buildings[house].status == sim::WorkStatus::Working);
    run(w, sd, 1); // 300
    CHECK(w.buildings[house].needStock[0] == 3);
    run(w, sd, 899); // 1199
    CHECK(w.buildings[house].needStock[0] == 1);
    CHECK(w.buildings[house].status == sim::WorkStatus::Working);
    run(w, sd, 1); // 1200: letzte Einheit verbraucht -> Grundbedarf fehlt
    CHECK(w.buildings[house].needStock[0] == 0);
    CHECK(w.buildings[house].status == sim::WorkStatus::MissingInput);
    CHECK(w.buildings[house].residents == 8);
    run(w, sd, 198); // 1398
    CHECK(w.buildings[house].residents == 8);
    run(w, sd, 1); // 1399: 200 Ticks unerfuellt -> einer geht
    CHECK(w.buildings[house].residents == 7);
    CHECK(w.buildings[house].unmet == 0); // pioneers have no tier below them to fall back to (before Devlog 089 it counted anyway)
    CHECK(w.buildings[house].needAcc[0] == 199 * 8 * 250); // 1200 auf 0 verbraucht, dann 199 Ticks mit 8 Einwohnern (Abzug erst danach)
    run(w, sd, 200); // 1599: Akkumulator laengst am Deckel, keine Schulden
    CHECK(w.buildings[house].needAcc[0] == sim::kNeedScale);
    CHECK(w.buildings[house].residents == 6);
}

TEST_CASE("population: steuern bremsen den zuzug (>120 %) und treiben aus (>160 %)") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    auto setup = [&](u8 tax, u16 residents) {
        sim::World w = makeFlatWorld(40, 12);
        sim::initEconomy(w, pop);
        place1(w, defs, kKontor, {1, 1}, 1);
        w.islands[0].city(1).stock[gFish] = 100;
        const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
        placeRoad(w, defs, {4, 3});
        w.buildings[house].residents = residents;
        w.buildings[house].needStock[0] = 4;
        const sim::Command cmd[1] = {sim::SetTax{1, 0, tax}};
        sim::step(w, sd, cmd);
        return std::pair{w, house};
    };
    auto [w130, h130] = setup(130, 0);
    run(w130, sd, 400);
    CHECK(w130.islands[0].city(1).taxRate[0] == 130);
    CHECK(w130.buildings[h130].residents == 0); // Stagnation: versorgt, aber niemand kommt
    CHECK(w130.buildings[h130].status == sim::WorkStatus::Working);

    auto [w170, h170] = setup(170, 8);
    run(w170, sd, 198); // insgesamt 199 Ticks
    CHECK(w170.buildings[h170].residents == 8);
    run(w170, sd, 1); // 200
    CHECK(w170.buildings[h170].residents == 7);

    auto [w100, h100] = setup(100, 8);
    run(w100, sd, 500);
    CHECK(w100.buildings[h100].residents == 8);

    // SetTax ausserhalb: Stufe >= kMaxTiers ignoriert, unbekannte Insel ignoriert, > 200 geclampt
    const sim::Command bad[4] = {sim::SetTax{1, 9, 50}, sim::SetTax{0, 0, 50}, sim::SetTax{9, 0, 50}, sim::SetTax{1, 1, 250}};
    sim::step(w100, sd, bad);
    CHECK(w100.islands[0].city(1).taxRate[0] == 100); // Insel 0 und Insel 9 haben nichts geaendert
    CHECK(w100.islands[0].city(1).taxRate[1] == 200);
}

TEST_CASE("population: aufstieg mit stoff nach advanceTicks, abstieg ohne nahrung nach declineTicks") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.islands[0].city(1).stock[gFish] = 100;
    w.islands[0].city(1).stock[gCloth] = 100;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    w.buildings[house].residents = 8; // voll
    // Einwohner: Fisch bei 21 zu Hause, Stoff bei 42 -> ab Tick 42 alles erfuellt -> Aufstieg bei 42 + 899 = 941
    run(w, sd, 42);
    CHECK(w.buildings[house].needStock[0] == 2);
    CHECK(w.buildings[house].needStock[1] == 2);
    CHECK(w.buildings[house].advance == 1);
    run(w, sd, 898); // 940
    CHECK(w.buildings[house].tier == 0);
    CHECK(w.buildings[house].advance == 899);
    run(w, sd, 1); // 941
    CHECK(w.buildings[house].tier == 1);
    CHECK(w.buildings[house].advance == 0);
    CHECK(w.buildings[house].residents == 8); // bleiben, Haus waechst jetzt bis 12
    run(w, sd, 500);
    CHECK(w.buildings[house].residents == 12);
    CHECK(w.buildings[house].tier == 1);

    // Fisch kappen: Lager und Vorrat leer, unterwegs nichts mehr
    w.islands[0].city(1).stock[gFish] = 0;
    w.buildings[house].needStock[0] = 0;
    for (sim::Cart& c : w.carts) if (c.home == house) c.amount = 0;
    run(w, sd, 1);
    CHECK(w.buildings[house].status == sim::WorkStatus::MissingInput);
    run(w, sd, 1300);
    CHECK(w.buildings[house].tier == 0); // nach 1200 unerfuellten Ticks zurueck zu Pionieren
    CHECK(w.buildings[house].residents <= 8);
    CHECK(w.buildings[house].residents < 12);
}

TEST_CASE("economy: steuern und unterhalt exakt, SetTax, geld darf negativ werden") {
    auto defs = makeTestDefs();
    defs[kWoodcutter].upkeepH = 600; // 6 Gold je Minute
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.islands[0].city(1).stock[gFish] = 100;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    w.buildings[house].residents = 8;
    w.buildings[house].needStock[0] = 4;
    CHECK(sim::taxPerMinuteH(w, sd) == 1600); // 8 * 2 Gold
    run(w, sd, 600);
    CHECK(w.player(1).money == 1016);
    CHECK(w.buildings[house].residents == 8);

    place1(w, defs, kWoodcutter, {7, 4}, 1);
    CHECK(sim::upkeepPerMinuteH(w, defs) == 600);
    run(w, sd, 600);
    CHECK(w.player(1).money == 1026); // +16 - 6

    // 150 %: mehr Steuern, aber unter stayMaxTax (160) — niemand zieht aus (200 % wuerde die Einwohner vertreiben)
    const sim::Command tax150[1] = {sim::SetTax{1, 0, 150}};
    sim::step(w, sd, tax150);
    CHECK(sim::taxPerMinuteH(w, sd) == 2400);
    run(w, sd, 599);
    CHECK(w.player(1).money == 1044); // +24 - 6
    CHECK(w.buildings[house].residents == 8);

    w.player(1).money = 0;
    w.player(1).moneyAcc = 0;
    const sim::Command tax0[1] = {sim::SetTax{1, 0, 0}};
    sim::step(w, sd, tax0);
    run(w, sd, 599);
    CHECK(w.player(1).money == -6);
}

TEST_CASE("economy: steuersatz gilt je insel / stadt") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12); // linke Haelfte Insel 1, rechte Insel 2
    sim::initEconomy(w, pop);
    auto settle = [&](u8 island, i32 x) { // Kontor + versorgtes Haus, Layout je Insel gleich
        place1(w, defs, kKontor, {x + 1, 1}, island);
        w.islands[island - 1].city(1).stock[gFish] = 100;
        const sim::BuildingHandle house = place1(w, defs, kHouse, {x + 4, 4}, island);
        placeRoad(w, defs, {x + 4, 3});
        w.buildings[house].residents = 8;
        w.buildings[house].needStock[0] = 4;
        return house;
    };
    const sim::BuildingHandle houseA = settle(1, 0), houseB = settle(2, 20);
    const sim::Command cmds[2] = {sim::SetTax{1, 0, 100}, sim::SetTax{2, 0, 170}};
    sim::step(w, sd, cmds);
    CHECK(w.islands[0].city(1).taxRate[0] == 100);
    CHECK(w.islands[1].city(1).taxRate[0] == 170);

    // 8 Einwohner * 2 Gold je Minute, Insel B mit 170 %
    CHECK(sim::taxPerMinuteH(w, sd, kP1, 1) == 1600);
    CHECK(sim::taxPerMinuteH(w, sd, kP1, 2) == 2720);
    CHECK(sim::taxPerMinuteH(w, sd, kP1) == 4320); // island = 0: alle Inseln
    CHECK(sim::taxPerMinuteH(w, sd) == 4320);      // player = 0: alle Parteien
    CHECK(sim::taxPerMinuteH(w, sd, 2) == 0);      // Partei 2 besitzt hier nichts

    // Nur die teure Insel wandert ab (> stayMaxTax 160), die guenstige bleibt voll
    run(w, sd, 200);
    CHECK(w.buildings[houseA].residents == 8);
    CHECK(w.buildings[houseB].residents == 7);

    std::array<sim::TierStats, sim::kMaxTiers> statsA{}, all{};
    sim::tierStats(w, sd, statsA, 1);
    sim::tierStats(w, sd, all);
    CHECK(statsA[0].houses == 1);
    CHECK(all[0].houses == 2);
}

TEST_CASE("economy: baukosten — geld und material, 'Material fehlt'") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    const u16 house = static_cast<u16>(defs.buildingIndex("house"));
    const u16 road = static_cast<u16>(defs.buildingIndex("road"));
    const usize wood = static_cast<usize>(defs.goodIndex("wood"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    CHECK(w.player(1).money == 5000);
    CHECK(w.islands[0].city(1).stock[wood] == 20); // Devlog 065

    const IVec2 spot = findSpot(w, bd, house, 1);
    REQUIRE(spot.x >= 0);
    const sim::Command build[1] = {sim::PlaceBuilding{house, spot}};
    sim::step(w, sd, build);
    REQUIRE(w.buildingAt(spot.x, spot.y) != nullptr);
    CHECK(w.player(1).money == 4950);
    CHECK(w.islands[0].city(1).stock[wood] == 17);

    // Ohne Holz kein Haus, Strasse (nur Geld) geht weiter. Der Platz wird als Hausplatz gesucht, solange Holz da ist:
    // der erste Strassenplatz der Insel kann seit Devlog 029 neben einem Fluss liegen, wo kein 2x2-Haus hinpasst.
    IVec2 spot2{-1, -1};
    for (i32 y = 0; y < w.size.y && spot2.x < 0; ++y)
        for (i32 x = 0; x < w.size.x && spot2.x < 0; ++x) // Haus und Strasse am selben Ursprung (der 1x1 liegt weiter vom Kontor weg)
            if (canPlace1(w, bd, house, {x, y}) == sim::PlaceError::None && canPlace1(w, bd, road, {x, y}) == sim::PlaceError::None) spot2 = {x, y};
    REQUIRE(spot2.x >= 0);
    w.islands[0].city(1).stock[wood] = 2;
    CHECK(canPlace1(w, bd, house, spot2) == sim::PlaceError::NoMaterials);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::NoMaterials)) == "materials missing");
    CHECK(canPlace1(w, bd, road, spot2) == sim::PlaceError::None);
    const sim::Command cmds[2] = {sim::PlaceBuilding{house, spot2}, sim::PlaceBuilding{road, spot2}};
    sim::step(w, sd, cmds);
    CHECK(w.player(1).money == 4945);
    CHECK(sim::isRoadAt(w, spot2.x, spot2.y));
}

TEST_CASE("population: demo 30 minuten — einwohner ziehen ein, bilanz positiv, deterministisch") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    auto make = [&]() {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
        sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
        return w;
    };
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(NEULAND_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    // Devlog 065: die Demo waechst ab 20 Holz in build-Etappen auf Insel 1 — die gehoeren zur Siedlung. Schiff und
    // Kolonie bleiben draussen (kein Schiff in diesem Test).
    std::erase_if(sc.timeline, [](const sim::TimelineStep& st) { return st.kind != sim::TimelineStep::Kind::Build || st.island != 1; });
    sim::World a = make(), b = make();
    const std::vector<sim::Command> cmds = sim::buildSettlement(a, bd, sc);
    auto play = [&](sim::World& w) {
        std::vector<sim::Command> c = cmds;
        for (int t = 0; t < 18000; ++t) {
            sim::timelineCommands(w, sd, sc, w.tick, 0, c);
            sim::step(w, sd, c);
            c.clear();
        }
    };
    const auto t0 = std::chrono::steady_clock::now();
    play(a);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    play(b);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK_MESSAGE(sec < 5.0 * kTimeBudgetScale, "30 Minuten dauerten ", sec, " s");

    int houses = 0, residents = 0;
    for (usize i = 1; i < a.buildings.size(); ++i) {
        const sim::Building& h = a.buildings[i];
        if (!h.alive || !bd[h.def].residence) continue;
        ++houses;
        residents += h.residents;
        CHECK(h.residents > 0);
    }
    CHECK(houses == 8); // Devlog 089: three at the start, the ensure steps bring them to 8 (before: 2 + 2)
    CHECK(residents >= 20);
    CHECK(a.player(1).money > 3000);                                          // Baukosten ~1300, danach positive Bilanz
    CHECK(sim::taxPerMinuteH(a, sd) > sim::upkeepPerMinuteH(a, bd)); // laufende Bilanz positiv
    const i32 cap = sim::islandCapacity(a, bd, 1, kP1);
    for (usize g = 0; g < sim::kMaxGoods; ++g) CHECK(a.islands[0].city(1).stock[g] <= cap);
}


// ---------------------------------------------------------------------------------------------------
// Ausbaustufen (Devlog 065): Kontor und Markthaus, Command UpgradeBuilding
// ---------------------------------------------------------------------------------------------------

namespace {
// Test-Defs mit zwei Kontorstufen (II: Siedler-Bedingung, mehr Lager und Karren; III: Ziegel) und einer Markthausstufe.
std::vector<sim::BuildingDef> makeUpgradeDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    sim::BuildingDef::Upgrade k2;
    k2.name = "Kontor II";
    k2.cost.money = 300;
    k2.cost.materials = {{gWood, 10}};
    k2.storage = 170;
    k2.carts = 3;
    k2.reqTier = 1; // Siedler (makeTestPop)
    k2.reqResidents = 10;
    sim::BuildingDef::Upgrade k3 = k2;
    k3.name = "Kontor III";
    k3.cost.materials = {{gWood, 5}, {2 /* bricks */, 6}};
    k3.storage = 250;
    k3.carts = 3;
    k3.reqResidents = 0;
    d[kKontor].upgrades = {k2, k3};
    sim::BuildingDef::Upgrade m2;
    m2.name = "Markthaus II";
    m2.cost.money = 100;
    m2.carts = 3;
    m2.upkeepH = 1200;
    d[kMarkthaus].upkeepH = 1000;
    d[kMarkthaus].upgrades = {m2};
    return d;
}

int cartsHome(const sim::World& w, sim::BuildingHandle h) {
    int n = 0;
    for (const sim::Cart& c : w.carts) n += c.home == h ? 1 : 0;
    return n;
}
} // namespace

TEST_CASE("ausbau: kontor — bedingung, kosten, mehr lager und karren, hoechste stufe, fremde partei (Devlog 065)") {
    const std::vector<sim::BuildingDef> defs = makeUpgradeDefs();
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(1).money = 1000;
    const sim::BuildingHandle k = sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, kP1);
    REQUIRE(k != 0);
    const IVec2 at{3, 3};
    CHECK(cartsHome(w, k) == 2);
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 100);
    CHECK(sim::levelName(defs[kKontor], 0) == defs[kKontor].name); // Grundstufe: der Def-Name

    // Ohne Siedler: abgelehnt, nichts bezahlt
    w.city(1, kP1).stock[gWood] = 30;
    CHECK(sim::canUpgrade(w, defs, k, kP1) == sim::UpgradeError::NeedsTier);
    const sim::Command up[1] = {sim::UpgradeBuilding{at}};
    sim::applyCommands(w, sd, up, kP1);
    CHECK(w.buildings[k].level == 0);
    CHECK(w.player(1).money == 1000);

    // Zehn Siedler in einem Haus (Stufe 1): jetzt geht es — fremde Partei bleibt draussen
    const sim::BuildingHandle house = sim::placeBuilding(w, defs, kHouse, {10, 2}, 1, kP1);
    REQUIRE(house != 0);
    w.buildings[house].tier = 1;
    w.buildings[house].residents = 10;
    CHECK(sim::residentsAtLeast(w, defs, kP1, 1) == 10);
    CHECK(sim::residentsAtLeast(w, defs, kP1, 0) == 10); // "diese oder eine hoehere Stufe"
    CHECK(sim::canUpgrade(w, defs, k, 2) == sim::UpgradeError::NotOwner);
    const sim::PlayerCommand foreign[1] = {sim::PlayerCommand{2, sim::UpgradeBuilding{at}}};
    sim::applyCommands(w, sd, foreign);
    CHECK(w.buildings[k].level == 0);

    const u64 before = sim::worldHash(w);
    sim::applyCommands(w, sd, up, kP1);
    CHECK(w.buildings[k].level == 1);
    CHECK(w.player(1).money == 700);
    CHECK(w.city(1, kP1).stock[gWood] == 20);
    CHECK(cartsHome(w, k) == 3);
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 170);
    CHECK(sim::levelName(defs[kKontor], w.buildings[k].level) == "Kontor II");
    CHECK(sim::worldHash(w) != before);

    // Stufe III braucht Ziegel, keine Bevoelkerung mehr; Karren bleiben bei 3
    CHECK(sim::canUpgrade(w, defs, k, kP1) == sim::UpgradeError::NoMaterials);
    w.city(1, kP1).stock[2] = 6;
    sim::applyCommands(w, sd, up, kP1);
    CHECK(w.buildings[k].level == 2);
    CHECK(cartsHome(w, k) == 3);
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 250);
    CHECK(w.city(1, kP1).stock[2] == 0);
    CHECK(sim::canUpgrade(w, defs, k, kP1) == sim::UpgradeError::MaxLevel);
    sim::applyCommands(w, sd, up, kP1);
    CHECK(w.buildings[k].level == 2);

    // Ein Gebaeude ohne Stufen ist nicht ausbaubar
    CHECK(sim::canUpgrade(w, defs, house, kP1) == sim::UpgradeError::BadBuilding);

    // Die Sim laeuft mit den neuen Karren weiter, das Lager haelt die neue Grenze
    w.city(1, kP1).stock[gFish] = 240;
    run(w, sd, 50);
    CHECK(w.city(1, kP1).stock[gFish] <= 250);
}

TEST_CASE("ausbau: markthaus — karren und unterhalt der stufe, abriss nimmt alle karren mit, save behaelt die stufe (Devlog 065)") {
    const std::vector<sim::BuildingDef> defs = makeUpgradeDefs();
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(1).money = 1000;
    const sim::BuildingHandle k = sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, kP1);
    const sim::BuildingHandle m = sim::placeBuilding(w, defs, kMarkthaus, {8, 2}, 1, kP1);
    REQUIRE(k != 0);
    REQUIRE(m != 0);
    CHECK(cartsHome(w, m) == 1);
    CHECK(sim::upkeepPerMinuteH(w, defs, kP1) == 1000);
    // Ein Altstand ohne Stufe: Speichern schreibt kein "level"
    const data::SaveDefs saveDefs = makeTestSaveDefs(defs, {}, &pop);
    nlohmann::json doc = data::worldToJson(w, saveDefs, data::SaveMeta{});
    CHECK_FALSE(doc["world"]["buildings"][m].contains("level"));

    const sim::Command up[1] = {sim::UpgradeBuilding{{9, 3}}};
    sim::applyCommands(w, sd, up, kP1);
    REQUIRE(w.buildings[m].level == 1);
    CHECK(w.player(1).money == 900);
    CHECK(cartsHome(w, m) == 3);
    CHECK(sim::upkeepPerMinuteH(w, defs, kP1) == 1200);
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 100); // Markthaus bringt kein Lager

    // Save/Load: Stufe und Karren reisen mit, Hash bleibt gleich
    doc = data::worldToJson(w, saveDefs, data::SaveMeta{});
    CHECK(doc["world"]["buildings"][m]["level"] == 1);
    sim::World back;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, back, meta) == data::LoadError::None);
    CHECK(back.buildings[m].level == 1);
    CHECK(cartsHome(back, m) == 3);
    CHECK(sim::worldHash(back) == sim::worldHash(w));
    // Bekommt die Stufe spaeter mehr Karren (Def angehoben), ergaenzt der Loader sie nach der **Stufe**, nicht nach der Grundstufe
    std::vector<sim::BuildingDef> more = defs;
    more[kMarkthaus].upgrades[0].carts = 4;
    sim::World grown;
    REQUIRE(data::worldFromJson(doc, makeTestSaveDefs(more, {}, &pop), grown, meta) == data::LoadError::None);
    CHECK(cartsHome(grown, m) == 4);
    CHECK(cartsHome(grown, k) == 2);

    // Abriss nimmt alle Karren des ausgebauten Markthauses mit
    REQUIRE(sim::demolish(w, defs, m));
    CHECK(cartsHome(w, m) == 0);
}

TEST_CASE("ausbau: zwei karren je verarbeiter fuellen den eingangspuffer nicht ueber (Devlog 065)") {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    defs[kMill].carts = 2;
    defs[kMill].inputBuffer = 4;
    defs[kMill].production.cycleTicks = 4000; // die Muehle verbraucht im Test praktisch nichts
    sim::World w = makeFlatWorld(40, 12);
    w.player(1).kind = sim::PlayerKind::Human;
    const sim::BuildingHandle k = sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, kP1);
    const sim::BuildingHandle mill = sim::placeBuilding(w, defs, kMill, {6, 3}, 1, kP1);
    REQUIRE(k != 0);
    REQUIRE(mill != 0);
    for (i32 x = 2; x < 10; ++x) REQUIRE(sim::placeRoad(w, {x, 5}, kP1)); // unter Kontor (y 2..4) und Muehle (y 3..4)
    w.city(1, kP1).stock[gGrain] = 50;
    i32 maxIn = 0;
    for (int t = 0; t < 600; ++t) {
        sim::step(w, defs, sim::kNoCommands);
        maxIn = std::max(maxIn, w.buildings[mill].inStock[0]);
    }
    CHECK(maxIn > 0);
    CHECK(maxIn <= defs[kMill].inputBuffer + defs[kMill].production.inputs[0].second); // nie mehr als Puffer (+ der Zyklus, der schon laeuft)
}

TEST_CASE("economy: a house with a need in every slot — the resident fetches all of them, each is used up, none overflows") {
    auto defs = makeTestDefs();
    sim::PopulationDef pop = makeTestPop();
    // Every slot is a need of its own; the goods differ, so a mix-up of slots would show. The first one makes room for all
    // residents, so they stay whatever the others do.
    const sim::PopulationDef::Tier& t = pop.tiers[0];
    pop.needs.clear();
    for (usize k = 0; k < sim::kMaxNeeds; ++k) pop.needs.push_back({{static_cast<i32>(k)}, 100, k == 0 ? 8 : 0, 0, -1, false});
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle house = place1(w, defs, kHouse, {6, 4}, 1);
    REQUIRE(house != 0);
    for (i32 x = 4; x <= 8; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, 1));
    w.buildings[house].residents = static_cast<u16>(t.maxResidents);
    for (usize k = 0; k < sim::kMaxNeeds; ++k) w.city(1, 1).stock[k] = 50;
    std::array<bool, sim::kMaxNeeds> seen{};
    for (int i = 0; i < 6000; ++i) {
        sim::step(w, sd, sim::kNoCommands);
        for (usize k = 0; k < sim::kMaxNeeds; ++k) {
            REQUIRE(w.buildings[house].needStock[k] <= pop.houseBuffer);
            seen[k] = seen[k] || w.buildings[house].needStock[k] > 0;
        }
    }
    for (usize k = 0; k < sim::kMaxNeeds; ++k) {
        INFO("slot " << k);
        CHECK(seen[k]);
        CHECK(w.city(1, 1).stock[k] + w.buildings[house].needStock[k] < 50); // consumed, not only carried
    }
    for (const i32 v : w.buildings[house].inStock) CHECK(v == 0);
}
