// Sim-Tests: test_bigmap_roads (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

// Bisher standen die drei Referenzwerte nur in PLAN.md/README; alle Hash-Tests waren relational. Ab M18 sind sie
// gepinnt: 18.2 bis 18.7 versprechen Verhaltensgleichheit, und das ist nur pruefbar, wenn der Massstab im Test
// steht. Bricht ein Meilenstein den Hash absichtlich (PLAN.md Verifikation 7), werden alter und neuer Wert dort
// festgehalten und die Literale hier umgestellt — nie nebenbei.
TEST_CASE("m18: referenz-hashes der 160er-karte sind gepinnt (demo 15/30 min, --no-ai 30 min)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    REQUIRE(defs.mapgen().size == IVec2{160, 160});
    const HeadlessRun ai = playHeadless(defs, defs.mapgen(), kDemoScenario, true, 30 * sim::kTicksPerMinute, 15 * sim::kTicksPerMinute);
    // M19 (Strassen im Tile, Hash absichtlich gebrochen): vorher bed6175456f51221 / 36801cf12a4f7d9b / 6fda83231bdee897
    CHECK(hex16(ai.hashMid) == "a5e9260a15334d85"); // Devlog 097: the AI builds the kite chain and sails for safflower, and the demo sails with four more wood for its tobacco farm. Before: 9cf1f6206aafa4ae · Devlog 096: the cigar maker moved the def indices of the villages, and the village sells cigars; the demo itself is unchanged. Before: 3d77edbacca7c6f5 · Devlog 095: new needs and recipes, the demo builds the kite chain. Before: 0f62723f1e90ee97 · Devlog 094: the kite maker moved the def indices of the villages; behaviour unchanged. Before: 79abc71de8c680a6 · Devlog 093: the dye works moved the def indices of the villages; behaviour unchanged. Before: 8080c4a9c31373dd · Devlog 092: the paper mill moved the def indices of the villages; behaviour unchanged. Before: c04d83888fabc534 · Devlog 091: safflower farm and field moved the def indices of the villages; behaviour unchanged. Before: 39ab1bdb7ca06092 · Devlog 089: the new rule for residents (every good raises the limit, more walkers) and the new demo timeline. Before: 77e0090a03eee13c · Devlog 088: alpaca farm, pasture and hatter moved the def indices of the villages; behaviour unchanged. Before: 7b5b9f57f5a6a5a5 · Devlog 087: the smokehouse moved the def indices of the villages; behaviour unchanged. Before: b7793c17a6cdfc70 · Devlog 086: food became fish and bread, the demo has one fisher less per stage. Before: 4ce044e09acb5f91 · Devlog 085: the AI plans better and makes its own tools; the game itself is unchanged, see the --no-ai hash. Before: 1f545aaa04b1c055 · Devlog 084: two more buildings, as in 082. Before: df39acef43b1b993 · Devlog 083: one more building, as in 082. Before: 009b5d0fd6380180 · Devlog 082: the mine moved the def indices of the villages; behaviour unchanged. Before: d7329213924c6a91 · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: cffc04ac5abc6281 · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: 5559730d85678045 · Devlog 076: mountain ranges and slightly larger small islands — a different map. Before: 156bcb6e828b7c8f · Devlog 071: e5546846861baa8b · neuland --demo --skip 9000 == sim_headless --minutes 15 (Start mit 20 Holz, Kontor-Unterhalt, Demo in Etappen, Devlog 065: f5ad57089d6dd738; Ausbaustufen + Raten nach dem Vorbild, Devlog 065: 2388e97031de06fc; Abholreihenfolge der Hub-Karren + Karren-Auslastung, Devlog 059: 88a0da3e33ea6b87; KI-Markthaeuser aus Logistikgruenden + 2 Markthaus-Karren, Devlog 044: e687813120e35127; Warenverteilung, Devlog 043: 9c9e40eada07ed22; Nahrung/Bedarf nach dem Vorbild, Devlog 042: 2bb7d3587191a7cc; KI-Felder, Devlog 041; Puffer-Deckel, Devlog 040: c727504e883af865; KI-Anschluss/Bruecken, Devlog 039: 358835ef457d4f3c; KI-Produktionsketten, Devlog 037: d82f95beabe8bfb6; KI-Markthaeuser: 6c120d1977f7ba8f; Arbeitsradius: 25c0d277dc175a44; KI-Bautakt: ad9589c38247ee11; Fluesse+Bruecken: 04064303312fd940; M21: b78bf50b72a28f2b, Rodung: bf14b2d2dfaded3c, M20: b0c665dfc0682000)
    CHECK(hex16(ai.hashEnd) == "6353b509c6960b22"); // Devlog 097: the AI builds the kite chain and sails for safflower, and the demo sails with four more wood for its tobacco farm. Before: d63caa6e38b7db63 · Devlog 096: the cigar maker moved the def indices of the villages, and the village sells cigars; the demo itself is unchanged. Before: 406c209cfa978480 · Devlog 095: new needs and recipes, the demo builds the kite chain. Before: b4f70dcd1cff0286 · Devlog 094: the kite maker moved the def indices of the villages; behaviour unchanged. Before: 184dbebc62c436fb · Devlog 093: the dye works moved the def indices of the villages; behaviour unchanged. Before: dc95d01fe6abee70 · Devlog 092: the paper mill moved the def indices of the villages; behaviour unchanged. Before: 90ae10e0082fdb55 · Devlog 091: safflower farm and field moved the def indices of the villages; behaviour unchanged. Before: 58843a2804517147 · Devlog 089: the new rule for residents (every good raises the limit, more walkers) and the new demo timeline. Before: 9f864eaba50e56a6 · Devlog 088: alpaca farm, pasture and hatter moved the def indices of the villages; behaviour unchanged. Before: abbdb198cf9967d7 · Devlog 087: the smokehouse moved the def indices of the villages; behaviour unchanged. Before: 8e915cf953ca255a · Devlog 086: food became fish and bread, the demo has one fisher less per stage. Before: dda7264df580699f · Devlog 085: the AI plans better and makes its own tools; the game itself is unchanged, see the --no-ai hash. Before: b86d6949dc7a077c · Devlog 084: two more buildings, as in 082. Before: 125ea8c6bc8103ba · Devlog 083: one more building, as in 082. Before: c6201b76beb45969 · Devlog 082: the mine moved the def indices of the villages; behaviour unchanged. Before: 527c972ef2849ae0 · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: 54f6bad557ec01fd · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: c3b904f63932ba79 · Devlog 076: mountain ranges and slightly larger small islands — a different map. Before: db5243f305e9f752 · Devlog 071: aa6f8b929b957eb4 · sim_headless --minutes 30 (Start mit 20 Holz, Demo in Etappen, Devlog 065: 77474dd0d515010b; Ausbaustufen + Raten nach dem Vorbild, Devlog 065: 3ae014a3897496bb; Abholreihenfolge/Auslastung, Devlog 059: f8302b6a78946b38; Markthaeuser/Logistik, Devlog 044: b9a54ad89716d61d; Warenverteilung, Devlog 043: ba250e292b67e995; Nahrung/Bedarf nach dem Vorbild, Devlog 042: ace191ebcb6b1efd; KI-Felder, Devlog 041; Puffer-Deckel, Devlog 040: 393f62b2ef1ae9f2; KI-Anschluss/Bruecken, Devlog 039: 0b15989fcec9f0df; KI-Produktionsketten, Devlog 037: d46d4363444f21c5; KI-Markthaeuser: f53c7f5f2484c130; Arbeitsradius: 8c9e4b56a5662e4f; KI-Bautakt: 7c959a3dfb186abc; Fluesse+Bruecken: a842243a1ecb0c9a; M21: 666513704a7ecbb1, ohne Doerfer f751f902c8d74420; Rodung: 7c568185111f2488)
    CHECK(ai.firstCitizenTick == 0); // Devlog 089: with opponents the first citizen of the demo comes only after minute 30 (without them at 17732, see below) · 14118 · Devlog 086: 13954 · Devlog 065: Demo waechst ab 20 Holz in Etappen, Kolonie erst bei Minute 17 (vorher 5751); Fluesse: 5751 (M21: 5731 — das Dorf auf Suedgold verschiebt den Kolonie-Kontorplatz, vorher 5723)              // Kennzahl neben dem Hash: sagt bei einem Bruch, *was* sich bewegt hat
    const HeadlessRun noAi = playHeadless(defs, defs.mapgen(), kDemoScenario, false, 30 * sim::kTicksPerMinute, 0);
    CHECK(hex16(noAi.hashEnd) == "6ddc3c69052e766c"); // Devlog 097: the demo sails with four more wood for its tobacco farm (the farm and the cigar maker come after these 30 minutes). Before: c766d0803c10a25c · Devlog 096: the cigar maker moved the def indices of the villages, and the village sells cigars; the demo itself is unchanged. Before: 72be772c7833db23 · Devlog 095: new needs and recipes, the demo builds the kite chain. Before: fa0b18bedb866975 · Devlog 094: the kite maker moved the def indices of the villages; behaviour unchanged. Before: 2732b72b12819a98 · Devlog 093: the dye works moved the def indices of the villages; behaviour unchanged. Before: 5c9efcb7e408d693 · Devlog 092: the paper mill moved the def indices of the villages; behaviour unchanged. Before: 83f3182a8974602e · Devlog 091: safflower farm and field moved the def indices of the villages; behaviour unchanged. Before: d2f7039ecd3cdb2c · Devlog 089: the new rule for residents (every good raises the limit, more walkers) and the new demo timeline. Before: daa74955376e847d · Devlog 088: alpaca farm, pasture and hatter moved the def indices of the villages; behaviour unchanged. Before: 8c531bc48a6c8938 · Devlog 087: the smokehouse moved the def indices of the villages; behaviour unchanged. Before: a2b231842a671219 · Devlog 086: food became fish and bread, the demo has one fisher less per stage. Before: 603552cf03d22be3 · Devlog 084: two more buildings, as in 082. Before: 3ab7cae1ef32c729 · Devlog 083: one more building, as in 082. Before: a32c2af3110a57ca · Devlog 082: the mine moved the def indices of the villages; behaviour unchanged. Before: 140e0d9b8c81e3af · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: 5a8b7ceda1df5b26 · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: eca3a143b8d7f442 · Devlog 076: mountain ranges and slightly larger small islands — a different map. Before: b03e021920bb5711 · Devlog 071: 832b964ed116cf0a · sim_headless --minutes 30 --no-ai (Start mit 20 Holz, Demo in Etappen, Devlog 065: d65a66c07cca31bc; Raten nach dem Vorbild, Devlog 065: 8d90aa0a6cd027ee; Abholreihenfolge/Auslastung, Devlog 059: df1e7446f9c4e8a0; zweiter Markthaus-Karren, Devlog 044: 751da207cb6df018; Warenverteilung, Devlog 043: 3c75568bcac2419a; Nahrung/Bedarf nach dem Vorbild, Devlog 042: ffc1147572d42e9c; Puffer-Deckel, Devlog 040 — erster --no-ai-Bruch seit dem Logistik-Rueckfall: 5323d1e69719bc58; Devlog 033 — erster --no-ai-Bruch seit den Fluessen: 7c36550235d6c541; M21 mit Dorf a1bc926d145a534d; ohne Dorf df61b5a669cce057; M20 bis Rodung: f33badd33561cf69)
    CHECK(noAi.firstCitizenTick == 0); // Devlog 095: settlers advance with kites, the first citizen comes at tick 21229, after these 30 minutes (test "demo: bis zum ersten buerger"). Before: 17732 · Devlog 089: chains open with the residents, pioneers advance with smoked fish · 14113 · Devlog 086: 13956 · Devlog 065 (vorher 5753);            // Fluesse: 5753 (M21: 5723) — 2 Ticks nach dem KI-Lauf (bis M20 lag --no-ai 2 Ticks dahinter) — Platzwahl, kein Fehler
}

TEST_CASE("m18: sim-zaehler zaehlen die suchen und sind hash-neutral") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::resetSimStats();
    const sim::SimStats zero = sim::simStats();
    CHECK(zero.roadReachCalls == 0);
    CHECK(zero.producerScans == 0);

    const HeadlessRun a = playHeadless(defs, defs.mapgen(), kDemoScenario, false, 600, 0);
    const sim::SimStats st = sim::simStats();
    CHECK(st.roadReachCalls >= 600);   // mindestens einmal je Tick (produce), dazu die Einzelabfragen
    CHECK(st.roadPathCalls > 0);       // Karren wurden losgeschickt
    CHECK(st.roadPathNodes >= st.roadPathCalls);
    CHECK(st.producerScans > 0);
    CHECK(st.consumerScans > 0);
    CHECK(st.navSearches == 0);        // die Zeitleiste segelt erst bei Tick 1600
    CHECK(st.navNodes == 0);

    // Zaehler liegen nie in der World: Reset oder nicht, der Hash ist derselbe — und Zaehler summieren weiter.
    const HeadlessRun b = playHeadless(defs, defs.mapgen(), kDemoScenario, false, 600, 0);
    CHECK(a.hashEnd == b.hashEnd);
    CHECK(sim::simStats().roadReachCalls >= 2 * st.roadReachCalls);
    sim::resetSimStats();
    CHECK(sim::simStats().roadPathCalls == 0);
}

TEST_CASE("m18: szenario-fenster ist daten (default = altes festes fenster), zu klein => posten fallen aus") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(sim::Scenario{}.window == IRect{-10, -8, 21, 19}); // Default = das alte feste Fenster
    sim::Scenario demo;
    REQUIRE(defs.loadScenario(kDemoScenario, demo));
    // Devlog 065: die Demo baut in Etappen, deren Strassen das Default-Fenster zerstueckeln — sie nennt ein groesseres
    CHECK(demo.window.x == -14);
    CHECK(demo.window.y == -12);
    CHECK(demo.window.w == 31);
    CHECK(demo.window.h == 27);
    sim::Scenario big;
    REQUIRE(defs.loadScenario(kDemo512, big));
    CHECK(big.window.w == 41);
    CHECK(big.window.h == 41);
    CHECK(big.window.x == -14);
    CHECK(big.window.y == -32);

    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeStartKontor(w, defs.buildingDefs(), static_cast<u16>(defs.buildingIndex("kontor")),
                                  static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    const std::vector<sim::Command> full = sim::buildSettlement(w, defs.buildingDefs(), demo);
    sim::Scenario explicitSame = demo; // dasselbe Fenster ausdruecklich gesetzt -> dieselben Commands
    explicitSame.window = {-14, -12, 31, 27};
    CHECK(sim::buildSettlement(w, defs.buildingDefs(), explicitSame).size() == full.size());
    sim::Scenario tiny = demo;
    tiny.window = {-2, -2, 5, 5};
    const std::vector<sim::Command> few = sim::buildSettlement(w, defs.buildingDefs(), tiny);
    CHECK(few.size() < full.size());
    // The same timeline, only stretched; since Devlog 095 with four steps more: on the big map mountain, river and coast lie
    // outside the reach of the trading post, so Nordland gets two market houses and the fishers a window of their own (twice)
    CHECK(big.timeline.size() == demo.timeline.size() + 4);
}

TEST_CASE("m18: --map-size: groessere karte mit denselben relativen inseln, deterministisch") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::MapGenConfig cfg = defs.mapgen();
    cfg.size = {512, 512};
    sim::World a, b, small;
    sim::generateWorld(a, cfg);
    sim::generateWorld(b, cfg);
    sim::generateWorld(small, defs.mapgen());
    CHECK(a.size == IVec2{512, 512});
    CHECK(a.tiles.size() == 512u * 512u);
    REQUIRE(a.islands.size() == 3);
    for (const sim::Island& isl : a.islands) CHECK(isl.landTiles > 0);
    CHECK(sim::terrainHash(a) == sim::terrainHash(b));
    CHECK(sim::terrainHash(a) != sim::terrainHash(small));
    // Zentren sind relativ: Insel 1 liegt bei ~(0.32, 0.30) der Karte
    const IRect bb = a.islands[0].bbox;
    CHECK(bb.x < 0.32 * 512);
    CHECK(bb.right() > 0.32 * 512);
    CHECK(bb.y < 0.30 * 512);
    CHECK(bb.bottom() > 0.30 * 512);
}

// Der Test muss die Zielgroesse treffen (Devlog 017): auf 512x512 muss das Szenario wirklich stehen — Kontor B
// gegruendet, Markthaus auf Insel 1, erster Buerger — sonst misst M18 eine halbe Welt.
TEST_CASE("m18: 512er-karte laedt, demo_512 steht vollstaendig und erreicht den ersten buerger") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    REQUIRE(defs.loadIslands(kIslands512));
    CHECK(defs.mapgen().size == IVec2{512, 512});
    REQUIRE(defs.mapgen().islands.size() == 6);
    CHECK(defs.mapgen().islands[0].name == "Nordland");
    CHECK(defs.mapgen().islands[1].name == "Suedgold");

    const auto t0 = std::chrono::steady_clock::now();
    // 45 minutes (Devlog 089: 35, Devlog 065: 30, before 15): since Devlog 095 settlers advance with kites, the chain opens at 100
    // settlers and the safflower comes from the colony, which sails at minute 23
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), kDemo512, true, 45 * sim::kTicksPerMinute, 0);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    const sim::World& w = r.world;
    CHECK(w.size == IVec2{512, 512});
    CHECK(w.islands.size() == 6);
    CHECK(w.islands[1].city(1).kontor != 0);        // Kontor B: die Ueberfahrt hat in die Zeitleiste gepasst
    CHECK(w.player(2).kind == sim::PlayerKind::Ai); // Gegner sitzt auf Ostwacht
    CHECK(w.islands[2].city(2).kontor != 0);
    const int markthaus = defs.buildingIndex("markthaus");
    int hubsIsland1 = 0, buildingsIsland2 = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive) continue;
        if (b.island == 1 && b.owner == 1 && b.def == static_cast<u16>(markthaus)) ++hubsIsland1;
        if (b.island == 2 && b.owner == 1) ++buildingsIsland2; // Strassen sind seit M19 keine Gebaeude
    }
    CHECK(hubsIsland1 == 3);       // Devlog 095: one towards the mountain (stonemason, mine), one towards the river (paper mill)
    CHECK(buildingsIsland2 >= 30); // trading post, pier, sugar cane farm, distillery, charcoal burner, safflower farm, 24 fields
    CHECK(r.firstCitizenTick > 0);
    CHECK(r.firstCitizenTick <= 45 * sim::kTicksPerMinute); // 40.6 minutes with the opponents on the map
    CHECK(w.ships[0].route.active);
    INFO("512er-Demo: erster Buerger bei Tick ", r.firstCitizenTick, ", ", sec, " s");
    CHECK(sec < 40.0 * kTimeBudgetScale);
}

// --- Devlog 106: the 768 map ---------------------------------------------------------------------------------------

TEST_CASE("map 768: ten islands, listed in the menu, and kMapFiles names every shipped map (Devlog 106)") {
    data::Defs::MapInfo info;
    REQUIRE(data::Defs::peekMap(kIslands768, info));
    CHECK(info.name == "Wide Sea");
    CHECK(info.size == IVec2{768, 768});
    CHECK(info.islands == 10);

    std::vector<std::string> shipped;
    for (const auto& e : std::filesystem::directory_iterator(kDefsDir))
        if (const std::string f = e.path().filename().string(); f.starts_with("islands")) shipped.push_back(f);
    std::sort(shipped.begin(), shipped.end());
    CHECK(shipped == std::vector<std::string>(std::begin(kMapFiles), std::end(kMapFiles)));
}

TEST_CASE("map 768: a ship finds the way between any two islands within the node limit (Devlog 106)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    REQUIRE(defs.loadIslands(kIslands768));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor"));
    sim::MapGenConfig cfg = defs.mapgen();
    sim::resetSimStats();
    for (const u64 seed : {cfg.seed, u64{1023}, u64{1037}}) { // the last two needed the most nodes of 41 seeds
        INFO("seed " << seed);
        cfg.seed = seed;
        sim::World w;
        sim::generateWorld(w, cfg);
        std::vector<IVec2> piers;
        for (const sim::Island& isl : w.islands) {
            IVec2 origin{}, pier{};
            REQUIRE(sim::hubSpot(w, bd, kontor, isl.id, 1, origin, pier));
            piers.push_back(sim::nearestWater(w, pier, 4));
        }
        sim::NavScratch scratch;
        std::vector<IVec2> path;
        for (usize a = 0; a < piers.size(); ++a)
            for (usize b = 0; b < piers.size(); ++b) {
                if (a == b) continue;
                CAPTURE(a);
                CAPTURE(b);
                CHECK(sim::findWaterPath(w, defs.nav(), piers[a], piers[b], scratch, path));
            }
    }
    MESSAGE("map 768: at most " << sim::simStats().navMaxNodes << " nodes");
}

TEST_CASE("map 768: a full match with six opponents, bit-identical twice; one more does not fit (Devlog 106)") {
    static_assert(sim::maxOpponents(true) == 6);
    static_assert(sim::maxOpponents(false) == 7);
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    REQUIRE(defs.loadIslands(kIslands768));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    auto start = [&](sim::World& w, bool villages, std::vector<u8> islands) {
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        sim::MatchSetup m = sim::defaultMatch(sd, true, defs.mapgen());
        CHECK(m.villages.size() == 2);
        if (!villages) m.villages.clear();
        m.opponents.clear();
        for (const u8 i : islands) m.opponents.push_back({i, defs.ai().preset("normal")->profile});
        return sim::setupMatch(w, sd, m, kontor, pier);
    };
    sim::World a, b, crowded, noVillages;
    CHECK(start(crowded, true, {3, 5, 6, 7, 8, 9, 10}) == static_cast<int>(sim::maxOpponents(true)));
    CHECK(start(noVillages, false, {3, 4, 5, 6, 7, 8, 9, 10}) == static_cast<int>(sim::maxOpponents(false)));

    REQUIRE(start(a, true, {3, 5, 6, 7, 8, 9}) == 6);
    REQUIRE(start(b, true, {3, 5, 6, 7, 8, 9}) == 6);
    for (int t = 0; t < 5 * static_cast<int>(sim::kTicksPerMinute); ++t) {
        sim::step(a, sd, std::span<const sim::Command>{});
        sim::step(b, sd, std::span<const sim::Command>{});
    }
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    for (u8 p = 2; p <= 7; ++p) {
        CAPTURE(int(p));
        CHECK(a.player(p).kind == sim::PlayerKind::Ai);
        CHECK(std::any_of(a.buildings.begin(), a.buildings.end(), [&](const sim::Building& x) { return x.alive && x.owner == p && x.def == defs.buildingIndex("house"); }));
    }
}

TEST_CASE("map 768: the role button of the menu offers only what fits into the match (Devlog 106)") {
    // three presets: 0 1 2 = AI, 3 = natives, 4 = free
    for (usize r = 0; r < 5; ++r) CHECK(ui::nextRole(r, 3, true, true) == (r + 1) % 5);
    CHECK(ui::nextRole(4, 3, false, true) == 3);  // six opponents and a village: free -> natives -> free
    CHECK(ui::nextRole(3, 3, false, true) == 4);
    CHECK(ui::nextRole(4, 3, false, false) == 4); // seven opponents: a free island stays free
    CHECK(ui::nextRole(2, 3, true, false) == 4);  // no village available
    CHECK(ui::nextRole(4, 0, true, true) == 0);   // no AI loaded: natives are 0 there
}

// --- 18.2 Minimap-Downsampling (ui/minimap_image.h) -----------------------------------------------------------------

TEST_CASE("m18: minimap — blockgroesse nach kartengroesse, block 1 bitgleich zur direktabtastung, farben wie vor m18") {
    CHECK(ui::minimapBlock({160, 160}) == 1);
    CHECK(ui::minimapBlock({256, 256}) == 1);
    CHECK(ui::minimapBlock({257, 200}) == 2);
    CHECK(ui::minimapBlock({512, 512}) == 2);
    CHECK(ui::minimapBlock({1024, 1024}) == 4);
    CHECK(ui::minimapBlock({4096, 4096}) == 16);
    CHECK(ui::minimapBlock({0, 0}) == 1);
    CHECK(ui::minimapBlock({300, 100}, 100) == 3);

    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), kDemoScenario, false, 3600, 0); // bebaute Welt: Kontor, Strassen, Felder (Devlog 065: die Felder kommen in den Etappen bis Tick 3300)
    const sim::World& w = r.world;
    ui::MinimapImage img;
    ui::minimapClasses(w, defs.buildingDefs(), ui::minimapBlock(w.size), img);
    CHECK(img.block == 1);
    CHECK(img.size == w.size);
    REQUIRE(img.cls.size() == w.tiles.size());
    usize mismatches = 0, kontor = 0, road = 0, field = 0, building = 0;
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const ui::MinimapClass c = img.cls[static_cast<usize>(y) * w.size.x + x];
            if (c != ui::minimapTileClass(w, defs.buildingDefs(), x, y)) ++mismatches;
            kontor += c == ui::MinimapClass::Kontor;
            road += c == ui::MinimapClass::Road;
            field += c == ui::MinimapClass::Field;
            building += c == ui::MinimapClass::Building;
        }
    CHECK(mismatches == 0);
    CHECK(kontor == 9); // ein 3x3-Kontor (Partei 1; --no-ai)
    CHECK(road > 20);
    CHECK(field == 12); // 12 pastures; since Devlog 089 the grain fields wait for 20 settlers (Devlog 065: 24, Devlog 029: 23)
    CHECK(building > 20);

    std::vector<u8> rgba;
    ui::minimapPaint(img, rgba);
    REQUIRE(rgba.size() == img.cls.size() * 4);
    for (usize i = 0; i < img.cls.size(); i += 997) CHECK(rgba[i * 4 + 3] == 255);
    // Farbwerte aus game/minimap.cpp vor M18
    const ui::MinimapRgb grass = ui::minimapColor(ui::MinimapClass::Grass), k = ui::minimapColor(ui::MinimapClass::Kontor);
    CHECK(grass.r == 90); CHECK(grass.g == 160); CHECK(grass.b == 74);
    CHECK(k.r == 224); CHECK(k.g == 176); CHECK(k.b == 64);
    const ui::MinimapRgb deep = ui::minimapColor(ui::MinimapClass::DeepWater);
    CHECK(deep.r == 27); CHECK(deep.g == 63); CHECK(deep.b == 110);
}

TEST_CASE("m18: minimap — dominanzregel: landstreifen ueberlebt den 4x4-block, gebautes schlaegt land, gleichstand geregelt") {
    const auto defs = makeTestDefs();
    // 20x8 Wasser, Block 4 => 5x2 Bildpunkte. Wasser hat island 0, Land bekommt Insel 1.
    sim::World w = makeFlatWorld(20, 8, sim::Terrain::Water);
    auto land = [&](i32 x, i32 y, sim::Terrain t) { w.at(x, y).terrain = t; w.at(x, y).island = 1; };
    // Block (0,0): ein 1-Tile-Landstreifen in Spalte 3 — 4 von 16 Tiles, verliert jede Mehrheitswahl
    for (i32 y = 0; y < 4; ++y) land(3, y, sim::Terrain::Grass);
    // Block (1,0): nur Wasser, Block (1,1): 8 DeepWater + 8 Water -> Water
    for (i32 y = 4; y < 8; ++y) for (i32 x = 4; x < 6; ++x) w.at(x, y).terrain = sim::Terrain::DeepWater;
    // Block (2,0): 8 Forest + 8 Mountain -> Mountain; Block (3,0): 8 Grass + 8 Forest -> Forest
    for (i32 y = 0; y < 4; ++y) for (i32 x = 8; x < 12; ++x) land(x, y, x < 10 ? sim::Terrain::Forest : sim::Terrain::Mountain);
    for (i32 y = 0; y < 4; ++y) for (i32 x = 12; x < 16; ++x) land(x, y, x < 14 ? sim::Terrain::Grass : sim::Terrain::Forest);
    // Block (4,0): 12 Beach + 4 Grass -> Beach (Mehrheit zaehlt, wenn es keinen Gleichstand gibt)
    for (i32 y = 0; y < 4; ++y) for (i32 x = 16; x < 20; ++x) land(x, y, x == 19 ? sim::Terrain::Grass : sim::Terrain::Beach);
    // Bloecke (2,1), (3,1), (4,1): Land fuer Gebaeude
    landBlock(w, {8, 4, 12, 4}, 1);
    // (2,1): Kontor 3x3 bei 8/4 + Haus 2x2 bei 8/7? -> Haus passt nicht in 4 Zeilen; Kontor allein plus Strasse bei 11/7
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {8, 4}, 1, kP1));
    REQUIRE(sim::placeRoad(w, {11, 7}, kP1));
    // (3,1): Haus 2x2 bei 12/4 + Strasse bei 15/7 -> Gebaeude schlaegt Strasse
    REQUIRE(sim::placeBuilding(w, defs, kHouse, {12, 4}, 1, kP1));
    REQUIRE(sim::placeRoad(w, {15, 7}, kP1));
    // (4,1): Strasse bei 16/4 + Feld bei 19/7 -> Strasse schlaegt Feld, beides schlaegt 14 Gras-Tiles
    REQUIRE(sim::placeRoad(w, {16, 4}, kP1));
    REQUIRE(sim::placeBuilding(w, defs, kField, {19, 7}, 1, kP1));

    ui::MinimapImage img;
    ui::minimapClasses(w, defs, 4, img);
    REQUIRE(img.size == IVec2{5, 2});
    using C = ui::MinimapClass;
    CHECK(img.cls[0] == C::Grass);     // der Streifen ueberlebt
    CHECK(img.cls[1] == C::Water);
    CHECK(img.cls[2] == C::Mountain);  // Gleichstand -> hoehere Klasse
    CHECK(img.cls[3] == C::Forest);
    CHECK(img.cls[4] == C::Beach);     // Mehrheit
    CHECK(img.cls[5] == C::Water);     // Wasser-Gleichstand -> Flachwasser
    CHECK(img.cls[6] == C::Water);     // Block (1,1) hat 8 Deep + 8 Water: Water
    CHECK(img.cls[7] == C::Kontor);
    CHECK(img.cls[8] == C::Building);
    CHECK(img.cls[9] == C::Road);

    // Ungerade Kartengroesse: der letzte Block ist schmaler, nichts faellt hinten ab
    sim::World odd = makeFlatWorld(10, 6, sim::Terrain::Water);
    for (i32 y = 0; y < 6; ++y) { odd.at(9, y).terrain = sim::Terrain::Grass; odd.at(9, y).island = 1; }
    ui::minimapClasses(odd, defs, 4, img);
    REQUIRE(img.size == IVec2{3, 2});
    CHECK(img.cls[2] == C::Grass); // Block x 8..9
    CHECK(img.cls[5] == C::Grass);
    CHECK(ui::minimapBlock(odd.size, 4) == 3);

    // Block 1 auf derselben Welt = Direktabtastung
    ui::minimapClasses(w, defs, 1, img);
    REQUIRE(img.cls.size() == w.tiles.size());
    CHECK(img.cls[static_cast<usize>(4) * 20 + 8] == C::Kontor);
    CHECK(img.cls[3] == C::Grass);
    CHECK(img.cls[0] == C::Water);
}

// Der Gegentest gegen einen Tick-gebundenen Reset: A2 fuellt bei Tick t memo[Farm] = "Verarbeiter erreichbar"; B2
// laeuft im selben Tick auf demselben Thread (derselbe thread_local Scratch) und wuerde mit `if (memoTick != tick)`
// den fremden Eintrag lesen — der Kontor holte dann nicht ab. Mit dem bedingungslosen Reset sind beide Laeufe
// bitgleich zu ihren Einzellaeufen.
TEST_CASE("m18: consumer-memo wird je runCarts zurueckgesetzt — zwei welten mit gleichen ticks im wechsel") {
    const auto defs = makeTestDefs();
    sim::World a = memoWorldA(defs), b = memoWorldB(defs);
    run(a, defs, 80);
    run(b, defs, 80);
    REQUIRE(a.carts[0].state == sim::CartState::Idle);     // Muehle hat Vortritt
    REQUIRE(b.carts[0].state == sim::CartState::ToSource); // kein Verarbeiter: Kontor holt
    const u64 hA = sim::worldHash(a), hB = sim::worldHash(b);

    sim::World a2 = memoWorldA(defs), b2 = memoWorldB(defs);
    for (int t = 0; t < 80; ++t) {
        sim::step(a2, defs, sim::kNoCommands);
        sim::step(b2, defs, sim::kNoCommands);
    }
    CHECK(sim::worldHash(a2) == hA);
    CHECK(sim::worldHash(b2) == hB);
    CHECK(a2.carts[0].state == sim::CartState::Idle);
    CHECK(b2.carts[0].state == sim::CartState::ToSource);
    CHECK(hA != hB); // sonst bewiese der Test nichts
}

TEST_CASE("m18: consumer-memo ist nach runCarts dimensioniert und traegt ja/nein je produzent") {
    const auto defs = makeTestDefs();
    const sim::SimDefs sd{defs, nullptr};
    sim::World a = memoWorldA(defs), b = memoWorldB(defs);
    run(a, defs, 79); // Farm-Zyklus 80: im 80. Tick liegt das erste Getreide im Puffer und der Kontor prueft die Farm
    run(b, defs, 79);
    sim::ProduceScratch s;
    sim::produce(a, defs, s);
    sim::runCarts(a, sd, s);
    REQUIRE(s.consumerMemo.size() == a.buildings.size());
    CHECK(s.consumerMemo[2] == 1); // Farm: Muehle erreichbar
    CHECK(s.consumerMemo[1] == 0); // Kontor: nie Kandidat
    CHECK(s.consumerMemo[3] == 0); // Feld: nie Kandidat
    sim::produce(b, defs, s);
    sim::runCarts(b, sd, s);
    REQUIRE(s.consumerMemo.size() == b.buildings.size()); // neu dimensioniert (B hat weniger Gebaeude)
    CHECK(s.consumerMemo[2] == 2); // Farm: kein Verarbeiter
    // Plausibilitaet der Zaehler auf diesem Pfad (der eigentliche Beleg fuer die Ersparnis steht im Devlog:
    // roadPathCalls der Demo vorher/nachher bei unveraendertem Hash)
    sim::resetSimStats();
    sim::World c = memoWorldA(defs);
    run(c, defs, 400);
    CHECK(sim::simStats().roadPathCalls > 0);
    CHECK(sim::simStats().roadPathCalls <= 400 * 4); // je Tick hoechstens Memo-Frage + 3 Karren-Wege
}

TEST_CASE("m18: gitter — kandidatenmenge ist obermenge der brute-force-treffer, jeder betrieb genau einmal") {
    const auto defs = makeTestDefs();
    Rng rng(42);
    sim::World w = indexWorld(defs, rng, 160);
    sim::ProduceScratch s;
    sim::roadReach(w, defs, s.roads);
    sim::buildIndex(w, defs, s);
    CHECK(s.maxFootprint == 3);
    CHECK(s.maxFetchRadius == 10);
    CHECK(s.grid.built(w));
    CHECK(s.grid.cellsX == 6);
    CHECK(s.grid.cellsY == 4);

    // Jeder lebende Betrieb genau einmal im Gitter, nichts anderes
    std::vector<int> seen(w.buildings.size(), 0);
    s.grid.forEachIn({0, 0, w.size.x, w.size.y}, [&](sim::BuildingHandle h) { ++seen[h]; });
    usize active = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        const bool isActive = b.alive && b.def < defs.size() && defs[b.def].production.active();
        active += isActive;
        CHECK(seen[i] == (isActive ? 1 : 0));
    }
    CHECK(active > 60);
    CHECK(s.grid.items.size() == active);

    // Obermenge: 300 zufaellige Anfragen (Ursprung, Footprint 1..3, Radius 0..12)
    usize gridTotal = 0, bruteTotal = 0;
    for (int q = 0; q < 300; ++q) {
        const IVec2 fp{rng.range(1, 4), rng.range(1, 4)};
        const IVec2 o{rng.range(-2, 96), rng.range(-2, 64)};
        const i32 r = rng.range(0, 13);
        std::vector<u8> inGrid(w.buildings.size(), 0);
        s.grid.forEachIn(s.queryRect(sim::reachRect(o, fp, r)), [&](sim::BuildingHandle h) { inGrid[h] = 1; ++gridTotal; });
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (!b.alive || !defs[b.def].production.active()) continue;
            if (sim::footprintDistance(o, fp, b.origin, defs[b.def].footprint) <= r) {
                ++bruteTotal;
                CHECK(inGrid[i] == 1);
            }
        }
    }
    CHECK(bruteTotal > 0);
    CHECK(gridTotal >= bruteTotal);
    CHECK(gridTotal < 300 * active); // und es ist wirklich eine Auswahl, kein Vollscan
}

TEST_CASE("m18: pickProducer und pickHub ueber gitter und hub-liste waehlen wie der lineare lauf (zufallsbestaende)") {
    const auto defs = makeTestDefs();
    Rng rng(7);
    sim::World w = indexWorld(defs, rng, 160);
    sim::ProduceScratch s;
    sim::roadReach(w, defs, s.roads);
    sim::buildIndex(w, defs, s);
    int compared = 0, nonZero = 0;
    for (int round = 0; round < 40; ++round) {
        // Bestaende wuerfeln — kleiner Wertebereich, damit Gleichstaende haeufig sind
        for (usize i = 1; i < w.buildings.size(); ++i) {
            sim::Building& b = w.buildings[i];
            if (!b.alive) continue;
            b.outStock = rng.range(0, 4);
            b.outReserved = rng.range(0, b.outStock + 1);
            for (usize k = 0; k < sim::kMaxInputs; ++k) b.inStock[k] = rng.range(0, 5);
        }
        for (sim::Island& isl : w.islands)
            for (u8 p = 1; p <= 2; ++p)
                for (usize g = 0; g < 8; ++g) isl.city(p).stock[g] = rng.range(0, 3) == 0 ? 100 : rng.range(0, 60);
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& home = w.buildings[i];
            if (!home.alive || home.def >= defs.size() || !sim::validPlayer(home.owner)) continue;
            const sim::BuildingDef& hd = defs[home.def];
            if (hd.hub) {
                for (const bool forHub : {true, false}) {
                    const sim::BuildingHandle a = sim::logistics_detail::pickProducer(w, defs, s, home, hd.radius, -1, forHub);
                    const sim::BuildingHandle b = oraclePickProducer(w, defs, s, home, hd, hd.radius, -1, forHub);
                    CHECK(a == b);
                    ++compared;
                    nonZero += a != 0;
                }
            } else if (hd.production.processor() || hd.residence) {
                for (const sim::GoodAmount& in : hd.production.inputs) {
                    const sim::BuildingHandle a = sim::logistics_detail::pickProducer(w, defs, s, home, hd.fetchRadius, in.first, false);
                    CHECK(a == oraclePickProducer(w, defs, s, home, hd, hd.fetchRadius, in.first, false));
                    ++compared;
                    nonZero += a != 0;
                }
                const sim::BuildingHandle h = sim::logistics_detail::pickHub(w, defs, s, home);
                CHECK(h == oraclePickHub(w, defs, s, home, hd));
                ++compared;
                nonZero += h != 0;
            }
        }
    }
    CHECK(compared > 1000);
    CHECK(nonZero > 100); // sonst vergleicht der Test nur Nullen
}

TEST_CASE("m18: hub-listen und hubConnected entsprechen dem linearen hubActive-lauf") {
    const auto defs = makeTestDefs();
    Rng rng(99);
    sim::World w = indexWorld(defs, rng, 120);
    sim::ProduceScratch s;
    sim::roadReach(w, defs, s.roads);
    sim::buildIndex(w, defs, s);
    usize hubsTotal = 0;
    for (u8 island = 0; island <= 2; ++island)
        for (u8 owner = 0; owner <= 2; ++owner) {
            std::vector<sim::BuildingHandle> list, linear;
            s.forEachHub(island, owner, [&](const sim::ProduceScratch::Hub& h) { list.push_back(h.handle); });
            for (usize i = 1; i < w.buildings.size(); ++i) {
                const sim::Building& h = w.buildings[i];
                if (h.alive && h.island == island && h.owner == owner && h.def < defs.size() && defs[h.def].hub && s.roads.hubActive[i])
                    linear.push_back(static_cast<sim::BuildingHandle>(i));
            }
            CHECK(list == linear); // gleiche Menge, gleiche (aufsteigende) Reihenfolge
            hubsTotal += list.size();
        }
    CHECK(hubsTotal >= 4);           // 3 Kontore + mindestens die Markthaeuser an der Achse
    CHECK(s.hubsOther.empty());
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive) continue;
        const IVec2 fp = defs[b.def].footprint;
        CHECK(sim::hubConnected(s, b.island, b.owner, b.origin, fp) == sim::inHubReach(w, defs, b.island, b.owner, b.origin, fp, s.roads.hubActive));
    }
    // Kapazitaet wie vor M18.4: Summe der storage aktiver Hubs je (Insel, Partei)
    CHECK(s.cap(1, 1) == sim::islandCapacity(w, defs, 1, 1, s.roads.hubActive));
    CHECK(s.cap(2, 1) == sim::islandCapacity(w, defs, 2, 1, s.roads.hubActive));
    CHECK(s.cap(1, 2) == sim::islandCapacity(w, defs, 1, 2, s.roads.hubActive));
}

// --- 18.5 Pfad-Spitzen: Knotengrenze und Suchradius aus ships.json -------------------------------------------------

TEST_CASE("m18: wasser-a* — knotengrenze macht aus der vollsuche 'kein weg', suchradius begrenzt nearestWater") {
    // Zwei Becken, getrennt durch eine Landmauer bei x = 30: von links nach rechts gibt es keinen Weg.
    sim::World w = makeFlatWorld(60, 30, sim::Terrain::Water);
    for (i32 y = 0; y < 30; ++y) { w.at(30, y).terrain = sim::Terrain::Grass; w.at(30, y).island = 1; }
    sim::NavScratch s;
    std::vector<IVec2> path;
    sim::NavDef nav; // Defaults: keine Grenze in Reichweite

    sim::resetSimStats();
    CHECK_FALSE(sim::findWaterPath(w, nav, {5, 5}, {55, 5}, s, path));
    const u64 full = sim::simStats().navNodes;
    CHECK(full > 500); // die ganze linke Haelfte (30 x 30 minus Rand) wurde durchsucht
    CHECK(sim::simStats().navMaxNodes == full);

    nav.maxNodes = 50;
    sim::resetSimStats();
    CHECK_FALSE(sim::findWaterPath(w, nav, {5, 5}, {55, 5}, s, path));
    CHECK(sim::simStats().navNodes <= 51); // Grenze greift: Spitze weg, Ergebnis gleich ("kein Weg")
    CHECK(path.empty());

    // Die Grenze ist Sim-Verhalten: ein existierender Weg, der mehr Knoten braucht, gilt dann ebenfalls als "kein Weg"
    nav.maxNodes = 4'000'000;
    REQUIRE(sim::findWaterPath(w, nav, {5, 5}, {25, 20}, s, path));
    CHECK(!path.empty());
    nav.maxNodes = 5;
    CHECK_FALSE(sim::findWaterPath(w, nav, {5, 5}, {25, 20}, s, path));
    nav.maxNodes = 4'000'000;

    // nearestWater: Ziel auf der Mauer -> direkt daneben ist Wasser (Ring 1); Radius 0 findet nichts
    CHECK(sim::nearestWater(w, {30, 15}, 48) != IVec2{-1, -1});
    CHECK(sim::nearestWater(w, {30, 15}, 0) == IVec2{-1, -1});
    CHECK(sim::nearestWater(w, {5, 5}, 0) == IVec2{5, 5}); // Wasser bleibt Wasser, ohne Suche
    nav.waterSearchRadius = 0;
    CHECK_FALSE(sim::findWaterPath(w, nav, {5, 5}, {30, 15}, s, path));
    nav.waterSearchRadius = 1;
    CHECK(sim::findWaterPath(w, nav, {5, 5}, {30, 15}, s, path)); // Wasser links der Mauer ist erreichbar

    // Defaults aus ships.json und die Zusage "160er-Karte erreicht die Grenze nie"
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.nav().maxNodes == 200000); // Devlog 106: 120000 was too little for the 768 map
    CHECK(defs.nav().waterSearchRadius == 48);
    sim::resetSimStats();
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), kDemoScenario, true, 30 * sim::kTicksPerMinute, 0);
    CHECK(hex16(r.hashEnd) == "6353b509c6960b22"); // Devlog 097: the AI builds the kite chain and sails for safflower, and the demo sails with four more wood for its tobacco farm. Before: d63caa6e38b7db63 · Devlog 096: the cigar maker moved the def indices of the villages, and the village sells cigars; the demo itself is unchanged. Before: 406c209cfa978480 · Devlog 095: new needs and recipes, the demo builds the kite chain. Before: b4f70dcd1cff0286 · Devlog 094: the kite maker moved the def indices of the villages; behaviour unchanged. Before: 184dbebc62c436fb · Devlog 093: the dye works moved the def indices of the villages; behaviour unchanged. Before: dc95d01fe6abee70 · Devlog 092: the paper mill moved the def indices of the villages; behaviour unchanged. Before: 90ae10e0082fdb55 · Devlog 091: safflower farm and field moved the def indices of the villages; behaviour unchanged. Before: 58843a2804517147 · Devlog 089: the new rule for residents (every good raises the limit, more walkers) and the new demo timeline. Before: 9f864eaba50e56a6 · Devlog 088: alpaca farm, pasture and hatter moved the def indices of the villages; behaviour unchanged. Before: abbdb198cf9967d7 · Devlog 087: the smokehouse moved the def indices of the villages; behaviour unchanged. Before: 8e915cf953ca255a · Devlog 086: food became fish and bread, the demo has one fisher less per stage. Before: dda7264df580699f · Devlog 085: the AI plans better and makes its own tools; the game itself is unchanged, see the --no-ai hash. Before: b86d6949dc7a077c · Devlog 084: two more buildings, as in 082. Before: 125ea8c6bc8103ba · Devlog 083: one more building, as in 082. Before: c6201b76beb45969 · Devlog 082: the mine moved the def indices of the villages; behaviour unchanged. Before: 527c972ef2849ae0 · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: 54f6bad557ec01fd · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: c3b904f63932ba79 · Devlog 076: mountain ranges and slightly larger small islands — a different map. Before: db5243f305e9f752 · Devlog 071: aa6f8b929b957eb4 · Start mit 20 Holz + Demo in Etappen (Devlog 065); Ausbaustufen + Raten nach dem Vorbild (Devlog 065): 77474dd0d515010b; Abholreihenfolge/Auslastung (Devlog 059): 3ae014a3897496bb; Markthaeuser/Logistik (Devlog 044): f8302b6a78946b38; Warenverteilung (Devlog 043): b9a54ad89716d61d; Nahrung/Bedarf nach dem Vorbild (Devlog 042): ba250e292b67e995; KI-Felder (Devlog 041): ace191ebcb6b1efd; Puffer-Deckel (Devlog 040): 393f62b2ef1ae9f2; KI-Anschluss/Bruecken (Devlog 039): 0b15989fcec9f0df; KI-Produktionsketten (Devlog 037): d46d4363444f21c5; KI-Markthaeuser: f53c7f5f2484c130; Arbeitsradius: 8c9e4b56a5662e4f; KI-Bautakt: 7c959a3dfb186abc; Fluesse+Bruecken: a842243a1ecb0c9a; M21: 666513704a7ecbb1; ohne Doerfer f751f902c8d74420; Rodung: 7c568185111f2488, M19: 1d31b5dadfe6c00f, M14: 36801cf12a4f7d9b
    CHECK(sim::simStats().navSearches > 0);
    CHECK(sim::simStats().navMaxNodes < static_cast<u64>(defs.nav().maxNodes) / 10); // 1 506 gemessen
}

TEST_CASE("m18: save v5 wird ueber die kette migriert (worldHash nur protokolliert), die aktuelle version bleibt hart") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(w, bdefs, kKontor, {1, 1}, 1, 1) != 0);
    w.player(1).money = 777;
    data::SaveMeta in;
    in.mapName = "Testsee";
    in.mapSize = {1, 1}; // wird ignoriert: geschrieben wird World::size
    const nlohmann::json doc = data::worldToJson(w, saveDefs, in);
    CHECK(doc["version"] == data::kSaveVersion);
    CHECK(doc["meta"]["mapName"] == "Testsee");
    CHECK(doc["meta"]["mapSize"][0] == 40);
    CHECK(doc["meta"]["mapSize"][1] == 12);

    // aktuelle Version rund: Name und Groesse kommen zurueck, nicht migriert
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK_FALSE(meta.migrated);
    CHECK(meta.mapName == "Testsee");
    CHECK(meta.mapSize == IVec2{40, 12});

    // v5-Dokument nachgestellt: Version 5, ohne die neuen meta-Felder
    nlohmann::json old = doc;
    old["version"] = 5;
    buildingsAsV10(old);
    old["meta"].erase("mapName");
    old["meta"].erase("mapSize");
    old["world"].erase("roads"); // v7-Feld gab es damals nicht (M19); die Kette 5->6->7 legt es wieder an
    sim::World r5;
    data::SaveMeta m5;
    REQUIRE(data::worldFromJson(old, saveDefs, r5, m5) == data::LoadError::None);
    CHECK(m5.migrated);
    CHECK(m5.mapName == "unbekannt");
    CHECK(m5.mapSize == IVec2{40, 12}); // aus world.size, nicht {0,0}
    CHECK(sim::worldHash(r5) == sim::worldHash(w));
    CHECK(old["version"] == 5); // das Dokument des Aufrufers bleibt unangetastet (Kopie auf dem Migrationspfad)

    // Migrationspfad: Struktur greift weiter, der gespeicherte Hash aber nicht
    nlohmann::json broken = old;
    broken["world"]["freeHead"] = 4000;
    sim::World untouched = makeFlatWorld(4, 4);
    const u64 hu = sim::worldHash(untouched);
    CHECK(data::worldFromJson(broken, saveDefs, untouched, m5) == data::LoadError::Corrupt);
    CHECK(sim::worldHash(untouched) == hu);
    nlohmann::json badHashOld = old;
    badHashOld["worldHash"] = "0000000000000000";
    sim::World r5b;
    CHECK(data::worldFromJson(badHashOld, saveDefs, r5b, m5) == data::LoadError::None); // nicht vergleichbar, nur protokolliert
    CHECK(m5.migrated);
    // ... auf der aktuellen Version dagegen hart wie immer
    nlohmann::json badHashNew = doc;
    badHashNew["worldHash"] = "0000000000000000";
    CHECK(data::worldFromJson(badHashNew, saveDefs, untouched, meta) == data::LoadError::HashMismatch);
    CHECK(sim::worldHash(untouched) == hu);
    // Range: 4 and the version after the current one are refused
    nlohmann::json v4 = doc, next = doc;
    v4["version"] = 4;
    next["version"] = data::kSaveVersion + 1;
    CHECK(data::worldFromJson(v4, saveDefs, untouched, meta) == data::LoadError::Version);
    CHECK(data::worldFromJson(next, saveDefs, untouched, meta) == data::LoadError::Version);
}

// Der echte Beleg fuer die Naht: ein mit dem v5-Schreiber erzeugter Stand (sim_headless --minutes 3 --save, vor dem
// Versionswechsel eingecheckt). Er pinnt bewusst auch die Def-IDs — aendern sich buildings.json/goods.json-IDs,
// faellt er mit UnknownId, und das ist dann eine Entscheidung, keine Ueberraschung.
TEST_CASE("m18: echter v5-spielstand aus dem archiv laedt migriert, saveInfo zeigt version und karte") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::SaveInfo info = data::saveInfo(kV5Fixture);
    REQUIRE(info.exists);
    CHECK(info.error == data::LoadError::None);
    CHECK(info.version == 5);
    CHECK(info.tick == 1800);
    CHECK(info.mapName == "unbekannt");
    CHECK(info.mapSize == IVec2{160, 160});

    sim::World w;
    data::SaveMeta meta;
    REQUIRE(data::loadGame(kV5Fixture, defs.saveDefs(), w, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(meta.mapName == "unbekannt");
    CHECK(meta.mapSize == IVec2{160, 160});
    CHECK(w.tick == 1800);
    CHECK(w.size == IVec2{160, 160});
    CHECK(w.islands.size() == 3);
    // Bis M18 der Hash des Schreibers (4650e9ff20b4084e). Seit M19 hashen Strassen als Tile-Bytes und die 106
    // Strassen-Slots sind tot: der migrierte Stand hat einen eigenen, festen Wert.
    CHECK(hex16(sim::worldHash(w)) == "cdbf7c187cc001f3"); // Devlog 089: the houses of the old savegame follow the new rule for residents (every good raises the limit, more walkers). Before: 36911ff1b868830d · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: 70348fae74d7a17e · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: 34cda15450442a10 · Devlog 071: the def of the stone road moved the def indices; behaviour unchanged. Before: b622504fd2fe4abf · M19: 64f3b5ae8e27c0c2; M20: 119263820b6f1f7a; M21 (trade/wait im Hash): 5bc7256dd0112d58 ; Devlog 044: zweiter Markthaus-Karren beim Laden ergaenzt
    // und er laeuft weiter wie ein frischer Stand
    const sim::SimDefs sd = defs.simDefs();
    for (int t = 0; t < 100; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.tick == 1900);

    // Erneut speichern schreibt die aktuelle Version mit dem uebernommenen Namen "unbekannt" — nichts wird geraten
    const std::string path = scratchFile("test_m18_resave.sav");
    REQUIRE(data::saveGame(path, w, defs.saveDefs(), meta));
    const data::SaveInfo again = data::saveInfo(path);
    CHECK(again.version == data::kSaveVersion);
    CHECK(again.mapName == "unbekannt");
    CHECK(again.mapSize == IVec2{160, 160});
    CHECK(again.tick == 1900);
    sim::World w2;
    data::SaveMeta m2;
    REQUIRE(data::loadGame(path, defs.saveDefs(), w2, m2) == data::LoadError::None);
    CHECK_FALSE(m2.migrated);
    CHECK(sim::worldHash(w2) == sim::worldHash(w));
    std::remove(path.c_str());
}

TEST_CASE("m18: container-version muss zum dokument passen; kartenname aus islands.json; peekMap") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.mapgen().name == "Small Sea");
    data::Defs::MapInfo info;
    REQUIRE(data::Defs::peekMap(kIslands512, info));
    CHECK(info.name == "Neuland");
    CHECK(info.size == IVec2{512, 512});
    CHECK(info.islands == 6);
    REQUIRE(data::Defs::peekMap(kDefsDir + "/islands.json", info));
    CHECK(info.name == "Small Sea");
    CHECK(info.size == IVec2{160, 160});
    CHECK(info.islands == 3);
    CHECK_FALSE(data::Defs::peekMap(kDefsDir + "/goods.json", info)); // keine Karte

    // Zusammengeklebt: v6-Payload in einem Container, dessen Header 5 sagt -> Corrupt (saveInfo und loadGame)
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    data::SaveMeta meta;
    meta.mapName = defs.mapgen().name;
    std::vector<u8> bytes = data::encodeSave(data::worldToJson(w, defs.saveDefs(), meta));
    bytes[8] = 5;
    const std::string path = scratchFile("test_m18_glued.sav");
    {
        std::ofstream f(path, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(data::saveInfo(path).error == data::LoadError::Corrupt);
    sim::World r;
    CHECK(data::loadGame(path, defs.saveDefs(), r, meta) == data::LoadError::Corrupt);
    std::remove(path.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------
// M19 — Strassen sind keine Gebaeude mehr: das Tile-Byte
// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("m19: tile bleibt 8 byte, roadOwner liegt im padding; hash-pass sieht roadOwner und roadType") {
    static_assert(sizeof(sim::Tile) == 8);
    static_assert(offsetof(sim::Tile, roadOwner) == 2);
    static_assert(offsetof(sim::Tile, building) == 4);

    sim::World w = makeFlatWorld(8, 8);
    const u64 h0 = sim::worldHash(w);
    const u64 t0 = sim::terrainHash(w);
    // The surface only counts where there is a road (Devlog 071); dirt does not change the hash of older worlds
    w.at(3, 3).roadType = sim::kRoadStone;
    CHECK(sim::worldHash(w) == h0);
    w.at(3, 3).roadType = sim::kRoadDirt;
    // roadOwner aendert den worldHash, nicht den terrainHash (Mapgen-Vertrag)
    w.at(3, 3).roadOwner = 1;
    const u64 h1 = sim::worldHash(w);
    CHECK(h1 != h0);
    CHECK(sim::terrainHash(w) == t0);
    // Position und Besitzer zaehlen
    w.at(3, 3).roadOwner = 2;
    CHECK(sim::worldHash(w) != h1);
    w.at(3, 3).roadOwner = 0;
    w.at(4, 3).roadOwner = 1;
    CHECK(sim::worldHash(w) != h1);
    w.at(4, 3).roadOwner = 0;
    CHECK(sim::worldHash(w) == h0);
}

TEST_CASE("m19: strasse und gebaeude schliessen sich aus, placeBuilding lehnt die strassen-def ab, placeAny verteilt") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(20, 20);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    REQUIRE(placeRoad(w, defs, {6, 6}));
    // Gebaeude oder Wald auf eine Strasse: Occupied — auch wenn nur ein Footprint-Tile die Strasse trifft
    CHECK(canPlace1(w, defs, kHouse, {6, 6}) == sim::PlaceError::Occupied);
    CHECK(canPlace1(w, defs, kHouse, {5, 5}) == sim::PlaceError::Occupied);
    CHECK(sim::canPlantForest(w, defs, {6, 6}, kP1) == sim::PlaceError::Occupied);
    // Strasse auf ein Gebaeude oder eine Strasse: Occupied
    CHECK(canPlace1(w, defs, kRoad, {1, 1}) == sim::PlaceError::Occupied);
    CHECK(canPlace1(w, defs, kRoad, {6, 6}) == sim::PlaceError::Occupied);
    CHECK(canPlace1(w, defs, kRoad, {7, 6}) != sim::PlaceError::Occupied);
    // placeBuilding mit Strassen-Def: 0, kein Tile beruehrt, kein Slot verbraucht
    const usize slots = w.buildings.size();
    CHECK(sim::placeBuilding(w, defs, kRoad, {8, 8}, 1, kP1) == 0);
    CHECK(w.at(8, 8).building == 0);
    CHECK(w.at(8, 8).roadOwner == 0);
    CHECK(w.buildings.size() == slots);
    // placeAny: Strasse -> Tile-Byte, Haus -> Building
    CHECK(sim::placeAny(w, defs, kRoad, {8, 8}, 1, kP1));
    CHECK(sim::roadOwnerAt(w, 8, 8) == kP1);
    CHECK(w.at(8, 8).building == 0);
    CHECK(w.buildings.size() == slots);
    CHECK(sim::placeAny(w, defs, kHouse, {10, 10}, 1, kP1));
    CHECK(w.buildings.size() == slots + 1);
    CHECK_FALSE(sim::placeAny(w, defs, kRoad, {10, 10}, 1, kP1)); // auf dem Haus
    CHECK_FALSE(sim::placeAny(w, defs, static_cast<u16>(defs.size()), {12, 12}, 1, kP1));
}

TEST_CASE("m19: abriss einer strasse trennt das netz; fremde strassen verbinden nichts und sind nicht abreissbar") {
    const auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);           // Footprint x 1..3, y 1..3
    for (i32 x = 4; x <= 10; ++x) REQUIRE(placeRoad(w, defs, {x, 2})); // eigene Strasse nach Osten
    REQUIRE(sim::placeRoad(w, {11, 2}, 2));                      // ... und eine fremde als Verlaengerung
    REQUIRE(sim::placeRoad(w, {12, 2}, 2));
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    auto reach = [&](i32 x, i32 y) { return rs.reach[static_cast<usize>(y) * 40 + static_cast<usize>(x)]; };
    CHECK(reach(4, 2) == 1);
    CHECK(reach(10, 2) == 1);
    CHECK(reach(11, 2) == 0); // fremd: verbindet nichts
    CHECK(reach(12, 2) == 0);
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, kP1, {10, 3}, {1, 1}));
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, 2, {10, 3}, {1, 1}));

    // Fremder Abriss: abgelehnt (NotOwner), Strasse steht noch
    const sim::Command foreign[1] = {sim::Demolish{{7, 2}}};
    sim::step(w, sd, foreign, 2);
    CHECK(sim::roadOwnerAt(w, 7, 2) == kP1);
    // Eigener Abriss: Luecke, alles dahinter faellt vom Netz
    const sim::Command own[1] = {sim::Demolish{{7, 2}}};
    sim::step(w, sd, own, kP1);
    CHECK(sim::roadOwnerAt(w, 7, 2) == 0);
    CHECK(w.at(7, 2).building == 0);
    sim::roadReach(w, defs, rs);
    CHECK(reach(6, 2) == 1);
    CHECK(reach(8, 2) == 0);
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, kP1, {10, 3}, {1, 1}));
    // Abriss auf leerem Tile: nichts passiert, kein Absturz
    const sim::Command empty[1] = {sim::Demolish{{20, 8}}};
    sim::step(w, sd, empty, kP1);
    // Strasse neu setzen per Command schliesst die Luecke wieder
    const sim::Command rebuild[1] = {sim::PlaceBuilding{kRoad, {7, 2}}};
    sim::step(w, sd, rebuild, kP1);
    CHECK(sim::roadOwnerAt(w, 7, 2) == kP1);
    sim::roadReach(w, defs, rs);
    CHECK(reach(10, 2) == 1);
}

TEST_CASE("m19: save v7 — strassen als eigenes rle-feld, round-trip bitgleich, pruefungen greifen") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(w, bdefs, kKontor, {1, 1}, 1, 1) != 0);
    // Muster: ein Lauf ueber das Zeilenende, ein Einzeltile, zwei Parteien nebeneinander
    for (i32 x = 37; x < 40; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, 1));
    for (i32 x = 0; x < 3; ++x) REQUIRE(sim::placeRoad(w, {x, 4}, 1)); // Zeile 4: Zeilen 1..3 gehoeren dem Kontor
    REQUIRE(sim::placeRoad(w, {20, 6}, 1));
    REQUIRE(sim::placeRoad(w, {21, 6}, 2));
    REQUIRE(sim::placeRoad(w, {22, 6}, 2));
    data::SaveMeta in;
    const nlohmann::json doc = data::worldToJson(w, saveDefs, in);
    CHECK(doc["version"] == data::kSaveVersion); // war 7 (M19)
    REQUIRE(doc["world"].contains("roads"));
    const nlohmann::json& roads = doc["world"]["roads"];
    REQUIRE(roads.is_array());
    CHECK(roads.size() % 2 == 0);
    i64 covered = 0;
    for (usize k = 1; k < roads.size(); k += 2) covered += roads[k].get<i64>();
    CHECK(covered == 40 * 12);
    CHECK(roads.size() == 2 * 6); // 0 | 1 (37,3..2,4 — *ein* Lauf ueber das Zeilenende) | 0 | 1 (20,6) | 2 | 0
    for (const nlohmann::json& b : doc["world"]["buildings"])
        if (b.is_object() && b.contains("def")) CHECK(b["def"] != "road");

    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK_FALSE(meta.migrated);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(sim::roadOwnerAt(r, 39, 3) == 1);
    CHECK(sim::roadOwnerAt(r, 0, 4) == 1);
    CHECK(sim::roadOwnerAt(r, 3, 4) == 0);
    CHECK(sim::roadOwnerAt(r, 21, 6) == 2);
    CHECK(sim::roadOwnerAt(r, 23, 6) == 0);

    // Pruefungen -> Corrupt, Zielwelt bleibt unangetastet
    sim::World untouched = makeFlatWorld(4, 4);
    const u64 hu = sim::worldHash(untouched);
    nlohmann::json noRoads = doc;
    noRoads["world"].erase("roads");
    CHECK(data::worldFromJson(noRoads, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    nlohmann::json badOwner = doc;
    badOwner["world"]["roads"] = nlohmann::json::array({sim::kMaxPlayers + 1, 480});
    CHECK(data::worldFromJson(badOwner, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    nlohmann::json shortRun = doc;
    shortRun["world"]["roads"] = nlohmann::json::array({0, 479});
    CHECK(data::worldFromJson(shortRun, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    nlohmann::json longRun = doc;
    longRun["world"]["roads"] = nlohmann::json::array({0, 481});
    CHECK(data::worldFromJson(longRun, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    nlohmann::json odd = doc;
    odd["world"]["roads"] = nlohmann::json::array({0, 480, 1});
    CHECK(data::worldFromJson(odd, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    nlohmann::json onBuilding = doc;
    onBuilding["world"]["roads"] = nlohmann::json::array({1, 480}); // Strasse ueberall — auch unter dem Kontor
    CHECK(data::worldFromJson(onBuilding, saveDefs, untouched, meta) == data::LoadError::Corrupt);
    CHECK(sim::worldHash(untouched) == hu);
    // gefaelschter Hash bleibt auf der aktuellen Version hart
    nlohmann::json badHash = doc;
    badHash["worldHash"] = "0000000000000000";
    CHECK(data::worldFromJson(badHash, saveDefs, untouched, meta) == data::LoadError::HashMismatch);
}

// Der echte Beleg fuer die Strassen-Migration: ein mit dem v6-Schreiber erzeugter Stand (sim_headless --minutes 3 --save
// am Stand 19.1, Strassen noch als Gebaeude). Wie der v5-Fixture pinnt er die Def-IDs mit.
TEST_CASE("m19: echter v6-spielstand (strassen als gebaeude) wird nach v7 migriert — slots tot, handles stabil") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const std::string kV6Fixture = std::string(NEULAND_SOURCE_DIR) + "/tests/fixtures/v6_demo.sav";
    const data::SaveInfo info = data::saveInfo(kV6Fixture);
    REQUIRE(info.exists);
    CHECK(info.version == 6);
    CHECK(info.tick == 1800);
    CHECK(info.mapName == "Kleine See");

    // Rohdokument: Strassen-Gebaeude zaehlen, damit der Vergleich nicht an einer Zahl aus dem Kopf haengt
    std::ifstream f(kV6Fixture, std::ios::binary);
    REQUIRE(f.good());
    const std::vector<u8> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    nlohmann::json raw;
    int containerVersion = 0;
    REQUIRE(data::decodeSave(bytes, raw, &containerVersion) == data::LoadError::None);
    CHECK(containerVersion == 6);
    CHECK_FALSE(raw["world"].contains("roads"));
    usize roadBuildings = 0, liveBuildings = 0;
    for (const nlohmann::json& b : raw["world"]["buildings"])
        if (b.is_object() && b.contains("def")) { ++liveBuildings; roadBuildings += b["def"] == "road"; }
    CHECK(roadBuildings == 106);
    CHECK(liveBuildings == 82 + 106);

    sim::World w;
    data::SaveMeta meta;
    REQUIRE(data::loadGame(kV6Fixture, defs.saveDefs(), w, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(meta.mapName == "Kleine See");
    CHECK(w.tick == 1800);
    usize roadTiles = 0;
    for (const sim::Tile& t : w.tiles) roadTiles += t.roadOwner != 0;
    CHECK(roadTiles == roadBuildings);
    usize living = 0, dead = 0;
    for (usize h = 1; h < w.buildings.size(); ++h) (w.buildings[h].alive ? living : dead)++;
    CHECK(living == liveBuildings - roadBuildings);
    CHECK(dead == roadBuildings);
    CHECK(w.buildings.size() == raw["world"]["buildings"].size()); // kein Handle-Remap
    // Free-List: laeuft genau durch die toten Slots, jeden einmal, und endet bei 0
    std::vector<u8> seen(w.buildings.size(), 0);
    usize chain = 0;
    for (sim::BuildingHandle h = w.freeHead; h != 0; h = w.buildings[h].next) {
        REQUIRE(h < w.buildings.size());
        REQUIRE_FALSE(w.buildings[h].alive);
        REQUIRE_FALSE(seen[h]);
        seen[h] = 1;
        ++chain;
    }
    CHECK(chain == dead);
    // Karren und Kontore zeigen weiter auf lebende Gebaeude; kein Strassen-Tile traegt ein Gebaeude
    for (const sim::Cart& c : w.carts) CHECK(w.building(c.home) != nullptr);
    for (const sim::Island& isl : w.islands)
        for (const sim::IslandCity& c : isl.cities)
            if (c.kontor != 0) CHECK(w.building(c.kontor) != nullptr);
    for (const sim::Tile& t : w.tiles)
        if (t.roadOwner != 0) CHECK(t.building == 0);
    // Derselbe Weltzustand wie der migrierte v5-Fixture (gleiche Demo, gleicher Tick) — und ein fester Wert
    CHECK(hex16(sim::worldHash(w)) == "cdbf7c187cc001f3"); // Devlog 089: the houses of the old savegame follow the new rule for residents (every good raises the limit, more walkers). Before: 36911ff1b868830d · Devlog 081: most residents ever are hashed; behaviour unchanged. Before: 70348fae74d7a17e · Devlog 080: ore deposits are hashed; behaviour unchanged. Before: 34cda15450442a10 · Devlog 071: the def of the stone road moved the def indices; behaviour unchanged. Before: b622504fd2fe4abf · M19: 64f3b5ae8e27c0c2; M20: 119263820b6f1f7a; M21 (trade/wait im Hash): 5bc7256dd0112d58 ; Devlog 044: zweiter Markthaus-Karren beim Laden ergaenzt

    // Laeuft weiter und speichert als aktuelle Version rund
    const sim::SimDefs sd = defs.simDefs();
    for (int t = 0; t < 100; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.tick == 1900);
    const std::string path = scratchFile("test_m19_resave.sav");
    REQUIRE(data::saveGame(path, w, defs.saveDefs(), meta));
    const data::SaveInfo again = data::saveInfo(path);
    CHECK(again.version == data::kSaveVersion);
    CHECK(again.mapName == "Kleine See");
    sim::World w2;
    data::SaveMeta m2;
    REQUIRE(data::loadGame(path, defs.saveDefs(), w2, m2) == data::LoadError::None);
    CHECK_FALSE(m2.migrated);
    CHECK(sim::worldHash(w2) == sim::worldHash(w));
    std::remove(path.c_str());
}

// --- M23.1: Tiefensortierung des SpriteBatch (gfx/sprite_sort.h, Devlog 049) ---------------------------------------

TEST_CASE("m23: depthKey ist ordnungstreu ueber alle tiefenbaender") {
    // Die Tiefen des Spiels — Status-Icons ueber der Szene (1e6, game_render3d.cpp), darueber die HUD-Schichten —
    // plus die Raender des Zahlenraums und eng benachbarte Werte, wie sie der Sprite-Renderer bis Devlog 054
    // erzeugte (Viertel- und Tausendstelschritte, grosse negative Baender).
    constexpr f32 kHud = 2e6f; // ui::kHudDepth (hud.h nicht einziehen: die Zahl ist die Vereinbarung)
    std::vector<f32> depths = {-1e5f - 0.5f, -1e5f,  -1e5f + 0.25f, -1e5f + 0.5f, 9.75f,  10.f,     10.5f,  11.5f, 10.5f + 0.001f,
                               11.f,         11.25f, 11.251f,       1e6f - 3.f,   1e6f - 2.f, 1e6f - 1.f, 1e6f,
                               -1.f,         -0.f,   0.f,           1.f,          3.4e38f, -3.4e38f, 0.25f,  -0.25f};
    for (u32 layer : {0u, 1u, 2u, 3u, 10u, 11u, 12u})
        for (u32 base : {0u, 10u, 20u}) depths.push_back(kHud + static_cast<f32>(layer + base));
    for (const f32 a : depths)
        for (const f32 b : depths) {
            INFO("a=", a, " b=", b);
            CHECK((a < b) == (gfx::depthKey(a) < gfx::depthKey(b)));
            CHECK((a == b) == (gfx::depthKey(a) == gfx::depthKey(b)));
        }
    CHECK(gfx::depthKey(-0.f) == gfx::depthKey(0.f)); // stable_sort sah beide als gleich — der Schluessel auch
}

TEST_CASE("m23: radixSortStable == stable_sort (orakel), gleichstand bleibt einfuegereihenfolge") {
    Rng rng(20260920);
    auto oracle = [](const std::vector<gfx::SortItem>& in) {
        std::vector<gfx::SortItem> out = in;
        std::stable_sort(out.begin(), out.end(), [](const gfx::SortItem& a, const gfx::SortItem& b) { return a.key < b.key; });
        return out;
    };
    auto run = [&](std::vector<gfx::SortItem> in) {
        const std::vector<gfx::SortItem> want = oracle(in);
        std::vector<gfx::SortItem> scratch(in.size());
        const gfx::SortItem* got = gfx::radixSortStable(in.data(), scratch.data(), static_cast<u32>(in.size()));
        REQUIRE(want.size() == in.size());
        for (usize i = 0; i < want.size(); ++i) {
            INFO("i=", i);
            REQUIRE(got[i].key == want[i].key);
            REQUIRE(got[i].idx == want[i].idx); // Gleichstand: dieselbe Reihenfolge wie stable_sort
        }
    };
    // HUD-Muster: 13 Schluessel, je ~100 Sprites in Einfuegereihenfolge, dazwischen stetige Entity-Tiefen
    for (const u32 n : {0u, 1u, 2u, 255u, 256u, 257u, 5000u}) {
        std::vector<gfx::SortItem> in;
        in.reserve(n);
        for (u32 i = 0; i < n; ++i) {
            const u32 r = rng.next() % 3;
            f32 d;
            if (r == 0) d = 2e6f + static_cast<f32>(rng.next() % 13);                         // HUD-Layer, exakte Gleichstaende
            else if (r == 1) d = static_cast<f32>(rng.next() % 320) + 0.25f * static_cast<f32>(rng.next() % 4) + 0.0925f; // eng gestaffelt
            else d = (rng.next() % 2) ? -1e5f : -1e5f - 0.5f;                                 // zwei Baender: Massen-Gleichstand
            in.push_back({gfx::depthKey(d), i});
        }
        run(in);
    }
    // Alle gleich: Identitaet
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 1000; ++i) in.push_back({gfx::depthKey(-1e5f), i}); run(in); }
    // Nur ein Byte variiert: drei der vier Passes werden uebersprungen, das Ergebnis muss trotzdem stimmen
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 3000; ++i) in.push_back({0xAABBCC00u | (rng.next() & 0xFFu), i}); run(in); }
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 3000; ++i) in.push_back({0x00CC00AAu | ((rng.next() & 0xFFu) << 16), i}); run(in); }
    // Voll zufaellige Schluessel, alle vier Passes aktiv
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 20000; ++i) in.push_back({rng.next(), i}); run(in); }
}

TEST_CASE("m19: def-validierung — eine strasse mit gebaeude-eigenschaften wird auf die strassen-regel gezwungen") {
    // Kopie der echten Defs, road-Def mit Extras — geladen ueber denselben Pfad wie das Spiel
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(NEULAND_SOURCE_DIR) / "build" / "test_m19_defs";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    fs::copy(fs::path(kDefsDir), dir, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    nlohmann::json j;
    {
        std::ifstream in(dir / "buildings.json");
        REQUIRE(in.good());
        in >> j;
    }
    bool patched = false;
    for (nlohmann::json& b : j["buildings"])
        if (b.value("id", "") == "road") {
            b["footprint"] = {2, 2};
            b["carts"] = 3;
            b["upkeep"] = 1.5;
            b["production"] = {{"output", {{"good", "wood"}, {"amount", 1}}}, {"cycleTicks", 50}};
            b["hub"] = true;
            b["storage"] = 50;
            b["radius"] = 4;
            patched = true;
        }
    REQUIRE(patched);
    {
        std::ofstream out(dir / "buildings.json");
        out << j.dump(1);
    }
    data::Defs defs;
    REQUIRE(defs.load(dir.string()));
    const int road = defs.buildingIndex("road");
    REQUIRE(road >= 0);
    const sim::BuildingDef& d = defs.buildings()[static_cast<usize>(road)];
    CHECK(d.road);
    CHECK(d.footprint == IVec2{1, 1});
    CHECK(d.carts == 0);
    CHECK(d.upkeepH == 0);
    CHECK_FALSE(d.production.active());
    CHECK_FALSE(d.hub);
    CHECK(d.storage == 0);
    CHECK(d.radius == 0);
    CHECK(d.cost.money == 5); // was Strassen behalten: Kosten, Terrain, Sprite, Kategorie
    fs::remove_all(dir, ec);
}

TEST_CASE("defs: inputBuffer unter dem zyklusbedarf wird auf den bedarf angehoben") {
    // Seit dem Deckel (Devlog 040) holt der Karren nur, was in den Puffer passt. Waere der Puffer kleiner als der
    // Bedarf eines Zyklus, koennte der Betrieb nie starten (production.cpp verlangt inStock[k] >= inputs[k].second)
    // — vorher rettete ihn das Ueberschiessen. Der Loader hebt deshalb an, statt still zu blockieren.
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(NEULAND_SOURCE_DIR) / "build" / "test_inbuf_defs";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    fs::copy(fs::path(kDefsDir), dir, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    nlohmann::json j;
    {
        std::ifstream in(dir / "buildings.json");
        REQUIRE(in.good());
        in >> j;
    }
    bool patched = false;
    for (nlohmann::json& b : j["buildings"])
        if (b.value("id", "") == "bakery") {
            b["production"]["input"] = {{"flour", 5}}; // Bedarf 5 bei Default-Puffer 4
            patched = true;
        }
    REQUIRE(patched);
    {
        std::ofstream out(dir / "buildings.json");
        out << j.dump(1);
    }
    data::Defs defs;
    REQUIRE(defs.load(dir.string()));
    const sim::BuildingDef& bakery = defs.buildings()[static_cast<usize>(defs.buildingIndex("bakery"))];
    CHECK(bakery.inputBuffer == 5);
    fs::remove_all(dir, ec);

    // Die ausgelieferten Defs erfuellen die Invariante ohne Anhebung — die Werft trifft sie exakt (Puffer 12,
    // Bedarf 12 Holz / 8 Stoff), alle uebrigen brauchen 1 je Zyklus.
    data::Defs shipped;
    REQUIRE(shipped.load(kDefsDir));
    for (const sim::BuildingDef& d : shipped.buildings())
        for (const sim::GoodAmount& in : d.production.inputs) CHECK(d.inputBuffer >= in.second);
    CHECK(shipped.buildings()[static_cast<usize>(shipped.buildingIndex("shipyard"))].inputBuffer == 12);
}

TEST_CASE("m19: minimap — strassen-tile ist ein tile-byte und bleibt klasse Road") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(8, 8);
    REQUIRE(sim::placeRoad(w, {2, 2}, 1));
    REQUIRE(sim::placeRoad(w, {3, 2}, 2)); // fremde Strasse: dieselbe Klasse
    using C = ui::MinimapClass;
    CHECK(ui::minimapTileClass(w, defs, 2, 2) == C::Road);
    CHECK(ui::minimapTileClass(w, defs, 3, 2) == C::Road);
    CHECK(ui::minimapTileClass(w, defs, 4, 2) == C::Grass);
    ui::MinimapImage img;
    ui::minimapClasses(w, defs, 1, img);
    CHECK(img.cls[2 * 8 + 2] == C::Road);
    CHECK(img.cls[2 * 8 + 4] == C::Grass);
}

