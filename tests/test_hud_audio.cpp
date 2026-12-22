// Sim-Tests: test_hud_audio (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"
#include "platform/frame_limiter.h"

// ---------------------------------------------------------------------------------------------------------------
// M8: HUD-Helfer (SDL-frei): UTF-8, Layout-Mathe, Textmodell
// ---------------------------------------------------------------------------------------------------------------

TEST_CASE("utf8: dekoder und ascii-faltung") {
    usize i = 0;
    const std::string_view s = "aä€\xF0\x9F\x98\x80";
    CHECK(utf8Next(s, i) == 'a');
    CHECK(utf8Next(s, i) == 0xE4);
    CHECK(utf8Next(s, i) == 0x20AC);
    CHECK(utf8Next(s, i) == 0x1F600);
    CHECK(i == s.size());
    CHECK(utf8Next(s, i) == 0); // Ende
    // abgeschnittene und ungueltige Folgen -> U+FFFD, kommt trotzdem voran
    i = 0;
    CHECK(utf8Next("\xC3", i) == kReplacementChar);
    CHECK(i == 1);
    i = 0;
    CHECK(utf8Next("\x80x", i) == kReplacementChar);
    CHECK(i == 1);
    i = 0;
    CHECK(utf8Next("\xE2\x28\xA1", i) == kReplacementChar); // falsches Fortsetzungsbyte
    CHECK(i == 1);
    i = 0;
    CHECK(utf8Next("\xC0\x80", i) == kReplacementChar); // overlong
    CHECK(i == 2);
    CHECK(asciiFold("Bäckerei Mühle Bürger Straße Ärger Öl Über") == "Baeckerei Muehle Buerger Strasse Aerger Oel Ueber");
    CHECK(asciiFold("2×2 – Holz → Werkzeug") == "2x2 - Holz -> Werkzeug");
    CHECK(asciiFold("plain ascii 123") == "plain ascii 123");
    CHECK(asciiFold("\xF0\x9F\x98\x80") == "?");
}

TEST_CASE("hud: layout fuer 720p@1 und 4k@2, ganzzahlig bei 1.25/1.5") {
    const ui::HudMetrics m;
    const ui::HudLayout a = ui::computeLayout(1280, 720, 1.f, m);
    CHECK(a.sidebar.w == 300.f);
    CHECK(a.sidebar.x == 980.f);
    CHECK(a.sidebar.h == 720.f);
    CHECK(a.topBar.w == 980.f);
    CHECK(a.topBar.h == 36.f);
    CHECK(a.viewport.x == 0.f);
    CHECK(a.viewport.y == 36.f);
    CHECK(a.viewport.w == 980.f);
    CHECK(a.viewport.h == 684.f);
    CHECK(a.content.x == 988.f);
    CHECK(a.content.w == 284.f);
    CHECK(a.minimap.w == 284.f);
    CHECK(a.minimap.h == 180.f);
    CHECK(a.minimap.bottom() == 712.f);
    // Kompass-Leiste (Devlog 034) zwischen Inhalt und Minimap, je ein Pad Abstand
    CHECK(a.compass.h == 32.f);
    CHECK(a.compass.w == 284.f);
    CHECK(a.compass.bottom() == a.minimap.y - 8.f);
    CHECK(a.content.bottom() == a.compass.y - 8.f);
    const Rect mm = ui::minimapMapRect(a.minimap, 4.f);
    CHECK(mm.w == 172.f);
    CHECK(mm.h == 172.f);
    CHECK(mm.x == a.minimap.x + 56.f);
    const Vec2 mid = ui::tileToMinimap(mm, {160, 160}, {80.f, 80.f});
    CHECK(mid.x == doctest::Approx(mm.x + 86.f));
    const Vec2 back = ui::minimapToTile(mm, {160, 160}, mid);
    CHECK(back.x == doctest::Approx(80.f));
    CHECK(back.y == doctest::Approx(80.f));
    CHECK(a.tabBar.bottom() <= a.content.y);
    CHECK(a.topBar.right() <= a.sidebar.x); // keine Ueberlappung
    const ui::HudLayout b = ui::computeLayout(3840, 2160, 2.f, m);
    CHECK(b.sidebar.w == 600.f);
    CHECK(b.topBar.h == 72.f);
    CHECK(b.viewport.w == 3240.f);
    CHECK(b.viewport.h == 2088.f);
    CHECK(b.sidebar.w / a.sidebar.w == doctest::Approx(2.f));
    for (const f32 sc : {1.25f, 1.5f, 1.75f}) {
        const ui::HudLayout c = ui::computeLayout(1920, 1080, sc, m);
        for (const f32 v : {c.sidebar.x, c.sidebar.w, c.topBar.h, c.tabBar.x, c.tabBar.y, c.tabBar.h, c.content.x, c.content.y, c.content.w})
            CHECK(v == std::floor(v));
    }
    // schmales Fenster: Sidebar nicht breiter als das Fenster
    const ui::HudLayout d = ui::computeLayout(200, 200, 1.f, m);
    CHECK(d.sidebar.w == 200.f);
    CHECK(d.topBar.w == 0.f);
    CHECK(d.content.h >= 0.f);
}

TEST_CASE("hud: 9-slice, raster, slider, clamp") {
    const ui::NineSlice n = ui::nineSliceRects({10.f, 20.f, 100.f, 50.f}, 48, 48, 12);
    // Teile decken das Ziel exakt, Ecken sind 12x12, Quellen decken den Sprite
    f32 area = 0;
    for (const Rect& r : n.dst) area += r.w * r.h;
    CHECK(area == doctest::Approx(100.f * 50.f));
    CHECK(n.dst[0].w == 12.f);
    CHECK(n.dst[0].h == 12.f);
    CHECK(n.dst[4].w == 76.f);
    CHECK(n.dst[4].h == 26.f);
    CHECK(n.dst[8].right() == 110.f);
    CHECK(n.dst[8].bottom() == 70.f);
    CHECK(n.src[0].w == 12);
    CHECK(n.src[4].w == 24);
    CHECK(n.src[8].right() == 48);
    CHECK(n.src[8].bottom() == 48);
    // degeneriertes Ziel: Border auf die Haelfte geklemmt, Mitte 0 breit
    const ui::NineSlice tiny = ui::nineSliceRects({0.f, 0.f, 10.f, 10.f}, 48, 48, 12);
    CHECK(tiny.dst[0].w == 5.f);
    CHECK(tiny.dst[4].w == 0.f);
    CHECK(tiny.dst[8].right() == 10.f);
    // Raster
    const Rect cell5 = ui::gridCellRect({100.f, 200.f, 300.f, 0.f}, 5, 4, 64.f, 64.f, 4.f);
    CHECK(cell5.x == 168.f);
    CHECK(cell5.y == 268.f);
    CHECK(ui::gridRows(17, 4) == 5);
    CHECK(ui::gridRows(0, 4) == 0);
    // Slider: Schritt 10, Round-Trip
    const Rect track{100.f, 0.f, 200.f, 10.f};
    CHECK(ui::sliderValue(100.f, track, 0, 200, 10) == 0);
    CHECK(ui::sliderValue(300.f, track, 0, 200, 10) == 200);
    CHECK(ui::sliderValue(50.f, track, 0, 200, 10) == 0);
    CHECK(ui::sliderValue(500.f, track, 0, 200, 10) == 200);
    CHECK(ui::sliderValue(133.f, track, 0, 200, 10) == 30); // 16,5 % -> 33 -> 30
    for (int v = 0; v <= 200; v += 10) CHECK(ui::sliderValue(ui::sliderKnobX(v, track, 0, 200), track, 0, 200, 10) == v);
    CHECK(ui::sliderKnobX(100, track, 0, 200) == 200.f);
    // Tooltip-Clamp
    const Rect c = ui::clampToScreen({1200.f, 700.f, 200.f, 100.f}, 1280.f, 720.f);
    CHECK(c.x == 1080.f);
    CHECK(c.y == 620.f);
    CHECK(ui::clampToScreen({-5.f, -5.f, 10.f, 10.f}, 100.f, 100.f).x == 0.f);
    // Zwei Spalten (Einstellungen-Fenster): Breiten + Luecke ergeben die Gesamtbreite
    const ui::Panes p = ui::splitPanes({10.f, 20.f, 300.f, 80.f}, 100.f, 12.f);
    CHECK(p.left.x == 10.f);
    CHECK(p.left.w == 100.f);
    CHECK(p.right.x == 122.f);
    CHECK(p.right.w == 188.f);
    CHECK(p.left.w + 12.f + p.right.w == 300.f);
    CHECK(p.left.y == 20.f);
    CHECK(p.right.y == 20.f);
    CHECK(p.left.h == 80.f);
    CHECK(p.right.h == 80.f);
    CHECK(p.right.right() == 310.f);
    // Entartete Faelle: nichts wird negativ
    const ui::Panes wide = ui::splitPanes({0.f, 0.f, 50.f, 10.f}, 400.f, 12.f);
    CHECK(wide.left.w == 38.f);
    CHECK(wide.right.w == 0.f);
    const ui::Panes noRoom = ui::splitPanes({0.f, 0.f, 8.f, 10.f}, 100.f, 12.f);
    CHECK(noRoom.left.w == 0.f);
    CHECK(noRoom.right.w == 0.f);
    CHECK(ui::splitPanes({0.f, 0.f, 0.f, 0.f}, 100.f, 12.f).right.w == 0.f);

    CHECK(ui::clockText(0) == "00:00");
    CHECK(ui::clockText(5845) == "09:44");
    CHECK(ui::clockText(36000) == "60:00");
}

TEST_CASE("m22: scrollbalken-mathe - daumen, rundlauf, klemmung") {
    const Rect area{100.f, 200.f, 40.f, 100.f};
    // Kein Ueberlauf => kein Balken
    CHECK(ui::scrollThumb(area, 100.f, 0.f, 4.f, 20.f).h == 0.f);
    CHECK(ui::scrollThumb(area, 50.f, 0.f, 4.f, 20.f).w == 0.f);
    CHECK(ui::scrollThumb({0.f, 0.f, 40.f, 0.f}, 500.f, 0.f, 4.f, 20.f).h == 0.f);
    // Doppelt so hoher Inhalt => halber Daumen, oben bei Offset 0, unten am Ende
    const Rect top = ui::scrollThumb(area, 200.f, 0.f, 4.f, 20.f);
    CHECK(top.h == 50.f);
    CHECK(top.y == 200.f);
    CHECK(top.right() == area.right());
    CHECK(top.w == 4.f);
    const Rect bot = ui::scrollThumb(area, 200.f, 100.f, 4.f, 20.f);
    CHECK(bot.bottom() == area.bottom());
    // Offset ausserhalb wird geklemmt, nicht extrapoliert
    CHECK(ui::scrollThumb(area, 200.f, 500.f, 4.f, 20.f).y == bot.y);
    CHECK(ui::scrollThumb(area, 200.f, -50.f, 4.f, 20.f).y == top.y);
    // Mindesthoehe greift bei sehr langem Inhalt
    CHECK(ui::scrollThumb(area, 10000.f, 0.f, 4.f, 20.f).h == 20.f);

    // Rundlauf Offset -> Daumen -> Offset, Greifpunkt an der Oberkante
    const f32 contentH = 400.f;
    const f32 thumbH = ui::scrollThumb(area, contentH, 0.f, 4.f, 20.f).h;
    CHECK(thumbH == 25.f);
    // Der Daumen sitzt auf ganzen px, der Rueckweg ist deshalb nur bis auf einen px-Schritt genau:
    // maxOff / (area.h - thumbH) = 300 / 75 = 4 Einheiten. Enden sind exakt, dazwischen monoton.
    const f32 quant = 300.f / (area.h - thumbH);
    f32 prev = -1.f;
    for (f32 off = 0.f; off <= 300.f; off += 25.f) {
        const Rect th = ui::scrollThumb(area, contentH, off, 4.f, 20.f);
        const f32 back = ui::scrollOffsetFromThumb(th.y, 0.f, area, contentH, thumbH);
        CHECK(std::fabs(back - off) <= quant);
        CHECK(back > prev);
        prev = back;
    }
    CHECK(ui::scrollOffsetFromThumb(ui::scrollThumb(area, contentH, 0.f, 4.f, 20.f).y, 0.f, area, contentH, thumbH) == 0.f);
    CHECK(ui::scrollOffsetFromThumb(ui::scrollThumb(area, contentH, 300.f, 4.f, 20.f).y, 0.f, area, contentH, thumbH) == 300.f);
    // Greifpunkt in der Daumenmitte verschiebt nur die Maus, nicht das Ergebnis
    const Rect mid = ui::scrollThumb(area, contentH, 150.f, 4.f, 20.f);
    CHECK(ui::scrollOffsetFromThumb(mid.y + 10.f, 10.f, area, contentH, thumbH) ==
          ui::scrollOffsetFromThumb(mid.y, 0.f, area, contentH, thumbH));
    // Klemmung an beiden Enden
    CHECK(ui::scrollOffsetFromThumb(area.y - 500.f, 0.f, area, contentH, thumbH) == 0.f);
    CHECK(ui::scrollOffsetFromThumb(area.bottom() + 500.f, 0.f, area, contentH, thumbH) == 300.f);
    // Entartet: kein Ueberlauf oder Daumen so hoch wie die Flaeche => Offset 0
    CHECK(ui::scrollOffsetFromThumb(250.f, 0.f, area, 80.f, 100.f) == 0.f);
    CHECK(ui::scrollOffsetFromThumb(250.f, 0.f, area, 400.f, 100.f) == 0.f);
}

TEST_CASE("m22: checkbox-kaestchen sitzt links und zentriert, klemmt in kleine zeilen") {
    const Rect box = ui::checkBoxRect({50.f, 100.f, 200.f, 30.f}, 16.f);
    CHECK(box.x == 50.f);
    CHECK(box.w == 16.f);
    CHECK(box.h == 16.f);
    CHECK(box.y == 107.f); // (30 - 16) / 2 = 7
    // Zeile kleiner als das Kaestchen: Kaestchen schrumpft, laeuft nicht heraus
    const Rect tight = ui::checkBoxRect({0.f, 0.f, 10.f, 8.f}, 16.f);
    CHECK(tight.w == 8.f);
    CHECK(tight.h == 8.f);
    CHECK(tight.bottom() <= 8.f);
}

TEST_CASE("m22: utf8Prev ist die Umkehrung von utf8Next, auch bei kaputten Folgen") {
    const std::string s = "aä€\xF0\x9F\x98\x80z"; // 1 + 2 + 3 + 4 + 1 Bytes
    std::vector<neuland::usize> bounds{0};
    for (neuland::usize i = 0; i < s.size();) {
        neuland::utf8Next(s, i);
        bounds.push_back(i);
    }
    CHECK(bounds.size() == 6);
    CHECK(bounds.back() == s.size());
    // Rueckwaerts trifft dieselben Grenzen und dieselben Codepoints
    neuland::usize back = s.size();
    for (neuland::usize k = bounds.size() - 1; k > 0; --k) {
        neuland::usize fwd = bounds[k - 1];
        const neuland::u32 cpFwd = neuland::utf8Next(s, fwd);
        const neuland::u32 cpBack = neuland::utf8Prev(s, back);
        CHECK(back == bounds[k - 1]);
        CHECK(cpBack == cpFwd);
    }
    CHECK(back == 0);
    CHECK(neuland::utf8Prev(s, back) == 0); // an der 0 bleibt es stehen
    CHECK(back == 0);
    // Kaputte Folge: verirrte Fortsetzungsbytes -> genau ein Byte zurueck, Ersatzzeichen.
    // Wichtig, damit man sich nicht festhaengt und nicht ueber gueltige Zeichen hinwegrutscht.
    const std::string bad = "a\x80\x80";
    neuland::usize i = bad.size();
    CHECK(neuland::utf8Prev(bad, i) == neuland::kReplacementChar);
    CHECK(i == 2);
    CHECK(neuland::utf8Prev(bad, i) == neuland::kReplacementChar);
    CHECK(i == 1);
    CHECK(neuland::utf8Prev(bad, i) == 'a'); // das 'a' bleibt ein 'a'
    CHECK(i == 0);
}

TEST_CASE("m22: text_edit - einfuegen, loeschen, auswahl und wortsprung bleiben auf zeichengrenzen") {
    using namespace neuland::ui;
    // Hilfsfunktion: liegt die Position auf einer Zeichengrenze?
    auto onBoundary = [](const TextEdit& t, neuland::usize p) {
        return p == 0 || p == t.text.size() || (static_cast<neuland::u8>(t.text[p]) & 0xC0) != 0x80;
    };
    TextEdit t;
    insert(t, "Bäckerei");
    CHECK(t.text == "Bäckerei");
    CHECK(t.caret == t.text.size());
    CHECK(!hasSelection(t));

    // Backspace loescht *ein Zeichen*, nicht ein Byte
    moveHome(t, false);
    moveRight(t, false, false); // hinter 'B'
    moveRight(t, false, false); // hinter 'ä' (2 Bytes)
    CHECK(t.caret == 3);
    backspace(t);
    CHECK(t.text == "Bckerei");
    CHECK(t.caret == 1);

    // Delete vorwaerts, ebenfalls zeichenweise
    t = TextEdit{"straße", 4, 4}; // hinter "stra"
    del(t);
    CHECK(t.text == "strae");
    CHECK(t.caret == 4);
    CHECK(onBoundary(t, t.caret));

    // Auswahl ersetzen
    t = TextEdit{"Bäckerei", 0, 0};
    selectAll(t);
    CHECK(hasSelection(t));
    CHECK(selectedText(t) == "Bäckerei");
    insert(t, "Mühle");
    CHECK(t.text == "Mühle");
    CHECK(!hasSelection(t));

    // Shift-Auswahl nach links, dann Backspace
    moveEnd(t, false);
    moveLeft(t, false, true);
    moveLeft(t, false, true);
    CHECK(selectedText(t) == "le");
    backspace(t);
    CHECK(t.text == "Müh");

    // Ohne Shift faellt die Auswahl auf die jeweilige Kante zusammen
    t = TextEdit{"abc def", 0, 0};
    selectAll(t);
    moveLeft(t, false, false);
    CHECK(t.caret == 0);
    selectAll(t);
    moveRight(t, false, false);
    CHECK(t.caret == t.text.size());

    // Wortsprung ueber Trennzeichen
    t = TextEdit{"Holz und Stoff", 14, 14};
    moveLeft(t, true, false);
    CHECK(t.caret == 9); // Anfang von "Stoff"
    moveLeft(t, true, false);
    CHECK(t.caret == 5); // Anfang von "und"
    moveRight(t, true, false);
    CHECK(t.caret == 9);
    moveRight(t, true, false);
    CHECK(t.caret == 14);

    // Jede Caret-Position liegt nach jeder Operation auf einer Grenze
    t = TextEdit{};
    for (const char* part : {"Bä", "ck", "€rei", "\xF0\x9F\x98\x80"}) {
        insert(t, part);
        CHECK(onBoundary(t, t.caret));
    }
    while (t.caret > 0) {
        moveLeft(t, false, false);
        CHECK(onBoundary(t, t.caret));
    }
    while (!t.text.empty()) {
        moveEnd(t, false);
        backspace(t);
        CHECK(onBoundary(t, t.caret));
    }
}

TEST_CASE("m22: text_edit - maxBytes kappt an der zeichengrenze, clampCaret rettet fremde positionen") {
    using namespace neuland::ui;
    // "ä" ist 2 Bytes: bei Grenze 2 passt nach "a" nur noch ein Byte -> das Zeichen bleibt ganz draussen,
    // es wird nie ein halbes eingefuegt.
    TextEdit t{"a", 1, 1};
    insert(t, "äöü", 2);
    CHECK(t.text == "a");
    // Grenze 3: genau ein Umlaut passt, der zweite nicht mehr
    insert(t, "äöü", 3);
    CHECK(t.text == "aä");
    CHECK(t.text.size() == 3);
    insert(t, "öü", 3);
    CHECK(t.text == "aä");
    // Volle Grenze: nichts kommt mehr dazu
    TextEdit full{"abcd", 4, 4};
    insert(full, "e", 4);
    CHECK(full.text == "abcd");
    // 0 = keine Grenze
    TextEdit free_{};
    insert(free_, "abcdefghij", 0);
    CHECK(free_.text.size() == 10);

    // Von aussen gesetzter Text mit Caret mitten in einer Folge -> auf die Grenze davor
    TextEdit odd{"äöü", 1, 5};
    clampCaret(odd);
    CHECK(odd.caret == 0);
    CHECK(odd.sel == 4);
    // Caret hinter dem Text -> auf das Ende
    TextEdit over{"ab", 99, 99};
    clampCaret(over);
    CHECK(over.caret == 2);
    CHECK(over.sel == 2);
}

TEST_CASE("m22: saveSlug macht aus freien namen ascii-dateistaemme, verschiedene namen kollidieren nicht") {
    using data::saveSlug;
    // Umlaute werden gefaltet (asciiFold), nicht ersetzt
    CHECK(saveSlug("Bäckerei-Stand") == "Baeckerei-Stand");
    CHECK(saveSlug("Mühle") == "Muehle");
    CHECK(saveSlug("Straße 1") == "Strasse 1");
    // Alles ausser [A-Za-z0-9-_ ] wird '_', Mehrfache werden zusammengezogen
    CHECK(saveSlug("a/b\\c:d") == "a_b_c_d");
    CHECK(saveSlug("a///b") == "a_b");
    CHECK(saveSlug("../../etc/passwd") == "etc_passwd");
    // Rand-Fuellzeichen fallen weg
    CHECK(saveSlug("  Nordland  ") == "Nordland");
    CHECK(saveSlug("__x__") == "x");
    // Leer / voellig unbrauchbar -> Vorgabe
    CHECK(saveSlug("") == "spielstand");
    CHECK(saveSlug("///") == "spielstand");
    CHECK(saveSlug("   ") == "spielstand");
    // Laengenkappung auf 48 Bytes
    const std::string longName(200, 'x');
    CHECK(saveSlug(longName).size() == 48);
    // Die belegten Staemme werden nie geliefert (auch nicht ueber Gross-/Kleinschreibung)
    CHECK(saveSlug("quick") != "quick");
    CHECK(saveSlug("Autosave") != "Autosave");
    CHECK(saveSlug("QUICK") == "QUICK_1");
    // Gegentest: verschiedene Namen duerfen nicht auf denselben Stamm fallen
    const char* names[] = {"Nordland", "Nordland 2", "Suedgold", "Bäckerei", "Baeckerei-2", "Ostwacht"};
    std::vector<std::string> slugs;
    for (const char* n : names) slugs.push_back(saveSlug(n));
    std::sort(slugs.begin(), slugs.end());
    CHECK(std::adjacent_find(slugs.begin(), slugs.end()) == slugs.end());
    // ... aber gleiche Namen ergeben denselben Stamm (Ueberschreiben muss treffen)
    CHECK(saveSlug("Bäckerei") == saveSlug("Bäckerei"));
}

TEST_CASE("m22: SaveMeta::name geht durch den round-trip, aeltere staende liefern leer") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::SaveDefs saveDefs = defs.saveDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());

    data::SaveMeta metaIn;
    metaIn.mapName = "Testkarte";
    metaIn.name = "Bäckerei-Stand"; // Anzeigename darf Umlaute tragen, nur die Datei ist ASCII
    const nlohmann::json doc = data::worldToJson(w, saveDefs, metaIn);
    CHECK(doc["meta"]["name"] == "Bäckerei-Stand");

    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(metaOut.name == "Bäckerei-Stand");
    CHECK(data::kSaveVersion == 17); // M22 bricht das Format nicht: `name` ist optional angehaengt

    // Stand ohne den Schluessel (so sehen v5..v9 aus): Name bleibt leer, alles andere laedt
    nlohmann::json old = doc;
    old["meta"].erase("name");
    sim::World r2;
    data::SaveMeta metaOut2;
    metaOut2.name = "vorher"; // worldFromJson baut lokal und tauscht: der Vorwert ueberlebt nicht
    REQUIRE(data::worldFromJson(old, saveDefs, r2, metaOut2) == data::LoadError::None);
    CHECK(metaOut2.name.empty()); // fehlender Schluessel => leer, das Panel zeigt dann den Dateistamm
    CHECK(metaOut2.mapName == "Testkarte");
}

TEST_CASE("drehung: kompass-leiste liegt ueber der minimap und verschwindet mit ihr") {
    ui::HudMetrics m;
    const ui::HudLayout a = ui::computeLayout(1280, 720, 1.25f, m);
    CHECK(a.compass.h == ui::lp(32.f, 1.25f));
    CHECK(a.compass.x == a.minimap.x);
    CHECK(a.compass.w == a.minimap.w);
    CHECK(a.compass.bottom() == a.minimap.y - ui::lp(8.f, 1.25f));
    CHECK(a.content.bottom() == a.compass.y - ui::lp(8.f, 1.25f));
    // Ohne Minimap keine Leiste, der Inhalt reicht bis unten
    m.minimapH = 0.f;
    const ui::HudLayout b = ui::computeLayout(1280, 720, 1.f, m);
    CHECK(b.compass.h == 0.f);
    CHECK(b.content.bottom() == 712.f);
    // Leiste abschaltbar, Minimap bleibt
    m.minimapH = 180.f;
    m.compassH = 0.f;
    const ui::HudLayout c = ui::computeLayout(1280, 720, 1.f, m);
    CHECK(c.compass.h == 0.f);
    CHECK(c.content.bottom() == c.minimap.y - 8.f);
    // Sehr niedriges Fenster: die Leiste wird geklemmt, nie negativ
    const ui::HudLayout d = ui::computeLayout(1280, 260, 1.f, ui::HudMetrics{});
    CHECK(d.compass.h >= 0.f);
    CHECK(d.content.h >= 0.f);
}

TEST_CASE("drehung: SaveMeta::camRot geht durch den round-trip, aeltere staende liefern 0") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::SaveDefs saveDefs = defs.saveDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());

    data::SaveMeta metaIn;
    metaIn.camX = 640.f;
    metaIn.camY = -96.f;
    metaIn.zoomLevel = 4;
    metaIn.camRot = 3;
    const nlohmann::json doc = data::worldToJson(w, saveDefs, metaIn);
    CHECK(doc["meta"]["camera"]["rot"] == 3);
    CHECK(data::kSaveVersion == 17); // optional angehaengt wie SaveMeta::name (M22): kein Versionssprung

    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(metaOut.camRot == 3);
    CHECK(metaOut.camX == 640.f); // camX/camY gehoeren zur Drehung — beide kommen zusammen zurueck
    CHECK(metaOut.zoomLevel == 4);

    // Stand ohne den Schluessel (v5..v9 vor der Kartendrehung): 0, Kamera sonst unveraendert
    nlohmann::json old = doc;
    old["meta"]["camera"].erase("rot");
    sim::World r2;
    data::SaveMeta metaOut2;
    REQUIRE(data::worldFromJson(old, saveDefs, r2, metaOut2) == data::LoadError::None);
    CHECK(metaOut2.camRot == 0);
    CHECK(metaOut2.zoomLevel == 4);
    // Von Hand verbogene Werte werden auf 0..3 gefaltet
    nlohmann::json odd = doc;
    odd["meta"]["camera"]["rot"] = 6;
    sim::World r3;
    data::SaveMeta metaOut3;
    REQUIRE(data::worldFromJson(odd, saveDefs, r3, metaOut3) == data::LoadError::None);
    CHECK(metaOut3.camRot == 2);
}

// Seit Devlog 054 schreibt das Spiel die 3D-Kamera; die Iso-Felder darueber bleiben lesbar, damit aeltere Staende
// ihre Blickposition behalten (Game::applyLoadResult rechnet sie um).
TEST_CASE("save: 3D-Kamera geht durch den round-trip, aeltere staende haben keine") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::SaveDefs saveDefs = defs.saveDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());

    data::SaveMeta metaIn;
    metaIn.camera3 = data::SaveMeta::Camera3{41.5f, 77.25f, 2.1f, 0.6f, 55.f};
    const nlohmann::json doc = data::worldToJson(w, saveDefs, metaIn);
    CHECK(doc["meta"]["camera"].contains("view3d"));
    CHECK(data::kSaveVersion == 17); // optional angehaengt: kein Versionssprung

    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, metaOut) == data::LoadError::None);
    REQUIRE(metaOut.camera3.has_value());
    CHECK(metaOut.camera3->targetX == doctest::Approx(41.5f));
    CHECK(metaOut.camera3->targetY == doctest::Approx(77.25f));
    CHECK(metaOut.camera3->yaw == doctest::Approx(2.1f));
    CHECK(metaOut.camera3->pitch == doctest::Approx(0.6f));
    CHECK(metaOut.camera3->dist == doctest::Approx(55.f));

    // Ein Stand ohne den Schluessel — alles vor Devlog 054 — hat keine 3D-Kamera, aber weiter seine Iso-Kamera
    data::SaveMeta legacy;
    legacy.camX = 640.f;
    legacy.camY = -96.f;
    legacy.zoomLevel = 4;
    legacy.camRot = 1;
    const nlohmann::json old = data::worldToJson(w, saveDefs, legacy);
    CHECK_FALSE(old["meta"]["camera"].contains("view3d"));
    sim::World r2;
    data::SaveMeta metaOut2;
    REQUIRE(data::worldFromJson(old, saveDefs, r2, metaOut2) == data::LoadError::None);
    CHECK_FALSE(metaOut2.camera3.has_value());
    CHECK(metaOut2.zoomLevel == 4);
    CHECK(metaOut2.camRot == 1);
}

TEST_CASE("m22: keymap - vorgabe ist konfliktfrei, jede aktion hat label und belegung") {
    using namespace neuland::keymap;
    const Keymap km = defaults();
    for (neuland::usize i = 0; i < kActionCount; ++i) {
        const Action a = static_cast<Action>(i);
        CHECK(std::string(actionLabel(a)).empty() == false);
        CHECK(std::string(actionId(a)).empty() == false);
        CHECK(km.at(0, a) != 0); // Primaerbelegung ist immer gesetzt
        // Die Ids sind JSON-Schluessel in settings.json und bleiben ASCII (die Labels duerfen Umlaute,
        // sie gehen ins Sprite-HUD, nicht nach ImGui — CLAUDE.md Regel 6)
        for (const char c : std::string(actionId(a))) CHECK(static_cast<unsigned char>(c) < 0x80);
        // Keine Aktion belegt eine Taste doppelt in beiden Slots
        if (km.at(1, a) != 0) CHECK(km.at(0, a) != km.at(1, a));
        CHECK(conflicts(km, km.at(0, a), a).empty());
        if (km.at(1, a) != 0) CHECK(conflicts(km, km.at(1, a), a).empty());
    }
    // Ids sind eindeutig (JSON-Schluessel)
    std::vector<std::string> ids;
    for (neuland::usize i = 0; i < kActionCount; ++i) ids.push_back(actionId(static_cast<Action>(i)));
    std::sort(ids.begin(), ids.end());
    CHECK(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
    // Die Vorgabe ist die Belegung, die bis M22 hart im Code stand
    CHECK(actionFor(km, SDLK_W) == Action::CameraUp);
    CHECK(actionFor(km, SDLK_UP) == Action::CameraUp);
    CHECK(actionFor(km, SDLK_SPACE) == Action::Pause);
    CHECK(actionFor(km, SDLK_F5) == Action::QuickSave);
    CHECK(actionFor(km, SDLK_F9) == Action::QuickLoad);
    CHECK(actionFor(km, SDLK_O) == Action::Settings);
    CHECK(actionFor(km, SDLK_H) == Action::Help);
    CHECK(actionFor(km, SDLK_X) == Action::Demolish);
    CHECK(actionFor(km, SDLK_3) == Action::Build3);
    // Nicht belegt / 0 => Count
    CHECK(actionFor(km, SDLK_Z) == Action::Count); // Q ist seit der Kartendrehung belegt (Devlog 034)
    CHECK(actionFor(km, 0) == Action::Count);
}

TEST_CASE("m22: keymap - tastennamen sind ein rundlauf, umbelegen raeumt die alte aktion") {
    using namespace neuland::keymap;
    Keymap km = defaults();
    // keyName/keyFromName sind zueinander invers fuer alles Belegte
    for (neuland::usize i = 0; i < kActionCount; ++i)
        for (int s = 0; s < kSlots; ++s)
            if (const neuland::u32 k = km.key[s][i]; k != 0) {
                const std::string n = keyName(k);
                CHECK(n.empty() == false);
                CHECK(keyFromName(n) == k);
            }
    CHECK(keyName(0).empty());
    CHECK(keyFromName("") == 0);
    CHECK(keyFromName("gibtsnicht") == 0);
    CHECK(keyName(SDLK_W) == "W");        // Buchstaben gross geschrieben
    CHECK(keyFromName("W") == SDLK_W);    // und wieder klein zurueck (SDLK_W ist 'w')
    CHECK(keyName(SDLK_PLUS) == "+");
    CHECK(keyName(SDLK_SPACE) == "Space");
    // Umlaut-Tasten (deutsche Tastatur): SDL meldet den Kleinbuchstaben-Codepunkt. Frueher hiess das "Taste 228",
    // und keyFromName konnte es nicht zuruecklesen — die Belegung war nach dem Neustart weg.
    CHECK(keyName(0xE4) == "\xC3\x84");   // ä -> "Ä"
    CHECK(keyFromName("\xC3\x84") == 0xE4);
    CHECK(keyFromName(keyName(0xDF)) == 0xDF); // ß hat keinen Grossbuchstaben in Latin-1
    CHECK(keyFromName(keyName(0xF6)) == 0xF6);
    CHECK(keyFromName(keyName(0xFC)) == 0xFC);
    CHECK(keyName(0x430) == "Key 1072"); // ausserhalb Latin-1 (kyrillisch): als Zahl, aber zuruecklesbar
    CHECK(keyFromName("Key 1072") == 0x430);
    CHECK(keyFromName("Taste 1072") == 0x430); // settings files from before devlog 069 hold the German names
    CHECK(keyFromName("Leertaste") == SDLK_SPACE);
    CHECK(keyFromName("Rückschritt") == SDLK_BACKSPACE);
    CHECK(keyFromName("Taste 228") == 0xE4); // alte settings.json
    CHECK(keyFromName("Taste ") == 0);
    CHECK(keyFromName("Taste 12x") == 0);

    // Umbelegen: die Taste verschwindet aus jeder anderen Aktion, sonst wirkte sie doppelt
    bind(km, 0, Action::Pause, SDLK_P);
    CHECK(actionFor(km, SDLK_P) == Action::Pause);
    CHECK(actionFor(km, SDLK_SPACE) == Action::Count);
    bind(km, 0, Action::Help, SDLK_P); // P von Pause wegnehmen
    CHECK(actionFor(km, SDLK_P) == Action::Help);
    CHECK(bound(km, Action::Pause, SDLK_P) == false);
    CHECK(km.at(0, Action::Pause) == 0); // Pause ist jetzt frei
    bind(km, 0, Action::Help, 0);        // 0 = freigeben
    CHECK(km.at(0, Action::Help) == 0);
    CHECK(actionFor(km, SDLK_P) == Action::Count);

    // conflicts() findet die Doppelbelegung, die per Hand in der JSON entstehen kann
    Keymap dup = defaults();
    dup.at(0, Action::Help) = SDLK_X; // wie ein von Hand editiertes settings.json
    const std::vector<Action> c = conflicts(dup, SDLK_X, Action::Help);
    REQUIRE(c.size() == 1);
    CHECK(c[0] == Action::Demolish);
    CHECK(conflicts(dup, SDLK_X, Action::Demolish).size() == 1);
    CHECK(conflicts(defaults(), SDLK_Z, Action::Help).empty());
    CHECK(actionFor(defaults(), SDLK_Q) == Action::RotateLeft); // Kartendrehung (Devlog 034)
    CHECK(actionFor(defaults(), SDLK_E) == Action::RotateRight);
    // Bild hoch/runter traegt seit M23.5 das Tempo; die Kartendrehung kommt mit Q/E aus, damit `,`/`.`
    // an die Gebaeude-Drehung gehen konnten.
    CHECK(actionFor(defaults(), SDLK_PAGEUP) == Action::Faster);
    CHECK(actionFor(defaults(), SDLK_PAGEDOWN) == Action::Slower);
    CHECK(actionFor(defaults(), SDLK_COMMA) == Action::BuildRotateLeft);
    CHECK(actionFor(defaults(), SDLK_PERIOD) == Action::BuildRotateRight);
}

TEST_CASE("m22: keymap - json rundlauf, kaputte eintraege lassen die vorgabe stehen") {
    using namespace neuland::keymap;
    Keymap km = defaults();
    bind(km, 0, Action::Pause, SDLK_P);
    bind(km, 1, Action::Help, SDLK_F4);
    const nlohmann::json j = toJson(km);
    CHECK(j["pause"][0] == "P");
    CHECK(j["help"][1] == "F4");

    Keymap back = defaults();
    fromJson(j, back);
    for (neuland::usize i = 0; i < kActionCount; ++i)
        for (int s = 0; s < kSlots; ++s) CHECK(back.key[s][i] == km.key[s][i]);

    // Unbekannter Name, falscher Typ, fehlende Aktion: Vorgabe bleibt stehen
    nlohmann::json bad = nlohmann::json::object();
    bad["pause"] = nlohmann::json::array({"gibtsnicht"});
    bad["help"] = "keinArray";
    bad["nichtsda"] = nlohmann::json::array({"Q"});
    Keymap tough = defaults();
    fromJson(bad, tough);
    CHECK(tough.at(0, Action::Pause) == SDLK_SPACE);
    CHECK(tough.at(0, Action::Help) == SDLK_H);
    fromJson(nlohmann::json("kein Objekt"), tough);
    CHECK(tough.at(0, Action::Pause) == SDLK_SPACE);
    // Leerer Name = absichtlich freigegeben (Unterschied zu "unbekannt")
    nlohmann::json freed = nlohmann::json::object();
    freed["pause"] = nlohmann::json::array({"", ""});
    fromJson(freed, tough);
    CHECK(tough.at(0, Action::Pause) == 0);

    // Gegentest: eine verdrehte Belegung ergibt eine *andere* Keymap als die Vorgabe
    Keymap twisted = defaults();
    bind(twisted, 0, Action::Pause, SDLK_P);
    bool differs = false;
    const Keymap def = defaults();
    for (neuland::usize i = 0; i < kActionCount; ++i)
        for (int s = 0; s < kSlots; ++s) differs = differs || twisted.key[s][i] != def.key[s][i];
    CHECK(differs);
}

TEST_CASE("settings: grafik-stufen runden und klemmen") {
    using namespace neuland::settings;
    // Aufsteigend, die erste Stufe ist jeweils "aus"
    CHECK(kShadowSizes[0] == 0);
    CHECK(kMsaaSteps[0] == 1);
    for (int i = 1; i < kShadowSizeCount; ++i) CHECK(kShadowSizes[i] > kShadowSizes[i - 1]);
    for (int i = 1; i < kMsaaStepCount; ++i) CHECK(kMsaaSteps[i] > kMsaaSteps[i - 1]);
    // Round-Trip: jede Stufe findet ihren eigenen Index
    for (int i = 0; i < kShadowSizeCount; ++i) CHECK(shadowIndex(shadowSizeAt(i)) == i);
    for (int i = 0; i < kMsaaStepCount; ++i) CHECK(msaaIndex(msaaAt(i)) == i);
    // Von Hand eingetragene Zwischenwerte landen auf der naechsten Stufe, Unsinn wird geklemmt
    CHECK(shadowSizeAt(shadowIndex(1500)) == 2048);
    CHECK(shadowSizeAt(shadowIndex(900)) == 0);
    CHECK(shadowSizeAt(shadowIndex(8192)) == 4096);
    CHECK(shadowSizeAt(shadowIndex(-7)) == 0);
    CHECK(msaaAt(msaaIndex(3)) == 2); // gleich weit von 2 und 4: die kleinere Stufe (die billigere)
    CHECK(msaaAt(msaaIndex(6)) == 4);
    CHECK(msaaAt(msaaIndex(0)) == 1);
    CHECK(msaaAt(msaaIndex(64)) == 8);
    CHECK(shadowSizeAt(99) == kShadowSizes[kShadowSizeCount - 1]);
    CHECK(msaaAt(-1) == kMsaaSteps[0]);
    // Die Vorgaben sind selbst Stufen
    const Graphics def;
    CHECK(shadowSizeAt(shadowIndex(def.shadowSize)) == def.shadowSize);
    CHECK(msaaAt(msaaIndex(def.msaa)) == def.msaa);
    CHECK(def.textures);
}

TEST_CASE("settings: the frame rate limit stays between 30 fps and the refresh rate") {
    using namespace neuland::settings;
    CHECK(Display{}.fpsLimit == 60);
    CHECK(effectiveFpsLimit(60, 165) == 60);
    CHECK(effectiveFpsLimit(165, 165) == 165);
    CHECK(effectiveFpsLimit(165, 60) == 60); // moved to a slower display
    CHECK(effectiveFpsLimit(5, 165) == 30);
    CHECK(effectiveFpsLimit(144, 0) == 60);  // refresh rate unknown
    CHECK(effectiveFpsLimit(60, 24) == 30);  // slower than the minimum: still a valid range
}

TEST_CASE("frame limiter: keeps the average, makes up for nothing after a hitch") {
    constexpr u64 kMs = 1'000'000, kPeriod = 1'000'000'000ull / 60;
    FrameLimiter limiter;
    u64 now = 5'000 * kMs;
    CHECK(limiter.waitNs(now, 60) == 0); // the first frame starts at once
    const u64 start = now;
    // Work of 2 to 12 ms per frame, and every wait ends 0.3 ms late: the beat still holds
    for (u64 i = 0; i < 600; ++i) {
        now += (2 + i % 11) * kMs;
        now += limiter.waitNs(now, 60) + 300'000;
    }
    CHECK(now - start >= 600 * kPeriod);
    CHECK(now - start < 600 * kPeriod + kMs);

    now += 500 * kMs; // hitch: the next frame starts at once, the one after it is a full period later
    CHECK(limiter.waitNs(now, 60) == 0);
    CHECK(limiter.waitNs(now, 60) == kPeriod);

    // A new limit applies from the next frame on, also from a slow one to a fast one
    CHECK(limiter.waitNs(now, 30) == 0);
    CHECK(limiter.waitNs(now, 120) == 0);
    CHECK(limiter.waitNs(now, 120) == 1'000'000'000ull / 120);

    for (int i = 0; i < 5; ++i) CHECK(limiter.waitNs(now, 0) == 0); // off
    CHECK(limiter.waitNs(now, 60) == 0); // back on: no debt from before
}

TEST_CASE("settings: autosave-stufen runden und klemmen") {
    using namespace neuland::settings;
    // Die Stufen sind aufsteigend und beginnen mit "aus"
    CHECK(kAutosaveSteps[0] == 0);
    for (int i = 1; i < kAutosaveStepCount; ++i) CHECK(kAutosaveSteps[i] > kAutosaveSteps[i - 1]);
    // Round-Trip: jede Stufe findet ihren eigenen Index
    for (int i = 0; i < kAutosaveStepCount; ++i) CHECK(autosaveIndex(autosaveMinutes(i)) == i);
    // Zwischenwerte (z.B. von Hand editierte settings.json) landen auf der naechsten Stufe
    CHECK(autosaveMinutes(autosaveIndex(7)) == 5);
    CHECK(autosaveMinutes(autosaveIndex(8)) == 10);
    CHECK(autosaveMinutes(autosaveIndex(3)) == 2);
    // Ausserhalb des Bereichs wird geklemmt, nicht gelesen
    CHECK(autosaveMinutes(autosaveIndex(-5)) == 0);
    CHECK(autosaveMinutes(autosaveIndex(9999)) == 30);
    CHECK(autosaveMinutes(-3) == kAutosaveSteps[0]);
    CHECK(autosaveMinutes(99) == kAutosaveSteps[kAutosaveStepCount - 1]);
}

TEST_CASE("hud: textmodell aus den echten defs") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    REQUIRE(sim::placeStartShip(w, bd, defs.shipDefs(), 0, 1) == 1);
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);
    sim::step(w, defs.simDefs(), cmds);
    run(w, defs.simDefs(), 400);

    // Das Textmodell liest seit M13 den Snapshot — er bringt hubActive mit, statt je Aufruf einen
    // kartenweiten Strassen-BFS zu fahren. Ab hier aendert der Test die Welt nicht mehr, ein publish genuegt.
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, defs.simDefs(), kP1, scratch, snap);

    // Data sheet: every buildable def has title = name and a cost line
    for (usize i = 0; i < defs.buildings().size(); ++i) {
        const ui::InfoLines l = ui::buildingDatasheetLines(defs, static_cast<u16>(i));
        REQUIRE(l.size() >= 3);
        CHECK(l[0].tone == ui::Tone::Title);
        CHECK(l[0].text == defs.buildings()[i].name);
        CHECK(l[2].text.rfind("Cost:", 0) == 0);
    }
    CHECK(ui::buildingDatasheetLines(defs, 999).empty());

    // Kontor: Hub-Zeilen, Lager
    const sim::BuildingHandle kontor = w.islands[0].city(1).kontor;
    const ui::InfoLines k = ui::buildingInfoLines(defs, snap, *w.building(kontor), kontor);
    REQUIRE(k.size() >= 4);
    CHECK(k[0].text == "Trading post");
    bool hasReach = false, hasStorage = false, hasCarts = false;
    for (const ui::InfoLine& l : k) {
        hasReach |= l.text.find("uild radius") != std::string::npos;
        hasStorage |= l.text.find("torage +") != std::string::npos;
        if (l.text.rfind("Cart load:", 0) == 0) { // Devlog 059: als Zahl und als Balken 0..1
            hasCarts = true;
            CHECK(l.text.find('%') != std::string::npos);
            CHECK(l.progress >= 0.f);
            CHECK(l.progress <= 1.f);
        }
    }
    CHECK(hasReach);
    CHECK(hasStorage);
    CHECK(hasCarts);
    // Ein Betrieb: Fortschrittsbalken vorhanden (0..1), Status-Zeile
    bool sawProducer = false;
    for (usize h = 1; h < w.buildings.size() && !sawProducer; ++h) {
        const sim::Building& b = w.buildings[h];
        if (!b.alive || !bd[b.def].production.active()) continue;
        const ui::InfoLines l = ui::buildingInfoLines(defs, snap, b, static_cast<u16>(h));
        bool bar = false, status = false;
        for (const ui::InfoLine& x : l) { if (x.progress >= 0.f) { bar = true; CHECK(x.progress <= 1.f); } status |= x.text.rfind("Status:", 0) == 0; }
        CHECK(bar);
        CHECK(status);
        sawProducer = true;
    }
    CHECK(sawProducer);
    // House: tier, how many live there, one line per good with its icon; the advance bar only while it advances (Devlog 090)
    bool sawHouse = false;
    for (usize h = 1; h < w.buildings.size() && !sawHouse; ++h) {
        const sim::Building& b = w.buildings[h];
        if (!b.alive || !bd[b.def].residence) continue;
        const ui::InfoLines l = ui::buildingInfoLines(defs, snap, b, static_cast<u16>(h));
        bool tier = false, summary = false, good = false, bar = false;
        for (const ui::InfoLine& x : l) {
            tier |= x.text.rfind("Tier:", 0) == 0;
            summary |= x.text.find(" residents") != std::string::npos && x.text.find(" of ") != std::string::npos;
            good |= x.good >= 0;
            bar |= x.text.rfind("Advancing to", 0) == 0 && x.progress >= 0.f;
        }
        CHECK(tier);
        CHECK(summary);
        CHECK(good);
        CHECK(bar == (b.advance > 0));
        sawHouse = true;
    }
    CHECK(sawHouse);

    // Schiff, Insel, Meer
    const ui::InfoLines s = ui::shipInfoLines(defs, snap, 1);
    REQUIRE(s.size() >= 3);
    CHECK(s[0].text.find("ship 1") != std::string::npos);
    CHECK(s[1].text.find(sim::shipStateName(w.ships[0].state)) != std::string::npos);
    CHECK(ui::shipInfoLines(defs, snap, 0).empty());
    const sim::Building* kb = w.building(kontor);
    const ui::InfoLines isl = ui::islandInfoLines(defs, snap, kb->origin, kP1);
    REQUIRE(isl.size() >= 4);
    CHECK(isl[0].text == w.islands[0].name);
    bool settled = false;
    for (const ui::InfoLine& l : isl) settled |= l.text.rfind("your trading post", 0) == 0 && l.tone == ui::Tone::Ok;
    CHECK(settled);
    const ui::InfoLines sea = ui::islandInfoLines(defs, snap, {0, 0}, kP1);
    REQUIRE(sea.size() == 2);
    CHECK(sea[0].text == "Open sea");
    CHECK(ui::islandInfoLines(defs, snap, {-1, -1}, kP1).empty());

    // Platzierung: auf dem Kontor belegt (Warn), auf Wasser Tabakfarm -> Warn, Wald pflanzen im Meer -> Warn
    const u16 fisher = static_cast<u16>(defs.buildingIndex("fisher"));
    CHECK(ui::placeLine(defs, snap, fisher, kb->origin, kP1).tone == ui::Tone::Warn);
    CHECK(ui::placeLine(defs, snap, fisher, {-1, -1}, kP1).tone == ui::Tone::Dim);
    // Effizienz-Schild am Bauplatz (Devlog 067): nur fuer Rohstoffe aus dem Gelaende, dieselbe Zahl wie die Sim
    const u16 woodcutter = static_cast<u16>(defs.buildingIndex("woodcutter"));
    for (const u16 def : {woodcutter, fisher}) {
        for (const IVec2 at : {kb->origin + IVec2{4, 0}, kb->origin + IVec2{-3, 2}, kb->origin + IVec2{0, 5}}) {
            const ui::GhostEfficiency g = ui::ghostEfficiency(defs, snap, def, at, kP1);
            CAPTURE(at.x);
            CAPTURE(at.y);
            REQUIRE(g.show);
            CHECK(g.need == defs.buildings()[def].resource.tiles);
            CHECK(g.tiles >= 0);
            CHECK(g.tiles <= g.need);
            CHECK(g.efficiency == sim::resourceEfficiency(w, defs.buildingDefs(), def, at, kP1));
            CHECK(g.title.text == (g.efficiency == 0 ? std::string("No resources") : "Efficiency " + std::to_string(g.efficiency) + " %"));
            CHECK(g.title.tone == (g.efficiency >= 100 ? ui::Tone::Ok : g.efficiency >= 50 ? ui::Tone::Normal : ui::Tone::Warn));
        }
    }
    CHECK(!ui::ghostEfficiency(defs, snap, static_cast<u16>(defs.buildingIndex("farm_grain")), kb->origin + IVec2{4, 0}, kP1).show); // Felder kommen erst
    CHECK(!ui::ghostEfficiency(defs, snap, woodcutter, {-1, -1}, kP1).show);
    CHECK(ui::plantLine(defs, snap, {0, 0}, kP1).tone == ui::Tone::Warn);
    CHECK(ui::foundLine(defs, snap, 1, kb->origin).tone == ui::Tone::Warn);
    CHECK(ui::foundLine(defs, snap, 1, kb->origin).text.rfind("Found trading post: ", 0) == 0); // Kontor-Tile: "belegt" (canPlace vor IslandSettled)

    // Lager-Zusammenfassung und Inselwahl
    const ui::StockSummary st = ui::stockSummary(defs, snap, 1, kP1);
    CHECK(st.capacity == sim::islandCapacity(w, bd, 1, kP1));
    CHECK(st.working + st.idle > 0);
    CHECK(st.relevant[static_cast<usize>(defs.goodIndex("wood"))]);
    CHECK_FALSE(ui::stockSummary(defs, snap, 0, kP1).relevant[0]);
    CHECK(ui::settledIslandOr(snap, 1, kP1) == 1);
    CHECK(ui::settledIslandOr(snap, 2, kP1) == 1); // Suedgold unbesiedelt -> Nordland
    CHECK(ui::settledIslandOr(snap, 0, kP1) == 1);
    CHECK(ui::unsettledIslandNear(snap, kb->origin, 3, kP1) == 0);
    const IRect& bb = w.islands[1].bbox;
    CHECK(ui::unsettledIslandNear(snap, {bb.x + bb.w / 2, bb.y + bb.h / 2}, 1, kP1) == 2);
}

TEST_CASE("audio: audio.json laedt — layer, kurven, gebaeude-mapping") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::AudioDefs& ad = defs.audio();
    REQUIRE(ad.valid);
    CHECK(ad.tracks.size() >= 1);
    CHECK(ad.layers.size() >= 8);
    CHECK(ad.slewPerSecond > 0.f);
    CHECK(ad.sampleStride >= 1);
    CHECK_FALSE(ad.sfxBuild.empty());

    // Die Terrain-Betten und die Punktquellen, auf denen die Tests unten aufbauen.
    REQUIRE(ad.layerIndex("sea") >= 0);
    REQUIRE(ad.layerIndex("town") >= 0);
    REQUIRE(ad.layerIndex("woodcutter") >= 0);
    CHECK(ad.layerIndex("gibtsnicht") == -1);

    const data::AudioLayerDef& sea = ad.layers[static_cast<usize>(ad.layerIndex("sea"))];
    CHECK(sea.source == data::AudioSource::Terrain);
    CHECK((sea.terrainMask & (1u << static_cast<int>(sim::Terrain::Water))) != 0);
    CHECK((sea.terrainMask & (1u << static_cast<int>(sim::Terrain::Forest))) == 0);

    // Gebaeude-IDs muessen auf gueltige Def-Indizes zeigen.
    const data::AudioLayerDef& wc = ad.layers[static_cast<usize>(ad.layerIndex("woodcutter"))];
    REQUIRE(wc.source == data::AudioSource::Buildings);
    REQUIRE(wc.buildings.size() == 3); // mine and toolsmith share the sound (Devlog 082, 084)
    CHECK(static_cast<int>(wc.buildings[0]) == defs.buildingIndex("woodcutter"));
    CHECK(static_cast<int>(wc.buildings[1]) == defs.buildingIndex("iron_mine"));
    for (const data::AudioLayerDef& l : ad.layers)
        for (u16 b : l.buildings) CHECK(b < defs.buildings().size());
}

TEST_CASE("audio: kurve klemmt und steigt monoton") {
    data::AudioCurve c{0.2f, 0.8f, 1.f};
    CHECK(c.eval(0.f) == doctest::Approx(0.f));
    CHECK(c.eval(0.2f) == doctest::Approx(0.f));
    CHECK(c.eval(0.5f) == doctest::Approx(0.5f));
    CHECK(c.eval(0.8f) == doctest::Approx(1.f));
    CHECK(c.eval(5.f) == doctest::Approx(1.f));
    CHECK(c.eval(-5.f) == doctest::Approx(0.f));
    f32 prev = -1.f;
    for (int i = 0; i <= 20; ++i) {
        const f32 v = c.eval(static_cast<f32>(i) / 20.f);
        CHECK(v >= prev);
        prev = v;
    }
    // min == max ist ein harter Schwellwert, kein Absturz
    data::AudioCurve step{0.5f, 0.5f, 1.f};
    CHECK(step.eval(0.4f) == doctest::Approx(0.f));
    CHECK(step.eval(0.6f) == doctest::Approx(1.f));
}

// Zoomwerte von weit weg bis nah dran — die Stufen des frueheren Sprite-Renderers, heute Stuetzstellen des
// stufenlosen Bereichs.
constexpr f32 kZooms[] = {0.5f, 0.75f, 1.f, 1.25f, 1.5f, 2.f, 2.5f, 3.f};

TEST_CASE("audio: zoom-pegel folgt der kamerahoehe") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::ZoomVolume& zv = defs.audio().zoomVolume;

    // Vorgabe aus audio.json: 20 % bei Zoom 0.5, linear voll ab 2.0
    CHECK(zv.minVolume == doctest::Approx(0.2f));
    CHECK(zv.curve.min == doctest::Approx(0.5f));
    CHECK(zv.curve.max == doctest::Approx(2.0f));

    // Der Bereich, den die Kamera abdeckt (Game::audioZoom: Vorgabe-Abstand = 1, naeher ist groesser)
    CHECK(zv.eval(0.5f) == doctest::Approx(0.20f));
    CHECK(zv.eval(0.75f) == doctest::Approx(0.3333f).epsilon(0.005));
    CHECK(zv.eval(1.0f) == doctest::Approx(0.4667f).epsilon(0.005));
    CHECK(zv.eval(1.25f) == doctest::Approx(0.60f).epsilon(0.005));
    CHECK(zv.eval(1.5f) == doctest::Approx(0.7333f).epsilon(0.005));
    CHECK(zv.eval(2.0f) == doctest::Approx(1.0f));
    CHECK(zv.eval(2.5f) == doctest::Approx(1.0f));
    CHECK(zv.eval(3.0f) == doctest::Approx(1.0f));

    // Ausserhalb geklemmt, dazwischen monoton steigend
    CHECK(zv.eval(0.1f) == doctest::Approx(0.2f));
    CHECK(zv.eval(99.f) == doctest::Approx(1.f));
    f32 prev = -1.f;
    for (const f32 zoom : kZooms) {
        const f32 v = zv.eval(zoom);
        CHECK(v >= prev);
        CHECK(v >= 0.f);
        CHECK(v <= 1.f);
        prev = v;
    }

    // Entartet (minZoom == maxZoom): harter Schwellwert, kein Absturz
    data::ZoomVolume step;
    step.curve = {1.f, 1.f, 1.f};
    step.minVolume = 0.3f;
    CHECK(step.eval(0.9f) == doctest::Approx(0.3f));
    CHECK(step.eval(1.1f) == doctest::Approx(1.0f));
}

TEST_CASE("audio: herauszoomen daempft das ambiente, nicht aber die sim") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::AudioDefs& ad = defs.audio();
    const int wcDef = defs.buildingIndex("woodcutter");
    REQUIRE(wcDef >= 0);

    sim::World w = makeFlatWorld(40, 40, sim::Terrain::Forest);
    sim::Building b;
    b.def = static_cast<u16>(wcDef);
    b.island = 1;
    b.origin = {19, 19};
    b.alive = true;
    b.status = sim::WorkStatus::Working;
    w.buildings.push_back(b);

    audio::Mix nah, weit;
    audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12, 2.0f), nah);
    audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12, 0.5f), weit);

    // Terrain-Bett: gleicher Blick, nur anderer Zoom -> Pegel im Verhaeltnis der Zoom-Kurve
    const f32 near_ = layerGain(ad, nah, "forest"), far_ = layerGain(ad, weit, "forest");
    CHECK(near_ > 0.f);
    CHECK(far_ > 0.f);
    CHECK(far_ < near_);
    CHECK(far_ / near_ == doctest::Approx(ad.zoomVolume.eval(0.5f) / ad.zoomVolume.eval(2.0f)).epsilon(0.01));

    // Gebaeude-Layer bleiben unter buildingMinZoom hart aus (Entscheidung: Grenze behalten)
    CHECK(layerGain(ad, nah, "woodcutter") > 0.f);
    CHECK(layerGain(ad, weit, "woodcutter") == doctest::Approx(0.f));

    // Ueber die Stufen hinweg steigt der Pegel monoton
    f32 prev = -1.f;
    for (const f32 zoom : kZooms) {
        audio::Mix m;
        audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12, zoom), m);
        const f32 g = layerGain(ad, m, "forest");
        CHECK(g >= prev);
        prev = g;
    }
}

TEST_CASE("audio: offenes meer -> nur see, siedlung -> stadt") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::AudioDefs& ad = defs.audio();
    REQUIRE(ad.valid);

    // Reines Wasser
    sim::World sea = makeFlatWorld(40, 40, sim::Terrain::Water);
    audio::Mix m;
    audio::evaluate(sea, defs.buildingDefs(), ad, viewAll(sea), m);
    CHECK(atCeiling(ad, m, "sea"));
    CHECK(layerGain(ad, m, "forest") == doctest::Approx(0.f));
    CHECK(layerGain(ad, m, "grass") == doctest::Approx(0.f));
    CHECK(layerGain(ad, m, "town") == doctest::Approx(0.f));

    // Reiner Wald
    sim::World forest = makeFlatWorld(40, 40, sim::Terrain::Forest);
    audio::evaluate(forest, defs.buildingDefs(), ad, viewAll(forest), m);
    CHECK(atCeiling(ad, m, "forest"));
    CHECK(layerGain(ad, m, "sea") == doctest::Approx(0.f));

    // Wiese mit bewohntem Haus: Stadt-Bett kommt aus den Einwohnern, nicht aus dem Terrain
    sim::World town = makeFlatWorld(40, 40, sim::Terrain::Grass);
    const int houseDef = defs.buildingIndex("house");
    REQUIRE(houseDef >= 0);
    sim::Building h;
    h.def = static_cast<u16>(houseDef);
    h.island = 1;
    h.origin = {20, 20};
    h.alive = true;
    h.residents = 100;
    town.buildings.push_back(h);
    audio::evaluate(town, defs.buildingDefs(), ad, viewAll(town), m);
    CHECK(atCeiling(ad, m, "town"));
    CHECK(atCeiling(ad, m, "grass"));
    CHECK(layerGain(ad, m, "sea") == doctest::Approx(0.f));

    // Ohne Einwohner bleibt die Stadt stumm, das Gras aber nicht
    town.buildings.back().residents = 0;
    audio::evaluate(town, defs.buildingDefs(), ad, viewAll(town), m);
    CHECK(layerGain(ad, m, "town") == doctest::Approx(0.f));
    CHECK(atCeiling(ad, m, "grass"));
}

TEST_CASE("audio: nur arbeitende gebaeude klingen, zoom schaltet sie ab") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::AudioDefs& ad = defs.audio();
    REQUIRE(ad.valid);
    const int wcDef = defs.buildingIndex("woodcutter");
    REQUIRE(wcDef >= 0);

    sim::World w = makeFlatWorld(40, 40, sim::Terrain::Forest);
    sim::Building b;
    b.def = static_cast<u16>(wcDef);
    b.island = 1;
    b.origin = {19, 19};
    b.alive = true;
    b.status = sim::WorkStatus::Working;
    w.buildings.push_back(b);

    audio::Mix m;
    audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12), m);
    const f32 working = layerGain(ad, m, "woodcutter");
    CHECK(working > 0.f);

    // Kein Wald mehr im Radius: die Sim setzt NoResource, der Holzfaeller verstummt.
    w.buildings.back().status = sim::WorkStatus::NoResource;
    audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12), m);
    CHECK(layerGain(ad, m, "woodcutter") == doctest::Approx(0.f));

    // Auch NotConnected und StorageFull schweigen.
    for (const sim::WorkStatus st : {sim::WorkStatus::NotConnected, sim::WorkStatus::NoRoad, sim::WorkStatus::StorageFull}) {
        w.buildings.back().status = st;
        audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12), m);
        CHECK(layerGain(ad, m, "woodcutter") == doctest::Approx(0.f));
    }

    // Weit herausgezoomt schweigen alle Gebaeude-Layer; die Terrain-Betten bleiben hoerbar,
    // sind dort aber durch zoomVolume gedaempft (siehe eigener Zoom-Testfall).
    w.buildings.back().status = sim::WorkStatus::Working;
    audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12, ad.buildingMinZoom - 0.25f), m);
    CHECK(layerGain(ad, m, "woodcutter") == doctest::Approx(0.f));
    CHECK(layerGain(ad, m, "forest") > 0.f);
    CHECK(layerGain(ad, m, "forest") < layerCeiling(ad, "forest"));

    // Ausserhalb des Blicks ebenfalls stumm.
    audio::evaluate(w, defs.buildingDefs(), ad, viewAt(38, 38, 1), m);
    CHECK(layerGain(ad, m, "woodcutter") == doctest::Approx(0.f));
}

TEST_CASE("audio: entfernung daempft, panorama folgt der iso-achse") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::AudioDefs& ad = defs.audio();
    const int wcDef = defs.buildingIndex("woodcutter");
    const int li = ad.layerIndex("woodcutter");
    REQUIRE(wcDef >= 0);
    REQUIRE(li >= 0);

    auto place = [&](sim::World& w, IVec2 at) {
        sim::Building b;
        b.def = static_cast<u16>(wcDef);
        b.island = 1;
        b.origin = at;
        b.alive = true;
        b.status = sim::WorkStatus::Working;
        w.buildings.push_back(b);
    };

    sim::World near_ = makeFlatWorld(60, 60, sim::Terrain::Forest);
    place(near_, {29, 29});
    sim::World far_ = makeFlatWorld(60, 60, sim::Terrain::Forest);
    place(far_, {29 + 10, 29 + 10});

    audio::Mix mn, mf;
    audio::evaluate(near_, defs.buildingDefs(), ad, viewAt(30, 30, 20), mn);
    audio::evaluate(far_, defs.buildingDefs(), ad, viewAt(30, 30, 20), mf);
    CHECK(mn.gain[static_cast<usize>(li)] > mf.gain[static_cast<usize>(li)]);

    // Auf dem Bildschirm ist x = (tx - ty) * kTileW/2: groesseres tx schwenkt nach rechts,
    // groesseres ty nach links. Gleicher Versatz in beiden Achsen bleibt mittig.
    sim::World right = makeFlatWorld(60, 60, sim::Terrain::Forest);
    place(right, {38, 29});
    sim::World left = makeFlatWorld(60, 60, sim::Terrain::Forest);
    place(left, {29, 38});
    sim::World mid = makeFlatWorld(60, 60, sim::Terrain::Forest);
    place(mid, {35, 35});

    audio::Mix mr, ml, mm;
    audio::evaluate(right, defs.buildingDefs(), ad, viewAt(30, 30, 20), mr);
    audio::evaluate(left, defs.buildingDefs(), ad, viewAt(30, 30, 20), ml);
    audio::evaluate(mid, defs.buildingDefs(), ad, viewAt(30, 30, 20), mm);
    CHECK(mr.pan[static_cast<usize>(li)] > 0.1f);
    CHECK(ml.pan[static_cast<usize>(li)] < -0.1f);
    CHECK(mm.pan[static_cast<usize>(li)] == doctest::Approx(0.f).epsilon(0.05));

    // Alle Pegel und Panoramawerte bleiben im gueltigen Bereich.
    for (const audio::Mix* m : {&mn, &mf, &mr, &ml, &mm})
        for (u32 i = 0; i < m->count; ++i) {
            CHECK(m->gain[i] >= 0.f);
            CHECK(m->gain[i] <= 1.f);
            CHECK(m->pan[i] >= -1.f);
            CHECK(m->pan[i] <= 1.f);
        }
}

TEST_CASE("drehung: das panorama folgt der kartendrehung, der pegel nicht") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::AudioDefs& ad = defs.audio();
    const int wcDef = defs.buildingIndex("woodcutter");
    const int li = ad.layerIndex("woodcutter");
    REQUIRE(wcDef >= 0);
    REQUIRE(li >= 0);
    const usize L = static_cast<usize>(li);

    // Holzfaeller bei Welt +x vom Hoerer: bei Drehung 0 rechts-unten im Bild, bei 90 Grad rechts-oben (also weiter
    // rechts), bei 180 Grad links-oben, bei 270 Grad links-unten — das Panorama wechselt bei der halben Drehung die Seite
    sim::World w = makeFlatWorld(60, 60, sim::Terrain::Forest);
    sim::Building b;
    b.def = static_cast<u16>(wcDef);
    b.island = 1;
    b.origin = {38, 29};
    b.alive = true;
    b.status = sim::WorkStatus::Working;
    w.buildings.push_back(b);

    f32 pan[4], gain[4];
    for (int r = 0; r < 4; ++r) {
        audio::ListenerView v = viewAt(30, 30, 20);
        v.rot = r;
        audio::Mix m;
        audio::evaluate(w, defs.buildingDefs(), ad, v, m);
        pan[r] = m.pan[L];
        gain[r] = m.gain[L];
    }
    CHECK(pan[0] > 0.1f);
    CHECK(pan[1] > 0.1f);
    CHECK(pan[2] < -0.1f);
    CHECK(pan[3] < -0.1f);
    CHECK(pan[2] == doctest::Approx(-pan[0]).epsilon(0.02));
    CHECK(pan[3] == doctest::Approx(-pan[1]).epsilon(0.02));
    for (int r = 1; r < 4; ++r) CHECK(gain[r] == doctest::Approx(gain[0])); // Abstand ist drehungsinvariant

    // Quelle bei Welt (+x, +y) gleich weit: bei 0 und 180 Grad mittig, bei 90 Grad rechts, bei 270 Grad links
    sim::World diag = makeFlatWorld(60, 60, sim::Terrain::Forest);
    b.origin = {35, 35};
    diag.buildings.push_back(b);
    f32 dpan[4];
    for (int r = 0; r < 4; ++r) {
        audio::ListenerView v = viewAt(30, 30, 20);
        v.rot = r;
        audio::Mix m;
        audio::evaluate(diag, defs.buildingDefs(), ad, v, m);
        dpan[r] = m.pan[L];
    }
    CHECK(dpan[0] == doctest::Approx(0.f).epsilon(0.05));
    CHECK(dpan[2] == doctest::Approx(0.f).epsilon(0.05));
    CHECK(dpan[1] > 0.1f);
    CHECK(dpan[3] < -0.1f);
}

TEST_CASE("audio: slew erreicht das ziel monoton und in endlicher zeit") {
    audio::Mix target{};
    target.count = 3;
    target.gain[0] = 1.f;
    target.gain[1] = 0.f;
    target.gain[2] = 0.5f;
    target.pan[2] = -1.f;

    audio::Mix cur{};
    cur.count = 3;
    cur.gain[1] = 1.f; // soll herunterblenden
    cur.pan[2] = 1.f;

    const f32 rate = 1.4f, dt = 1.f / 60.f;
    f32 prev0 = cur.gain[0], prev1 = cur.gain[1];
    int steps = 0;
    for (; steps < 1000; ++steps) {
        audio::slew(cur, target, rate, dt);
        CHECK(cur.gain[0] >= prev0); // steigt monoton
        CHECK(cur.gain[1] <= prev1); // faellt monoton
        prev0 = cur.gain[0];
        prev1 = cur.gain[1];
        if (cur.gain[0] == target.gain[0] && cur.gain[1] == target.gain[1] && cur.gain[2] == target.gain[2] &&
            cur.pan[2] == target.pan[2])
            break;
    }
    CHECK(steps < 1000);
    // 1.4 pro Sekunde: eine volle Blende dauert rund 0.71 s, nicht laenger als eine Sekunde.
    CHECK(static_cast<f32>(steps) * dt < 1.f);
    CHECK(cur.gain[0] == doctest::Approx(1.f));
    CHECK(cur.gain[1] == doctest::Approx(0.f));
    CHECK(cur.pan[2] == doctest::Approx(-1.f));

    // Kein Ziel, keine Bewegung: erneutes Slewen aendert nichts mehr.
    const audio::Mix stable = cur;
    audio::slew(cur, target, rate, dt);
    for (u32 i = 0; i < cur.count; ++i) CHECK(cur.gain[i] == doctest::Approx(stable.gain[i]));
}

TEST_CASE("audio: leere defs und entartete blicke stuerzen nicht ab") {
    data::AudioDefs empty;
    sim::World w = makeFlatWorld(20, 20, sim::Terrain::Grass);
    audio::Mix m;
    audio::evaluate(w, sim::BuildingDefs{}, empty, viewAll(w), m);
    CHECK(m.count == 0);

    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    // Blick komplett ausserhalb der Karte
    audio::ListenerView out;
    out.tiles = {100, 100, 10, 10};
    out.center = {105.f, 105.f};
    out.zoom = 1.f;
    out.halfWidthIso = 10.f;
    audio::evaluate(w, defs.buildingDefs(), defs.audio(), out, m);
    for (u32 i = 0; i < m.count; ++i) CHECK(m.gain[i] == doctest::Approx(0.f));

    // Rechteck ohne Flaeche
    audio::ListenerView degenerate = viewAll(w);
    degenerate.tiles.w = 0;
    audio::evaluate(w, defs.buildingDefs(), defs.audio(), degenerate, m);
    for (u32 i = 0; i < m.count; ++i) CHECK(m.gain[i] == doctest::Approx(0.f));
}

TEST_CASE("audio: ambiente laesst die sim unberuehrt (worldHash)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const u64 before = sim::worldHash(w);
    audio::Mix m;
    for (int i = 0; i < 50; ++i) {
        audio::evaluate(w, defs.buildingDefs(), defs.audio(), viewAt(20 + i, 30, 15), m);
        audio::Mix cur{};
        audio::slew(cur, m, defs.audio().slewPerSecond, 1.f / 60.f);
    }
    CHECK(sim::worldHash(w) == before);
}

