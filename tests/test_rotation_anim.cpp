// Sim-Tests: test_rotation_anim (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

#include "game/workers.h"

TEST_CASE("m23: rotFootprint transponiert nur bei ungerader drehung, footprintOf liest die gebaeude-drehung") {
    const IVec2 werft{3, 2}, quad{2, 2};
    CHECK(sim::rotFootprint(werft, 0) == IVec2{3, 2});
    CHECK(sim::rotFootprint(werft, 1) == IVec2{2, 3});
    CHECK(sim::rotFootprint(werft, 2) == IVec2{3, 2});
    CHECK(sim::rotFootprint(werft, 3) == IVec2{2, 3});
    for (u8 r = 0; r < 4; ++r) CHECK(sim::rotFootprint(quad, r) == quad); // quadratisch = drehinvariant (haelt den Hash)
    // Zweimal dieselbe Vierteldrehung ist wieder die Ausgangsform, und die Flaeche bleibt in jeder Stufe gleich
    for (u8 r = 0; r < 4; ++r) {
        CHECK(sim::rotFootprint(sim::rotFootprint(werft, r), r) == werft);
        const IVec2 f = sim::rotFootprint(werft, r);
        CHECK(f.x * f.y == werft.x * werft.y);
    }
    // footprintOf zieht die Drehung aus dem Gebaeude, nicht aus der Def
    const std::vector<sim::BuildingDef> defs = makeRotDefs();
    sim::Building b;
    b.def = kHouse;
    CHECK(sim::footprintOf(defs, b) == IVec2{3, 2});
    b.rot = 1;
    CHECK(sim::footprintOf(defs, b) == IVec2{2, 3});
}

TEST_CASE("m23: gedrehte werft belegt das transponierte rechteck — canPlace, tiles, abriss") {
    const std::vector<sim::BuildingDef> defs = makeRotDefs();
    sim::World w = makeFlatWorld(24, 16);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, kP1) != 0); // Bauradius

    // Gesetzt wird mit rot 1: origin bleibt oben-links, belegt sind 2x3 Tiles
    const IVec2 at{6, 6};
    REQUIRE(sim::canPlace(w, defs, kHouse, at, kP1, false, nullptr, 1) == sim::PlaceError::None);
    const sim::BuildingHandle h = sim::placeBuilding(w, defs, kHouse, at, 1, kP1, 1);
    REQUIRE(h != 0);
    CHECK(w.buildings[h].rot == 1);
    CHECK(sim::footprintOf(defs, w.buildings[h]) == IVec2{2, 3});
    CHECK(occupiedTiles(w, h).size() == 6);
    for (i32 dy = 0; dy < 3; ++dy)
        for (i32 dx = 0; dx < 2; ++dx) CHECK(w.at(at.x + dx, at.y + dy).building == h);
    CHECK(w.at(at.x + 2, at.y).building == 0); // die dritte Spalte gehoert der *ungedrehten* Werft, nicht dieser

    // Die Drehung entscheidet ueber Passen und Nicht-Passen: eine 2 Tiles breite Luecke nimmt nur rot 1/3
    sim::World gap = makeFlatWorld(24, 16);
    REQUIRE(sim::placeBuilding(gap, defs, kKontor, {2, 2}, 1, kP1) != 0);
    for (i32 y = 5; y < 10; ++y) gap.at(8, y).terrain = sim::Terrain::Mountain; // Wand rechts der Luecke
    CHECK(sim::canPlace(gap, defs, kHouse, {6, 6}, kP1, false, nullptr, 0) == sim::PlaceError::BadTerrain); // 3 breit passt nicht
    CHECK(sim::canPlace(gap, defs, kHouse, {6, 6}, kP1, false, nullptr, 1) == sim::PlaceError::None);       // 2 breit passt
    CHECK(sim::canPlace(gap, defs, kHouse, {6, 6}, kP1, false, nullptr, 3) == sim::PlaceError::None);

    // Abriss gibt genau die belegten Tiles frei — mit der Def-Groesse gerechnet bliebe eine Spalte haengen
    REQUIRE(sim::demolish(w, defs, h));
    CHECK(occupiedTiles(w, h).empty());
    for (i32 dy = 0; dy < 3; ++dy)
        for (i32 dx = 0; dx < 2; ++dx) CHECK(w.at(at.x + dx, at.y + dy).building == 0);
}

TEST_CASE("m23: PlaceBuilding traegt die drehung, und die drehung liegt im worldHash") {
    const std::vector<sim::BuildingDef> defs = makeRotDefs();
    auto build = [&](u8 rot) {
        sim::World w = makeFlatWorld(24, 16);
        sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, kP1);
        const sim::Command cmds[1] = {sim::PlaceBuilding{kHouse, {6, 6}, rot}};
        sim::step(w, sim::BuildingDefs(defs), cmds, kP1);
        return w;
    };
    const sim::World a = build(0), b = build(1), a2 = build(0);
    const sim::Building* ba = a.buildingAt(6, 6);
    const sim::Building* bb = b.buildingAt(6, 6);
    REQUIRE(ba);
    REQUIRE(bb);
    CHECK(ba->rot == 0);
    CHECK(bb->rot == 1);
    // Gegentest (PLAN.md: zu jeder Determinismuszusage gehoert einer): dieselbe Command-Liste, nur die Drehung
    // anders => *anderer* Hash. Sonst zeigte die Wiederholung darunter nur, dass der Hash nichts bemerkt.
    CHECK(sim::worldHash(a) != sim::worldHash(b));
    CHECK(sim::worldHash(a) == sim::worldHash(a2)); // und gleiche Eingabe bleibt gleich
}

TEST_CASE("m23: save-rundlauf rekonstruiert tile::building einer gedrehten werft") {
    // data/save.cpp baut Tile::building beim Laden aus dem Footprint neu auf. Ohne die Drehung belegte die
    // geladene Welt ein anderes Rechteck als die gespeicherte — bei einer 3x2-Werft faellt das sofort auf.
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const data::SaveDefs saveDefs = defs.saveDefs();
    const i32 shipyard = defs.buildingIndex("shipyard");
    REQUIRE(shipyard >= 0);
    REQUIRE(bd[static_cast<usize>(shipyard)].footprint == IVec2{3, 2}); // sonst prueft der Test nichts

    sim::World w = makeFlatWorld(24, 16);
    for (i32 y = 0; y < w.size.y; ++y) { // Kueste fuer coast=true
        w.at(11, y).terrain = sim::Terrain::Water;
        w.at(11, y).island = 0;
    }
    const sim::BuildingHandle h = sim::placeBuilding(w, bd, static_cast<u16>(shipyard), {9, 6}, 1, kP1, 1);
    REQUIRE(h != 0);
    REQUIRE(sim::footprintOf(bd, w.buildings[h]) == IVec2{2, 3});
    const u64 h0 = sim::worldHash(w);

    sim::World r;
    data::SaveMeta meta;
    const nlohmann::json doc = data::worldToJson(w, saveDefs, {});
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == h0);
    CHECK(r.buildings[h].rot == 1);
    CHECK(sameTileBuildings(w, r));
}

TEST_CASE("m23: buildRotSteps — richtungslos gar nicht, drehsymmetrisch zwei stufen, sonst vier") {
    // Strasse und Feld sind richtungslos: drehen waere ein Nullbild.
    CHECK(neuland::buildRotSteps(false, IVec2{1, 1}, true) == 1);
    CHECK(neuland::buildRotSteps(true, IVec2{1, 1}, true) == 1);
    // Sieht ein Gebaeude nach 180 Grad wieder gleich aus, gibt es nur zwei sichtbare Stufen, damit jeder
    // Tastendruck etwas aendert. Seit Devlog 054 uebergibt das Spiel hier immer `true`: ein 3D-Modell zeigt aus
    // jeder Richtung eine andere Seite.
    CHECK(neuland::buildRotSteps(false, IVec2{2, 2}, false) == 2);
    CHECK(neuland::buildRotSteps(true, IVec2{2, 2}, false) == 4);
    // Nicht quadratisch: die Drehung aendert die belegte Flaeche, also immer vier Stufen.
    CHECK(neuland::buildRotSteps(false, IVec2{3, 2}, false) == 4);
    CHECK(neuland::buildRotSteps(true, IVec2{3, 2}, false) == 4);
}

TEST_CASE("m23: die zwei zyklen laufen rund, clampRot holt eine stehengebliebene drehung ein") {
    BuildMode bm; // select() bleibt aussen vor: es haengt am Renderpfad, der Zyklus nicht
    CHECK(bm.rot() == 0);
    for (int k = 1; k <= 4; ++k) { // vier Stufen: nach vier Schritten wieder am Anfang
        bm.rotate(+1, 4);
        CHECK(bm.rot() == k % 4);
    }
    bm.rotate(-1, 4);
    CHECK(bm.rot() == 3); // rueckwaerts ueber die Null
    // Zwei Stufen pendeln zwischen 0 und 1 — nicht zwischen 0 und 2, das waere ohne Ansichten das Basis-Sprite
    bm.clampRot(2);
    CHECK(bm.rot() == 1);
    bm.rotate(+1, 2);
    CHECK(bm.rot() == 0);
    bm.rotate(-1, 2);
    CHECK(bm.rot() == 1);
    // Richtungslos: die Drehung faellt weg und bleibt weg
    bm.rotate(+1, 1);
    CHECK(bm.rot() == 1);
    bm.clampRot(1);
    CHECK(bm.rot() == 0);
}

TEST_CASE("m23: alte settings.json zieht das tempo auf bild hoch/runter, damit , und . frei werden") {
    using namespace neuland::keymap;
    // Eine Datei von vor M23.5: kein buildRotate*, Tempo noch auf `.`/`,`, Kartendrehung mit Zweitbelegung.
    nlohmann::json old = toJson(defaults());
    old.erase("buildRotateLeft");
    old.erase("buildRotateRight");
    old["faster"] = nlohmann::json::array({".", ""});
    old["slower"] = nlohmann::json::array({",", ""});
    old["rotateLeft"] = nlohmann::json::array({"Q", "Bild hoch"});
    old["rotateRight"] = nlohmann::json::array({"E", "Bild runter"});

    Keymap km = defaults();
    fromJson(old, km);
    // `,`/`.` gehoeren jetzt der Gebaeude-Drehung — ohne die Migration waeren sie doppelt belegt und das
    // Tempo stumm, weil actionFor die erste Aktion nimmt.
    CHECK(actionFor(km, SDLK_COMMA) == Action::BuildRotateLeft);
    CHECK(actionFor(km, SDLK_PERIOD) == Action::BuildRotateRight);
    CHECK(km.at(0, Action::Faster) == SDLK_PAGEUP);
    CHECK(km.at(0, Action::Slower) == SDLK_PAGEDOWN);
    CHECK(bound(km, Action::RotateLeft, SDLK_PAGEUP) == false); // bind() hat die Zweitbelegung geraeumt
    CHECK(bound(km, Action::RotateRight, SDLK_PAGEDOWN) == false);
    CHECK(km.at(0, Action::RotateLeft) == SDLK_Q); // Q/E bleiben
    for (neuland::usize i = 0; i < kActionCount; ++i)
        CHECK(conflicts(km, km.at(0, static_cast<Action>(i)), static_cast<Action>(i)).empty());

    // Wer das Tempo selbst umbelegt hat, behaelt seine Wahl — dann ist `,`/`.` ohnehin frei.
    nlohmann::json custom = old;
    custom["faster"] = nlohmann::json::array({"F", ""});
    custom["slower"] = nlohmann::json::array({"G", ""});
    Keymap km2 = defaults();
    fromJson(custom, km2);
    CHECK(km2.at(0, Action::Faster) == SDLK_F);
    CHECK(km2.at(0, Action::Slower) == SDLK_G);
    CHECK(actionFor(km2, SDLK_COMMA) == Action::BuildRotateLeft);

    // Eine schon neue Datei wird nicht noch einmal migriert
    nlohmann::json now = toJson(defaults());
    now["faster"] = nlohmann::json::array({"F", ""});
    Keymap km3 = defaults();
    fromJson(now, km3);
    CHECK(km3.at(0, Action::Faster) == SDLK_F);
}

// --- Animationen (Devlog 045, seit Devlog 053 die Rotoren der 3D-Modelle) -----------------------------
// Reiner Ansichtscode, deshalb steht hier nur Arithmetik: Wert -> Phase, Fortschritt -> Phase (game/anim.h).

TEST_CASE("anim: animPhase ist periodisch und faengt entartete perioden ab") {
    CHECK(neuland::animPhase(0.f, 0.45f) == doctest::Approx(0.f));
    CHECK(neuland::animPhase(0.45f, 0.45f) == doctest::Approx(0.f)); // volle Periode = wieder am Anfang
    CHECK(neuland::animPhase(0.225f, 0.45f) == doctest::Approx(0.5f));
    CHECK(neuland::animPhase(1.35f, 0.45f) == doctest::Approx(0.f));
    CHECK(neuland::animPhase(-0.1f, 1.f) == doctest::Approx(0.9f));
    CHECK(neuland::animPhase(5.f, 0.f) == doctest::Approx(0.f)); // Periode 0: kein Nulldivisions-NaN
    CHECK(neuland::animPhase(5.f, -2.f) == doctest::Approx(0.f));
    for (int i = -30; i <= 30; ++i) {
        const f32 p = neuland::animPhase(static_cast<f32>(i) * 0.37f, 0.6f);
        CHECK(p >= 0.f);
        CHECK(p < 1.f);
    }
}

TEST_CASE("anim: workPhase folgt dem produktionsfortschritt") {
    sim::Building b;
    b.status = sim::WorkStatus::Working;
    b.efficiency = 100;
    const i32 cycleTicks = 40; // goal = 4000
    const f32 goal = static_cast<f32>(cycleTicks) * static_cast<f32>(sim::kProgressScale);

    b.progress = 0;
    CHECK(workPhase(b, cycleTicks, 4.f, 0.f) == doctest::Approx(0.f));
    b.progress = static_cast<u32>(goal / 8.f); // 1/8 Zyklus, 4 Umlaeufe -> halber Umlauf
    CHECK(workPhase(b, cycleTicks, 4.f, 0.f) == doctest::Approx(0.5f));
    b.progress = static_cast<u32>(goal / 4.f); // 1/4 Zyklus -> voller Umlauf -> wieder 0
    CHECK(workPhase(b, cycleTicks, 4.f, 0.f) == doctest::Approx(0.f));
    b.progress = static_cast<u32>(goal / 2.f);
    CHECK(workPhase(b, cycleTicks, 1.f, 0.f) == doctest::Approx(0.5f));

    // Innerhalb eines Umlaufs monoton
    f32 prev = -1.f;
    for (u32 p = 0; p < static_cast<u32>(goal) / 4; p += 25) {
        b.progress = p;
        const f32 ph = workPhase(b, cycleTicks, 4.f, 0.f);
        CHECK(ph > prev);
        prev = ph;
    }

    // alpha glaettet innerhalb des Ticks — aber nur, solange wirklich gearbeitet wird
    b.progress = 0;
    CHECK(workPhase(b, cycleTicks, 1.f, 1.f) == doctest::Approx(100.f / goal));
    b.status = sim::WorkStatus::MissingInput;
    CHECK(workPhase(b, cycleTicks, 1.f, 1.f) == doctest::Approx(0.f));

    // Gebaeude ohne Produktion (Kontor, Wohnhaus): keine Phase, keine Nulldivision
    b.status = sim::WorkStatus::Working;
    CHECK(workPhase(b, 0, 4.f, 0.5f) == doctest::Approx(0.f));
}

TEST_CASE("anim: muehlenphase steht still, wenn die muehle nicht mahlt") {
    // Der Beweis, dass die Animation keinen eigenen Zustand braucht: Building::progress *ist* die Phase.
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle mill = place1(w, defs, kMill, {6, 1}, 1);
    REQUIRE(mill != 0);
    for (i32 x = 4; x <= 7; ++x) placeRoad(w, defs, {x, 3});
    w.buildings[mill].inStock[0] = 2; // Getreide direkt in den Eingangspuffer, ohne Farm und Karren

    run(w, defs, 20); // halber Zyklus (cycleTicks 40, efficiency 100)
    CHECK(w.buildings[mill].status == sim::WorkStatus::Working);
    CHECK(w.buildings[mill].progress == 2000);
    const f32 half = workPhase(w.buildings[mill], defs[kMill].production.cycleTicks, 1.f, 0.f);
    CHECK(half == doctest::Approx(0.5f));

    // Strasse kappen: die Muehle faellt aus dem Betrieb, progress bleibt mitten im Zyklus stehen — und mit
    // ihm die Fluegel. Genau das will man sehen: sie springen nicht auf Bild 0 zurueck.
    REQUIRE(sim::removeRoad(w, {5, 3}));
    run(w, defs, 30);
    CHECK(w.buildings[mill].status == sim::WorkStatus::NoRoad); // Hub in Reichweite, aber kein Strassenweg dorthin
    CHECK(w.buildings[mill].progress == 2000);
    CHECK(workPhase(w.buildings[mill], defs[kMill].production.cycleTicks, 1.f, 0.f) == doctest::Approx(half));
    CHECK(workPhase(w.buildings[mill], defs[kMill].production.cycleTicks, 1.f, 1.f) == doctest::Approx(half));

    // Wieder angeschlossen: es geht weiter, wo es aufgehoert hat
    REQUIRE(placeRoad(w, defs, {5, 3}));
    run(w, defs, 10);
    CHECK(w.buildings[mill].status == sim::WorkStatus::Working);
    CHECK(w.buildings[mill].progress == 3000);
    CHECK(workPhase(w.buildings[mill], defs[kMill].production.cycleTicks, 1.f, 0.f) == doctest::Approx(0.75f));
}

TEST_CASE("m23: budgetCount deckelt, was ein frame in die atlanten kopiert") {
    // Ergebnisse mit bekannter Nutzlast bauen: budgetCount zaehlt nur bmp.pixels.size().
    auto res = [](u16 id, usize bytes) {
        gfx::RasterResult r;
        r.id = id;
        r.ok = true;
        r.bmp.pixels.resize(bytes);
        return r;
    };
    std::vector<gfx::RasterResult> p;
    p.push_back(res(0, 100));
    p.push_back(res(1, 100));
    p.push_back(res(2, 100));
    p.push_back(res(3, 100));

    CHECK(gfx::budgetCount(p, 0) == 4);   // kein Deckel: alles
    CHECK(gfx::budgetCount(p, 1000) == 4); // Budget groesser als der Stapel
    CHECK(gfx::budgetCount(p, 400) == 4);  // exakt der ganze Stapel
    CHECK(gfx::budgetCount(p, 250) == 3);  // 100+100+100 erreicht/ueberschreitet 250
    CHECK(gfx::budgetCount(p, 200) == 2);
    CHECK(gfx::budgetCount(p, 100) == 1);
    // Immer mindestens eines: ein einzelnes Bild, das groesser als das ganze Budget ist, bliebe sonst
    // fuer immer liegen und der Sprite waere nie zu sehen.
    CHECK(gfx::budgetCount(p, 1) == 1);
    std::vector<gfx::RasterResult> big;
    big.push_back(res(0, 64u * 1024 * 1024));
    CHECK(gfx::budgetCount(big, 1024) == 1);
    // Leerer Stapel: nichts zu tun, kein Unterlauf
    CHECK(gfx::budgetCount({}, 0) == 0);
    CHECK(gfx::budgetCount({}, 4096) == 0);
}


TEST_CASE("anim: arbeiter geht hin, arbeitet und ist genau dann zurueck, wenn der puffer hochzaehlt (Devlog 067)") {
    // Reine Weg-Rechnung: Hinweg bis out, am Ziel bis back, Rueckweg bis 1.
    WorkerTrip t;
    t.home = {2.f, 3.f};
    t.spot = {6.f, 3.f};
    const f32 reach = 0.3f, period = 0.37f;
    WorkerPose p = workerPose(t, 0.f, 0.25f, 0.75f, reach, period);
    CHECK(p.pos.x == doctest::Approx(2.f));
    CHECK(p.dir.x == doctest::Approx(1.f));
    CHECK(p.stride == doctest::Approx(0.f));
    p = workerPose(t, 0.5f, 0.25f, 0.75f, reach, period);
    CHECK(p.atSpot);
    CHECK(p.pos.x == doctest::Approx(6.f - reach)); // vor dem Baum stehengeblieben
    CHECK(p.stride == doctest::Approx(0.f));         // Beine in Ruhelage
    p = workerPose(t, 0.125f, 0.25f, 0.75f, reach, period);
    CHECK(p.pos.x == doctest::Approx(2.f + (4.f - reach) * 0.5f));
    p = workerPose(t, 0.875f, 0.25f, 0.75f, reach, period);
    CHECK(p.dir.x == doctest::Approx(-1.f)); // auf dem Rueckweg dreht er um
    CHECK(p.pos.x == doctest::Approx(2.f + (4.f - reach) * 0.5f));
    p = workerPose(t, 1.f, 0.25f, 0.75f, reach, period);
    CHECK(p.pos.x == doctest::Approx(2.f)); // daheim
    CHECK(p.stride == doctest::Approx(0.f).epsilon(1e-4)); // ganze Schrittzahl je Weg
    p = workerPose(t, 0.25f - 1e-6f, 0.25f, 0.75f, reach, period);
    CHECK((p.stride < 1e-3f || p.stride > 1.f - 1e-3f)); // auch beim Ankommen

    // Im Spiel: ein Holzfaeller mit drei Waldtiles. Das Ziel bleibt ueber einen Zyklus dasselbe, und bei jedem
    // Zyklusende — progress faellt zurueck, der Puffer zaehlt hoch — steht der Arbeiter wieder am Haus.
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    for (i32 x = 5; x <= 7; ++x) w.at(x, 8).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    REQUIRE(wc != 0);
    placeRoad(w, defs, {4, 3});
    run(w, defs, 2);
    REQUIRE(w.buildings[wc].status == sim::WorkStatus::Working);
    const i32 cycle = defs[kWoodcutter].production.cycleTicks;
    std::vector<IVec2> scratch;
    int wraps = 0;
    u32 lastProgress = w.buildings[wc].progress;
    i32 lastOut = w.buildings[wc].outStock;
    WorkerTrip trip;
    REQUIRE(workerTrip(w, defs, w.buildings[wc], wc, scratch, trip));
    CHECK(!trip.water);
    CHECK(trip.spot.y > 8.f); // auf dem Waldstreifen
    CHECK(trip.spot.y < 9.f);
    CHECK(trip.home.y == doctest::Approx(6.f)); // aus der Wand zum Wald hin (Footprint y 4..6)
    for (int k = 0; k < cycle * 3; ++k) {
        run(w, defs, 1);
        const sim::Building& b = w.buildings[wc];
        WorkerTrip now;
        REQUIRE(workerTrip(w, defs, b, wc, scratch, now));
        if (b.progress < lastProgress) { // Zyklusende: genau jetzt zaehlt der Puffer hoch
            ++wraps;
            CHECK(b.outStock > lastOut - 1); // (ein Karren darf im selben Tick abgeholt haben)
            const WorkerPose home = workerPose(trip, 1.f, 0.25f, 0.75f, 0.3f, 0.f);
            CHECK(home.pos.x == doctest::Approx(trip.home.x));
            CHECK(home.pos.y == doctest::Approx(trip.home.y));
        } else {
            CHECK(now.spot.x == doctest::Approx(trip.spot.x)); // dasselbe Ziel bis zum Zyklusende
            CHECK(now.spot.y == doctest::Approx(trip.spot.y));
        }
        trip = now;
        lastProgress = b.progress;
        lastOut = b.outStock;
    }
    CHECK(wraps >= 2);
}
