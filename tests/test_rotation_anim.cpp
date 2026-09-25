// Sim-Tests: test_rotation_anim (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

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

TEST_CASE("m23: buildRotSteps — richtungslos gar nicht, ohne gezeichnete ansichten zwei stufen, sonst vier") {
    // Strasse und Feld sind richtungslos: drehen waere ein Nullbild.
    CHECK(anno::buildRotSteps(false, IVec2{1, 1}, true) == 1);
    CHECK(anno::buildRotSteps(true, IVec2{1, 1}, true) == 1);
    // Ohne gezeichnete Ansichten liefert der Rueckfall bei 180 Grad wieder das Basis-Sprite: zwei sichtbare
    // Stufen (Basis, gespiegelt), damit jeder Tastendruck etwas aendert.
    CHECK(anno::buildRotSteps(false, IVec2{2, 2}, false) == 2);
    CHECK(anno::buildRotSteps(true, IVec2{2, 2}, false) == 4);
    // Nicht quadratisch: die Drehung aendert die belegte Flaeche, also immer vier Stufen — auch ohne Ansichten.
    CHECK(anno::buildRotSteps(false, IVec2{3, 2}, false) == 4);
    CHECK(anno::buildRotSteps(true, IVec2{3, 2}, false) == 4);

    // gfx::RotatedSprite::drawnViews entscheidet die erste Eingabe: alles Rueckfall heisst "nichts gezeichnet"
    gfx::RotatedSprite fallback;
    fallback.id[0] = fallback.id[1] = fallback.id[2] = fallback.id[3] = 7;
    fallback.mirror[1] = fallback.mirror[3] = true;
    CHECK(fallback.drawnViews() == false);
    gfx::RotatedSprite drawn = fallback;
    drawn.id[1] = 8;
    CHECK(drawn.drawnViews() == true);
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
    using namespace anno::keymap;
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
    for (anno::usize i = 0; i < kActionCount; ++i)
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

// --- Animationen (Devlog 045) -----------------------------------------------------------------------
// Reiner Ansichtscode, deshalb steht hier nur Arithmetik: Phase -> Bildindex, Anker -> View-Koordinate,
// Fortschritt -> Phase. Die SpriteLibrary selbst braucht ein SDL_GPUDevice und bleibt draussen; testbar ist
// der Teil, der sich verrechnen kann.

TEST_CASE("anim: animFrameAt wickelt die phase auf 0..n-1") {
    CHECK(gfx::animFrameAt(8, 0.f) == 0);
    CHECK(gfx::animFrameAt(8, 0.99f) == 7);
    CHECK(gfx::animFrameAt(8, 1.f) == 0);     // genau 1.0 ist wieder Bild 0, nicht Bild 8
    CHECK(gfx::animFrameAt(8, 1.5f) == 4);
    CHECK(gfx::animFrameAt(8, -0.125f) == 7); // rueckwaerts laufende Phase bleibt im Bereich
    CHECK(gfx::animFrameAt(8, -1.f) == 0);
    CHECK(gfx::animFrameAt(4, 0.25f) == 1);
    CHECK(gfx::animFrameAt(4, 0.749f) == 2);
    // Waechter: eine Bildfolge der Laenge 0 oder 1 verhaelt sich wie ein statischer Sprite
    CHECK(gfx::animFrameAt(0, 0.7f) == 0);
    CHECK(gfx::animFrameAt(1, 0.7f) == 0);
    // Jede Phase liefert einen gueltigen Index — der Rueckgabewert indiziert direkt in frames[]
    for (int i = -40; i <= 40; ++i) CHECK(gfx::animFrameAt(6, static_cast<f32>(i) * 0.1f) < 6);
}

TEST_CASE("anim: animPhase ist periodisch und faengt entartete perioden ab") {
    CHECK(gfx::animPhase(0.f, 0.45f) == doctest::Approx(0.f));
    CHECK(gfx::animPhase(0.45f, 0.45f) == doctest::Approx(0.f)); // volle Periode = wieder am Anfang
    CHECK(gfx::animPhase(0.225f, 0.45f) == doctest::Approx(0.5f));
    CHECK(gfx::animPhase(1.35f, 0.45f) == doctest::Approx(0.f));
    CHECK(gfx::animPhase(-0.1f, 1.f) == doctest::Approx(0.9f));
    CHECK(gfx::animPhase(5.f, 0.f) == doctest::Approx(0.f)); // Periode 0: kein Nulldivisions-NaN
    CHECK(gfx::animPhase(5.f, -2.f) == doctest::Approx(0.f));
    for (int i = -30; i <= 30; ++i) {
        const f32 p = gfx::animPhase(static_cast<f32>(i) * 0.37f, 0.6f);
        CHECK(p >= 0.f);
        CHECK(p < 1.f);
    }
}

TEST_CASE("anim: frame-namen folgen der konvention") {
    CHECK(gfx::animFrameName("units/cart", 0) == "units/cart"); // Bild 0 ist die Datei ohne Suffix
    CHECK(gfx::animFrameName("units/cart", 1) == "units/cart_a1");
    CHECK(gfx::animFrameName("units/cart", 3) == "units/cart_a3");
    CHECK(gfx::animFrameName("units/cart_2", 3) == "units/cart_2_a3"); // Richtung vor Bild
    CHECK(gfx::animFrameName("buildings/mill_sails", 7) == "buildings/mill_sails_a7");
}

TEST_CASE("drehung: heading4 stimmt mit kDir8 ueberein") {
    // Die vier 4-Nachbar-Richtungen liegen auf den geraden kDir8-Indizes; heading4(d) muss dasselbe leisten
    // wie heading8(2*d), nur in halben Schritten.
    for (int r = 0; r < 4; ++r) {
        const gfx::ViewRot vr{r, {10, 10}};
        for (int d = 0; d < 4; ++d) {
            const int vd = vr.heading4(d);
            CHECK(vd >= 0);
            CHECK(vd < 4);
            CHECK(vd == vr.heading8(2 * d) / 2);
            CHECK(vr.rotDir(sim::kDir8[2 * d]) == sim::kDir8[2 * vd]); // Blickrichtung im Bild = gedrehte Welt-Richtung
        }
        int hit[4] = {0, 0, 0, 0};
        for (int d = 0; d < 4; ++d) hit[vr.heading4(d)]++;
        for (const int n : hit) CHECK(n == 1); // bijektiv
    }
    CHECK(gfx::ViewRot{0, {10, 10}}.heading4(2) == 2);
    CHECK(gfx::ViewRot{2, {10, 10}}.heading4(0) == 2); // 180 Grad: +x wird -x
}

TEST_CASE("anim: overlay liegt ueber allen streifen seines gebaeudes") {
    const IVec2 fps[] = {{1, 1}, {2, 2}, {3, 2}, {2, 3}, {3, 3}};
    const IVec2 origins[] = {{0, 0}, {5, 3}, {12, 9}, {31, 17}};
    for (const IVec2 fp : fps) {
        for (const IVec2 o : origins) {
            const f32 d = gfx::overlayAnchorDepth(o, fp);
            const i32 front = o.x + o.y + fp.x + fp.y - 2; // groesste Tile-Summe des Footprints
            CHECK(d == doctest::Approx(static_cast<f32>(front) + 0.75f));

            // (a) ueber jedem Streifen des eigenen Gebaeudes
            for (int k = 0; k < gfx::footprintStrips(fp); ++k) CHECK(d > gfx::footprintStripDepth(o, fp, k));
            // ... und ueber jeder Einheit im eigenen Band (entityDepth ist nach oben offen: < Summe + 0.75)
            const Vec2 front2{static_cast<f32>(o.x + fp.x - 1) + 0.999f, static_cast<f32>(o.y + fp.y - 1) + 0.999f};
            CHECK(d > gfx::entityDepth(front2));

            // (b) unter allem, was ein Band weiter vorn liegt
            const IVec2 ahead{o.x + fp.x, o.y + fp.y - 1}; // Tile-Summe = front + 1
            CHECK(gfx::tileDepth(ahead) == doctest::Approx(static_cast<f32>(front) + 1.f));
            CHECK(d < gfx::tileDepth(ahead));                      // Wald/Berg davor
            CHECK(d < gfx::entityDepth(toVec2(ahead)));            // Karren/Schiff davor
            CHECK(d < gfx::footprintStripDepth(ahead, {1, 1}, 0)); // Gebaeude davor
            CHECK(d < gfx::kGhostDepth);                           // Ghost und Status-Icons
        }
    }
}

TEST_CASE("anim: overlay-anker dreht mit karte und gebaeude") {
    // Geprueft wird gegen die Stelle, an der prepareBuildings den Sprite ansetzt: View-Footprint aus
    // ViewRot::toViewRect und sim::rotFootprint, Bildindex k = (Building::rot + ViewRot::r) & 3.
    const IVec2 defFp{3, 2}; // nicht quadratisch — quadratische Faelle verdecken jeden Fehler
    const IVec2 origin{7, 4};
    const Vec2 centre{1.5f, 1.f};
    for (int brot = 0; brot < 4; ++brot) {
        for (int r = 0; r < 4; ++r) {
            const gfx::ViewRot vr{r, {40, 40}};
            const gfx::ViewRot::Rect2 v = vr.toViewRect(origin, sim::rotFootprint(defFp, static_cast<u8>(brot)));
            const int k = (brot + r) & 3;
            const Vec2 a = gfx::footprintPointToView(v.origin, defFp, k, true, false, centre);
            // Die Footprint-Mitte trifft die Mitte des View-Rechtecks — fuer jede Kombination beider Drehungen
            CHECK(a.x == doctest::Approx(static_cast<f32>(v.origin.x) + static_cast<f32>(v.fp.x) * 0.5f));
            CHECK(a.y == doctest::Approx(static_cast<f32>(v.origin.y) + static_cast<f32>(v.fp.y) * 0.5f));

            // Die vier Footprint-Ecken landen bijektiv auf den Ecken des View-Rechtecks
            const Vec2 corners[4] = {{0.f, 0.f},
                                     {static_cast<f32>(defFp.x), 0.f},
                                     {static_cast<f32>(defFp.x), static_cast<f32>(defFp.y)},
                                     {0.f, static_cast<f32>(defFp.y)}};
            const Vec2 want[4] = {toVec2(v.origin),
                                  toVec2(v.origin) + Vec2{static_cast<f32>(v.fp.x), 0.f},
                                  toVec2(v.origin) + Vec2{static_cast<f32>(v.fp.x), static_cast<f32>(v.fp.y)},
                                  toVec2(v.origin) + Vec2{0.f, static_cast<f32>(v.fp.y)}};
            int hit[4] = {0, 0, 0, 0};
            for (const Vec2 c : corners) {
                const Vec2 got = gfx::footprintPointToView(v.origin, defFp, k, true, false, c);
                for (int j = 0; j < 4; ++j)
                    if (got == want[j]) hit[j]++;
            }
            for (const int n : hit) CHECK(n == 1);
        }
    }
    // Spiegel-Rueckfall (90/270 Grad ohne gezeichnete Variante): gezeichnet wird das *Basisbild* gespiegelt,
    // die lokale Lage transponiert also, weil die Spiegelung (vx - vy) umdreht und (vx + vy) stehen laesst.
    const Vec2 m = gfx::footprintPointToView({0, 0}, defFp, 1, false, true, {0.25f, 1.75f});
    CHECK(m.x == doctest::Approx(1.75f));
    CHECK(m.y == doctest::Approx(0.25f));
    // 180 Grad ohne gezeichnete Variante: Basisbild unveraendert, also auch der Anker
    const Vec2 h = gfx::footprintPointToView({0, 0}, defFp, 2, false, false, {0.25f, 1.75f});
    CHECK(h.x == doctest::Approx(0.25f));
    CHECK(h.y == doctest::Approx(1.75f));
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

TEST_CASE("defs: animations.json laedt einheiten-clips und gebaeude-overlays") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::AnimDefs& a = defs.animations();
    // Der Renderer indiziert direkt nach Gebaeude-Def-Index — die Liste muss immer vollstaendig sein. Das
    // haelt zugleich fest, dass loadAnimations nach loadTrade laeuft (das haengt die Dorf-Profile hinten an).
    REQUIRE(a.buildings.size() == defs.buildings().size());

    const data::AnimUnitDef* cart = a.unit("cart");
    REQUIRE(cart != nullptr);
    CHECK(cart->sprite == "units/cart");
    CHECK(cart->dirs == 4);
    CHECK(cart->drive == data::AnimDriveDef::Distance);
    CHECK(cart->period > 0.f);
    const data::AnimUnitDef* walker = a.unit("walker");
    REQUIRE(walker != nullptr);
    CHECK(walker->sprite == "units/walker");
    CHECK(walker->dirs == 4);
    CHECK(a.unit("gibtsnicht") == nullptr);

    const int mill = defs.buildingIndex("mill");
    REQUIRE(mill >= 0);
    const data::AnimOverlayDef& ov = a.buildings[static_cast<usize>(mill)].overlay;
    CHECK(ov.active());
    CHECK(ov.sprite == "buildings/mill_sails");
    CHECK(ov.drive == data::AnimDriveDef::Work);
    CHECK(ov.cycles > 0.f);
    // Anker in der Turmmitte des 2x2-Footprints, 40 Welt-Pixel ueber dem Boden (wie billboard() im Generator)
    CHECK(ov.ax == doctest::Approx(1.125f));
    CHECK(ov.ay == doctest::Approx(1.125f));
    CHECK(ov.az == doctest::Approx(40.f));

    // Ein Gebaeude ohne Eintrag bleibt unanimiert — der Normalfall, und er darf nichts kosten
    const int kontor = defs.buildingIndex("kontor");
    REQUIRE(kontor >= 0);
    CHECK_FALSE(a.buildings[static_cast<usize>(kontor)].overlay.active());
    CHECK_FALSE(a.buildings[static_cast<usize>(kontor)].clip.active());

    CHECK(data::animDriveByName("time", data::AnimDriveDef::Work) == data::AnimDriveDef::Time);
    CHECK(data::animDriveByName("distance", data::AnimDriveDef::Work) == data::AnimDriveDef::Distance);
    CHECK(data::animDriveByName("quatsch", data::AnimDriveDef::Work) == data::AnimDriveDef::Work);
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

