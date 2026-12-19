// Sim-Tests: test_threads (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("m15: der sim-thread aendert den lauf nicht (mehrfach, mit jitter)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    constexpr u64 kTicks = 1200;

    // Referenz: alles inline im Aufrufer-Thread (--sync-sim).
    const RunnerRun ref = runViaRunner(defs, sc, false, 0, kTicks);
    CHECK(ref.tick == kTicks);

    // Derselbe Lauf auf dem Sim-Thread, fuenfmal. Mehrfach ist Pflicht: ein Race kann zweimal
    // hintereinander gleich ausgehen (THREADING.md §9, Punkt 2).
    for (int i = 0; i < 5; ++i) {
        const RunnerRun t = runViaRunner(defs, sc, true, 0, kTicks);
        CHECK(t.hash == ref.hash);
        CHECK(t.tick == ref.tick);
    }

    // Mit Jitter-Injektion: kuenstliche, variable Verzoegerungen im Sim-Thread (eigener Zufallsstrom,
    // nie core/rng.h). Der Hash darf sich davon nicht bewegen.
    for (int i = 0; i < 3; ++i) CHECK(runViaRunner(defs, sc, true, 300, kTicks).hash == ref.hash);
}

TEST_CASE("m15: gegentest — derselbe command einen tick spaeter ergibt einen anderen hash") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    const int road = defs.buildingIndex("road");
    REQUIRE(road >= 0);
    // Irgendein wirksamer Eingriff auf der Startinsel — er muss nur den Weltzustand beruehren.
    const sim::Command cmds[3] = {sim::PlaceBuilding{static_cast<u16>(road), {66, 36}},
                                  sim::PlaceBuilding{static_cast<u16>(road), {66, 37}},
                                  sim::SetTax{1, 0, 40}};
    constexpr u64 kTicks = 900;
    // The commands come at tick 600 (until Devlog 089: 300). The tax only shows where people live, and since 089 a house fills
    // from its first good on: at tick 300 the runner's houses were still empty, and both runs ended alike.

    const RunnerRun early = runViaRunner(defs, sc, true, 0, kTicks, 600, cmds);
    const RunnerRun late = runViaRunner(defs, sc, true, 0, kTicks, 601, cmds);
    CHECK(early.tick == late.tick);
    // Ohne diesen Fall beweist der Test darueber nichts: er zeigt nur, dass die Zuordnung
    // Command -> Tick ueberhaupt sichtbar ist. Waere sie es nicht, koennte ein Thread sie unbemerkt
    // verschieben, ohne dass ein Hash-Vergleich anschlaegt.
    CHECK(early.hash != late.hash);
    // Und beide sind fuer sich reproduzierbar, auch unter Jitter.
    CHECK(runViaRunner(defs, sc, true, 200, kTicks, 600, cmds).hash == early.hash);
}

TEST_CASE("m15: der host tickt wie die alte hand-gefuehrte schleife (zeitleiste sim-seitig)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    constexpr u64 kTicks = 900;

    // Vor M15 rief Game::tick timelineCommands selbst und haengte die Commands an die Liste. Genau das
    // wird hier von Hand nachgebaut — kommt derselbe Hash heraus, war der Umzug in den SimHost
    // verhaltensgleich, und `neuland --demo --skip N` bleibt bitgleich zu `sim_headless`.
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    const int kontor = defs.buildingIndex("kontor"), pier = defs.buildingIndex("pier");
    // M20/M21: dieselbe Startsequenz wie der Host (Doerfer, Mensch, Gegner) — der Vergleich gilt der Tick-Schleife, nicht dem Aufbau
    REQUIRE(sim::setupMatch(w, defs.simDefs(), sim::defaultMatch(defs.simDefs(), true, defs.mapgen()), static_cast<u16>(kontor), static_cast<u16>(pier)) > 0);
    std::vector<sim::Command> cmds = sim::buildSettlement(w, defs.buildingDefs(), sc);
    for (u64 i = 0; i < kTicks; ++i) {
        sim::timelineCommands(w, defs.simDefs(), sc, w.tick, 1, cmds);
        sim::step(w, defs.simDefs(), std::span<const sim::Command>{cmds}, 1);
        cmds.clear();
    }

    CHECK(runViaRunner(defs, sc, false, 0, kTicks).hash == sim::worldHash(w));
    CHECK(runViaRunner(defs, sc, true, 0, kTicks).hash == sim::worldHash(w));
}

TEST_CASE("m15: ein gehaltenes lease steht still, waehrend die sim weiterlaeuft") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    SimRunner r;
    r.init(&defs, 1, true, true);
    r.setTimeScale(0.f);
    r.start();
    r.requestReset();
    r.runTicks(20);
    r.waitIdle();

    const SnapshotLease held = r.acquire();
    REQUIRE(held.valid());
    const u64 tick = held->world.tick;
    const u64 hash = sim::worldHash(held->world);
    const sim::Tile* tiles = held->world.tiles.data();

    r.runTicks(50);
    r.waitIdle();
    // Das ist der ganze Sinn des Leases: der Leser sieht einen stehenden Zustand, auch waehrend die
    // Sim 50 Ticks weiterlaeuft. Ohne ihn haette der Renderer eine Welt unter sich, die sich bewegt —
    // genau die Stelle, die THREADING.md §10 als riskanteste Leserstelle nennt (carts.cpp).
    CHECK(held->world.tick == tick);
    CHECK(sim::worldHash(held->world) == hash);
    CHECK(held->world.tiles.data() == tiles);

    const SnapshotLease fresh = r.acquire();
    REQUIRE(fresh.valid());
    CHECK(fresh->world.tick == tick + 50);
    CHECK(fresh->world.tiles.data() != tiles); // ein anderer Slot des Rings
    r.stop();
}

TEST_CASE("m15: der puffer-ring recycelt seine slots (kein realloc im tick)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    SimRunner r;
    r.init(&defs, 1, true, false); // inline: der Ring ist derselbe, der Test bleibt ohne Wanduhr
    r.setTimeScale(0.f);
    r.requestReset();
    r.runTicks(30); // aufwaermen: jeder Slot war dran, die Vektoren haben ihre Kapazitaet

    std::vector<const sim::Tile*> seen;
    for (int i = 0; i < 40; ++i) {
        r.runTicks(1);
        const SnapshotLease l = r.acquire();
        REQUIRE(l.valid());
        const sim::Tile* p = l->world.tiles.data();
        if (std::find(seen.begin(), seen.end(), p) == seen.end()) seen.push_back(p);
    }
    // Die M13-Zusage "publish alloziert nicht", neu formuliert fuer den Ring: es rotieren genau die
    // Slots des Pools, es kommt kein neuer Puffer dazu.
    CHECK(seen.size() <= 3);
    CHECK(seen.size() >= 2); // und es rotiert wirklich, statt immer denselben zu ueberschreiben
}

TEST_CASE("m15: journal-replay faehrt eine gespielte sitzung nach") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    const int road = defs.buildingIndex("road");
    REQUIRE(road >= 0);
    const sim::Command cmds[2] = {sim::PlaceBuilding{static_cast<u16>(road), {66, 36}}, sim::SetTax{1, 0, 40}};

    SimRunner r;
    r.init(&defs, 1, true, true);
    r.setTimeScale(0.f);
    r.start();
    r.requestReset();
    r.requestScenario(sc, true, true);
    r.runTicks(200);
    r.post(cmds);
    r.runTicks(300);
    r.waitIdle();

    u64 live = 0, replay = 0, tick = 0;
    REQUIRE(r.verifyReplay(live, replay, tick));
    CHECK(tick == 500);
    CHECK(live == replay); // dieselben Commands zu denselben Ticks ergeben dieselbe Welt
    CHECK(r.stats().journalCommands == 2);
    r.stop();

    // Gegentest: derselbe Ursprung ohne die Commands muss einen **anderen** Hash liefern. Sonst waere
    // das Journal wirkungslos und der Vergleich darueber nichtssagend.
    CHECK(runViaRunner(defs, sc, true, 0, 500).hash != live);
}

TEST_CASE("m15: laden ist eine anfrage und landet an einer tick-grenze") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_m15.sav";

    SimRunner r;
    r.init(&defs, 1, true, true);
    r.setTimeScale(0.f);
    r.start();
    r.requestReset();
    r.requestScenario(sc, true, true);
    r.runTicks(400);
    r.waitIdle();

    u64 savedTick = 0, savedHash = 0;
    {
        const SnapshotLease l = r.acquire();
        REQUIRE(l.valid());
        savedTick = l->world.tick;
        savedHash = sim::worldHash(l->world);
        data::SaveMeta m;
        m.demoActive = true;
        REQUIRE(r.save(path, m, *l)); // geschrieben wird aus dem Snapshot, nebenlaeufig zum Sim-Thread
    }

    r.runTicks(200); // weiterlaufen lassen, damit das Laden wirklich etwas zurueckdreht
    r.waitIdle();
    {
        const SnapshotLease l = r.acquire();
        CHECK(l->world.tick == savedTick + 200);
    }

    r.requestLoad(path, sc);
    r.waitIdle();
    SimRunner::LoadResult res;
    REQUIRE(r.pollLoadResult(res));
    CHECK(res.error == data::LoadError::None);
    {
        const SnapshotLease l = r.acquire();
        REQUIRE(l.valid());
        CHECK(l->world.tick == savedTick);
        CHECK(sim::worldHash(l->world) == savedHash); // kein zerrissener Zustand
    }

    // Und der geladene Stand laeuft identisch weiter — das Journal beginnt beim Laden neu.
    r.runTicks(200);
    r.waitIdle();
    u64 live = 0, replay = 0, tick = 0;
    REQUIRE(r.verifyReplay(live, replay, tick));
    CHECK(tick == savedTick + 200);
    CHECK(live == replay);
    r.stop();
    std::remove(path.c_str());
}

TEST_CASE("m15: ein weltwechsel verwirft commands, die gegen die alte welt gepostet wurden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    const int road = defs.buildingIndex("road");
    REQUIRE(road >= 0);
    // Dieselben wirksamen Eingriffe wie im Gegentest oben: sie bewegen den Hash nachweislich.
    const sim::Command cmds[3] = {sim::PlaceBuilding{static_cast<u16>(road), {66, 36}},
                                  sim::PlaceBuilding{static_cast<u16>(road), {66, 37}},
                                  sim::SetTax{1, 0, 40}};

    // Pausiert bauen, dann neu starten: die Commands liegen gepostet, aber ungetickt in der Inbox.
    // Sie gehoeren zur alten Welt und duerfen im ersten Tick der neuen nicht auftauchen.
    const auto run = [&](bool threaded, bool postBeforeReset) {
        SimRunner r;
        r.init(&defs, 1, true, threaded);
        r.setTimeScale(0.f);
        r.start();
        r.requestReset();
        r.requestScenario(sc, true, true);
        r.runTicks(300);
        r.waitIdle();
        if (postBeforeReset) r.post(cmds);
        r.requestReset();
        r.requestScenario(sc, true, true);
        r.runTicks(600);
        r.waitIdle();
        u64 h = 0;
        {
            const SnapshotLease l = r.acquire();
            REQUIRE(l.valid());
            h = sim::worldHash(l->world);
        }
        r.stop();
        return h;
    };

    const u64 clean = run(false, false);
    CHECK(run(false, true) == clean); // --sync-sim: submit fuehrt den Reset sofort aus
    CHECK(run(true, false) == clean);
    CHECK(run(true, true) == clean);
}

TEST_CASE("m15: ein geladener stand faehrt mit seiner eigenen zeitleiste weiter, nicht mit der der ladenden sitzung") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    REQUIRE(!sc.timeline.empty());
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_timeline.sav";
    constexpr u64 kSaveAt = 400, kAfter = 2200; // die Demo-Zeitleiste hat Schritte ab Tick 1500

    // Referenz ohne Unterbrechung; zugleich der Stand bei kSaveAt, einmal mit und einmal ohne Szenario gespeichert
    u64 ref = 0;
    {
        SimRunner r;
        r.init(&defs, 1, true, true);
        r.setTimeScale(0.f);
        r.start();
        r.requestReset();
        r.requestScenario(sc, true, true);
        r.runTicks(kSaveAt);
        r.waitIdle();
        {
            const SnapshotLease l = r.acquire();
            REQUIRE(l.valid());
            CHECK(l->scenarioActive); // die Sim-Regel, veroeffentlicht im Snapshot
            data::SaveMeta m;
            m.demoActive = l->scenarioActive;
            m.scenario = sc;
            REQUIRE(r.save(path, m, *l));
            m.scenario.reset(); // wie ein Stand von vor dem Review
            REQUIRE(r.save(path + ".alt", m, *l));
        }
        r.runTicks(kAfter);
        r.waitIdle();
        const SnapshotLease l = r.acquire();
        ref = sim::worldHash(l->world);
        r.stop();
    }

    // Laden in einer Sitzung ohne (bzw. mit anderer) Zeitleiste: mitgeschickt wird ein leeres Szenario
    const auto loadAndRun = [&](const std::string& file, bool& activeOut) {
        SimRunner r;
        r.init(&defs, 1, true, true);
        r.setTimeScale(0.f);
        r.start();
        r.requestLoad(file, sim::Scenario{});
        r.waitIdle();
        SimRunner::LoadResult res;
        REQUIRE(r.pollLoadResult(res));
        REQUIRE(res.error == data::LoadError::None);
        activeOut = res.scenarioActive;
        r.runTicks(kAfter);
        r.waitIdle();
        u64 h = 0;
        {
            const SnapshotLease l = r.acquire();
            h = sim::worldHash(l->world);
        }
        r.stop();
        return h;
    };
    bool active = false;
    CHECK(loadAndRun(path, active) == ref); // der Stand bringt seine Zeitleiste mit
    CHECK(active);
    // Gegenprobe: ohne sie laeuft der Stand anders weiter — der Test oben beweist also etwas
    CHECK(loadAndRun(path + ".alt", active) != ref);
    CHECK(!active);
    std::remove(path.c_str());
    std::remove((path + ".alt").c_str());
}

TEST_CASE("m15: die freilaufende sim-uhr tickt selbst und bleibt reproduzierbar") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));

    SimRunner r;
    r.init(&defs, 1, true, true);
    r.setTimeScale(0.f);
    r.start();
    r.requestReset();
    r.requestScenario(sc, true, true);
    r.runTicks(100);
    r.waitIdle();
    const u64 before = r.acquire()->world.tick;

    // Ab hier taktet der Sim-Thread selbst. Der Test prueft **nicht** eine exakte Tickzahl — die haengt
    // an der Wanduhr und waere flaky —, sondern dass die Uhr laeuft und der Lauf trotzdem reproduzierbar
    // bleibt: das Journal muss ihn Tick fuer Tick nachfahren koennen.
    r.setTimeScale(8.f); // 80 Ticks/s: ~30 Ticks in 400 ms, mit reichlich Luft nach unten
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    r.setTimeScale(0.f);
    r.waitIdle();

    const u64 after = r.acquire()->world.tick;
    CHECK(after > before);      // die Uhr laeuft ohne Zutun des Aufrufers
    CHECK(after < before + 400); // und laeuft nicht davon (Nachhol-Bremse)

    u64 live = 0, replay = 0, tick = 0;
    REQUIRE(r.verifyReplay(live, replay, tick));
    CHECK(tick == after);
    CHECK(live == replay);
    // Pause haelt die Welt wirklich an, statt nur nicht zu veroeffentlichen.
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(r.acquire()->world.tick == after);
    r.stop();
}

TEST_CASE("m16: aiThink ist die komposition der drei bausteine") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const auto ai = makeTestAi();
    const sim::SimDefs sd{defs, &pop, {}, nullptr, &ai};

    sim::World a = makeMultiAiWorld(defs, pop, 3);
    sim::World b = a;

    // Der einthreadige Weg, wie ihn sim::step nimmt.
    std::vector<sim::PlayerCommand> viaThink;
    sim::aiThink(a, sd, viaThink);

    // Derselbe Weg von Hand: erst alle planen, dann alle uebernehmen — das ist es, was die KI-Threads
    // tun. Kaeme dabei etwas anderes heraus, waere M16 nicht bitgleich zu M15.
    std::vector<u8> slots;
    sim::aiSlots(b, sd, slots);
    std::vector<sim::AiPlan> plans(slots.size());
    for (usize i = 0; i < slots.size(); ++i) sim::aiPlanFor(b, sd, slots[i], plans[i]);
    std::vector<sim::PlayerCommand> viaPlans;
    sim::aiApply(b, plans, viaPlans);

    CHECK(sim::worldHash(a) == sim::worldHash(b)); // dieselben Folgezustaende in World::ai
    REQUIRE(viaThink.size() == viaPlans.size());
    for (usize i = 0; i < viaThink.size(); ++i) {
        CHECK(viaThink[i].player == viaPlans[i].player);
        CHECK(viaThink[i].seq == viaPlans[i].seq);
        CHECK(viaThink[i].cmd.index() == viaPlans[i].cmd.index());
    }
    // Und die Liste steht bereits in Lockstep-Ordnung: Sortieren aendert nichts.
    std::vector<sim::PlayerCommand> sorted = viaPlans;
    sim::lockstepSort(sorted);
    for (usize i = 0; i < sorted.size(); ++i) {
        CHECK(sorted[i].player == viaPlans[i].player);
        CHECK(sorted[i].seq == viaPlans[i].seq);
    }
}

TEST_CASE("m16: eine partei liest den ki-zustand der anderen nicht") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const auto ai = makeTestAi();
    const sim::SimDefs sd{defs, &pop, {}, nullptr, &ai};
    sim::World w = makeMultiAiWorld(defs, pop, 3);
    for (u8 p = 2; p <= 4; ++p) w.aiState(p).nextThink = 0; // alle denken jetzt

    sim::AiPlan ref;
    sim::aiPlanFor(w, sd, 2, ref);

    // Die `ai`-Eintraege der anderen Parteien verbiegen. Das ist die Bedingung dafuer, dass alle Slots
    // auf **demselben** Snapshot planen duerfen: vor M16 schrieb aiThink den Folgezustand von Slot 2
    // in die Welt, bevor Slot 3 plante. Waere das je relevant, waeren Threads nicht gleichwertig.
    sim::World tampered = w;
    for (u8 p = 3; p <= 4; ++p)
        tampered.aiState(p) = sim::AiState{Rng{4242}, 999, sim::AiGoal::Housing, 3, 2};

    sim::AiPlan same;
    sim::aiPlanFor(tampered, sd, 2, same);
    CHECK(same.state.rng.state == ref.state.rng.state);
    CHECK(same.state.nextThink == ref.state.nextThink);
    CHECK(same.state.goal == ref.state.goal);
    REQUIRE(same.cmds.size() == ref.cmds.size());
    for (usize i = 0; i < ref.cmds.size(); ++i) CHECK(same.cmds[i].index() == ref.cmds[i].index());
}

TEST_CASE("m16: die ki-threads aendern den lauf nicht (mehrfach, mit jitter)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    constexpr u64 kTicks = 1200;

    // Referenz: KI inline auf dem Sim-Thread (--sync-ai).
    const RunnerRun ref = runViaRunner(defs, sc, true, 0, kTicks, -1, sim::kNoCommands, /*syncAi=*/true);
    CHECK(ref.tick == kTicks);

    // Dieselbe Rechnung auf eigenen KI-Threads, fuenfmal. Mehrfach ist Pflicht: ein Race kann zweimal
    // hintereinander gleich ausgehen (THREADING.md §9).
    for (int i = 0; i < 5; ++i) CHECK(runViaRunner(defs, sc, true, 0, kTicks).hash == ref.hash);

    // Mit Jitter — der trifft jetzt auch die Barriere, weil er im Planer-Thread sitzt.
    for (int i = 0; i < 3; ++i) CHECK(runViaRunner(defs, sc, true, 300, kTicks).hash == ref.hash);

    // Und gegen den vollstaendig einthreadigen Lauf (--sync-sim impliziert --sync-ai).
    CHECK(runViaRunner(defs, sc, false, 0, kTicks).hash == ref.hash);
}

TEST_CASE("m16: 1 / 2 / 4 / 8 planende parteien ergeben denselben lauf wie einthreadig") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const auto ai = makeTestAi();
    const sim::SimDefs sd{defs, &pop, {}, nullptr, &ai};

    // R10 woertlich: variierende Threadzahl. Ein Thread je planender Partei — also variiert die Zahl
    // der Parteien die Zahl der Threads. Der Vergleich laeuft gegen `sim::step` mit KI im Tick.
    for (const int n : {1, 2, 4, 7}) { // 7 KI-Parteien + Mensch = kMaxPlayers
        sim::World ref = makeMultiAiWorld(defs, pop, n);
        for (int t = 0; t < 400; ++t) sim::step(ref, sd, sim::kNoCommands, 1);

        // Derselbe Lauf, aber die Planung liefe auf n Threads: erst alle planen, dann alle uebernehmen.
        sim::World par = makeMultiAiWorld(defs, pop, n);
        std::vector<u8> slots;
        std::vector<sim::AiPlan> plans;
        std::vector<sim::PlayerCommand> merged;
        for (int t = 0; t < 400; ++t) {
            sim::aiSlots(par, sd, slots);
            if (plans.size() < slots.size()) plans.resize(slots.size());
            for (usize i = 0; i < slots.size(); ++i) sim::aiPlanFor(par, sd, slots[i], plans[i]);
            merged.clear();
            sim::aiApply(par, std::span<const sim::AiPlan>{plans.data(), slots.size()}, merged);
            sim::lockstepSort(merged);
            sim::step(par, sim::SimDefs{defs, &pop}, std::span<const sim::PlayerCommand>{merged});
        }
        CHECK(sim::worldHash(ref) == sim::worldHash(par));
    }
}

TEST_CASE("m16: gegentest — plaene in verdrehter slot-reihenfolge ergeben einen anderen hash") {
    const auto defs = makeAiDefs();
    const auto pop = makeTestPop();
    const auto ai = makeTestAi();
    const sim::SimDefs sd{defs, &pop, {}, nullptr, &ai};
    const sim::SimDefs plain{defs, &pop}; // ohne KI-Def: sim::step darf nicht noch einmal denken

    auto run = [&](bool reverse, bool sort) {
        sim::World w = makeMultiAiWorld(defs, pop, 4);
        for (u8 p = 2; p <= 5; ++p) w.aiState(p).nextThink = 0; // alle denken im selben Tick
        std::vector<u8> slots;
        std::vector<sim::AiPlan> plans;
        std::vector<sim::PlayerCommand> merged;
        for (int t = 0; t < 400; ++t) {
            sim::aiSlots(w, sd, slots);
            if (plans.size() < slots.size()) plans.resize(slots.size());
            for (usize i = 0; i < slots.size(); ++i) sim::aiPlanFor(w, sd, slots[i], plans[i]);
            merged.clear();
            if (reverse) { // absichtlich falsch zusammengefuehrt: hoechster Slot zuerst
                for (usize i = slots.size(); i-- > 0;)
                    sim::aiApply(w, std::span<const sim::AiPlan>{plans.data() + i, 1}, merged);
            } else {
                sim::aiApply(w, std::span<const sim::AiPlan>{plans.data(), slots.size()}, merged);
            }
            if (sort) sim::lockstepSort(merged);
            sim::step(w, plain, std::span<const sim::PlayerCommand>{merged});
        }
        return sim::worldHash(w);
    };

    const u64 ordered = run(false, false);
    // Ohne diesen Fall beweisen die Tests darueber nichts: sie zeigen nur, dass die Slot-Reihenfolge
    // ueberhaupt sichtbar ist. Waere sie es nicht, koennte ein Thread sie unbemerkt verdrehen.
    CHECK(run(true, false) != ordered);
    // Und `lockstepSort` stellt sie wieder her — das ist der Sinn von (tick, slot, seq) aus R4.
    CHECK(run(true, true) == ordered);
    CHECK(run(false, true) == ordered); // auf einer bereits richtigen Liste ein No-op
}

TEST_CASE("m16: 1 / 2 / 4 / 7 planer-threads liefern denselben lauf wie inline") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const int kontorDef = defs.buildingIndex("kontor"), pierDef = defs.buildingIndex("pier");
    REQUIRE(kontorDef >= 0);
    const u16 kontor = static_cast<u16>(kontorDef);
    const u16 pier = pierDef >= 0 ? static_cast<u16>(pierDef) : u16{0xFFFF};
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_m16.sav";

    // R10 woertlich: derselbe Lauf mit variierender Threadzahl. Ein Thread je planender Partei — also
    // variiert die Zahl der KI-Parteien die Zahl der Threads. Die Welt kommt ueber einen Spielstand in
    // den Runner, weil ai.json nur einen Gegner aufsetzt.
    for (const int n : {1, 2, 4, 7}) {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::placeStartKontor(w, defs.buildingDefs(), kontor, pier, 1, 1));
        int placed = 0;
        for (u8 p = 2; p <= sim::kMaxPlayers && placed < n; ++p) {
            const u8 island = static_cast<u8>(1 + static_cast<usize>(placed) % w.islands.size());
            if (!sim::placeStartKontor(w, defs.buildingDefs(), kontor, pier, island, p)) continue;
            w.player(p).kind = sim::PlayerKind::Ai;
            w.player(p).money = defs.population().startMoney;
            w.aiState(p).nextThink = 0; // alle denken im selben Tick: die Barriere traegt dann n Slots
            ++placed;
        }
        REQUIRE(placed == n);
        REQUIRE(data::saveGame(path, w, defs.saveDefs(), data::SaveMeta{}));

        auto run = [&](bool syncAi, u32 jitter, u32* threads) {
            SimRunner r;
            r.init(&defs, 1, true, true, syncAi);
            r.setTimeScale(0.f);
            r.setJitter(jitter);
            r.start();
            r.requestLoad(path, sim::Scenario{});
            r.runTicks(600);
            r.waitIdle();
            SimRunner::LoadResult res;
            REQUIRE(r.pollLoadResult(res));
            REQUIRE(res.error == data::LoadError::None);
            if (threads) *threads = r.stats().aiThreads;
            const SnapshotLease l = r.acquire();
            REQUIRE(l.valid());
            const u64 h = sim::worldHash(l->world);
            return h;
        };

        u32 threads = 0;
        const u64 ref = run(true, 0, nullptr);        // --sync-ai: alles inline auf dem Sim-Thread
        CHECK(run(false, 0, &threads) == ref);        // n eigene Planer-Threads
        CHECK(static_cast<int>(threads) == n);        // und es waren wirklich n
        CHECK(run(false, 200, nullptr) == ref);       // dasselbe unter Jitter an der Barriere
        CHECK(run(false, 0, nullptr) == ref);         // zweimal ist Pflicht: ein Race kann gleich ausgehen
    }
    std::remove(path.c_str());
}


// Devlog 071: paving is the first phase of the AI that reads the carts of the snapshot. Same world, planned inline and on
// planner threads (with jitter), must give the same roads.
TEST_CASE("roads: a paving AI gives the same run inline and on planner threads") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    const std::string path = std::string(NEULAND_SOURCE_DIR) + "/build/test_paving.sav";
    auto stoneTiles = [](const sim::World& w) {
        return std::count_if(w.tiles.begin(), w.tiles.end(), [](const sim::Tile& t) { return t.roadType == sim::kRoadStone; });
    };
    {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        sim::MatchSetup m = sim::defaultMatch(sd, true);
        m.opponents[0].profile = {3, 3, 3};
        REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
        for (u64 t = 0; t < 10 * sim::kTicksPerMinute; ++t) sim::step(w, sd, sim::kNoCommands);
        w.city(sim::homeIslandOf(w, 2), 2).stock[static_cast<usize>(defs.goodIndex("bricks"))] = 90; // the town is too young to have its own
        w.player(2).money = 20000;
        REQUIRE(stoneTiles(w) == 0);
        REQUIRE(data::saveGame(path, w, defs.saveDefs(), data::SaveMeta{}));
    }
    auto run = [&](bool syncAi, u32 jitter, u64& hash) {
        SimRunner r;
        r.init(&defs, 1, true, true, syncAi);
        r.setTimeScale(0.f);
        r.setJitter(jitter);
        r.start();
        r.requestLoad(path, sim::Scenario{});
        r.runTicks(900);
        r.waitIdle();
        const SnapshotLease l = r.acquire();
        REQUIRE(l.valid());
        hash = sim::worldHash(l->world);
        return stoneTiles(l->world);
    };
    u64 ref = 0, threaded = 0;
    const auto paved = run(true, 0, ref);
    CHECK(paved > 10);
    for (const u32 jitter : {0u, 200u}) {
        CHECK(run(false, jitter, threaded) == paved);
        CHECK(threaded == ref);
    }
    std::remove(path.c_str());
}
