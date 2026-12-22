// Sim-Tests: test_ai (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("m14: aiCommands ist rein — gleiche eingaben, gleiche commands und derselbe folgezustand") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World w = makeAiWorld(defs, pop);

    const sim::AiState before = w.aiState(2);
    std::vector<sim::Command> a, b;
    const sim::AiState after1 = sim::aiCommands(w, sd, 2, before, a);
    const sim::AiState after2 = sim::aiCommands(w, sd, 2, before, b);
    CHECK(a.size() == b.size());
    CHECK(!a.empty()); // die KI hat auf einer leeren Insel etwas zu tun
    CHECK(after1.rng.state == after2.rng.state);
    CHECK(after1.nextThink == after2.nextThink);
    CHECK(after1.goal == after2.goal);
    CHECK(after1.goalDef == after2.goalDef);
    for (usize i = 0; i < a.size() && i < b.size(); ++i) {
        const auto* pa = std::get_if<sim::PlaceBuilding>(&a[i]);
        const auto* pb = std::get_if<sim::PlaceBuilding>(&b[i]);
        REQUIRE((pa != nullptr) == (pb != nullptr));
        if (pa) {
            CHECK(pa->def == pb->def);
            CHECK(pa->origin == pb->origin);
        }
    }
    // Die Welt bleibt unberuehrt: aiCommands nimmt sie `const`, es gibt keinen zweiten Schreibpfad.
    CHECK(sim::worldHash(w) == sim::worldHash(makeAiWorld(defs, pop)));
    // Vor nextThink passiert nichts.
    std::vector<sim::Command> idle;
    const sim::AiState again = sim::aiCommands(w, sd, 2, after1, idle);
    CHECK(idle.empty());
    CHECK(again.nextThink == after1.nextThink);
}

TEST_CASE("m14: abgebrochen wird nach arbeitseinheiten, nicht nach der uhr") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    sim::World w = makeAiWorld(defs, pop);

    sim::AiDef wide = makeTestAi();
    sim::SimDefs sdWide{defs, &pop};
    sdWide.ai = &wide;
    std::vector<sim::Command> many;
    sim::aiCommands(w, sdWide, 2, w.aiState(2), many);

    sim::AiDef narrow = makeTestAi();
    for (sim::AiEconomyDef& e : narrow.economy) e.maxPlaceTries = 1; // genau ein geprueftes Tile je Suche
    sim::SimDefs sdNarrow{defs, &pop};
    sdNarrow.ai = &narrow;
    std::vector<sim::Command> few;
    sim::aiCommands(w, sdNarrow, 2, w.aiState(2), few);

    CHECK(few.size() < many.size()); // die Grenze wirkt
    CHECK(!many.empty());

    sim::AiDef capped = makeTestAi();
    for (sim::AiEconomyDef& e : capped.economy) e.maxCommands = 1;
    sim::SimDefs sdCapped{defs, &pop};
    sdCapped.ai = &capped;
    std::vector<sim::Command> one;
    sim::aiCommands(w, sdCapped, 2, w.aiState(2), one);
    CHECK(one.size() <= 1);
}

TEST_CASE("m14: die ki fasst fremdes eigentum nicht an") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeTestAi();
    sim::SimDefs withAi{defs, &pop};
    withAi.ai = &aiDef;
    const sim::SimDefs noAi{defs, &pop};

    // Der Mensch ist untaetig und hat *keine Produktion* — damit haengt sein Geld nicht an der
    // Reihenfolge der Handle-Vergabe (produce() laeuft Handles aufsteigend, siehe production.h).
    auto build = [&](sim::World& w) {
        const sim::BuildingHandle house = sim::placeBuilding(w, defs, kHouse, {2, 5}, 1, 1);
        REQUIRE(house != 0);
        w.buildings[house].residents = 8;
        w.buildings[house].needStock[0] = 1000;
        return house;
    };
    sim::World a = makeAiWorld(defs, pop);
    sim::World b = makeAiWorld(defs, pop);
    const sim::BuildingHandle houseA = build(a), houseB = build(b);
    CHECK(houseA == houseB);
    const IVec2 origin = a.buildings[houseA].origin;
    const i32 stockBefore = a.city(1, 1).stock[gWood];

    for (int i = 0; i < 600; ++i) sim::step(a, withAi, sim::kNoCommands); // KI baut
    for (int i = 0; i < 600; ++i) sim::step(b, noAi, sim::kNoCommands);   // niemand baut

    // Die KI hat gebaut ...
    int aiBuildings = 0;
    for (usize i = 1; i < a.buildings.size(); ++i)
        if (a.buildings[i].alive && a.buildings[i].owner == 2) ++aiBuildings;
    CHECK(aiBuildings > 1); // mehr als nur das Kontor

    // ... aber nichts vom Menschen angefasst: Gebaeude leben, gehoeren ihm, stehen wo sie standen.
    REQUIRE(a.building(houseA) != nullptr);
    CHECK(a.buildings[houseA].owner == 1);
    CHECK(a.buildings[houseA].origin == origin);
    CHECK(a.building(a.city(1, 1).kontor) != nullptr);
    for (usize i = 1; i < a.buildings.size(); ++i)
        if (a.buildings[i].alive && a.buildings[i].owner == 1)
            CHECK(b.buildings[i].owner == 1); // kein Gebaeude hat den Besitzer gewechselt

    // Geld und Lager des Menschen entwickeln sich exakt wie ohne Gegner — die KI zahlt aus ihrer Kasse.
    CHECK(a.player(1).money == b.player(1).money);
    CHECK(a.city(1, 1).stock[gWood] == b.city(1, 1).stock[gWood]);
    CHECK(a.city(1, 1).stock[gWood] == stockBefore);
    CHECK(a.city(1, 1).taxRate[0] == b.city(1, 1).taxRate[0]);

    // Und die KI hat wirklich bezahlt, statt gratis zu bauen.
    CHECK(a.player(2).money < pop.startMoney);
    CHECK(a.city(1, 2).stock[gWood] < 200);
}

TEST_CASE("m14: die ki baut nicht im baugebiet des menschen") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World w = makeAiWorld(defs, pop);
    const sim::Building* mine = w.building(w.city(1, 1).kontor);
    REQUIRE(mine != nullptr);
    const IVec2 myOrigin = mine->origin;
    const i32 myRadius = defs[kKontor].radius;

    for (int i = 0; i < 900; ++i) sim::step(w, sd, sim::kNoCommands);

    int checked = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.owner != 2) continue;
        ++checked;
        // territoryCheck laesst einen fremden aktiven Hub immer gewinnen — kein KI-Gebaeude darf im
        // Bauradius des menschlichen Kontors liegen.
        CHECK(sim::footprintDistance(b.origin, defs[b.def].footprint, myOrigin, defs[kKontor].footprint) > myRadius);
    }
    CHECK(checked > 1);
}

TEST_CASE("m14: determinismus — und der gegentest ueber die slot-reihenfolge") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;

    sim::World a = makeAiWorld(defs, pop), b = makeAiWorld(defs, pop);
    for (int i = 0; i < 400; ++i) sim::step(a, sd, sim::kNoCommands);
    for (int i = 0; i < 400; ++i) sim::step(b, sd, sim::kNoCommands);
    CHECK(sim::worldHash(a) == sim::worldHash(b));

    // Gegentest (THREADING.md R10): dieselben KI-Commands in umgekehrter Slot-Reihenfolge angewendet
    // muessen einen *anderen* Hash liefern. Ohne ihn zeigt der Vergleich oben nur, dass der Test die
    // Reihenfolge gar nicht bemerken wuerde.
    sim::World c = makeAiWorld(defs, pop);
    c.player(3).kind = sim::PlayerKind::Ai; // zweiter Gegner, damit es ueberhaupt zwei Slots gibt
    c.player(3).money = pop.startMoney;
    REQUIRE(sim::placeBuilding(c, defs, kKontor, {45, 3}, 2, 3) != 0);
    c.city(2, 3).stock[gWood] = 200;
    sim::World d = c;

    for (int i = 0; i < 200; ++i) sim::step(c, sd, sim::kNoCommands); // aufsteigend (aiThink)
    for (int i = 0; i < 200; ++i) {                                   // absteigend — verboten, aber messbar
        std::vector<sim::PlayerCommand> merged;
        for (u8 p = sim::kMaxPlayers; p >= 1; --p) {
            if (d.player(p).kind != sim::PlayerKind::Ai) continue;
            std::vector<sim::Command> cmds;
            d.aiState(p) = sim::aiCommands(d, sd, p, d.aiState(p), cmds);
            for (const sim::Command& cmd : cmds) merged.push_back(sim::PlayerCommand{p, cmd});
        }
        sim::SimDefs plain = sd;
        plain.ai = nullptr; // sonst denkt aiThink im step noch einmal
        sim::step(d, plain, std::span<const sim::PlayerCommand>{merged});
    }
    CHECK(sim::worldHash(c) != sim::worldHash(d));
}

TEST_CASE("m14: spielstand mitten im ki-spiel setzt identisch fort") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    REQUIRE(defs.hasAi());

    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    const int kontor = defs.buildingIndex("kontor"), pier = defs.buildingIndex("pier");
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(kontor), static_cast<u16>(pier), 1, 1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    REQUIRE(sim::setupOpponents(w, sd, static_cast<u16>(kontor), static_cast<u16>(pier)) > 0);
    for (int i = 0; i < 1200; ++i) sim::step(w, sd, sim::kNoCommands);
    REQUIRE(w.aiState(2).nextThink > 0); // die KI hat wirklich gedacht

    const nlohmann::json doc = data::worldToJson(w, defs.saveDefs(), {});
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, defs.saveDefs(), r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(w));

    // Und weiterlaufen lassen: ohne das KI-Gedaechtnis in der World liefe der geladene Stand anders.
    for (int i = 0; i < 600; ++i) sim::step(w, sd, sim::kNoCommands);
    for (int i = 0; i < 600; ++i) sim::step(r, sd, sim::kNoCommands);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
}

TEST_CASE("m14: setupOpponents setzt partei, geld, kontor und uebergibt das startlager") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    REQUIRE(defs.hasAi());
    REQUIRE(!defs.ai().opponents.empty());
    const u8 target = defs.ai().opponents[0];

    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    const int kontor = defs.buildingIndex("kontor"), pier = defs.buildingIndex("pier");
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(kontor), static_cast<u16>(pier), 1, 1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    CHECK(w.city(target, 1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 0); // M20: kein Insel-Startlager mehr
    i32 startWood = 0; // Startpaket je Partei (population.json; Devlog 065: 20 Holz)
    for (const sim::GoodAmount& g : defs.population().startStock)
        if (g.first == defs.goodIndex("wood")) startWood = g.second;
    CHECK(startWood == 20);

    REQUIRE(sim::setupOpponents(w, sd, static_cast<u16>(kontor), static_cast<u16>(pier)) == 1);
    CHECK(w.player(2).kind == sim::PlayerKind::Ai);
    CHECK(w.player(2).money == defs.population().startMoney);
    CHECK(w.city(target, 2).kontor != 0);
    // Die KI bekommt das Startpaket auf ihrer Startinsel; Partei 1 hat dort nichts.
    CHECK(w.city(target, 2).stock[static_cast<usize>(defs.goodIndex("wood"))] == startWood);
    CHECK(w.city(target, 1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 0);
    // M20: die KI bekommt ein Startschiff wie der Mensch (hier das einzige, der Mensch hat in diesem Test keins)
    REQUIRE(w.ships.size() == 1);
    CHECK(w.ships[0].owner == 2);
    CHECK(w.aiState(2).profile == sim::AiProfile{2, 2, 2});

    // Zweiter Aufruf: die Insel ist besiedelt, es kommt kein weiterer Gegner dazu.
    CHECK(sim::setupOpponents(w, sd, static_cast<u16>(kontor), static_cast<u16>(pier)) == 0);
    CHECK(w.player(3).kind == sim::PlayerKind::None);
}

// ===================================================================================================
// M20 — KI mit Tiefe
//
// 20.1 ist hash-neutral: Regel-Praedikate mit Defaults "aus", Profil-Stufen mit Stufe 2 = M14, die eine
// Startsequenz `setupMatch` und Zaehler. Das Gate dafuer ist `m18: referenz-hashes` (unveraendert).
// ===================================================================================================

TEST_CASE("m20: regel-praedikate — belowStock, fruchtbarkeit, heimat/kolonie, wirtschaftsstufe, input vor ort") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 20); // Insel 1 (x < 20): Getreide, Insel 2: Tabak + Zucker
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 2) != 0);
    w.city(1, 2).stock[gWood] = 200;
    const sim::AiProfile normal{};

    // Defaults: eine Regel ohne Bedingungen gilt ueberall
    sim::AiRule plain{kHouse, 1, 0, 0};
    CHECK(sim::ruleApplies(w, defs, plain, 1, 2, true, normal));
    CHECK(sim::ruleApplies(w, defs, plain, 2, 2, false, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, plain, 0, 2, true, normal));  // keine Insel
    CHECK_FALSE(sim::ruleApplies(w, defs, plain, 1, 0, true, normal));  // keine Partei
    sim::AiRule bad{static_cast<u16>(defs.size()), 1, 0, 0};
    CHECK_FALSE(sim::ruleApplies(w, defs, bad, 1, 2, true, normal));

    // Lagerbedingung: nur solange der Bestand unter der Schwelle liegt
    sim::AiRule below = plain;
    below.belowGood = gWood;
    below.belowAmount = 50;
    CHECK_FALSE(sim::ruleApplies(w, defs, below, 1, 2, true, normal)); // 200 >= 50
    w.city(1, 2).stock[gWood] = 10;
    CHECK(sim::ruleApplies(w, defs, below, 1, 2, true, normal));
    w.city(1, 2).stock[gWood] = 200;

    // Fruchtbarkeit: Hof und sein Feld nur, wo die Insel sie hat — kein JSON-Feld noetig
    sim::AiRule farm{kFarm, 1, 0, 0}, field{kField, 1, 0, 0}, tobacco{kTobaccoFarm, 1, 0, 0};
    CHECK(sim::ruleApplies(w, defs, farm, 1, 2, true, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, farm, 2, 2, false, normal));
    CHECK(sim::ruleApplies(w, defs, field, 1, 2, true, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, field, 2, 2, false, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, tobacco, 1, 2, true, normal));
    CHECK(sim::ruleApplies(w, defs, tobacco, 2, 2, false, normal));

    // Heimat / Kolonie
    sim::AiRule home = plain, colony = plain;
    home.where = sim::AiRule::Where::Home;
    colony.where = sim::AiRule::Where::Colony;
    CHECK(sim::ruleApplies(w, defs, home, 1, 2, true, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, home, 1, 2, false, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, colony, 1, 2, true, normal));
    CHECK(sim::ruleApplies(w, defs, colony, 1, 2, false, normal));

    // Wirtschaftsstufe: 0 wirkt wie 2
    sim::AiRule pro = plain;
    pro.minEconomy = 3;
    CHECK_FALSE(sim::ruleApplies(w, defs, pro, 1, 2, true, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, pro, 1, 2, true, sim::AiProfile{0, 0, 0}));
    CHECK(sim::ruleApplies(w, defs, pro, 1, 2, true, sim::AiProfile{3, 1, 1}));
    pro.minEconomy = 2;
    CHECK(sim::ruleApplies(w, defs, pro, 1, 2, true, normal));
    CHECK_FALSE(sim::ruleApplies(w, defs, pro, 1, 2, true, sim::AiProfile{1, 3, 3}));

    // Input vor Ort: die Muehle erst, wenn ein *eigener* Hof auf *dieser* Insel Getreide erzeugt
    sim::AiRule mill{kMill, 1, 0, 0};
    mill.needsInputOnIsland = true;
    CHECK_FALSE(sim::ruleApplies(w, defs, mill, 1, 2, true, normal));
    REQUIRE(sim::placeBuilding(w, defs, kFarm, {8, 8}, 1, 1) != 0); // fremder Hof zaehlt nicht
    CHECK_FALSE(sim::ruleApplies(w, defs, mill, 1, 2, true, normal));
    REQUIRE(sim::placeBuilding(w, defs, kFarm, {8, 12}, 1, 2) != 0);
    CHECK(sim::ruleApplies(w, defs, mill, 1, 2, true, normal));
    sim::AiRule house = plain;
    house.needsInputOnIsland = true; // kein Verarbeiter: Bedingung ist wirkungslos
    CHECK(sim::ruleApplies(w, defs, house, 2, 2, false, normal));
}

TEST_CASE("m20: ai.json — grundwerte tragen alle drei stufen, stufenbloecke ueberschreiben, presets werden aufgeloest") {
    // Die echte Datei (M20): Stufe 2 traegt die M14-Grundwerte, leicht/schwer weichen nur in den Stufenbloecken ab
    data::Defs real;
    REQUIRE(real.load(kDefsDir));
    REQUIRE(real.hasAi());
    const sim::AiDef& a = real.ai();
    CHECK(a.economy[1].thinkTicks == 80);
    CHECK(a.economy[1].maxCommands == 14);
    CHECK(a.economy[1].reserveMoney == 150);
    CHECK(a.economy[1].fieldTarget == 100);
    CHECK(a.economy[0].thinkTicks == 120);     // leicht: langsamer, ...
    CHECK(a.economy[0].maxCommands == 8);
    CHECK(a.economy[0].reserveMoney == 400);
    CHECK(a.economy[0].fieldTarget == 60);      // ... zu wenige Felder je Hof ...      // ... zu wenige Felder je Hof ...
    CHECK(a.economy[0].spotSamples == 1);       // ... erster statt bester Bauplatz ...
    CHECK_FALSE(a.economy[0].demolish);         // ... kein Abriss ...
    CHECK(a.expansion[0].sea);                  // ... to sea late, one colony, no trade with villages (Devlog 109)
    CHECK(a.expansion[0].seaHouses == 32);
    CHECK(a.expansion[0].maxColonies == 1);
    CHECK_FALSE(a.expansion[0].trade);
    CHECK(a.expansion[1].seaHouses == 0);
    CHECK(a.economy[0].maxPlaceTries == 400);   // nicht ueberschrieben: Grundwert
    CHECK(a.economy[2].thinkTicks == 60);
    CHECK(a.economy[2].maxCommands == 18);
    CHECK(a.economy[2].spotSamples == 6);       // Devlog 037: mehr Kandidaten, damit die Kettenbewertung etwas zu waehlen hat
    CHECK(a.economy[0].chainRadii.empty());     // Produktionsketten (Devlog 037): leicht aus ...
    CHECK(a.economy[1].chainRadii == std::vector<i32>{10});    // ... normal im Karrenradius ...
    CHECK(a.economy[2].chainRadii == std::vector<i32>{5, 7, 9, 11, 12}); // ... schwer erst dicht, dann gestuft nach aussen (Devlog 042: {5, 10} reichte der dichteren Siedlung nicht mehr, der Sprung auf das ganze Baugebiet kostete Abstand)
    CHECK(a.expansion[1].sea);
    CHECK(a.expansion[2].triggerHouses == 1);
    CHECK(a.expansion[1].cargo.size() == 2);
    REQUIRE(a.presets.size() == 3);
    REQUIRE(a.preset("normal") != nullptr);
    CHECK(a.preset("normal")->profile == sim::AiProfile{2, 2, 2});
    CHECK(a.preset("easy")->profile == sim::AiProfile{1, 1, 1});
    CHECK(a.preset("hard")->profile == sim::AiProfile{3, 3, 3});
    CHECK(a.presetFor(sim::AiProfile{3, 3, 3}) == a.preset("hard"));
    CHECK(a.presetFor(sim::AiProfile{1, 2, 3}) == nullptr);
    CHECK(&a.eco(sim::AiProfile{0, 0, 0}) == &a.economy[1]);
    CHECK(&a.eco(sim::AiProfile{3, 1, 1}) == &a.economy[2]);
    // Devlog 065: + stonemason, 085: + tool chain, 089: + smokehouse, alpaca farm, hatter, 097: + the chains across the sea,
    // a woodcutter per paper mill and two for a colony, an earlier start of the tool chain from level 2 on; the colony's own
    // rules for grain and wool are gone, those chains are `any` now
    REQUIRE(a.rules.size() == 33);
    using Where = sim::AiRule::Where;
    auto rule = [&](const char* id, usize nth = 0) -> const sim::AiRule& { // the nth rule for this building, in the order of the list
        const sim::AiRule* found = nullptr;
        for (const sim::AiRule& r : a.rules)
            if (r.def == real.buildingIndex(id) && !found && nth-- == 0) found = &r;
        REQUIRE(found);
        return *found;
    };
    auto at = [&](const char* id, usize nth = 0) { return static_cast<usize>(&rule(id, nth) - a.rules.data()); };
    CHECK(rule("woodcutter").where == Where::Home);            // Kette der Heimat
    CHECK(rule("woodcutter", 1).perOwnDef == real.buildingIndex("paper_mill")); // Devlog 097: a mill burns what a woodcutter fells,
    CHECK(rule("woodcutter", 1).belowGood == real.goodIndex("wood"));          // so one more each, but only while wood is short
    CHECK(rule("woodcutter", 2).where == Where::Colony);       // Devlog 097: a colony fells its own wood
    CHECK(rule("fisher", 1).belowGood == real.goodIndex("fish")); // more fishers only while fish is short
    CHECK(rule("fisher", 1).belowAmount == 60);
    CHECK(rule("mill").needsInputOnIsland);                    // Muehle erst mit Getreide vor Ort
    for (const char* id : {"farm_grain", "mill", "bakery"}) {  // Devlog 086: the bread chain waits for the first settlers
        CHECK(rule(id).fromTier == 1);
        CHECK(rule(id).where == Where::Any);                   // Devlog 097: wherever grain grows, at home or in the colony
    }
    CHECK(rule("woodcutter").fromTier == -1);
    CHECK(rule("farm_sheep").where == Where::Any);
    CHECK(rule("farm_sheep").perOwnDef == real.buildingIndex("dye_works")); // Devlog 097: a dye works takes the cloth of a sheep farm
    CHECK(rule("weaver").perOwnDef == real.buildingIndex("dye_works"));
    CHECK(at("smokehouse") == at("weaver") + 1);               // Devlog 089: smoked fish, alpaca wool, felt hats after the weaver
    CHECK(at("farm_alpaca") == at("weaver") + 2);
    CHECK(at("hatter") == at("weaver") + 3);
    CHECK(rule("stonemason").needsResourceOnIsland);           // Devlog 065: bricks, only where a mountain is in reach
    CHECK(rule("stonemason").minEfficiency == 50);             // Devlog 097: and not on a site with a single mountain tile
    CHECK(rule("stonemason").atMost == 2);
    CHECK(rule("charcoal_burner").forMine == real.buildingIndex("iron_mine")); // Devlog 085: the charcoal burner first, then the mine, ...
    CHECK(rule("charcoal_burner").belowAmount == 10);          // ... once tools run low; the easy AI keeps this, it needs no more
    CHECK(rule("charcoal_burner").minEconomy == 1);
    CHECK(rule("charcoal_burner", 1).belowAmount == 17);       // Devlog 097: from level 2 on as soon as the first two workshops have theirs
    CHECK(rule("charcoal_burner", 1).minEconomy == 2);
    CHECK(rule("charcoal_burner", 1).forMine == real.buildingIndex("iron_mine"));
    CHECK(rule("charcoal_burner").aboveGood == -1);            // ... and without waiting for bricks: the forest is gone by then
    CHECK(rule("iron_mine").with == real.buildingIndex("charcoal_burner"));
    CHECK(rule("iron_mine", 1).belowAmount == 17);
    CHECK(rule("iron_mine", 1).minEconomy == 2);
    CHECK(rule("smelter").with == real.buildingIndex("iron_mine")); // ... the smelter once it stands, the toolsmith after the smelter
    CHECK(rule("smelter").aboveGood == real.goodIndex("bricks"));
    CHECK(rule("toolsmith").with == real.buildingIndex("smelter"));
    // Devlog 097, the kite chain: one after the other from the end, so that a second mill never comes before the first kite maker
    CHECK(at("kite_maker") < at("dye_works"));
    CHECK(at("dye_works") < at("paper_mill"));
    CHECK(at("toolsmith") < at("kite_maker"));
    for (const char* id : {"kite_maker", "dye_works", "paper_mill", "farm_safflower"}) CHECK(rule(id).forGood == real.goodIndex("kite"));
    CHECK(rule("kite_maker").perOwnDef == real.buildingIndex("dye_works"));
    CHECK(rule("dye_works").perOwnDef == real.buildingIndex("paper_mill"));
    CHECK(rule("paper_mill").perOwnDef == real.buildingIndex("kite_maker"));
    CHECK(rule("paper_mill").atLeast == 1);
    CHECK(rule("paper_mill").belowGood == real.goodIndex("kite")); // another chain only while kites are short
    CHECK(rule("farm_safflower").where == Where::Any);         // wherever it grows: the colony of a home with grain, the home of one without
    CHECK(rule("farm_safflower").atLeast == 1);
    CHECK(rule("farm_safflower", 1).perOwnDef == real.buildingIndex("paper_mill"));
    CHECK(rule("cigar_maker").where == Where::Home);           // the tobacco comes home as a raw material (Devlog 096)
    CHECK(rule("cigar_maker").forGood == real.goodIndex("cigars"));
    CHECK(rule("cigar_maker").perOwn == 2);                    // with the paper two mills leave over
    CHECK(rule("farm_tobacco").perOwnDef == real.buildingIndex("cigar_maker"));
    const sim::AiRule& hub = rule("markthaus");
    CHECK(hub.saveHouses == 6);
    CHECK(a.economy[0].essentialPatience == 12);
    CHECK(a.economy[0].maxPackage == 30);
    CHECK(a.expansion[1].saveHouses == 18);
    CHECK(a.expansion[1].minColonyLand > 0); // Devlog 101: normal and hard sail, neither for a colony without ground
    CHECK(a.expansion[2].minColonyLand == a.expansion[1].minColonyLand);
    CHECK(hub.expand);                                         // Markthaus: Erweiterungsregel (Phase 2c), Devlog 033
    CHECK(hub.minEconomy == 1);                                // ... und zwar fuer jede Stufe, auch die leichte
    CHECK(hub.where == Where::Any);                            // Heimat und Kolonie
    CHECK(hub.atMost == 0);                                    // kein Deckel: die Insel begrenzt ueber minGain
    CHECK(hub.minGain == 40);
    CHECK(hub.minFree == 80);                                  // Devlog 097: and it grows before the land runs out
    CHECK(at("markthaus") > at("farm_tobacco"));               // the chains come before market house and house
    CHECK(rule("farm_sugar").where == Where::Colony);          // sugar cane only in the colony
    CHECK(rule("charcoal_burner", 2).where == Where::Colony);  // Devlog 095: the distillery burns coal ...
    CHECK(rule("charcoal_burner", 2).with == real.buildingIndex("distillery")); // ... so the burner comes once it stands
    CHECK(a.upgrade.on);                                         // Devlog 065: Ausbau von Kontor und Markthaus
    CHECK(a.upgrade.maxHubLoad == 85);
    CHECK(a.upgrade.minHubJam == 0);
    CHECK(a.upgrade.fillPercent == 90);

    // Kopie mit Stufenbloecken, Presets und Regel-Bedingungen — geladen ueber denselben Pfad wie das Spiel
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(NEULAND_SOURCE_DIR) / "build" / "test_m20_defs";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    fs::copy(fs::path(kDefsDir), dir, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    nlohmann::json j;
    {
        std::ifstream in(dir / "ai.json");
        REQUIRE(in.good());
        in >> j;
    }
    j["economy"] = nlohmann::json::array({{{"thinkTicks", 60}, {"maxCommands", 8}, {"fieldTarget", 60}},
                                          nlohmann::json::object(),
                                          {{"thinkTicks", 30}, {"spotSamples", 4}, {"demolish", true}, {"resourceCheck", true}, {"keepForest", true}}});
    j["expansion"] = nlohmann::json::array({{{"sea", false}}, {{"sea", true}, {"maxColonies", 1}, {"cargo", {{"wood", 50}, {"tools", 8}}}},
                                            {{"sea", true}, {"triggerHouses", 1}, {"cargo", {{"wood", 60}, {"unbekannt", 3}}}}});
    j["presets"] = {{"easy", {{"name", "Leicht"}, {"economy", 1}, {"expansion", 1}, {"combat", 1}}},
                    {"custom", {{"name", "Eigen"}, {"economy", 3}, {"expansion", 1}}}}; // combat fehlt -> 2
    j["build"] = nlohmann::json::array({{{"id", "fisher"}, {"atLeast", 2}, {"belowStock", {{"fish", 40}}}},
                                        {{"id", "mill"}, {"atLeast", 1}, {"needsInputOnIsland", true}, {"minEconomy", 2}, {"fromTier", "citizen"}},
                                        {{"id", "farm_tobacco"}, {"atLeast", 1}, {"where", "colony"}},
                                        {{"id", "house"}, {"atLeast", 1}, {"where", "home"}, {"fromTier", "unsinn"}},
                                        {{"id", "house"}, {"atLeast", 1}, {"where", "unsinn"}, {"minEconomy", 9}}});
    {
        std::ofstream out(dir / "ai.json");
        out << j.dump(1);
    }
    data::Defs defs;
    REQUIRE(defs.load(dir.string()));
    const sim::AiDef& b = defs.ai();
    CHECK(b.economy[0].thinkTicks == 60);
    CHECK(b.economy[0].maxCommands == 8);
    CHECK(b.economy[0].fieldTarget == 60);
    CHECK(b.economy[0].reserveMoney == 150); // nicht ueberschrieben: Grundwert
    CHECK(b.economy[1].thinkTicks == 80);    // leerer Block = Grundwerte
    CHECK(b.economy[2].thinkTicks == 30);
    CHECK(b.economy[2].spotSamples == 4);
    CHECK(b.economy[2].demolish);
    CHECK(b.economy[2].resourceCheck);
    CHECK(b.economy[2].keepForest);
    CHECK_FALSE(b.economy[0].keepForest); // Default
    CHECK_FALSE(b.expansion[0].sea);
    CHECK(b.expansion[1].sea);
    CHECK(b.expansion[1].maxColonies == 1);
    REQUIRE(b.expansion[1].cargo.size() == 2);
    CHECK(std::count(b.expansion[1].cargo.begin(), b.expansion[1].cargo.end(), sim::GoodAmount{defs.goodIndex("wood"), 50}) == 1); // JSON-Objekte sind alphabetisch
    CHECK(b.expansion[2].triggerHouses == 1);
    CHECK(b.expansion[2].cargo.size() == 1); // unbekannte Ware wird mit Warnung verworfen
    REQUIRE(b.presets.size() == 2);
    CHECK(b.preset("easy")->name == "Leicht");
    CHECK(b.preset("custom")->profile == sim::AiProfile{3, 1, 2});
    CHECK(b.preset("normal") == nullptr);
    REQUIRE(b.rules.size() == 5);
    CHECK(b.rules[0].belowGood == defs.goodIndex("fish"));
    CHECK(b.rules[0].belowAmount == 40);
    CHECK(b.rules[1].needsInputOnIsland);
    CHECK(b.rules[1].minEconomy == 2);
    CHECK(b.rules[1].fromTier == 2);
    CHECK(b.rules[3].fromTier == -1); // unknown tier: no condition (with a warning)
    CHECK(b.rules[2].where == sim::AiRule::Where::Colony);
    CHECK(b.rules[3].where == sim::AiRule::Where::Home);
    CHECK(b.rules[4].where == sim::AiRule::Where::Any); // unbekannt -> any (mit Warnung)
    CHECK(b.rules[4].minEconomy == 3);                  // geklemmt
    fs::remove_all(dir, ec);
}

TEST_CASE("m20: setupMatch — mensch auf insel 3, gegner auf insel 1: startlager, schiff 1, heimatinsel, doppelte insel") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    const auto wood = static_cast<usize>(defs.goodIndex("wood"));

    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    sim::MatchSetup m;
    m.humanIsland = 3;
    m.opponents = {{1, sim::AiProfile{3, 3, 3}}};
    REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
    CHECK(w.player(1).kind == sim::PlayerKind::Human);
    CHECK(w.player(2).kind == sim::PlayerKind::Ai);
    CHECK(w.player(2).money == defs.population().startMoney);
    CHECK(w.city(3, 1).kontor != 0);
    CHECK(w.city(1, 2).kontor != 0);
    CHECK(w.city(1, 1).kontor == 0);
    CHECK(sim::homeIslandOf(w, 1) == 3);
    CHECK(sim::homeIslandOf(w, 2) == 1);
    CHECK(sim::homeIslandOf(w, 3) == 0);
    CHECK(sim::homeIslandOf(w, 0) == 0);
    // Startpaket je Partei: beide bekommen dasselbe auf ihrer Startinsel, sonst liegt nirgends etwas
    CHECK(w.city(3, 1).stock[wood] == 20); // Devlog 065: Start mit 20 Holz
    CHECK(w.city(1, 2).stock[wood] == 20);
    CHECK(w.city(1, 1).stock[wood] == 0);
    // Schiff 1 gehoert dem Menschen, Schiff 2 der KI; das Profil steht am Gedaechtnis der Partei
    REQUIRE(w.ships.size() == 2);
    CHECK(w.ships[0].owner == 1);
    CHECK(w.ships[1].owner == 2);
    CHECK(w.aiState(2).profile == sim::AiProfile{3, 3, 3});
    CHECK(w.aiState(1).profile == sim::AiProfile{2, 2, 2});
    CHECK(sim::posTile(w.ships[0].pos).x >= w.islands[2].bbox.x - 2);

    // Doppelte und ungueltige Inseln: uebersprungen, Reihenfolge nach Insel-ID
    sim::World v;
    sim::generateWorld(v, defs.mapgen());
    sim::initEconomy(v, defs.population());
    sim::MatchSetup dup;
    dup.humanIsland = 1;
    dup.opponents = {{3, {}}, {3, {}}, {2, {}}, {0, {}}, {9, {}}, {1, {}}}; // 1 ist besiedelt (Mensch)
    CHECK(sim::setupMatch(v, sd, dup, kontor, pier) == 2);
    CHECK(v.player(2).kind == sim::PlayerKind::Ai);
    CHECK(v.city(2, 2).kontor != 0); // Insel 2 zuerst (sortiert), also Partei 2
    CHECK(v.player(3).kind == sim::PlayerKind::Ai);
    CHECK(v.city(3, 3).kontor != 0);
    CHECK(v.player(4).kind == sim::PlayerKind::None);

    // Die Default-Partie ist der alte Aufbau: Mensch Insel 1, ein Gegner auf Insel 3, ohne KI-Schiff
    const sim::MatchSetup def = sim::defaultMatch(sd, true);
    CHECK(def.humanIsland == 1);
    REQUIRE(def.opponents.size() == 1);
    CHECK(def.opponents[0].island == 3);
    CHECK(def.opponents[0].profile == sim::AiProfile{2, 2, 2});
    CHECK(def.aiShips);
    // Kartenweites Startpaket ueberschreibt das aus population.json — fuer alle Parteien gleich
    const std::vector<sim::GoodAmount> mapStock{{defs.goodIndex("wood"), 7}};
    CHECK(sim::defaultMatch(sd, true, mapStock).startStock == mapStock);
    sim::World y;
    sim::generateWorld(y, defs.mapgen());
    sim::initEconomy(y, defs.population());
    sim::MatchSetup ov = sim::defaultMatch(sd, true, mapStock);
    REQUIRE(sim::setupMatch(y, sd, ov, kontor, pier) == 1);
    CHECK(y.city(1, 1).stock[wood] == 7);
    CHECK(y.city(3, 2).stock[wood] == 7);
    CHECK(y.city(1, 1).stock[static_cast<usize>(defs.goodIndex("tools"))] == 0);
    CHECK(sim::defaultMatch(sd, false).opponents.empty());
    CHECK(sim::defaultMatch(defs.simDefsNoAi(), true).opponents.empty());
    // Ungueltige Startinsel: -1, nichts gesetzt
    sim::World x;
    sim::generateWorld(x, defs.mapgen());
    sim::MatchSetup badIsland;
    badIsland.humanIsland = 7;
    CHECK(sim::setupMatch(x, sd, badIsland, kontor, pier) == -1);
    CHECK(x.buildings.size() == 1);
}

TEST_CASE("m20: sim-zaehler je partei zaehlen runden, commands und bauplaetze — und sind hash-neutral") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World a = makeAiWorld(defs, pop);
    sim::World b = makeAiWorld(defs, pop);
    sim::resetSimStats();
    for (int i = 0; i < 200; ++i) sim::step(a, sd, sim::kNoCommands);
    const sim::AiPartyStats ki = sim::simStats().ai[1];
    CHECK(ki.rounds == 20); // thinkTicks 10, Tick 0..199
    CHECK(ki.commands > 0);
    CHECK(ki.placeTries > 0);
    CHECK(sim::simStats().layoutTiles >= ki.placeTries);
    const sim::AiPartyStats human = sim::simStats().ai[0];
    CHECK(human.rounds == 0);
    CHECK(human.commands == 0);
    // Zaehler zuruecksetzen und noch einmal: derselbe Hash, die Zaehler sind Messung, kein Zustand
    sim::resetSimStats();
    for (int i = 0; i < 200; ++i) sim::step(b, sd, sim::kNoCommands);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(sim::simStats().ai[1].rounds == ki.rounds);
    CHECK(sim::simStats().ai[1].commands == ki.commands);
}

TEST_CASE("m20: building ist dicht gepackt") {
    CHECK(sizeof(sim::Building) == (60 + 6 * sim::kMaxNeeds + 3) / 4 * 4); // 6 bytes per slot of a house (Devlog 079)
    CHECK(sizeof(sim::AiProfile) == 3);
}

TEST_CASE("m20: territorium — wer zuerst da war, bekommt das ueberlappende baugebiet; tiebreak handle; inHubReach unveraendert") {
    const auto defs = makeTestDefs(); // Kontor 3x3 Radius 12
    auto build = [&](u64 tickA, u64 tickB) {
        sim::World w = makeFlatWorld(40, 20);
        w.player(1).kind = sim::PlayerKind::Human;
        w.player(2).kind = sim::PlayerKind::Ai;
        w.tick = tickA;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);  // deckt x bis 15
        w.tick = tickB;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {14, 1}, 1, 2) != 0); // deckt x ab 2
        w.tick = 100;
        return w;
    };
    // Mensch zuerst: der Schnitt {8,8} gehoert ihm, die KI darf dort nicht — und umgekehrt bei {17,10} (nur KI in Reichweite)
    {
        sim::World w = build(0, 10);
        CHECK(w.buildings[1].builtTick == 0);
        CHECK(w.buildings[2].builtTick == 10);
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 1) == sim::PlaceError::None);
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 2) == sim::PlaceError::ForeignTerritory);
        CHECK(sim::canPlace(w, defs, kHouse, {17, 10}, 2) == sim::PlaceError::None);
        CHECK(sim::canPlace(w, defs, kHouse, {17, 10}, 1) == sim::PlaceError::ForeignTerritory); // nur der fremde Hub deckt die Stelle
        // Anbindung bleibt eine Frage des eigenen Hubs: die KI *haette* einen Hub in Reichweite, nur bauen darf sie nicht
        CHECK(sim::inHubReach(w, defs, 1, 2, {8, 8}, {2, 2}));
        CHECK(sim::inHubReach(w, defs, 1, 1, {8, 8}, {2, 2}));
        CHECK_FALSE(sim::inHubReach(w, defs, 1, 1, {17, 10}, {2, 2}));
    }
    // KI zuerst: dieselbe Stelle kippt zu ihr
    {
        sim::World w = build(10, 0);
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 2) == sim::PlaceError::None);
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 1) == sim::PlaceError::ForeignTerritory);
    }
    // Gleichstand (beide Tick 0, wie migrierte Staende): das kleinere Handle — der zuerst gesetzte — gewinnt
    {
        sim::World w = build(0, 0);
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 1) == sim::PlaceError::None);
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 2) == sim::PlaceError::ForeignTerritory);
    }
    // Ein juengeres Markthaus der KI im Grenzgebiet aendert nichts am Alter des Gebiets
    {
        sim::World w = build(0, 10);
        w.tick = 50;
        REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {10, 12}, 1, 2) != 0); // Radius 10, deckt {8,8}
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 1) == sim::PlaceError::None);
        CHECK(sim::canPlace(w, defs, kHouse, {8, 8}, 2) == sim::PlaceError::ForeignTerritory);
    }
}

TEST_CASE("m20: aiState-erweiterung und builtTick liegen im hash; positionale init bleibt gueltig") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(20, 10);
    const u64 h0 = sim::worldHash(w);
    w.aiState(3).profile.economy = 3;
    const u64 h1 = sim::worldHash(w);
    CHECK(h1 != h0);
    w.aiState(3).profile.economy = 2;
    CHECK(sim::worldHash(w) == h0);
    w.aiState(3).sea.phase = sim::AiSeaPhase::Sailing;
    CHECK(sim::worldHash(w) != h0);
    w.aiState(3).sea.phase = sim::AiSeaPhase::Idle;
    w.aiState(3).sea.failedMask = 4;
    CHECK(sim::worldHash(w) != h0);
    w.aiState(3).sea.failedMask = 0;
    w.aiState(3).lastDemolishDef = 1;
    CHECK(sim::worldHash(w) != h0);
    w.aiState(3).lastDemolishDef = 0;
    CHECK(sim::worldHash(w) == h0);
    // builtTick: dasselbe Gebaeude, ein anderer Bau-Tick -> anderer Hash
    sim::World a = w, b = w;
    a.tick = 0;
    b.tick = 7;
    REQUIRE(sim::placeBuilding(a, defs, kHouse, {2, 2}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(b, defs, kHouse, {2, 2}, 1, 1) != 0);
    b.tick = 0;
    CHECK(a.buildings[1].builtTick == 0);
    CHECK(b.buildings[1].builtTick == 7);
    CHECK(sim::worldHash(a) != sim::worldHash(b));
    // Positionale Initialisierung der alten fuenf Felder (Muster aus den m14/m16-Tests)
    const sim::AiState st{Rng{4242}, 999, sim::AiGoal::Housing, 3, 2};
    CHECK(st.profile == sim::AiProfile{2, 2, 2});
    CHECK(st.sea.phase == sim::AiSeaPhase::Idle);
    CHECK(st.lastDemolishTick == 0);
}

TEST_CASE("m20: save v8 — builtTick und ki-gedaechtnis im round-trip, pruefungen greifen, v7 -> v8 setzt defaults") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(40, 12);
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, bdefs, kKontor, {1, 1}, 1, 1) != 0);
    w.tick = 123;
    REQUIRE(sim::placeBuilding(w, bdefs, kHouse, {6, 6}, 1, 1) != 0);
    sim::AiState& st = w.aiState(2);
    st.profile = {1, 2, 3};
    st.sea.phase = sim::AiSeaPhase::Trading;
    st.sea.island = 2;
    st.sea.origin = {3, 4};
    st.sea.since = 77;
    st.sea.tries = 1;
    st.sea.failedMask = 5;
    st.lastDemolishTick = 9;
    st.lastDemolishDef = 6;
    data::SaveMeta in;
    const nlohmann::json doc = data::worldToJson(w, saveDefs, in);
    CHECK(doc["version"] == data::kSaveVersion); // M20: 8, seit M21: 9
    CHECK(doc["world"]["buildings"][2]["builtTick"] == 123);
    CHECK(doc["world"]["ai"][1]["profile"] == nlohmann::json::array({1, 2, 3}));
    CHECK(doc["world"]["ai"][1]["sea"]["phase"] == "trading");
    CHECK(doc["world"]["ai"][1]["demolish"]["def"] == 6);

    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK_FALSE(meta.migrated);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.buildings[2].builtTick == 123);
    CHECK(r.aiState(2).profile == sim::AiProfile{1, 2, 3});
    CHECK(r.aiState(2).sea.phase == sim::AiSeaPhase::Trading);
    CHECK(r.aiState(2).sea.origin == IVec2{3, 4});
    CHECK(r.aiState(2).sea.failedMask == 5);
    CHECK(r.aiState(2).lastDemolishTick == 9);

    // Pruefungen: fehlende Pflichtfelder und unbekannte Phase -> Corrupt, Zielwelt unangetastet
    sim::World untouched = makeFlatWorld(4, 4);
    const u64 hu = sim::worldHash(untouched);
    nlohmann::json noProfile = doc;
    noProfile["world"]["ai"][1].erase("profile");
    CHECK(data::worldFromJson(noProfile, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    nlohmann::json badPhase = doc;
    badPhase["world"]["ai"][1]["sea"]["phase"] = "ballast";
    CHECK(data::worldFromJson(badPhase, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    nlohmann::json noBuilt = doc;
    noBuilt["world"]["buildings"][2].erase("builtTick");
    CHECK(data::worldFromJson(noBuilt, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    CHECK(sim::worldHash(untouched) == hu);

    // v7-Dokument: ohne builtTick/profile/sea/demolish, Version 7 -> Migration legt Defaults an
    nlohmann::json old = doc;
    old["version"] = 7;
    buildingsAsV10(old);
    for (nlohmann::json& b : old["world"]["buildings"])
        if (b.is_object()) b.erase("builtTick");
    for (nlohmann::json& a : old["world"]["ai"]) {
        a.erase("profile");
        a.erase("sea");
        a.erase("demolish");
    }
    sim::World m;
    REQUIRE(data::worldFromJson(old, saveDefs, m, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(m.buildings[1].builtTick == 0);
    CHECK(m.buildings[2].builtTick == 0);
    CHECK(m.aiState(2).profile == sim::AiProfile{2, 2, 2});
    CHECK(m.aiState(2).sea.phase == sim::AiSeaPhase::Idle);
    CHECK(m.aiState(2).lastDemolishDef == 0);
    CHECK(m.buildings[2].origin == IVec2{6, 6});
    // Eine Version ueber der aktuellen gibt es nicht
    nlohmann::json future = doc;
    future["version"] = data::kSaveVersion + 1;
    CHECK(data::worldFromJson(future, saveDefs, untouched, meta) == data::LoadError::Version);
}

TEST_CASE("m20: echter v7-spielstand (tests/fixtures/v7_demo.sav) laedt migriert — builtTick 0, profil normal, laeuft weiter") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const std::string kV7Fixture = std::string(NEULAND_SOURCE_DIR) + "/tests/fixtures/v7_demo.sav";
    const data::SaveInfo info = data::saveInfo(kV7Fixture);
    REQUIRE(info.exists);
    CHECK(info.version == 7);
    CHECK(info.tick == 1800);
    CHECK(info.mapName == "Kleine See");
    sim::World w;
    data::SaveMeta meta;
    REQUIRE(data::loadGame(kV7Fixture, defs.saveDefs(), w, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(w.tick == 1800);
    usize living = 0;
    for (usize h = 1; h < w.buildings.size(); ++h)
        if (w.buildings[h].alive) { ++living; CHECK(w.buildings[h].builtTick == 0); }
    CHECK(living == 82);
    for (u8 p = 1; p <= sim::kMaxPlayers; ++p) {
        CHECK(w.aiState(p).profile == sim::AiProfile{2, 2, 2});
        CHECK(w.aiState(p).sea.phase == sim::AiSeaPhase::Idle);
    }
    CHECK(w.player(2).kind == sim::PlayerKind::Ai); // der Gegner aus dem alten Stand, ohne Schiff
    for (const sim::Ship& s : w.ships) CHECK(s.owner == 1);
    CHECK(hex16(sim::worldHash(w)) == "74a6a4c1f77907c8"); // Devlog 089: the houses of the old savegame follow the new rule for residents (every good raises the limit, more walkers). Before: 63ca8b41ccd546b2 · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: fa602e0493fc23ad · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: 103fa3c0b89e5143 · Devlog 071: the def of the stone road moved the def indices; behaviour unchanged. Before: db65fd26553ab7c4 · M20: eb7b159ee2354d42; M21 (trade/wait im Hash): 650762434a34fe20 ; Devlog 044: zweiter Markthaus-Karren
    const sim::SimDefs sd = defs.simDefs();
    for (int t = 0; t < 100; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.tick == 1900);
    const std::string path = scratchFile("test_m20_resave.sav");
    REQUIRE(data::saveGame(path, w, defs.saveDefs(), meta));
    CHECK(data::saveInfo(path).version == data::kSaveVersion);
    sim::World w2;
    data::SaveMeta m2;
    REQUIRE(data::loadGame(path, defs.saveDefs(), w2, m2) == data::LoadError::None);
    CHECK_FALSE(m2.migrated);
    CHECK(sim::worldHash(w2) == sim::worldHash(w));
    std::remove(path.c_str());
}

TEST_CASE("m20: abriss — betrieb ohne ressource faellt nach der karenz, verwaiste felder folgen, leicht reisst nichts ab") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeBehaviourAi(true, true, 1);
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    // Ein Holzfaeller der KI auf Strand: kein Wald im Radius, und auf Strand laesst sich keiner pflanzen (Phase 2 kann
    // ihn also nicht retten — im Gras wuerde die KI einfach Wald setzen, und der Abriss kaeme nie).
    auto world = [&] {
        sim::World w = makeAiWorld(defs, pop);
        for (i32 y = 6; y <= 16; ++y)
            for (i32 x = 22; x <= 33; ++x) w.at(x, y).terrain = sim::Terrain::Beach;
        return w;
    };
    sim::World w = world();
    const sim::BuildingHandle wc = sim::placeBuilding(w, defs, kWoodcutter, {26, 10}, 1, 2);
    REQUIRE(wc != 0);
    CHECK(w.buildings[wc].builtTick == 0);
    // Ein Hof mit zwei Feldern; der Hof wird von Hand abgerissen, die Felder muessen der KI dann als verwaist auffallen
    const sim::BuildingHandle farm = sim::placeBuilding(w, defs, kFarm, {40, 14}, 1, 2);
    REQUIRE(farm != 0);
    const sim::BuildingHandle f1 = sim::placeBuilding(w, defs, kField, {43, 14}, 1, 2), f2 = sim::placeBuilding(w, defs, kField, {43, 15}, 1, 2);
    REQUIRE((f1 != 0 && f2 != 0));

    sim::resetSimStats();
    for (int t = 0; t < 40; ++t) sim::step(w, sd, sim::kNoCommands); // vor der Karenz (50 Ticks): steht noch
    CHECK(w.building(wc) != nullptr);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoResource);
    for (int t = 0; t < 40; ++t) sim::step(w, sd, sim::kNoCommands);
    // Karenz vorbei, eine Denkrunde spaeter weg. Ueber das Tile pruefen: der freie Slot wird sofort wiederverwendet.
    const sim::Building* there = w.buildingAt(26, 10);
    CHECK((!there || there->def != kWoodcutter));
    CHECK(sim::simStats().ai[1].demolishes >= 1);
    CHECK(w.aiState(2).lastDemolishDef == kWoodcutter);
    CHECK(w.aiState(2).lastDemolishTick >= 50);
    // Verwaiste Felder: Hof weg -> die Felder fallen in den naechsten Runden (ohne Karenz, je Runde eines)
    REQUIRE(sim::demolish(w, defs, farm));
    for (int t = 0; t < 40; ++t) sim::step(w, sd, sim::kNoCommands);
    const sim::Building* g1 = w.buildingAt(43, 14);
    const sim::Building* g2 = w.buildingAt(43, 15);
    CHECK((!g1 || g1->def != kField));
    CHECK((!g2 || g2->def != kField));

    // Leichte KI (Stufe 1 ohne Abriss): derselbe Holzfaeller bleibt stehen
    sim::AiDef easy = aiDef;
    easy.economy[0].demolish = false;
    sd.ai = &easy;
    sim::World v = world();
    v.aiState(2).profile = {1, 1, 1};
    const sim::BuildingHandle wc2 = sim::placeBuilding(v, defs, kWoodcutter, {26, 10}, 1, 2);
    REQUIRE(wc2 != 0);
    for (int t = 0; t < 200; ++t) sim::step(v, sd, sim::kNoCommands);
    CHECK(v.building(wc2) != nullptr);
    CHECK(v.buildings[wc2].status == sim::WorkStatus::NoResource);
}

TEST_CASE("m20: abriss-cooldown — was gerade abgerissen wurde, baut die ki eine weile nicht nach") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    sim::AiDef aiDef = makeBehaviourAi(true, true, 1);
    aiDef.rules = {{kHouse, 1, 1, 6}}; // nur Haeuser, damit keine andere Regel die Leiter blockiert
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World w = makeAiWorld(defs, pop);
    w.tick = 1000;
    // Ohne Gedaechtnis: die Haus-Regel feuert (Holzfaeller/Fischer scheitern an resourceCheck bzw. Kueste, dann Haus)
    auto housesIn = [&](const sim::AiState& st) {
        std::vector<sim::Command> cmds;
        sim::aiCommands(w, sd, 2, st, cmds);
        int n = 0;
        for (const sim::Command& c : cmds)
            if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && p->def == kHouse) ++n;
        return n;
    };
    sim::AiState fresh = w.aiState(2);
    fresh.nextThink = 0;
    CHECK(housesIn(fresh) >= 1);
    // Mit frischem Abriss eines Hauses: keine Haeuser, bis der Cooldown (500) abgelaufen ist
    sim::AiState cooling = fresh;
    cooling.lastDemolishTick = 900;
    cooling.lastDemolishDef = kHouse;
    CHECK(housesIn(cooling) == 0);
    w.tick = 900 + 500;
    CHECK(housesIn(cooling) >= 1);
}

TEST_CASE("ai: a field without its farm goes, and the lock on the workshop torn down before it stays (Devlog 102)") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    sim::AiDef aiDef = makeBehaviourAi(true, true, 1);
    aiDef.rules = {{kHouse, 1, 1, 6}};
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World w = makeAiWorld(defs, pop);
    w.tick = 1000;
    REQUIRE(sim::placeBuilding(w, defs, kField, {28, 8}, 1, 2) != 0);
    sim::AiState st;
    st.lastDemolishTick = 900;
    st.lastDemolishDef = kHouse;
    const std::vector<sim::Command> cmds = aiRound(w, sd, st);
    CHECK(std::any_of(cmds.begin(), cmds.end(), [](const sim::Command& c) { return std::holds_alternative<sim::Demolish>(c); }));
    CHECK(countDef(cmds, kHouse) == 0); // still locked, in the same round and after it
    CHECK(st.lastDemolishDef == kHouse);
    CHECK(st.lastDemolishTick == 900);
}

TEST_CASE("m20: resourceCheck setzt keinen betrieb mit effizienz 0; bauplatzqualitaet ist deterministisch und wirkt") {
    // Seit Devlog 033 ist das Suchfenster das Baugebiet des Hubs. Mit dem gestutzten Radius 3 aus
    // makeSmallRadiusDefs waere es 9x9 — zu klein, als dass 1 und 4 Kandidaten je verschieden waehlen koennten.
    // Radius 10 gibt der KI ein Fenster wie frueher (buildRange 8), ohne dass sich die beiden Baugebiete ueberlappen.
    auto defs = makeAiDefs();
    defs[kKontor].radius = 10;
    const auto pop = makeTestPop();
    // Kleiner Waldfleck im Suchfenster (Kontor {22,14}, Fenster = Kontorradius): mit resourceCheck steht der Holzfaeller daran,
    // ohne landet er beim ersten freien Platz — und pflanzt sich den Wald spaeter selbst
    const IRect patch{27, 7, 3, 3};
    auto world = [&] {
        sim::World w = makeAiWorld(defs, pop);
        for (i32 y = patch.y; y < patch.bottom(); ++y)
            for (i32 x = patch.x; x < patch.right(); ++x) w.at(x, y).terrain = sim::Terrain::Forest;
        w.city(1, 2).stock[gWood] = 2000;
        w.player(2).money = 100000;
        return w;
    };
    auto run = [&](const sim::AiDef& a, int ticks) {
        sim::SimDefs sd{defs, &pop};
        sd.ai = &a;
        sim::World w = world();
        sim::resetSimStats();
        for (int t = 0; t < ticks; ++t) sim::step(w, sd, sim::kNoCommands);
        return w;
    };
    auto nearPatch = [&](const sim::Building& b) { return sim::footprintDistance(b.origin, {2, 2}, {patch.x, patch.y}, {patch.w, patch.h}) <= 3; };
    const sim::AiDef checked = makeBehaviourAi(false, true, 1), unchecked = makeBehaviourAi(false, false, 1);
    {
        sim::World w = run(checked, 400);
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i)
            if (w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].def == kWoodcutter) { ++n; CHECK(nearPatch(w.buildings[i])); }
        CHECK(n >= 1);
    }
    {
        sim::World w = run(unchecked, 400);
        int away = 0, n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i)
            if (w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].def == kWoodcutter) { ++n; away += !nearPatch(w.buildings[i]); }
        CHECK(n >= 1);
        CHECK(away >= 1); // "schlechtere Entscheidung aus Daten": Platz ohne Wald, spaeter mit gepflanztem Wald geflickt
    }
    // Bauplatzqualitaet: 1 Kandidat ist der M14-Pfad; 4 Kandidaten liefern einen anderen, ebenso deterministischen Lauf
    const sim::AiDef one = makeBehaviourAi(false, false, 1), four = makeBehaviourAi(false, false, 4);
    const u64 h1 = sim::worldHash(run(one, 600));
    const u64 samples1 = sim::simStats().ai[1].spotSamples;
    const u64 h1b = sim::worldHash(run(one, 600));
    const u64 h4 = sim::worldHash(run(four, 600));
    const u64 samples4 = sim::simStats().ai[1].spotSamples;
    const u64 h4b = sim::worldHash(run(four, 600));
    CHECK(h1 == h1b);
    CHECK(h4 == h4b);
    CHECK(h1 != h4);
    CHECK(samples1 > 0);
    CHECK(samples4 > samples1); // es wurden mehrere Kandidaten je Bauplatz bewertet
}

// Devlog 097: settlers advance with kites (095), and since this step the AI builds that chain and fetches its safflower across
// the sea. For two steps in between the test asked for alcohol in the houses instead; it is citizens again.
TEST_CASE("m20: see-automat — die ki gruendet eine kolonie, holt faerberdistel heim und kommt zu buergern (160er-karte, 90 min)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, true), kontor, pier) == 1); // Gegner normal auf Ostwacht (3)
    REQUIRE(w.ships.size() == 2);
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, defs.buildingDefs(), sc);
    u64 colonyTick = 0, routeTick = 0, citizenTick = 0, kiteTick = 0, safflowerTick = 0;
    u64 lateTicks = 0, lateWithKites = 0; // the last 30 minutes: how often did a house on the home island have kites in stock?
    usize kiteSlot = sim::kMaxNeeds;
    for (usize k = 0; k < defs.population().slots(); ++k)
        if (defs.population().needs[k].goods.front() == defs.goodIndex("kite")) kiteSlot = k;
    REQUIRE(kiteSlot < sim::kMaxNeeds);
    const auto safflower = static_cast<usize>(defs.goodIndex("safflower"));
    auto flies = [&](const sim::Building& b) { return b.alive && b.owner == 2 && b.island == 3 && sd.buildings[b.def].residence && b.needStock[kiteSlot] > 0; };
    std::vector<sim::AiSeaPhase> seen;
    sim::resetSimStats();
    for (u64 t = 0; t < 90 * sim::kTicksPerMinute; ++t) {
        if (t) cmds.clear();
        sim::timelineCommands(w, sd, sc, w.tick, 1, cmds);
        sim::step(w, sd, cmds);
        const sim::AiSeaPhase ph = w.aiState(2).sea.phase;
        if (seen.empty() || seen.back() != ph) seen.push_back(ph);
        if (!colonyTick && w.city(2, 2).kontor != 0) colonyTick = w.tick;
        if (!routeTick && w.ships[1].route.active) routeTick = w.tick;
        if (!safflowerTick && w.city(3, 2).stock[safflower] > 0) safflowerTick = w.tick;
        if (!citizenTick)
            for (usize i = 1; i < w.buildings.size(); ++i)
                if (w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].tier >= 2 && w.buildings[i].residents > 0) { citizenTick = w.tick; break; }
        if (!kiteTick && std::any_of(w.buildings.begin() + 1, w.buildings.end(), flies)) kiteTick = w.tick;
        if (t >= 60 * sim::kTicksPerMinute && t % 10 == 0) { // jede Sekunde reicht
            ++lateTicks;
            if (std::any_of(w.buildings.begin() + 1, w.buildings.end(), flies)) ++lateWithKites;
        }
    }
    // Reihenfolge der Phasen: Idle -> Loading -> Sailing -> Founding -> Unloading -> Colonizing -> Trading
    using P = sim::AiSeaPhase;
    const std::vector<P> expected{P::Idle, P::Loading, P::Sailing, P::Founding, P::Unloading, P::Colonizing, P::Trading};
    CHECK(seen == expected);
    CHECK(colonyTick > 0);
    CHECK(routeTick > colonyTick);
    // The acceptance since Devlog 097: an AI fetches a raw material across the sea and makes the advance good of its
    // settlers from it. The dye works at home needs the safflower of the colony, the kite maker its dyed cloth.
    CHECK(safflowerTick > routeTick);
    CHECK(kiteTick > safflowerTick);
    CHECK(citizenTick > kiteTick);
    MESSAGE("sea: colony at minute " << colonyTick / sim::kTicksPerMinute << ", safflower at home " << safflowerTick / sim::kTicksPerMinute
            << ", first kite in a house " << kiteTick / sim::kTicksPerMinute << ", first citizen " << citizenTick / sim::kTicksPerMinute);
    CHECK(w.aiState(2).sea.island == 2); // Suedgold: die einzige Insel mit Faerberdistel
    CHECK(w.ships[1].owner == 2);
    // Home is stop 0 (Devlog 097): a route that is set while the ship is under way sends it to stop 0, so the AI changes it
    // on the way home, and what the colony lacks is on board at the next call there.
    const sim::TradeRoute& route = w.ships[1].route;
    CHECK(route.stops[0].island == 3);
    CHECK(route.stops[1].island == 2);
    auto loads = [&](const sim::RouteStop& stop, const char* good) {
        return std::any_of(stop.goods.begin(), stop.goods.end(), [&](const sim::GoodAmount& g) { return g.first == defs.goodIndex(good) && g.second > 0; });
    };
    CHECK(loads(route.stops[1], "safflower"));
    CHECK(loads(route.stops[1], "alcohol")); // an extra founds no colony, but it comes along
    CHECK_FALSE(loads(route.stops[1], "kite"));
    // Not the stock on the last tick: it is empty just when the houses are well supplied. Asked is whether the chain *keeps*
    // them supplied, over the last half hour (Devlog 059).
    MESSAGE("sea: in " << lateWithKites << " of " << lateTicks << " seconds of the last 30 minutes a house at home has kites");
    CHECK(lateWithKites * 3 >= lateTicks * 2); // at least two thirds of the time
    CHECK(sim::homeIslandOf(w, 2) == 3); // die Kolonie (kleinere ID) ist nicht zur Heimat geworden
    CHECK(sim::simStats().ai[1].seaCommands >= 6);
    // Der Mensch hat sein Kontor B auf derselben Insel gegruendet (Demo-Zeitleiste) — zwei Parteien teilen sich Suedgold
    CHECK(w.city(2, 1).kontor != 0);
    // Colony: the safflower farm, but no houses (where: colony) and no workshop of the kite chain; those stand at home
    auto count = [&](u8 island, const char* id) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i)
            n += w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].island == island && defs.buildings()[w.buildings[i].def].id == id;
        return n;
    };
    CHECK(count(2, "farm_safflower") >= 1);
    CHECK(count(2, "woodcutter") >= 1);
    CHECK(count(2, "house") == 0);
    for (const char* id : {"paper_mill", "dye_works", "kite_maker"}) {
        CHECK(count(3, id) >= 1);
        CHECK(count(2, id) == 0);
    }
}

TEST_CASE("m20: see-automat — gesperrte inseln werden nicht angefahren, failed faellt nach dem timeout zurueck, ohne sea bleibt die partei zu hause") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    // (a) Suedgold als gescheitert markiert: es gibt kein anderes Ziel, die KI bleibt im Hafen
    {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, true), kontor, pier) == 1);
        w.aiState(2).sea.failedMask = u64{1} << 2;
        for (u64 t = 0; t < 60 * sim::kTicksPerMinute; ++t) {
            w.aiState(2).sea.since = w.tick; // blocked just now: a block lapses after a while (Devlog 101, test_ai_sea.cpp)
            sim::step(w, sd, sim::kNoCommands);
        }
        CHECK(w.aiState(2).sea.phase == sim::AiSeaPhase::Idle);
        CHECK(w.city(2, 2).kontor == 0);
        CHECK(w.ships[1].state == sim::ShipState::Docked);
        CHECK_FALSE(w.ships[1].route.active);
    }
    // (b) Failed: nach phaseTimeoutTicks wieder frei — Sperrliste geleert, der Automat laeuft weiter (Idle oder schon Loading)
    {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, true), kontor, pier) == 1);
        w.aiState(2).sea.phase = sim::AiSeaPhase::Failed;
        w.aiState(2).sea.since = 0;
        w.aiState(2).sea.failedMask = u64{1} << 2;
        const u32 timeout = defs.ai().exp(w.aiState(2).profile).phaseTimeoutTicks;
        for (u64 t = 0; t < timeout / 2; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(w.aiState(2).sea.phase == sim::AiSeaPhase::Failed);
        CHECK(w.aiState(2).sea.failedMask != 0);
        for (u64 t = 0; t < timeout / 2 + 100; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(w.aiState(2).sea.phase != sim::AiSeaPhase::Failed);
        CHECK(w.aiState(2).sea.failedMask == 0);
    }
    // (c) An AI whose expansion level does not sail never goes to sea. Until Devlog 109 that was the easy one.
    {
        sim::AiDef ai = defs.ai();
        ai.expansion[0].sea = false;
        sim::SimDefs noSea = sd;
        noSea.ai = &ai;
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        sim::MatchSetup m = sim::defaultMatch(sd, true);
        m.opponents[0].profile = {1, 1, 1};
        REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
        sim::resetSimStats();
        for (u64 t = 0; t < 60 * sim::kTicksPerMinute; ++t) sim::step(w, noSea, sim::kNoCommands);
        CHECK(w.aiState(2).sea.phase == sim::AiSeaPhase::Idle);
        CHECK(sim::simStats().ai[1].seaCommands == 0);
        CHECK(w.city(2, 2).kontor == 0);
    }
}

TEST_CASE("m20: profil-wirkung — leicht baut langsamer auf, nur die see bringt buerger, jeder lauf deterministisch") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    struct Result { i32 buildings = 0; i32 buildings20 = 0; i32 houses20 = 0; i32 residents20 = 0; i32 citizenHouses = 0; i32 alcoholMinutes = 0; i32 firstCitizen = 999; u64 hash = 0; };
    usize alcoholSlot = sim::kMaxNeeds;
    for (usize k = 0; k < defs.population().slots(); ++k)
        if (defs.population().needs[k].goods.front() == defs.goodIndex("alcohol")) alcoholSlot = k;
    REQUIRE(alcoholSlot < sim::kMaxNeeds);
    auto count = [&](const sim::World& w, i32& buildings, i32* houses = nullptr, i32* citizens = nullptr, i32* residents = nullptr) {
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (!b.alive || b.owner != 2) continue;
            ++buildings;
            if (houses && b.def < sd.buildings.size() && sd.buildings[b.def].residence) ++*houses;
            if (residents && b.def < sd.buildings.size() && sd.buildings[b.def].residence) *residents += b.residents;
            if (citizens && b.tier >= 2 && b.residents > 0) ++*citizens;
        }
    };
    auto run = [&](sim::AiProfile p) {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        sim::MatchSetup m = sim::defaultMatch(sd, true);
        m.opponents[0].profile = p;
        REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
        Result r;
        for (u64 t = 0; t < 90 * sim::kTicksPerMinute; ++t) {
            sim::step(w, sd, sim::kNoCommands);
            if (w.tick == 20 * sim::kTicksPerMinute) count(w, r.buildings20, &r.houses20, nullptr, &r.residents20);
            if (w.tick % sim::kTicksPerMinute == 0 && r.firstCitizen == 999 &&
                std::any_of(w.buildings.begin() + 1, w.buildings.end(), [](const sim::Building& b) { return b.alive && b.owner == 2 && b.tier >= 2 && b.residents > 0; }))
                r.firstCitizen = static_cast<i32>(w.tick / sim::kTicksPerMinute);
            if (w.tick % sim::kTicksPerMinute == 0) // minutes in which a house of the AI has alcohol in stock
                r.alcoholMinutes += std::any_of(w.buildings.begin() + 1, w.buildings.end(), [&](const sim::Building& b) {
                    return b.alive && b.owner == 2 && sd.buildings[b.def].residence && b.needStock[alcoholSlot] > 0; });
        }
        r.hash = sim::worldHash(w);
        count(w, r.buildings, nullptr, &r.citizenHouses);
        return r;
    };
    const Result easy = run({1, 1, 1}), normal = run({2, 2, 2}), hard = run({3, 3, 3});
    // **Gemessen wird das Tempo, nicht der Endstand** (Devlog 033). Bis dahin war der Massstab die Steuerkraft
    // nach 90 Minuten — das ging, solange `buildRange` die leichte KI auf ein kleineres Baugebiet festnagelte.
    // Seit die Flaeche an der Insel haengt und nicht mehr an der Stufe, reizt *jede* Stufe dieselbe Insel aus;
    // nach 90 Minuten stehen ueberall gleich viele Gebaeude, und die Steuerrate sagt dann nur noch, wer sich
    // eine Kolonie leistet. Der Unterschied, den das Profil verspricht, liegt im Aufbau: nach 20 Minuten ist
    // die schwere KI fertig und die leichte noch lange nicht.
    CHECK(easy.buildings20 < normal.buildings20);
    CHECK(easy.buildings20 < hard.buildings20);
    // Since Devlog 089 a house grows with its goods: the hard AI has its chains earlier, the easy one about as many houses
    // after 20 minutes (16 to 16 on this map) but fewer people in them. The houses may tie, the residents may not.
    CHECK(easy.houses20 <= normal.houses20);
    CHECK(easy.houses20 <= hard.houses20);
    CHECK(easy.residents20 < normal.residents20);
    CHECK(easy.residents20 < hard.residents20);
    MESSAGE("after 20 min: houses " << easy.houses20 << "/" << normal.houses20 << "/" << hard.houses20 << ", residents " << easy.residents20
            << "/" << normal.residents20 << "/" << hard.residents20);
    // Devlog 097: settlers advance with kites (095), and kites need safflower from a warm island. The easy AI sails
    // late (Devlog 109) and gets its first citizen long after the others. How many houses of citizens stand after 90 minutes varies too much
    // on a single map: over 96 seeds it has a third of theirs or less. Normal and hard found a colony and get citizens. Alcohol is an extra now and
    // comes along if the colony has tools left for a distillery, which is not told apart here.
    CHECK(easy.firstCitizen > normal.firstCitizen + 10);
    CHECK(easy.firstCitizen > hard.firstCitizen + 10);
    CHECK(normal.citizenHouses > 0);
    CHECK(hard.citizenHouses > 0);
    MESSAGE("first citizen after " << easy.firstCitizen << "/" << normal.firstCitizen << "/" << hard.firstCitizen << " min, houses of citizens after 90 min: " << easy.citizenHouses << "/" << normal.citizenHouses << "/" << hard.citizenHouses
            << ", minutes with alcohol in a house: " << easy.alcoholMinutes << "/" << normal.alcoholMinutes << "/" << hard.alcoholMinutes);
    CHECK(normal.hash != hard.hash);
    CHECK(run({1, 1, 1}).hash == easy.hash); // deterministisch
    // Die Achsen wirken getrennt: Wirtschaft 3 ohne Expansion ist nicht dasselbe wie schwer
    CHECK(run({3, 1, 1}).hash != hard.hash);
}

// --- 20.4: Parteien im Spiel (Textmodell, Farben) ---------------------------------------------------------------

TEST_CASE("m20: textmodell — fremdes schiff und ki-gebaeude nennen den besitzer mit profil, eigene nicht") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    sim::MatchSetup m = sim::defaultMatch(sd, true);
    m.opponents[0].profile = {3, 3, 3};
    REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
    REQUIRE(w.ships.size() == 2);
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, 1, scratch, snap);
    auto joined = [](const ui::InfoLines& lines) {
        std::string s;
        for (const ui::InfoLine& l : lines) s += l.text + "\n";
        return s;
    };
    // Schiff 1 (Mensch): kein Besitzer-Hinweis, Fahr-Hinweis ja
    const std::string own = joined(ui::shipInfoLines(defs, snap, 1));
    CHECK(own.find("Belongs to") == std::string::npos);
    CHECK(own.find("Right click: sail") != std::string::npos);
    // Schiff 2 (KI, schwer): Besitzer mit Voreinstellung, keine Befehle
    const std::string foreign = joined(ui::shipInfoLines(defs, snap, 2));
    CHECK(foreign.find("Belongs to opponent (party 2, Hard)") != std::string::npos);
    CHECK(foreign.find("Foreign ship: no orders") != std::string::npos);
    CHECK(foreign.find("Rechtsklick") == std::string::npos);
    // KI-Kontor: dieselbe Zeile; frei eingestellte Achsen als W/E/K
    const sim::BuildingHandle k2 = w.city(3, 2).kontor;
    REQUIRE(k2 != 0);
    const std::string kontorText = joined(ui::buildingInfoLines(defs, snap, w.buildings[k2], k2));
    CHECK(kontorText.find("Belongs to opponent (party 2, Hard)") != std::string::npos);
    w.aiState(2).profile = {3, 1, 2};
    sim::publish(w, sd, 1, scratch, snap);
    const std::string custom = joined(ui::buildingInfoLines(defs, snap, w.buildings[k2], k2));
    CHECK(custom.find("Belongs to opponent (party 2, E3/X1/C2)") != std::string::npos);
    // Aus Sicht der KI (viewPlayer 2) ist ihr Schiff eigen und das des Menschen fremd
    sim::publish(w, sd, 2, scratch, snap);
    CHECK(joined(ui::shipInfoLines(defs, snap, 2)).find("Belongs to") == std::string::npos);
    CHECK(joined(ui::shipInfoLines(defs, snap, 1)).find("Belongs to party 1") != std::string::npos);
}

TEST_CASE("m20: parteifarben — acht verschiedene, slot 1 gold, slot 2 das alte rot, overlay vormultipliziert") {
    for (u8 a = 1; a <= sim::kMaxPlayers; ++a)
        for (u8 b = static_cast<u8>(a + 1); b <= sim::kMaxPlayers; ++b) CHECK(ui::partyColor(a) != ui::partyColor(b));
    CHECK(ui::partyColor(1) == ui::packRgba(255, 210, 90));  // col::gold
    CHECK(ui::partyColor(2) == ui::packRgba(225, 110, 95));  // col::rival
    CHECK(ui::partyColor(0) == ui::partyColor(2));           // ungueltig -> "fremd"
    CHECK(ui::partyColor(9) == ui::partyColor(2));
    const u32 ov = ui::partyOverlay(1, 128);
    CHECK((ov >> 24) == 128);
    CHECK((ov & 0xFF) == 255 * 128 / 255);
    CHECK(((ov >> 8) & 0xFF) == 210 * 128 / 255);
}

TEST_CASE("markthaus: hubGain zaehlt nur neues bauland — eigenes und fremdes gebiet bringen nichts") {
    const auto defs = makeTestDefs(); // Kontor Radius 12, Markthaus Radius 10
    sim::World w = makeFlatWorld(80, 40);
    for (i32 x = 0; x < 80; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {10, 1}, 1, 1) != 0); // Footprint 10..12/1..3, Radius 12

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    // Mitten im Kontorgebiet: alles schon vergeben, kein Gewinn.
    CHECK(sim::hubGain(w, defs, kMarkthaus, {11, 3}, 1, rs.hubActive) == 0); // Radius 10 komplett im Kontorradius 12
    // Am Rand: der Teil des Radius, der ueber das Kontorgebiet hinausragt, ist der Gewinn.
    const i32 edge = sim::hubGain(w, defs, kMarkthaus, {22, 5}, 1, rs.hubActive);
    CHECK(edge > 0);
    // Weiter draussen gewinnt mehr — aber nie mehr als das ganze reachRect (22x22 bei Radius 10, Footprint 2x2).
    const i32 outer = sim::hubGain(w, defs, kMarkthaus, {28, 12}, 1, rs.hubActive);
    CHECK(outer > edge);
    CHECK(outer <= 22 * 22);
    // Wasser, Berg und Fluss sind kein Bauland.
    sim::World dry = w;
    for (i32 y = 2; y < 30; ++y)
        for (i32 x = 30; x < 60; ++x) dry.at(x, y).terrain = sim::Terrain::Mountain;
    sim::roadReach(dry, defs, rs);
    CHECK(sim::hubGain(dry, defs, kMarkthaus, {28, 12}, 1, rs.hubActive) < outer);

    // Fremdes Gebiet ist nichts zu holen: ein aelteres Kontor der Partei 2 deckt die Zielflaeche ab.
    sim::World foreign = w;
    REQUIRE(sim::placeBuilding(foreign, defs, kKontor, {40, 1}, 1, 2) != 0);
    sim::roadReach(foreign, defs, rs);
    CHECK(sim::hubGain(foreign, defs, kMarkthaus, {28, 12}, 1, rs.hubActive) < outer);

    // Keine Hub-Def, kein Gewinn.
    sim::roadReach(w, defs, rs);
    CHECK(sim::hubGain(w, defs, kHouse, {28, 12}, 1, rs.hubActive) == 0);
}

TEST_CASE("markthaus: hubRelief zaehlt gestaute betriebe — aber keine ueberproduktion") {
    const auto defs = makeTestDefs(); // Kontor Radius 12, Markthaus Radius 10
    const auto pop = makeTestPop();
    sim::World w = makeFlatWorld(80, 40);
    sim::initEconomy(w, pop);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {10, 10}, 1, 1) != 0); // Footprint 10..12/10..12
    // Strassenzeile unter dem Kontor, daran drei Holzfaeller — alle im Markthausradius um {8, 11}.
    for (i32 x = 4; x <= 22; ++x) REQUIRE(sim::placeRoad(w, {x, 13}, 1));
    sim::BuildingHandle prod[3]{};
    const IVec2 spots[3] = {{4, 14}, {7, 14}, {10, 14}};
    for (int i = 0; i < 3; ++i) {
        prod[i] = sim::placeBuilding(w, defs, kWoodcutter, spots[i], 1, 1);
        REQUIRE(prod[i] != 0);
        w.buildings[prod[i]].outStock = defs[kWoodcutter].buffer;
        w.buildings[prod[i]].status = sim::WorkStatus::StorageFull; // "niemand holt ab"
    }
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    const i32 cap = sim::islandCapacity(w, defs, 1, 1, rs.hubActive);
    REQUIRE(cap > 0);
    w.city(1, 1).stock[gWood] = 0;

    // Drei gestaute Betriebe im Radius, Platz im Lager: volle Abholnot.
    CHECK(sim::hubRelief(w, defs, kMarkthaus, {8, 11}, 1, 1, rs.reach, cap) == 3);
    // **Die Kern-Unterscheidung**: steht das Lager auf Kapazitaet, ist der Puffer wegen Ueberproduktion voll.
    // pickProducer sperrt die Abholung dann ohnehin, und ein Markthaus bringt storage 0 — also kein Grund zu bauen.
    sim::World full = w;
    full.city(1, 1).stock[gWood] = cap;
    CHECK(sim::hubRelief(full, defs, kMarkthaus, {8, 11}, 1, 1, rs.reach, cap) == 0);
    // Wer laeuft, staut nicht.
    sim::World running = w;
    running.buildings[prod[0]].status = sim::WorkStatus::Working;
    CHECK(sim::hubRelief(running, defs, kMarkthaus, {8, 11}, 1, 1, rs.reach, cap) == 2);
    // Ausserhalb des Radius, fremde Partei, Nicht-Hub-Def: nichts davon zaehlt.
    CHECK(sim::hubRelief(w, defs, kMarkthaus, {60, 30}, 1, 1, rs.reach, cap) == 0);
    CHECK(sim::hubRelief(w, defs, kMarkthaus, {8, 11}, 1, 2, rs.reach, cap) == 0);
    CHECK(sim::hubRelief(w, defs, kHouse, {8, 11}, 1, 1, rs.reach, cap) == 0);
    // Ohne Strassenzugang kommt kein Karren hin — dann hilft auch ein Hub nicht.
    sim::World noRoad = w;
    for (i32 x = 4; x <= 22; ++x) sim::removeRoad(noRoad, {x, 13});
    sim::RoadScratch rs2;
    sim::roadReach(noRoad, defs, rs2);
    CHECK(sim::hubRelief(noRoad, defs, kMarkthaus, {8, 11}, 1, 1, rs2.reach, cap) == 0);
}

TEST_CASE("markthaus: die ki baut auch ohne landgewinn, wenn ware liegenbleibt (Devlog 044)") {
    // Die Insel liegt vollstaendig im Kontorradius: hubGain ist ueberall 0, die Regel aus Devlog 033 kann
    // also nie greifen. Genau das war der Befund im Spielstand rene22 — im Sueden blieb Ware liegen, und ein
    // Markthaus aus reinen Logistikgruenden war strukturell unbaubar.
    auto defs = makeTestDefs();
    defs[kKontor].carts = 0; // niemand holt ab, damit die Betriebe wirklich stauen
    const auto pop = makeTestPop();

    auto world = [&]() {
        sim::World w = makeFlatWorld(30, 30, sim::Terrain::Forest);
        for (i32 y = 0; y < 30; ++y)
            for (i32 x = 0; x < 30; ++x)
                if (x > 26 || y > 26) { w.at(x, y).terrain = sim::Terrain::Water; w.at(x, y).island = 0; }
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {12, 12}, 1, 2) != 0); // Radius 12 deckt 0..26 in x und y
        for (i32 x = 4; x <= 11; ++x) REQUIRE(sim::placeRoad(w, {x, 13}, 2));
        const IVec2 spots[3] = {{4, 14}, {7, 14}, {9, 11}};
        for (const IVec2 s : spots) REQUIRE(sim::placeBuilding(w, defs, kWoodcutter, s, 1, 2) != 0);
        w.city(1, 2).stock[gWood] = 50; // unter der Inselkapazitaet 100 — sonst waere es Ueberproduktion und hubRelief 0
        return w;
    };
    auto markthaeuser = [&](const sim::World& w) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i)
            n += w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].def == kMarkthaus;
        return n;
    };
    // Gegenprobe zuerst: ohne minRelief bleibt es beim Landgewinn — und der ist hier 0.
    {
        const sim::AiDef ai = makeExpandAi(40);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world();
        for (int t = 0; t < 600; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(markthaeuser(w) == 0);
        CHECK(w.aiState(2).fails == 0); // "lohnt sich gerade nicht" ist kein Fehlschlag (Devlog 033)
    }
    // Mit Abholnot als zweitem Baugrund entsteht das Markthaus.
    {
        const sim::AiDef ai = makeExpandAi(40, 0, 1, 3, 40);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world();
        for (int t = 0; t < 600; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(markthaeuser(w) >= 1);
        CHECK(w.aiState(2).goal == sim::AiGoal::Expand);
    }
}

TEST_CASE("markthaus: ueberlastet ist ein hub erst mit beidem — karren ausgelastet und betriebe, die warten (Devlog 059)") {
    const auto defs = makeTestDefs(); // Kontor Radius 12 / 2 Karren, Markthaus Radius 10 / 1 Karren
    const auto pop = makeTestPop();
    sim::World w = makeFlatWorld(80, 40);
    sim::initEconomy(w, pop);
    const sim::BuildingHandle kontor = sim::placeBuilding(w, defs, kKontor, {10, 10}, 1, 1); // Footprint 10..12/10..12
    REQUIRE(kontor != 0);
    for (i32 x = 4; x <= 30; ++x) REQUIRE(sim::placeRoad(w, {x, 13}, 1));
    // Vier Betriebe am Kontor: drei stauen, einer laeuft.
    sim::BuildingHandle prod[4]{};
    const IVec2 spots[4] = {{4, 14}, {7, 14}, {10, 14}, {13, 14}};
    for (int i = 0; i < 4; ++i) {
        prod[i] = sim::placeBuilding(w, defs, kWoodcutter, spots[i], 1, 1);
        REQUIRE(prod[i] != 0);
        w.buildings[prod[i]].outStock = i < 3 ? defs[kWoodcutter].buffer : 1;
        w.buildings[prod[i]].status = i < 3 ? sim::WorkStatus::StorageFull : sim::WorkStatus::Working;
    }
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    sim::HubLoadRule rule;
    rule.minLoad = sim::cartLoadFromPercent(85);
    rule.minJam = 3;
    rule.islandCap = sim::islandCapacity(w, defs, 1, 1, rs.hubActive);
    REQUIRE(rule.islandCap > 0);
    w.city(1, 1).stock[gWood] = 0;
    // Die Auslastung schreibt sonst sim/logistics.cpp fort; hier wird der Traeger direkt gesetzt (world.h).
    auto setLoad = [](sim::World& world, sim::BuildingHandle h, i32 percent) { world.buildings[h].needAcc[0] = sim::cartLoadFromPercent(percent); };

    CHECK(sim::hubJam(w, defs, w.buildings[kontor], rs.reach, rule.islandCap) == 3);
    // Karren haben Luft: drei volle Puffer allein sind kein Ueberlast-Befund (das ist die Abholnot aus Devlog 044).
    setLoad(w, kontor, 60);
    CHECK_FALSE(sim::hubOverloaded(w, defs, 1, 1, rs.reach, rs.hubActive, rule));
    CHECK(sim::hubLoadRelief(w, defs, kMarkthaus, {8, 11}, 1, 1, rs.reach, rs.hubActive, rule) == 0);
    // Karren ausgelastet und drei warten: ueberlastet. Ein Markthaus bei {8, 16} naehme ihm alle vier Betriebe ab —
    // auch den, der gerade laeuft: es soll die Arbeit teilen, nicht nur drei Puffer leeren.
    setLoad(w, kontor, 90);
    CHECK(sim::hubOverloaded(w, defs, 1, 1, rs.reach, rs.hubActive, rule));
    CHECK(sim::hubLoadRelief(w, defs, kMarkthaus, {8, 16}, 1, 1, rs.reach, rs.hubActive, rule) == 4);
    CHECK(sim::hubLoadRelief(w, defs, kMarkthaus, {60, 30}, 1, 1, rs.reach, rs.hubActive, rule) == 0); // ausser Reichweite
    CHECK(sim::hubLoadRelief(w, defs, kMarkthaus, {8, 16}, 1, 2, rs.reach, rs.hubActive, rule) == 0);  // fremde Partei
    CHECK(sim::hubLoadRelief(w, defs, kHouse, {8, 16}, 1, 1, rs.reach, rs.hubActive, rule) == 0);      // kein Hub
    // Ausgelastet, aber nur zwei warten: die Karren fahren viel, es bleibt aber kaum etwas liegen.
    {
        sim::World few = w;
        few.buildings[prod[0]].status = sim::WorkStatus::Working;
        CHECK(sim::hubJam(few, defs, few.buildings[kontor], rs.reach, rule.islandCap) == 2);
        CHECK_FALSE(sim::hubOverloaded(few, defs, 1, 1, rs.reach, rs.hubActive, rule));
    }
    // Volles Lager ist Ueberproduktion, kein Stau.
    {
        sim::World full = w;
        full.city(1, 1).stock[gWood] = rule.islandCap;
        CHECK(sim::hubJam(full, defs, full.buildings[kontor], rs.reach, rule.islandCap) == 0);
        CHECK_FALSE(sim::hubOverloaded(full, defs, 1, 1, rs.reach, rs.hubActive, rule));
    }
    // Deckelt sich selbst: steht das Markthaus, liegen dieselben Betriebe auch im Radius eines Hubs mit Luft
    // (ein neuer Hub beginnt bei Auslastung 0) — fuer einen dritten Hub an derselben Stelle zaehlt keiner mehr.
    {
        sim::World relieved = w;
        // Zwischen den Holzfaellern {4,14} und {7,14} ist die Spalte x = 6 frei: dort laeuft die Strasse hinunter.
        for (i32 y = 14; y <= 17; ++y) REQUIRE(sim::placeRoad(relieved, {6, y}, 1));
        const sim::BuildingHandle mh = sim::placeBuilding(relieved, defs, kMarkthaus, {7, 16}, 1, 1);
        REQUIRE(mh != 0);
        sim::RoadScratch rs2;
        sim::roadReach(relieved, defs, rs2);
        REQUIRE(rs2.hubActive[mh] == 1);
        CHECK(sim::hubCartLoad(relieved.buildings[mh]) == 0u);
        CHECK(sim::hubOverloaded(relieved, defs, 1, 1, rs2.reach, rs2.hubActive, rule)); // das Kontor ist es weiterhin ...
        CHECK(sim::hubLoadRelief(relieved, defs, kMarkthaus, {12, 16}, 1, 1, rs2.reach, rs2.hubActive, rule) == 0); // ... aber hier gibt es nichts mehr zu teilen
    }
}

TEST_CASE("markthaus: die ki entlastet einen ueberlasteten hub — ueber die hausregel hinaus, und sie spart darauf (Devlog 059)") {
    // Wie im Fall aus Devlog 044: die Insel liegt ganz im Kontorradius, Landgewinn gibt es keinen. Hier kommen die
    // Karren des Kontors kaum vom Fleck (Tempo 1): sie sind dauernd unterwegs, und die Holzfaeller laufen voll.
    auto defs = makeTestDefs();
    defs[kKontor].cartSpeed = 1;
    defs[kMarkthaus].cost.money = 50;
    defs[kMarkthaus].cost.materials = {{gWood, 10}};
    defs[kHouse].cost.money = 10;
    defs[kHouse].cost.materials = {{gWood, 4}};
    const auto pop = makeTestPop();

    auto world = [&](i32 wood) {
        sim::World w = makeFlatWorld(30, 30, sim::Terrain::Forest);
        for (i32 y = 0; y < 30; ++y)
            for (i32 x = 0; x < 30; ++x)
                if (x > 26 || y > 26) { w.at(x, y).terrain = sim::Terrain::Water; w.at(x, y).island = 0; }
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {12, 12}, 1, 2) != 0);
        for (i32 x = 2; x <= 11; ++x) REQUIRE(sim::placeRoad(w, {x, 13}, 2));
        const IVec2 spots[4] = {{2, 14}, {5, 14}, {8, 14}, {9, 11}};
        for (const IVec2 s : spots) REQUIRE(sim::placeBuilding(w, defs, kWoodcutter, s, 1, 2) != 0);
        w.city(1, 2).stock[gWood] = wood;
        return w;
    };
    auto count = [&](const sim::World& w, u16 def) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) n += w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].def == def;
        return n;
    };
    // Regel: Zielzahl 0 (kein Haus, perHouses 4), kein Landgewinn moeglich, Abholnot (minRelief) aus — bleibt allein
    // die Entlastung. `holdRounds` und die Hausregel kommen je Fall dazu.
    auto makeAi = [&](i32 maxHubLoad, i32 holdRounds, bool houses) {
        sim::AiDef ai = makeExpandAi(40, 4, 0, 0, 40);
        ai.rules[0].maxHubLoad = maxHubLoad;
        ai.rules[0].minHubJam = 3;
        ai.rules[0].minLoadRelief = 3;
        ai.rules[0].holdRounds = holdRounds;
        if (houses) {
            sim::AiRule h;
            h.def = kHouse;
            h.atLeast = 3; // drei Haeuser: bei perHouses 4 rechtfertigen sie noch kein Markthaus
            ai.rules.push_back(h);
        }
        return ai;
    };

    // Gegenprobe: ohne die Regel entsteht nichts — die Zielzahl ist 0 und der Landgewinn auch.
    {
        const sim::AiDef ai = makeAi(0, 0, false);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world(50);
        for (int t = 0; t < 2500; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(count(w, kMarkthaus) == 0);
    }
    // Mit der Regel: sobald die Karren ausgelastet sind und drei Betriebe warten, baut die KI ein Markthaus —
    // obwohl kein einziges Wohnhaus steht.
    {
        const sim::AiDef ai = makeAi(85, 0, false);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world(50);
        int builtAt = -1;
        for (int t = 0; t < 2500 && builtAt < 0; ++t) {
            sim::step(w, sd, sim::kNoCommands);
            if (count(w, kMarkthaus) > 0) builtAt = t;
        }
        CHECK(builtAt > 300); // nicht sofort: erst muss die Auslastung gemessen sein und der Puffer voll
        REQUIRE(builtAt >= 0);
        CHECK(sim::hubCartLoadPercent(w.buildings[1]) >= 85);
        CHECK(w.aiState(2).goal == sim::AiGoal::Expand);
        // ... und nur eins: der neue Hub hat Luft, seine Betriebe zaehlen nicht mehr.
        for (int t = 0; t < 600; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(count(w, kMarkthaus) == 1);
    }
    // Sparen: das Holz reicht nicht (6 von 10), und die Hausregel verbaut je Haus vier davon. Ohne holdRounds kommen
    // erst alle drei Haeuser und dann, wenn nichts mehr Holz frisst, das Markthaus. Mit holdRounds setzt die
    // Wachstumsphase aus, sobald feststeht, dass der Hub ueberlastet ist — das Markthaus kommt frueher, die Haeuser danach.
    struct Outcome {
        int builtAt = -1, housesThen = -1, housesEnd = -1;
    };
    auto runCase = [&](i32 holdRounds) {
        const sim::AiDef ai = makeAi(85, holdRounds, true);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world(6);
        Outcome o;
        for (int t = 0; t < 20000; ++t) {
            sim::step(w, sd, sim::kNoCommands);
            if (o.builtAt < 0 && count(w, kMarkthaus) > 0) {
                o.builtAt = t;
                o.housesThen = count(w, kHouse);
            }
        }
        o.housesEnd = count(w, kHouse);
        return o;
    };
    const Outcome spend = runCase(0), save = runCase(10000);
    MESSAGE("ohne Sparen: Markthaus bei Tick " << spend.builtAt << " nach " << spend.housesThen << " Haeusern; mit: bei Tick " << save.builtAt << " nach "
                                              << save.housesThen << " Haeusern");
    REQUIRE(spend.builtAt >= 0);
    REQUIRE(save.builtAt >= 0);
    CHECK(spend.housesThen == 3);             // erst alle Haeuser
    CHECK(save.housesThen < 3);               // hier nicht: das Holz blieb liegen
    CHECK(save.builtAt < spend.builtAt);
    CHECK(save.housesEnd == 3);               // danach waechst die Siedlung weiter
}

TEST_CASE("markthaus: das suchfenster folgt den hubs — erst mit markthaus baut die ki ausserhalb des kontorradius") {
    const auto defs = makeAiDefs(); // makeSmallRadiusDefs: Kontor Radius 3
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi();
    ai.rules = {{kHouse, 1, 1, 40}}; // nur Haeuser, und mehr als in den Kontorradius 3 passen
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;

    auto world = [&] {
        sim::World w = makeFlatWorld(60, 20);
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {20, 8}, 1, 2) != 0); // Footprint 20..22/8..10, Radius 3
        w.city(1, 2).stock[gWood] = 2000;
        return w;
    };
    // Alles, was weiter als 3 vom Kontor-Footprint weg liegt, ist ohne Markthaus unerreichbar.
    auto beyondKontor = [&](const sim::World& w) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (!b.alive || b.owner != 2 || b.def == kKontor) continue;
            if (sim::footprintDistance(b.origin, defs[b.def].footprint, {20, 8}, {3, 3}) > 3) ++n;
        }
        return n;
    };

    sim::World plain = world();
    for (int t = 0; t < 1500; ++t) sim::step(plain, sd, sim::kNoCommands);
    CHECK(beyondKontor(plain) == 0); // Gegenprobe: ohne zweiten Hub bleibt die KI im Kontorradius

    // Dasselbe mit einem angebundenen Markthaus am Rand des Kontorgebiets: sein Radius 10 oeffnet neues Gebiet,
    // und das Fenster der KI zieht mit.
    sim::World wide = world();
    for (i32 x = 23; x <= 26; ++x) REQUIRE(sim::placeRoad(wide, {x, 9}, 2)); // Kette vom Kontor zum Markthaus
    REQUIRE(sim::placeBuilding(wide, defs, kMarkthaus, {25, 10}, 1, 2) != 0);
    for (int t = 0; t < 1500; ++t) sim::step(wide, sd, sim::kNoCommands);
    CHECK(beyondKontor(wide) > 0);
}

TEST_CASE("markthaus: die erweiterungsphase baut nach landgewinn, die insel deckelt sie, und ein fehlversuch ist kein fehlschlag") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();

    auto world = [&](i32 size) {
        sim::World w = makeFlatWorld(size, size);
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {size / 2, size / 2}, 1, 2) != 0);
        w.city(1, 2).stock[gWood] = 2000;
        return w;
    };
    auto markthaeuser = [&](const sim::World& w) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i)
            n += w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].def == kMarkthaus;
        return n;
    };

    // Grosse Insel: die Regel greift, das Markthaus entsteht.
    {
        const sim::AiDef ai = makeExpandAi(20);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world(60);
        for (int t = 0; t < 200; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(markthaeuser(w) == 1);
        CHECK(w.aiState(2).goal == sim::AiGoal::Expand);
    }
    // Derselbe Aufbau, aber der geforderte Landgewinn ist groesser als die Insel: nichts wird gebaut — und die
    // KI zaehlt das **nicht** als Fehlversuch, sonst blockierte sie sich die Wachstumsphase weg.
    {
        const sim::AiDef ai = makeExpandAi(100000);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world(60);
        for (int t = 0; t < 200; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(markthaeuser(w) == 0);
        CHECK(w.aiState(2).fails == 0);
        CHECK(w.aiState(2).goal != sim::AiGoal::Expand);
    }
    // Zielzahl aus perHouses: ohne Haeuser bleibt es bei atLeast.
    {
        const sim::AiDef ai = makeExpandAi(20, 4, 0);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world(60);
        for (int t = 0; t < 200; ++t) sim::step(w, sd, sim::kNoCommands);
        CHECK(markthaeuser(w) == 0); // 0 Haeuser => Ziel 0
    }
}

TEST_CASE("markthaus: ein abgehaengtes markthaus zaehlt nicht als erfuellt — sonst hoert die ki fuer immer auf") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    const auto pop = makeTestPop();
    const sim::AiDef ai = makeExpandAi(20, 0, 1); // Ziel: 1 Markthaus
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;

    auto world = [&]() {
        sim::World w = makeFlatWorld(60, 30); // Insel 1 = x 0..29
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {10, 15}, 1, 2) != 0);
        w.city(1, 2).stock[gWood] = 2000;
        return w;
    };
    auto count = [&](const sim::World& w, int& active) {
        sim::RoadScratch rs;
        sim::roadReach(w, defs, rs);
        int n = active = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            if (!w.buildings[i].alive || w.buildings[i].owner != 2 || w.buildings[i].def != kMarkthaus) continue;
            ++n;
            active += rs.hubActive[i] != 0;
        }
        return n;
    };

    // Ein Markthaus ausserhalb des Kontorradius, ohne Strasse: es ist inaktiv und bleibt es auch (die
    // Anbindungsphase findet keinen Weg, weil ringsum kein eigenes Baugebiet liegt). Genau die Lage aus rene22.
    {
        sim::World w = world();
        REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {27, 15}, 1, 2) != 0);
        int active = 0;
        REQUIRE(count(w, active) == 1);
        REQUIRE(active == 0);
        run(w, sd, 300);
        CHECK(count(w, active) == 2); // der tote Hub zaehlt nicht, also entsteht ein echter
        CHECK(active >= 1);           // ... und das Ziel ist erst mit einem *angeschlossenen* erfuellt
        for (usize i = 1; i < w.buildings.size(); ++i) { // der neue steht im Baugebiet, nicht beim toten
            const sim::Building& b = w.buildings[i];
            if (b.alive && b.owner == 2 && b.def == kMarkthaus && b.origin.x != 27) CHECK(b.origin.x <= 25);
        }
    }
    // Gegenprobe: ist das vorhandene Markthaus per Strasse am Kontor, ist das Ziel erfuellt und nichts passiert.
    {
        sim::World w = world();
        REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {14, 15}, 1, 2) != 0);
        REQUIRE(sim::placeRoad(w, {13, 16}, 2)); // Kontor (10..12) <-> Strasse <-> Markthaus (14..15)
        int active = 0;
        REQUIRE(count(w, active) == 1);
        REQUIRE(active == 1);
        run(w, sd, 300);
        CHECK(count(w, active) == 1);
        CHECK(active == 1);
    }
}

TEST_CASE("markthaus: keepForest darf die erweiterung nicht sperren — der hub rodet, das wohnhaus nicht") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    defs[kWoodcutter].resource.radius = 30; // ein Holzfaeller deckt die ganze Insel: jeder Bauplatz ist "sein" Wald
    const auto pop = makeTestPop();

    auto world = [&]() {
        sim::World w = makeFlatWorld(60, 30, sim::Terrain::Forest);
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {10, 15}, 1, 2) != 0);
        REQUIRE(sim::placeBuilding(w, defs, kWoodcutter, {14, 15}, 1, 2) != 0);
        w.city(1, 2).stock[gWood] = 2000;
        return w;
    };
    auto countOf = [&](const sim::World& w, u16 def) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) n += w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].def == def;
        return n;
    };

    // Markthaus: der Hub ist die Grenzverschiebung, er darf roden — sonst friert eine zugebaute Insel die
    // Partei ein (rene22, Insel 3: alle verbliebenen Plaetze lagen auf eigenem Holzfaellerwald).
    {
        sim::AiDef ai = makeExpandAi(20);
        for (sim::AiEconomyDef& e : ai.economy) e.keepForest = true;
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world();
        run(w, sd, 300);
        CHECK(countOf(w, kMarkthaus) == 1);
        CHECK(w.aiState(2).goal == sim::AiGoal::Expand);
    }
    // Wohnhaus: hier bleibt die Schonung, wie sie war — der Wald des eigenen Holzfaellers ueberlebt.
    {
        sim::AiDef ai = makeExpandAi(20);
        for (sim::AiEconomyDef& e : ai.economy) e.keepForest = true;
        ai.rules = {{kHouse, 1, 1, 40}};
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world();
        sim::resetSimStats();
        run(w, sd, 300);
        CHECK(countOf(w, kHouse) == 0);
        CHECK(sim::simStats().forestSpared > 0); // verworfen, nicht "kein Platz gefunden"
    }
}

TEST_CASE("markthaus: ruleApplies laesst die erweiterung auf jeder stufe zu, auch auf der leichten") {
    const auto defs = makeAiDefs();
    sim::World w = makeFlatWorld(40, 20);
    sim::initEconomy(w, makeTestPop());
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {20, 8}, 1, 2) != 0);

    sim::AiRule r;
    r.def = kMarkthaus;
    r.expand = true;
    for (u8 level = 1; level <= 3; ++level) CHECK(sim::ruleApplies(w, defs, r, 1, 2, true, sim::AiProfile{level, level, level}));
    CHECK(sim::ruleApplies(w, defs, r, 1, 2, false, sim::AiProfile{1, 1, 1})); // where Any: auch auf der Kolonie
    r.minEconomy = 2;                                                          // Gegenprobe: so war es bis Devlog 033
    CHECK_FALSE(sim::ruleApplies(w, defs, r, 1, 2, true, sim::AiProfile{1, 1, 1}));
}

TEST_CASE("markthaus: verarbeiter faellt aufs lager zurueck, wenn zum betrieb im radius kein weg fuehrt") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(60, 20);
    sim::initEconomy(w, pop);
    for (i32 x = 0; x < 60; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 1}, 1, 1) != 0); // Footprint 2..4/1..3, Radius 12

    // Strassennetz A am Kontor, Netz B am Markthaus — verbunden sind sie **nur ueber das Markthaus**, nicht
    // ueber Strassen. Genau diese Topologie erzeugt die Hub-Kette aus M6, und genau daran scheiterte der
    // Karren eines Verarbeiters bisher (Devlog 033).
    for (i32 x = 5; x <= 12; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, 1)); // A: am Kontor
    REQUIRE(sim::placeRoad(w, {8, 4}, 1));                              // A: Stich zur Muehle
    const sim::BuildingHandle mh = sim::placeBuilding(w, defs, kMarkthaus, {13, 3}, 1, 1);
    REQUIRE(mh != 0);
    for (i32 x = 15; x <= 18; ++x) REQUIRE(sim::placeRoad(w, {x, 4}, 1)); // B: am Markthaus, ohne Anschluss an A
    for (i32 y = 5; y <= 18; ++y) REQUIRE(sim::placeRoad(w, {18, y}, 1)); // B weit aussen herum nach unten ...
    for (i32 x = 8; x <= 17; ++x) REQUIRE(sim::placeRoad(w, {x, 18}, 1)); // ... und zurueck unter die Muehle

    const sim::BuildingHandle mill = sim::placeBuilding(w, defs, kMill, {8, 5}, 1, 1);
    // Der Hof liegt im fetchRadius der Muehle (genau 10), aber ausserhalb *beider* Hub-Radien — sonst holte
    // ein Hub-Karren sein Getreide weg, und pickForProcessor faende ohnehin keinen Produzenten mehr.
    const sim::BuildingHandle farm = sim::placeBuilding(w, defs, kFarm, {8, 16}, 1, 1);
    REQUIRE(mill != 0);
    REQUIRE(farm != 0);

    // Der Aufbau ist der behauptete: beide Hubs aktiv, beide Gebaeude angebunden, der Hof im fetchRadius der
    // Muehle — aber es gibt keinen Strassenweg von der Muehle zum Hof.
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[mh] == 1);
    CHECK(sim::isConnected(w, defs, w.buildings[mill]));
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, 1, w.buildings[farm].origin, defs[kFarm].footprint));
    CHECK(sim::footprintDistance(w.buildings[mill].origin, defs[kMill].footprint, w.buildings[farm].origin,
                                 defs[kFarm].footprint) <= defs[kMill].fetchRadius);
    std::vector<IVec2> path;
    CHECK_FALSE(sim::roadPath(w, defs, w.buildings[mill].origin, defs[kMill].footprint, w.buildings[farm].origin,
                              defs[kFarm].footprint, 1, 1, rs, path));

    w.buildings[farm].outStock = defs[kFarm].buffer; // der Hof haette Getreide — fuer die Muehle unerreichbar
    w.city(1, 1).stock[gGrain] = 50;                 // das Kontor auch, und dorthin fuehrt ein Weg
    for (int t = 0; t < 400; ++t) sim::step(w, sd, sim::kNoCommands);

    // Bis Devlog 033 blieb die Muehle hier auf MissingInput stehen: pickForProcessor waehlte den Hof, dispatch
    // fand keinen Weg und gab auf, ohne das Lager zu versuchen.
    CHECK(w.buildings[mill].status != sim::WorkStatus::MissingInput);
    CHECK(w.buildings[mill].inStock[0] > 0);
    CHECK(w.city(1, 1).stock[gFlour] > 0); // und sie hat gemahlen
}

TEST_CASE("logistik: der hub ueberspringt einen unerreichbaren betrieb statt aufzugeben (Devlog 044)") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(60, 24, sim::Terrain::Forest);
    sim::initEconomy(w, pop);
    for (i32 x = 0; x < 60; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 1}, 1, 1) != 0); // Footprint 2..4/1..3, Radius 12

    // Dieselbe Topologie wie im Spielstand rene22: Netz A haengt am Kontor, Netz B nur ueber das **Gebaeude**
    // des Markthauses daran. roadReach kettet darueber (der Betrieb gilt als angebunden), roadPath nicht.
    for (i32 x = 5; x <= 19; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, 1));  // A, bis ans Markthaus
    const sim::BuildingHandle mh = sim::placeBuilding(w, defs, kMarkthaus, {20, 3}, 1, 1);
    REQUIRE(mh != 0);
    for (i32 y = 3; y <= 21; ++y) REQUIRE(sim::placeRoad(w, {22, y}, 1)); // B: am Markthaus vorbei nach unten
    for (i32 x = 8; x <= 21; ++x) REQUIRE(sim::placeRoad(w, {x, 21}, 1)); // ... und zurueck nach links
    REQUIRE(sim::placeRoad(w, {8, 16}, 1));
    REQUIRE(sim::placeRoad(w, {8, 17}, 1));
    REQUIRE(sim::placeRoad(w, {8, 18}, 1));
    REQUIRE(sim::placeRoad(w, {8, 20}, 1));
    REQUIRE(sim::placeRoad(w, {8, 19}, 1));

    // Der gestaute Betrieb: im Kontorradius, aber nur ueber Netz B angebunden — kein Karrenweg vom Kontor.
    const sim::BuildingHandle stuck = sim::placeBuilding(w, defs, kWoodcutter, {8, 14}, 1, 1);
    // Der erreichbare Betrieb: direkt an Netz A, aber mit **kleinerem** Puffer — er verliert die Auswahl.
    const sim::BuildingHandle ok = sim::placeBuilding(w, defs, kWoodcutter, {6, 4}, 1, 1);
    REQUIRE(stuck != 0);
    REQUIRE(ok != 0);
    w.buildings[stuck].outStock = defs[kWoodcutter].buffer; // 4 — gewinnt pickProducer
    w.buildings[ok].outStock = 2;

    // Der Aufbau ist der behauptete.
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    const IVec2 kfp = defs[kKontor].footprint, wfp = defs[kWoodcutter].footprint;
    REQUIRE(rs.hubActive[mh] == 1);
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, 1, w.buildings[stuck].origin, wfp)); // gilt als angebunden ...
    CHECK(sim::footprintDistance({2, 1}, kfp, w.buildings[stuck].origin, wfp) <= defs[kKontor].radius);
    std::vector<IVec2> path;
    CHECK_FALSE(sim::roadPath(w, defs, {2, 1}, kfp, w.buildings[stuck].origin, wfp, 1, 1, rs, path)); // ... ist aber unerreichbar
    CHECK(sim::roadPath(w, defs, {2, 1}, kfp, w.buildings[ok].origin, wfp, 1, 1, rs, path));
    // Ausserhalb des Markthausradius, damit wirklich nur das Kontor in Frage kommt.
    CHECK(sim::footprintDistance({20, 3}, defs[kMarkthaus].footprint, w.buildings[stuck].origin, wfp) > defs[kMarkthaus].radius);

    w.city(1, 1).stock[gWood] = 0;
    for (int t = 0; t < 600; ++t) sim::step(w, sd, sim::kNoCommands);

    // Bis Devlog 044 waehlte der Kontor-Karren jeden Neuversuch denselben unerreichbaren Betrieb und blieb
    // stehen — ein einziger Betrieb legte die ganze Abholung des Hubs still. Jetzt nimmt er den naechstbesten.
    CHECK(w.city(1, 1).stock[gWood] > 0);
    CHECK(w.buildings[stuck].outStock == defs[kWoodcutter].buffer); // der unerreichbare bleibt voll
}

TEST_CASE("markthaus: jeder AiGoal-Wert ueberlebt den spielstand — auch der neue Expand") {
    // Die Id-Tabelle in data/save.cpp ist ueber kAiGoalCount dimensioniert, aber von Hand gefuellt: ein neuer
    // Enum-Wert ohne Eintrag waere ein nullptr im Array und faellt erst beim Speichern auf. Der Test geht
    // deshalb ueber *alle* Werte, nicht nur ueber den neuen.
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::SaveDefs saveDefs = defs.saveDefs();
    for (int g = 0; g < sim::kAiGoalCount; ++g) {
        sim::World w = makeFlatWorld(20, 12);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.aiState(2).goal = static_cast<sim::AiGoal>(g);
        w.aiState(2).goalDef = 1;
        sim::World r;
        data::SaveMeta meta;
        const nlohmann::json doc = data::worldToJson(w, saveDefs, {});
        REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
        CHECK(static_cast<int>(r.aiState(2).goal) == g);
        CHECK(std::string(sim::aiGoalName(static_cast<sim::AiGoal>(g))) != "?"); // und einen Namen hat er auch
    }
}

TEST_CASE("kette: die muehle steht am hof und erreicht ihn per strasse — ohne chainRadii bleibt alles wie m20") {
    // makeAiWorld: KI-Kontor {22,14} (Footprint 22..24/14..16); Radius 10 statt der gestutzten 3, damit das Fenster
    // Platz fuer eine Wahl hat. Insel 1 ist x < 30, das Baugebiet des Menschen endet bei 13/13.
    auto defs = makeAiDefs();
    defs[kKontor].radius = 10;
    const auto pop = makeTestPop();
    const IVec2 farm{27, 5};
    auto world = [&] {
        sim::World w = makeAiWorld(defs, pop);
        w.city(1, 2).stock[gWood] = 2000;
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kFarm, farm, 1, 2) != 0);          // Hof oben rechts, weit vom Kontor
        for (i32 y = 7; y <= 14; ++y) REQUIRE(sim::placeRoad(w, {27, y}, 2));   // Stich vom Hof nach unten ...
        for (i32 x = 25; x <= 26; ++x) REQUIRE(sim::placeRoad(w, {x, 14}, 2));  // ... und ans Kontor (25/14 liegt neben 24/14)
        return w;
    };
    auto run = [&](const sim::AiDef& ai) {
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world();
        sim::resetSimStats();
        for (int t = 0; t < 200; ++t) sim::step(w, sd, sim::kNoCommands);
        return w;
    };

    const sim::AiDef on = makeChainAi({5});
    sim::World w = run(on);
    const sim::Building* mill = ownBuilding(w, kMill);
    REQUIRE(mill != nullptr);
    CHECK(sim::footprintDistance(mill->origin, {2, 2}, farm, {2, 2}) <= 5); // im engen Kettenfenster ...
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    std::vector<IVec2> path;
    CHECK(sim::roadPath(w, defs, mill->origin, {2, 2}, farm, {2, 2}, 1, 2, rs, path)); // ... und der Karren kommt hin
    CHECK(sim::simStats().ai[1].chainSearches >= 1);
    CHECK(sim::simStats().ai[1].chainHits == 1);
    CHECK(sim::simStats().ai[1].chainDirect == 1);
    CHECK(sim::worldHash(run(on)) == sim::worldHash(w)); // deterministisch

    // Gegenprobe: ohne Kettenradien laeuft die Platzwahl von M20 — keine Partnersuche, kein Kettenfenster.
    const sim::AiDef off = makeChainAi({});
    sim::World plain = run(off);
    REQUIRE(ownBuilding(plain, kMill) != nullptr);
    CHECK(sim::simStats().ai[1].chainSearches == 0);
    CHECK(sim::simStats().ai[1].chainHits == 0);
    CHECK(sim::simStats().ai[1].chainDirect == 0);
}

TEST_CASE("kette: partnerwahl — die zweite muehle geht zum hof ohne muehle") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 10;
    const auto pop = makeTestPop();
    const IVec2 farmA{12, 12}, millA{15, 12}, farmB{28, 28};
    sim::World w = makeFlatWorld(80, 40); // Insel 1 ist x < 40
    sim::initEconomy(w, pop);
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(2).money = 100000;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {20, 20}, 1, 2) != 0); // Footprint 20..22/20..22, Fenster 10..32
    w.city(1, 2).stock[gWood] = 2000;
    REQUIRE(sim::placeBuilding(w, defs, kFarm, farmA, 1, 2) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kMill, millA, 1, 2) != 0); // Hof A hat seine Muehle (Abstand 1)
    REQUIRE(sim::placeBuilding(w, defs, kFarm, farmB, 1, 2) != 0); // Hof B: 11 von Muehle A entfernt, also ohne
    CHECK(sim::footprintDistance(farmB, {2, 2}, millA, {2, 2}) > defs[kMill].fetchRadius);
    for (i32 x = 12; x <= 19; ++x) REQUIRE(sim::placeRoad(w, {x, 14}, 2)); // A und Muehle A ...
    for (i32 y = 15; y <= 20; ++y) REQUIRE(sim::placeRoad(w, {19, y}, 2)); // ... ans Kontor (19/20 neben 20/20)
    for (i32 y = 22; y <= 28; ++y) REQUIRE(sim::placeRoad(w, {27, y}, 2)); // B (27/28 neben 28/28) ...
    for (i32 x = 23; x <= 26; ++x) REQUIRE(sim::placeRoad(w, {x, 22}, 2)); // ... ans Kontor (23/22 neben 22/22)

    const sim::AiDef ai = makeChainAi({5, 10}, 2, kMill, 2); // Ziel 2 Muehlen, eine steht
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    for (int t = 0; t < 200; ++t) sim::step(w, sd, sim::kNoCommands);
    const sim::Building* mill = ownBuilding(w, kMill, millA);
    REQUIRE(mill != nullptr);
    const i32 toB = sim::footprintDistance(mill->origin, {2, 2}, farmB, {2, 2});
    const i32 toA = sim::footprintDistance(mill->origin, {2, 2}, farmA, {2, 2});
    CHECK(toB <= 5);  // im engen Fenster um B
    CHECK(toB < toA); // und nicht bei A, obwohl A der aeltere Hof ist
}

TEST_CASE("kette: transportweg schlaegt kontornaehe — hinter dem hub gibt es keinen strassenweg") {
    // Topologie aus "markthaus: verarbeiter faellt aufs lager zurueck": Netz A am Kontor, Netz B am Markthaus, verbunden
    // nur ueber das Markthaus. Der Hof haengt an Netz B. Zwei Taschen im Gebirge sind die einzigen Bauplaetze:
    // P1 an Netz A, 3 vom Kontor, ohne Strassenweg zum Hof; P2 an Netz B, 11 vom Kontor, 12 Strassentiles zum Hof.
    // Beide liegen im fetchRadius (10) des Hofs — die Luftlinie sieht keinen Unterschied, der Karren schon.
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const IVec2 farm{8, 13}, p1{8, 5}, p2{16, 13};
    auto world = [&] {
        sim::World w = makeFlatWorld(60, 20);
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        for (i32 x = 0; x < 60; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 1}, 1, 2) != 0); // Footprint 2..4/1..3, Radius 12
        w.city(1, 2).stock[gWood] = 2000;
        for (i32 x = 5; x <= 12; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, 2));   // Netz A am Kontor
        REQUIRE(sim::placeRoad(w, {8, 4}, 2));                                  // Stich zu P1
        REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {13, 3}, 1, 2) != 0);   // Footprint 13..14/3..4
        for (i32 x = 15; x <= 18; ++x) REQUIRE(sim::placeRoad(w, {x, 4}, 2));   // Netz B am Markthaus ...
        for (i32 y = 5; y <= 15; ++y) REQUIRE(sim::placeRoad(w, {18, y}, 2));   // ... aussen herum nach unten ...
        for (i32 x = 8; x <= 17; ++x) REQUIRE(sim::placeRoad(w, {x, 15}, 2));   // ... und unter den Hof
        REQUIRE(sim::placeBuilding(w, defs, kFarm, farm, 1, 2) != 0);           // Footprint 8..9/13..14, Strasse 8/15
        // Alles andere Gebirge: nur die beiden Taschen bleiben bebaubar
        for (i32 y = 1; y < 20; ++y)
            for (i32 x = 0; x < 30; ++x) {
                const bool pocket = (x >= p1.x && x < p1.x + 2 && y >= p1.y && y < p1.y + 2) || (x >= p2.x && x < p2.x + 2 && y >= p2.y && y < p2.y + 2);
                if (!pocket && !sim::isRoadAt(w, x, y) && !w.buildingAt(x, y)) w.at(x, y).terrain = sim::Terrain::Mountain;
            }
        // Der Aufbau ist der behauptete: P1 ohne, P2 mit Strassenweg zum Hof, beide in seinem fetchRadius.
        sim::RoadScratch rs;
        sim::roadReach(w, defs, rs);
        std::vector<IVec2> path;
        CHECK_FALSE(sim::roadPath(w, defs, p1, {2, 2}, farm, {2, 2}, 1, 2, rs, path));
        CHECK(sim::roadPath(w, defs, p2, {2, 2}, farm, {2, 2}, 1, 2, rs, path));
        CHECK(sim::footprintDistance(p1, {2, 2}, farm, {2, 2}) <= defs[kMill].fetchRadius);
        CHECK(sim::footprintDistance(p2, {2, 2}, farm, {2, 2}) <= defs[kMill].fetchRadius);
        CHECK(sim::canPlace(w, defs, kMill, p1, 2, rs.hubActive) == sim::PlaceError::None);
        CHECK(sim::canPlace(w, defs, kMill, p2, 2, rs.hubActive) == sim::PlaceError::None);
        return w;
    };
    auto run = [&](const sim::AiDef& ai) {
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = world();
        sim::resetSimStats();
        for (int t = 0; t < 200; ++t) sim::step(w, sd, sim::kNoCommands);
        return w;
    };
    // Mit Kettenradius: der Transportweg entscheidet — P2, obwohl P1 am Kontor liegt.
    sim::World on = run(makeChainAi({10}, 4));
    const sim::Building* mill = ownBuilding(on, kMill);
    REQUIRE(mill != nullptr);
    CHECK(mill->origin == p2);
    CHECK(sim::simStats().ai[1].chainDirect == 1);
    // Gegenprobe ohne Kettenradius: gleich langer Weg (0 neue Tiles), Tiebreak Kontornaehe — P1.
    sim::World off = run(makeChainAi({}, 4));
    const sim::Building* plain = ownBuilding(off, kMill);
    REQUIRE(plain != nullptr);
    CHECK(plain->origin == p1);
}

TEST_CASE("kette: die arbeitsgrenze gilt auch mit kettenfenstern") {
    // Wie "m14: abgebrochen wird nach arbeitseinheiten": maxPlaceTries 1 muss auch dann beissen, wenn Kettenfenster
    // dazukommen — das Budget wird auf alle Fenster verteilt, nie je Fenster neu gewaehrt.
    auto defs = makeAiDefs();
    defs[kKontor].radius = 10;
    const auto pop = makeTestPop();
    sim::World w = makeAiWorld(defs, pop);
    w.city(1, 2).stock[gWood] = 2000;
    w.player(2).money = 100000;
    REQUIRE(sim::placeBuilding(w, defs, kFarm, {27, 5}, 1, 2) != 0);
    for (i32 y = 7; y <= 14; ++y) REQUIRE(sim::placeRoad(w, {27, y}, 2));
    for (i32 x = 25; x <= 26; ++x) REQUIRE(sim::placeRoad(w, {x, 14}, 2));
    for (int t = 0; t < 5; ++t) sim::step(w, sim::SimDefs{defs, &pop}, sim::kNoCommands); // Status der Gebaeude steht

    sim::AiDef wide = makeChainAi({5, 10}, 4);
    sim::SimDefs sdWide{defs, &pop};
    sdWide.ai = &wide;
    sim::resetSimStats();
    std::vector<sim::Command> many;
    sim::aiCommands(w, sdWide, 2, w.aiState(2), many);
    const u64 wideTiles = sim::simStats().layoutTiles;
    CHECK(!many.empty());
    CHECK(sim::simStats().ai[1].chainSearches == 1); // die Partnersuche lief, die Kettenfenster waren im Spiel

    sim::AiDef narrow = makeChainAi({5, 10}, 4);
    for (sim::AiEconomyDef& e : narrow.economy) e.maxPlaceTries = 1;
    sim::SimDefs sdNarrow{defs, &pop};
    sdNarrow.ai = &narrow;
    sim::resetSimStats();
    std::vector<sim::Command> few;
    sim::aiCommands(w, sdNarrow, 2, w.aiState(2), few);
    CHECK(sim::simStats().layoutTiles < wideTiles); // ob mit einem Tile je Fenster ein Platz gefunden wird, ist Glueck — die Arbeit nicht
    CHECK(sim::simStats().layoutTiles <= 3 * 4 * 2); // je Fenster (2 Ketten + 1 Hub) hoechstens ein Tile je Kandidatenaufruf (spotSamples*2)
}

TEST_CASE("kette: abnahme — die schwere ki stellt ihre verarbeiter dichter an die produzenten als die leichte (160er-karte, 40 min)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    struct Chains { int processors = 0, direct = 0; i64 distSum = 0; };
    // Je Verarbeiter der KI auf der Heimatinsel: Abstand zum naechsten eigenen Produzenten seines Inputs, und ob der
    // Karren ihn direkt erreicht (fetchRadius + Strassenweg) — dieselbe Frage wie `sim_headless` unter "Ketten:".
    auto measure = [&](sim::AiProfile p, u64 seed, Chains& c) {
        sim::MapGenConfig map = defs.mapgen();
        map.seed = seed;
        sim::World w;
        sim::generateWorld(w, map);
        sim::initEconomy(w, defs.population());
        sim::MatchSetup m = sim::defaultMatch(sd, true);
        m.opponents[0].profile = p;
        REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
        // 40 statt 30 Minuten seit Devlog 065: mit 20 Startholz braucht die leichte KI gut zehn Minuten laenger fuer ihre Ketten
        for (u64 t = 0; t < 40 * sim::kTicksPerMinute; ++t) sim::step(w, sd, sim::kNoCommands);
        const sim::BuildingDefs bd = sd.buildings;
        const u8 home = sim::homeIslandOf(w, 2);
        sim::RoadScratch rs;
        sim::roadReach(w, bd, rs);
        std::vector<IVec2> path;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (!b.alive || b.owner != 2 || b.island != home || !bd[b.def].production.processor()) continue;
            // Devlog 097: not those that stand on ground kept for them, by the river or the mine and not by their producer
            const std::string& id = defs.buildings()[b.def].id;
            if (id == "paper_mill" || id == "dye_works" || id == "kite_maker" || id == "cigar_maker" || id == "smelter" || id == "toolsmith") continue;
            const IVec2 bfp = sim::footprintOf(bd, b);
            i32 best = -1;
            bool direct = false;
            for (usize j = 1; j < w.buildings.size(); ++j) {
                const sim::Building& q = w.buildings[j];
                if (!q.alive || q.owner != 2 || q.island != home || !bd[q.def].production.active()) continue;
                if (bd[q.def].production.outputGood != bd[b.def].production.inputs[0].first) continue;
                const IVec2 qfp = sim::footprintOf(bd, q);
                const i32 dist = sim::footprintDistance(b.origin, bfp, q.origin, qfp);
                if (best < 0 || dist < best) best = dist;
                if (!direct && dist <= bd[b.def].fetchRadius && sim::roadPath(w, bd, b.origin, bfp, q.origin, qfp, home, 2, rs, path)) direct = true;
            }
            if (best < 0) continue; // ohne Produzenten auf der Insel (needsInputOnIsland verhindert das)
            ++c.processors;
            c.distSum += best;
            c.direct += direct;
        }
    };
    // Several maps since devlog 071: a single game has three to six processors, one of them built elsewhere decides it. Over
    // 96 seeds the distance is 5.7 (easy) against 4.3 tiles (hard), with and without paved roads.
    Chains easy, hard;
    for (u64 k = 0; k < 6; ++k) {
        measure({1, 1, 1}, defs.mapgen().seed + k * 7919, easy);
        measure({3, 3, 3}, defs.mapgen().seed + k * 7919, hard);
    }
    REQUIRE(easy.processors >= 3 * 6); // Devlog 065: Muehle/Baeckerei/Weberei je eine, mehr erst ab 16 Haeusern (perHouses)
    REQUIRE(hard.processors >= 4 * 6);
    // Gemessen (2026-09-05, ohne Demo-Siedlung): leicht 5 von 7 direkt, schwer 6 von 9 — die leichte KI baut kompakt und
    // ohne See, ihre Quote ist Glueck der kleinen Siedlung. Was die Stufe verspricht, ist der **Abstand**: schwer steht
    // dichter (3,3 gegen 5,1 Tiles in der Demo-Partie), und mindestens zwei Drittel ihrer Verarbeiter holen direkt.
    // Devlog 086: up to four mills and bakeries, built only once there are settlers and the land is fuller. Before 20 of 28
    // fetched directly (71 %), now 22 of 34 (65 %) at the same distance (4.9 tiles); the promise is the distance below.
    // Devlog 097: the hard AI has nine processors per game by now instead of six (a weaver more per dye works, bakeries and
    // smokehouses earlier), the later ones find the ring around their producer taken: 27 of 54 fetch directly (50 %) at 6.4
    // tiles, easy 31 of 66 at 7.5. At least half; the promise is still the distance below.
    CHECK(hard.direct * 2 >= hard.processors);
    CHECK(hard.distSum * easy.processors < easy.distSum * hard.processors);
    MESSAGE("kette: leicht " << easy.direct << "/" << easy.processors << " direkt, Abstand " << easy.distSum << "/" << easy.processors
                             << "; schwer " << hard.direct << "/" << hard.processors << " direkt, Abstand " << hard.distSum << "/" << hard.processors);
}

TEST_CASE("felder: ein hof bekommt seinen kranz in einer runde, nicht in zwoelf") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    // Vor Devlog 041 setzte die Phase genau **ein** Feld je Hof und Runde — zwoelf Tiles brauchten zwoelf Runden.
    for (const u8 perRound : {u8{2}, u8{6}, u8{12}}) {
        const sim::AiDef aiDef = makeFieldAi(perRound, 100);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &aiDef;
        sim::World w = makeAiWorld(defs, pop);
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kFarm, {22, 8}, 1, 2) != 0);
        sim::AiState st;
        CHECK(countDef(aiRound(w, sd, st), kField) == perRound); // genau das Rundenbudget, nicht eins
    }
}

TEST_CASE("felder: gestoppt wird bei fieldTarget, nicht erst bei voll") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    // fieldTarget 50 bei tiles 12 heisst sechs Felder (efficiencyFromTiles: 6*100/12 == 50), 100 heisst zwoelf.
    for (const auto& [target, want] : {std::pair<u8, int>{50, 6}, std::pair<u8, int>{100, 12}}) {
        const sim::AiDef aiDef = makeFieldAi(64, target);
        sim::SimDefs sd{defs, &pop};
        sd.ai = &aiDef;
        sim::World w = makeAiWorld(defs, pop);
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kFarm, {22, 8}, 1, 2) != 0);
        sim::AiState st;
        CHECK(countDef(aiRound(w, sd, st), kField) == want);
    }
}

TEST_CASE("felder: das feldbudget ist getrennt von maxCommands") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    sim::AiDef aiDef = makeFieldAi(12, 100);
    for (sim::AiEconomyDef& e : aiDef.economy) e.maxCommands = 1; // Platz fuer genau einen Wachstums-Command
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World w = makeAiWorld(defs, pop);
    w.player(2).money = 100000;
    REQUIRE(sim::placeBuilding(w, defs, kFarm, {22, 8}, 1, 2) != 0);
    sim::AiState st;
    const std::vector<sim::Command> cmds = aiRound(w, sd, st);
    CHECK(countDef(cmds, kField) == 12); // die Felder kommen trotz maxCommands 1 vollstaendig
    // Gegenprobe: ohne Feldbudget bleibt genau das uebrig, was maxCommands hergibt
    for (sim::AiEconomyDef& e : aiDef.economy) e.fieldsPerRound = 0;
    sim::AiState st0;
    const std::vector<sim::Command> none = aiRound(w, sd, st0);
    CHECK(countDef(none, kField) == 0);
    CHECK(none.size() <= 1);
}

TEST_CASE("felder: der hof bringt seine felder gleich mit") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeFieldAi(12, 100);
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World w = makeAiWorld(defs, pop);
    w.player(2).money = 100000;
    // Kein Hof in der Welt: die KI baut ihn in dieser Runde — und haengt ihm die Felder gleich an, statt ihn
    // eine Runde lang bei 0 % stehen zu lassen, wo ihn die Abrissphase als nutzlos sieht.
    sim::AiState st;
    const std::vector<sim::Command> cmds = aiRound(w, sd, st);
    REQUIRE(countDef(cmds, kFarm) == 1);
    CHECK(countDef(cmds, kField) > 0);
    // Reihenfolge: erst der Hof, dann seine Felder — sonst lehnt canPlace sie mit NoResourceOwner ab.
    usize farmAt = 0, firstField = cmds.size();
    for (usize i = 0; i < cmds.size(); ++i)
        if (const auto* p = std::get_if<sim::PlaceBuilding>(&cmds[i]); p) {
            if (p->def == kFarm) farmAt = i;
            if (p->def == kField && firstField == cmds.size()) firstField = i;
        }
    CHECK(farmAt < firstField);
    // ... und die Welt nimmt genau das an: nach dem Tick steht der Hof nicht bei 0 %.
    sim::step(w, sd, sim::kNoCommands);
    int farms = 0;
    for (usize i = 1; i < w.buildings.size(); ++i)
        if (w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].def == kFarm) {
            ++farms;
            CHECK(w.buildings[i].efficiency > 0);
        }
    CHECK(farms == 1);
}

TEST_CASE("felder: der strassenkragen des hofs bleibt frei") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeFieldAi(12, 100);
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    sim::World w = makeAiWorld(defs, pop);
    w.player(2).money = 100000;
    const IVec2 origin{22, 8};
    REQUIRE(sim::placeBuilding(w, defs, kFarm, origin, 1, 2) != 0);
    sim::AiState st;
    int fields = 0;
    for (const sim::Command& c : aiRound(w, sd, st))
        if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && p->def == kField) {
            ++fields;
            // Kragen = die acht Tiles, die den Footprint **4-adjazent** beruehren: Abstand 1 und genau eine Achse
            // im Footprint. Ueber sie kommen Strasse und Karrenweg an den Hof — ein geschlossener Ring mauert ihn
            // ein (gemessen: die schwere KI verlor damit vier von neun direkten Karrenwegen zu ihren Produzenten).
            const bool inX = p->origin.x >= origin.x && p->origin.x < origin.x + 2;
            const bool inY = p->origin.y >= origin.y && p->origin.y < origin.y + 2;
            const bool touching = sim::footprintDistance(p->origin, {1, 1}, origin, {2, 2}) == 1;
            const bool inCollar = touching && inX != inY;
            CHECK_FALSE(inCollar);
        }
    CHECK(fields == 12); // trotz Kragen voll: die vier Ecken von Ring 1 und acht Tiles aus Ring 2
}

TEST_CASE("felder: die feldphase verbraucht keinen zufall") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeFieldAi(12, 100);
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    // Zwei Welten mit demselben Hof, einmal nackt und einmal schon voll bestueckt: in beiden baut die
    // Wachstumsphase dasselbe, nur die Feldphase hat Arbeit. Der Feldbau laeuft ohne findSpot und darf den
    // Zufallsstrom deshalb nicht anfassen — sonst haengt die Bauplatzwahl aller anderen Phasen daran, wie viele
    // Hoefe gerade Felder brauchen, und jede Balancing-Messung wird unvergleichbar.
    auto rngAfterRound = [&](bool prefilled) {
        sim::World w = makeAiWorld(defs, pop);
        w.player(2).money = 100000;
        const IVec2 origin{22, 8};
        REQUIRE(sim::placeBuilding(w, defs, kFarm, origin, 1, 2) != 0);
        if (prefilled) // die zwoelf Tiles von Ring 1 von Hand: der Hof steht damit schon auf 100 %
            for (i32 y = origin.y - 1; y <= origin.y + 2; ++y)
                for (i32 x = origin.x - 1; x <= origin.x + 2; ++x)
                    if (x < origin.x || x > origin.x + 1 || y < origin.y || y > origin.y + 1)
                        REQUIRE(sim::placeBuilding(w, defs, kField, {x, y}, 1, 2) != 0);
        sim::AiState st;
        std::vector<sim::Command> out;
        st = sim::aiCommands(w, sd, 2, st, out);
        CHECK(countDef(out, kField) == (prefilled ? 0 : 12));
        return st.rng.state;
    };
    CHECK(rngAfterRound(false) == rngAfterRound(true));
}

TEST_CASE("felder: fieldRoom setzt den hof dorthin, wo seine felder passen") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    // Ein Kessel im Baugebiet: um {18,8} herum ist ab Abstand 2 alles Berg, dort waeren nie zwoelf Felder
    // moeglich. Ohne fieldRoom entscheidet allein der kuerzeste Weg, mit fieldRoom die Feldflaeche.
    const IVec2 hollow{18, 8};
    auto world = [&] {
        sim::World w = makeAiWorld(defs, pop);
        w.player(2).money = 100000;
        for (i32 y = 4; y <= 13; ++y)
            for (i32 x = 14; x <= 23; ++x)
                if (sim::footprintDistance({x, y}, {1, 1}, hollow, {2, 2}) == 2) w.at(x, y).terrain = sim::Terrain::Mountain;
        return w;
    };
    auto farmOf = [&](const sim::AiDef& a) {
        sim::SimDefs sd{defs, &pop};
        sd.ai = &a;
        const sim::World w = world();
        sim::AiState st;
        std::vector<sim::Command> out;
        st = sim::aiCommands(w, sd, 2, st, out);
        IVec2 at{-1, -1};
        for (const sim::Command& c : out)
            if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && p->def == kFarm) at = p->origin;
        return at;
    };
    const IVec2 roomy = farmOf(makeFieldAi(12, 100, true));
    REQUIRE(roomy.x >= 0);
    CHECK(roomy != hollow); // im Kessel kaeme der Hof nie ueber ein Viertel Ausstoss
}


// ---------------------------------------------------------------------------------------------------------------
// Devlog 065: Steinmetz nur mit Berg in Reichweite, Ausbau von Kontor und Markthaus
// ---------------------------------------------------------------------------------------------------------------

TEST_CASE("ausbau: ki-regel needsResourceOnIsland — steinmetz nur mit berg in reichweite des eigenen gebiets (Devlog 065)") {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    sim::BuildingDef mason;
    mason.id = "stonemason";
    mason.footprint = {2, 2};
    mason.terrainMask = sim::terrainBit(sim::Terrain::Grass);
    mason.resource.terrainMask = sim::terrainBit(sim::Terrain::Mountain);
    mason.resource.radius = 3;
    mason.resource.tiles = 6;
    mason.production.outputGood = 2;
    mason.production.outputAmount = 1;
    mason.production.cycleTicks = 207;
    defs.push_back(mason);
    const u16 masonDef = static_cast<u16>(defs.size() - 1);
    sim::World w = makeFlatWorld(60, 20);
    w.player(1).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, kP1) != 0);
    sim::AiRule r;
    r.def = masonDef;
    r.atLeast = 1;
    r.needsResourceOnIsland = true;
    const sim::AiProfile prof{};
    CHECK_FALSE(sim::ruleApplies(w, defs, r, 1, kP1, true, prof)); // kein Berg
    // Berg auf der Insel, aber ausserhalb von Baugebiet (12) + Ressourcenradius (3) des Kontors
    w.at(25, 10).terrain = sim::Terrain::Mountain;
    CHECK_FALSE(sim::ruleApplies(w, defs, r, 1, kP1, true, prof));
    // Berg in Reichweite
    w.at(17, 4).terrain = sim::Terrain::Mountain;
    CHECK(sim::ruleApplies(w, defs, r, 1, kP1, true, prof));
    // Ohne die Bedingung gilt die Regel immer (altes Verhalten)
    w.at(17, 4).terrain = sim::Terrain::Grass;
    r.needsResourceOnIsland = false;
    CHECK(sim::ruleApplies(w, defs, r, 1, kP1, true, prof));
}

TEST_CASE("ausbau: abnahme — die ki baut kontor und markthaus aus und setzt einen steinmetz (160er-karte, 75 min, Devlog 065)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), kDemoScenario, true, 75 * sim::kTicksPerMinute, 0); // Devlog 085: the bricks go to the tool chain first (was 45)
    const sim::World& w = r.world;
    const sim::BuildingDefs bd = defs.buildingDefs();
    const u8 ai = 2;
    REQUIRE(w.player(ai).kind == sim::PlayerKind::Ai);
    int kontorLevel = -1, markthausUp = 0, masons = 0, masonIdle = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.owner != ai || b.def >= bd.size()) continue;
        const sim::BuildingDef& d = bd[b.def];
        if (d.kontor && b.island == sim::homeIslandOf(w, ai)) kontorLevel = b.level;
        if (d.id == "markthaus" && b.level > 0) ++markthausUp;
        if (d.id == "stonemason") {
            ++masons;
            if (b.efficiency == 0) ++masonIdle;
        }
        // Karren passen zur Stufe — der Ausbau hat sie angelegt, keiner fehlt, keiner zu viel
        if (d.hub && !d.upgrades.empty()) {
            int carts = 0;
            for (const sim::Cart& c : w.carts) carts += c.home == i ? 1 : 0;
            CHECK(carts == sim::cartsAt(d, b.level));
        }
    }
    MESSAGE("ausbau: Kontor-Stufe " << kontorLevel << ", ausgebaute Markthaeuser " << markthausUp << ", Steinmetze " << masons);
    CHECK(kontorLevel >= 1);
    CHECK(markthausUp >= 1);
    CHECK(masons >= 1);
    CHECK(masonIdle == 0);
}
