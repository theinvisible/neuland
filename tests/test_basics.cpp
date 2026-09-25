// Sim-Tests: test_basics (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("world step increments tick") {
    sim::World w;
    CHECK(w.tick == 0);
    for (int i = 0; i < 10; ++i) sim::step(w, sim::BuildingDefs{}, sim::kNoCommands);
    CHECK(w.tick == 10);
}

TEST_CASE("defs: goods und inseln laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.goods().size() >= 8);
    CHECK(defs.goodIndex("wood") >= 0);
    CHECK(defs.goodIndex("gibtsnicht") == -1);
    REQUIRE(defs.mapgen().islands.size() == 3);
    // Insel A: Getreide+Wolle, Insel B: Tabak+Zuckerrohr — Masken disjunkt (C ist die KI-Heimat, wie A)
    const u32 a = defs.mapgen().islands[0].fertilityMask;
    const u32 b = defs.mapgen().islands[1].fertilityMask;
    CHECK(a != 0);
    CHECK(b != 0);
    CHECK((a & b) == 0);
    CHECK(defs.fertilityNames(a).find("Getreide") != std::string::npos);
}

TEST_CASE("mapgen: deterministisch, zwei Inseln, konsistente IDs") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));

    sim::World w1, w2;
    sim::generateWorld(w1, defs.mapgen());
    sim::generateWorld(w2, defs.mapgen());
    CHECK(sim::terrainHash(w1) == sim::terrainHash(w2));

    sim::MapGenConfig other = defs.mapgen();
    other.seed += 1;
    sim::World w3;
    sim::generateWorld(w3, other);
    CHECK(sim::terrainHash(w1) != sim::terrainHash(w3));

    REQUIRE(w1.islands.size() == 3);
    CHECK(w1.islands[0].landTiles > 200);
    CHECK(w1.islands[1].landTiles > 200);
    CHECK(w1.islands[2].landTiles > 200);

    // Jedes Land-Tile gehoert einer Insel, Wasser niemandem
    for (i32 y = 0; y < w1.size.y; ++y) {
        for (i32 x = 0; x < w1.size.x; ++x) {
            const sim::Tile& t = w1.at(x, y);
            if (sim::isLand(t.terrain)) {
                REQUIRE(t.island >= 1);
                REQUIRE(t.island <= w1.islands.size());
            } else {
                REQUIRE(t.island == 0);
            }
        }
    }

    // Inseln beruehren den Kartenrand nicht (Schiffe muessen aussen herum kommen)
    for (const sim::Island& isl : w1.islands) {
        CHECK(isl.bbox.x > 0);
        CHECK(isl.bbox.y > 0);
        CHECK(isl.bbox.right() < w1.size.x);
        CHECK(isl.bbox.bottom() < w1.size.y);
    }
}

TEST_CASE("iso: tile <-> world roundtrip") {
    for (int ty = -3; ty <= 3; ++ty) {
        for (int tx = -3; tx <= 3; ++tx) {
            const Vec2 w = gfx::tileToWorld(static_cast<f32>(tx) + 0.5f, static_cast<f32>(ty) + 0.5f); // Rautenmitte
            const Vec2 t = gfx::worldToTile(w);
            CHECK(static_cast<int>(std::floor(t.x)) == tx);
            CHECK(static_cast<int>(std::floor(t.y)) == ty);
        }
    }
    // Nachbarn: +x geht nach rechts-unten, +y nach links-unten
    const Vec2 o = gfx::tileToWorld(0, 0);
    const Vec2 px = gfx::tileToWorld(1, 0);
    const Vec2 py = gfx::tileToWorld(0, 1);
    CHECK(px.x > o.x);
    CHECK(px.y > o.y);
    CHECK(py.x < o.x);
    CHECK(py.y > o.y);
}

TEST_CASE("iso: tile-groessen und -positionen sind bei allen Zoom x DPI ganzzahlig") {
    const f32 dpis[] = {1.f, 1.25f, 1.5f, 1.75f, 2.f};
    for (const f32 zoom : gfx::kZoomScales) {
        for (const f32 dpi : dpis) {
            const f32 s = zoom * dpi;
            const f32 tw = gfx::kTileW * s, th = gfx::kTileH * s;
            CHECK(tw == std::round(tw));
            CHECK(th == std::round(th));
            for (int ty = 0; ty < 5; ++ty) {
                for (int tx = 0; tx < 5; ++tx) {
                    const Vec2 p = gfx::tileToWorld(static_cast<f32>(tx), static_cast<f32>(ty)) * s;
                    CHECK(p.x == std::round(p.x));
                    CHECK(p.y == std::round(p.y));
                }
            }
        }
    }
}

TEST_CASE("iso: zoomAt haelt den Punkt unter dem Cursor fest") {
    for (int from = 0; from < gfx::kZoomLevels; ++from) {
        for (int to = 0; to < gfx::kZoomLevels; ++to) {
            gfx::Camera cam;
            cam.center = {123.f, 456.f};
            cam.zoomLevel = from;
            cam.dpiScale = 1.25f;
            const Vec2 mouse{300.f, 200.f};
            const Vec2 before = cam.screenToWorld(mouse, cam.origin(1600, 900));
            cam.zoomAt(to, mouse, 1600, 900);
            CHECK(cam.zoomLevel == to);
            const Vec2 after = cam.screenToWorld(mouse, cam.origin(1600, 900));
            // origin() rundet auf ganze Bildschirm-Pixel -> max. 1 px Abweichung in Welt-Einheiten
            CHECK(std::abs(before.x - after.x) <= 1.f / cam.scale() + 1e-3f);
            CHECK(std::abs(before.y - after.y) <= 1.f / cam.scale() + 1e-3f);
        }
    }
}

TEST_CASE("iso: zoomAt ignoriert ungueltige Stufen") {
    gfx::Camera cam;
    cam.zoomLevel = 0;
    cam.zoomAt(-1, {0, 0}, 100, 100);
    CHECK(cam.zoomLevel == 0);
    cam.zoomLevel = gfx::kZoomLevels - 1;
    cam.zoomAt(gfx::kZoomLevels, {0, 0}, 100, 100);
    CHECK(cam.zoomLevel == gfx::kZoomLevels - 1);
}

// ---------------------------------------------------------------------------------------------------
// Kartendrehung (Devlog 034): ViewRot ist reine Ansicht — Welt-Tiles <-> View-Tiles, kein Sim-Zustand
// ---------------------------------------------------------------------------------------------------

TEST_CASE("drehung: toView/fromView sind bijektionen auf einer nicht-quadratischen karte") {
    const IVec2 size{7, 4};
    for (int r = 0; r < 4; ++r) {
        const gfx::ViewRot vr{r, size};
        const IVec2 vs = vr.viewSize();
        CHECK(vs.x * vs.y == size.x * size.y);
        if (r & 1) CHECK(vs == IVec2{size.y, size.x});
        else CHECK(vs == size);
        std::vector<int> seen(static_cast<usize>(vs.x * vs.y), 0);
        for (i32 y = 0; y < size.y; ++y)
            for (i32 x = 0; x < size.x; ++x) {
                const IVec2 v = vr.toView({x, y});
                REQUIRE(v.x >= 0);
                REQUIRE(v.y >= 0);
                REQUIRE(v.x < vs.x);
                REQUIRE(v.y < vs.y);
                seen[static_cast<usize>(v.y * vs.x + v.x)]++;
                CHECK(vr.fromView(v) == IVec2{x, y});
                // Kontinuierlich: Tile-Mitten bleiben Tile-Mitten, ganzzahlige Ecken bleiben ganzzahlig
                const Vec2 c = vr.toViewF({static_cast<f32>(x) + 0.5f, static_cast<f32>(y) + 0.5f});
                CHECK(c.x == doctest::Approx(static_cast<f32>(v.x) + 0.5f));
                CHECK(c.y == doctest::Approx(static_cast<f32>(v.y) + 0.5f));
                const Vec2 back = vr.fromViewF(c);
                CHECK(back.x == doctest::Approx(static_cast<f32>(x) + 0.5f));
                CHECK(back.y == doctest::Approx(static_cast<f32>(y) + 0.5f));
            }
        for (const int n : seen) CHECK(n == 1); // jedes View-Tile genau einmal getroffen
    }
    // Zweimal um ein Viertel (das zweite Mal auf der schon gedrehten Karte) = eine halbe Drehung
    const gfx::ViewRot r1{1, size}, r1b{1, gfx::ViewRot{1, size}.viewSize()}, r2{2, size};
    for (i32 y = 0; y < size.y; ++y)
        for (i32 x = 0; x < size.x; ++x) CHECK(r1b.toView(r1.toView({x, y})) == r2.toView({x, y}));
    // Richtungen: der lineare Teil passt zur Punktabbildung
    for (int r = 0; r < 4; ++r) {
        const gfx::ViewRot vr{r, size};
        for (const IVec2 d : {IVec2{1, 0}, IVec2{0, 1}, IVec2{-1, 0}, IVec2{0, -1}, IVec2{1, 1}})
            CHECK(vr.toView(IVec2{2, 2} + d) - vr.toView({2, 2}) == vr.rotDir(d));
    }
}

TEST_CASE("drehung: toViewRect erhaelt die tile-menge, fromViewRect ist die umkehrung") {
    const IVec2 size{9, 6};
    const IVec2 origin{2, 1}, fp{3, 2}; // Werft
    for (int r = 0; r < 4; ++r) {
        const gfx::ViewRot vr{r, size};
        const gfx::ViewRot::Rect2 v = vr.toViewRect(origin, fp);
        CHECK(v.fp == ((r & 1) ? IVec2{fp.y, fp.x} : fp));
        // Menge der gedrehten Footprint-Tiles == Menge der Tiles des View-Rechtecks
        std::vector<IVec2> a, b;
        for (i32 dy = 0; dy < fp.y; ++dy)
            for (i32 dx = 0; dx < fp.x; ++dx) a.push_back(vr.toView(origin + IVec2{dx, dy}));
        for (i32 dy = 0; dy < v.fp.y; ++dy)
            for (i32 dx = 0; dx < v.fp.x; ++dx) b.push_back(v.origin + IVec2{dx, dy});
        auto key = [](IVec2 t) { return t.y * 1000 + t.x; };
        std::sort(a.begin(), a.end(), [&](IVec2 p, IVec2 q) { return key(p) < key(q); });
        std::sort(b.begin(), b.end(), [&](IVec2 p, IVec2 q) { return key(p) < key(q); });
        CHECK(a == b);
        // IRect-Form hin und zurueck
        const IRect w{origin.x, origin.y, fp.x, fp.y};
        const IRect vw = vr.toViewRect(w);
        CHECK(vw.x == v.origin.x);
        CHECK(vw.y == v.origin.y);
        CHECK(vw.w == v.fp.x);
        CHECK(vw.h == v.fp.y);
        const IRect back = vr.fromViewRect(vw);
        CHECK(back.x == w.x);
        CHECK(back.y == w.y);
        CHECK(back.w == w.w);
        CHECK(back.h == w.h);
    }
}

TEST_CASE("drehung: heading8 stimmt mit kDir8 ueberein, strassenarme permutieren") {
    for (int r = 0; r < 4; ++r) {
        const gfx::ViewRot vr{r, {10, 10}};
        for (int h = 0; h < 8; ++h) {
            const int vh = vr.heading8(h);
            CHECK(vh >= 0);
            CHECK(vh < 8);
            CHECK(vr.rotDir(sim::kDir8[h]) == sim::kDir8[vh]); // Fahrtrichtung im Bild = gedrehte Welt-Richtung
        }
        // Die vier Nachbarn (+x, -x, +y, -y) werden bijektiv aufeinander abgebildet
        const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        int hit[4] = {0, 0, 0, 0};
        for (int k = 0; k < 4; ++k)
            for (int j = 0; j < 4; ++j)
                if (vr.rotDir(n4[k]) == n4[j]) hit[j]++;
        for (const int n : hit) CHECK(n == 1);
    }
    const gfx::ViewRot half{2, {10, 10}};
    CHECK(half.rotDir({1, 0}) == IVec2{-1, 0}); // 180 Grad: px <-> nx
    CHECK(half.rotDir({0, 1}) == IVec2{0, -1}); // py <-> ny
    CHECK(half.heading8(0) == 4);
    CHECK(gfx::ViewRot{0, {10, 10}}.heading8(5) == 5);
}

TEST_CASE("drehung: gedrehte tile-positionen bleiben bei allen zoom x dpi ganzzahlig") {
    const f32 dpis[] = {1.f, 1.25f, 1.5f, 1.75f, 2.f};
    for (int r = 0; r < 4; ++r) {
        const gfx::ViewRot vr{r, {5, 7}};
        for (const f32 zoom : gfx::kZoomScales)
            for (const f32 dpi : dpis) {
                const f32 s = zoom * dpi;
                for (int ty = 0; ty < 7; ++ty)
                    for (int tx = 0; tx < 5; ++tx) {
                        const Vec2 v = vr.toViewF({static_cast<f32>(tx), static_cast<f32>(ty)});
                        const Vec2 p = gfx::tileToWorld(v.x, v.y) * s;
                        CHECK(p.x == std::round(p.x));
                        CHECK(p.y == std::round(p.y));
                    }
            }
    }
}

TEST_CASE("m23: floorDiv/ceilDiv runden auch negatives korrekt") {
    CHECK(gfx::floorDiv(-7, 2) == -4);
    CHECK(gfx::ceilDiv(-7, 2) == -3);
    CHECK(gfx::floorDiv(-8, 2) == -4);
    CHECK(gfx::ceilDiv(-8, 2) == -4);
    CHECK(gfx::floorDiv(7, 2) == 3);
    CHECK(gfx::ceilDiv(7, 2) == 4);
    CHECK(gfx::floorDiv(0, 3) == 0);
    CHECK(gfx::ceilDiv(-1, 30) == 0);
    CHECK(gfx::floorDiv(-1, 30) == -1);
}

TEST_CASE("m23: kachelband ist genau die menge der sichtbaren kacheln (orakel)") {
    // Zoom x DPI in Viertelschritten: A = 32*s und B = 16*s sind ganzzahlig, org ist gerundet, alle Zwischenwerte
    // dyadisch — das Band ist dann exakt, nicht nur konservativ. Deshalb hier ein hartes "genau dann, wenn".
    const IVec2 size{200, 125};
    u64 checked = 0;
    for (int r = 0; r < 4; ++r) {
        const IVec2 vs = (r & 1) ? IVec2{size.y, size.x} : size; // View-Karte bei ungerader Drehung (H x W)
        for (int z = 0; z < gfx::kZoomLevels; ++z)
            for (const f32 dpi : {1.f, 1.25f, 1.5f, 1.75f, 2.f})
                for (const IVec2 vp : {IVec2{1600, 900}, IVec2{400, 300}, IVec2{3840, 2160}}) {
                    const Vec2 centers[] = {gfx::tileToWorld(static_cast<f32>(vs.x) * 0.5f, static_cast<f32>(vs.y) * 0.5f),
                                            gfx::tileToWorld(0.f, 0.f), gfx::tileToWorld(static_cast<f32>(vs.x), static_cast<f32>(vs.y)),
                                            gfx::tileToWorld(37.f, 91.f) + Vec2{5.f, 3.f}};
                    for (const Vec2 center : centers) {
                        gfx::Camera cam;
                        cam.center = center;
                        cam.zoomLevel = z;
                        cam.dpiScale = dpi;
                        cam.rot = r;
                        const f32 s = cam.scale();
                        const Vec2 org = cam.origin(static_cast<u32>(vp.x), static_cast<u32>(vp.y));
                        const f32 vw = static_cast<f32>(vp.x), vh = static_cast<f32>(vp.y);
                        const f32 maxW = 64.f * s, maxH = 48.f * s; // groesstes Terrain-Sprite (forest/mountain 64x48)
                        const gfx::ViewBand band = gfx::visibleBand(s, org, vw, vh, maxW, maxH);
                        const IVec2 rows = gfx::bandRows(band);
                        u32 oracleCount = 0, bandCount = 0;
                        for (i32 vy = -4; vy < vs.y + 4; ++vy) {
                            const IVec2 span = gfx::rowSpan(band, vy);
                            for (i32 vx = -4; vx < vs.x + 4; ++vx) {
                                const bool visible = tileVisibleOracle(cam, org, vw, vh, maxW, maxH, vx, vy);
                                const bool inBand = vy >= rows.x && vy <= rows.y && vx >= span.x && vx <= span.y;
                                oracleCount += visible;
                                bandCount += inBand;
                                if (visible != inBand) {
                                    INFO("rot ", r, " zoom ", z, " dpi ", dpi, " vp ", vp.x, "x", vp.y, " center ", center.x, "/", center.y,
                                         " tile ", vx, "/", vy, " visible ", visible, " band ", inBand);
                                    REQUIRE(visible == inBand);
                                }
                                ++checked;
                            }
                        }
                        CHECK(bandCount == oracleCount);
                    }
                }
    }
    CHECK(checked > 1'000'000); // damit der Test nicht still leerlaeuft
}

TEST_CASE("m23: kachelband bei krummer dpi ist obermenge und hoechstens eine kachel zu weit") {
    const IVec2 vs{200, 125};
    for (const f32 dpi : {1.1f, 1.37f, 0.9f})
        for (int z = 0; z < gfx::kZoomLevels; ++z) {
            gfx::Camera cam;
            cam.center = gfx::tileToWorld(100.f, 60.f) + Vec2{3.f, 7.f};
            cam.zoomLevel = z;
            cam.dpiScale = dpi;
            const f32 s = cam.scale();
            const Vec2 org = cam.origin(1600, 900);
            const f32 maxW = 64.f * s, maxH = 48.f * s;
            const gfx::ViewBand band = gfx::visibleBand(s, org, 1600.f, 900.f, maxW, maxH);
            const IVec2 rows = gfx::bandRows(band);
            for (i32 vy = -4; vy < vs.y + 4; ++vy) {
                const IVec2 span = gfx::rowSpan(band, vy);
                for (i32 vx = -4; vx < vs.x + 4; ++vx) {
                    const bool visible = tileVisibleOracle(cam, org, 1600.f, 900.f, maxW, maxH, vx, vy);
                    const bool inBand = vy >= rows.x && vy <= rows.y && vx >= span.x && vx <= span.y;
                    INFO("dpi ", dpi, " zoom ", z, " tile ", vx, "/", vy);
                    if (visible) REQUIRE(inBand); // nie eine sichtbare Kachel verlieren
                    // Zu viel darf nur am Rand des Bands stehen: eine Zeile oder Spalte, nicht mehr.
                    if (inBand && !visible) REQUIRE((vy == rows.x || vy == rows.y || vx == span.x || vx == span.y));
                }
            }
        }
}

TEST_CASE("m23: kachelband weit ausserhalb der karte ist nach dem klemmen leer") {
    const IVec2 vs{200, 125};
    gfx::Camera cam;
    cam.center = {1e6f, 1e6f};
    cam.zoomLevel = 2;
    const Vec2 org = cam.origin(1600, 900);
    const gfx::ViewBand band = gfx::visibleBand(cam.scale(), org, 1600.f, 900.f, 64.f, 48.f);
    const IVec2 rows = gfx::bandRows(band);
    u32 tiles = 0;
    for (i32 vy = std::max(0, rows.x), vyEnd = std::min(vs.y - 1, rows.y); vy <= vyEnd; ++vy) {
        const IVec2 span = gfx::rowSpan(band, vy);
        for (i32 vx = std::max(0, span.x), vxEnd = std::min(vs.x - 1, span.y); vx <= vxEnd; ++vx) ++tiles;
    }
    CHECK(tiles == 0);
}

TEST_CASE("drehung: picking-rundlauf bildschirm -> welt-tile -> bildschirm bei allen ausrichtungen") {
    const IVec2 size{200, 125}; // gross genug, dass die Sonden auch bei Zoom 0.5 in der Karten-Raute liegen
    for (int r = 0; r < 4; ++r) {
        const gfx::ViewRot vr{r, size};
        for (int lvl = 0; lvl < gfx::kZoomLevels; ++lvl) {
            gfx::Camera cam;
            cam.zoomLevel = lvl;
            cam.dpiScale = 1.25f;
            cam.rot = r;
            const Vec2 mid = vr.toViewF({100.f, 62.5f});
            cam.center = gfx::tileToWorld(mid.x, mid.y);
            const Vec2 org = cam.origin(1600, 900);
            const Vec2 probes[] = {{800.f, 450.f}, {310.f, 120.f}, {1290.f, 700.f}, {803.f, 447.f}};
            for (const Vec2 p : probes) {
                const Vec2 v = gfx::worldToTile(cam.screenToWorld(p, org));
                const IVec2 t = vr.fromView({static_cast<i32>(std::floor(v.x)), static_cast<i32>(std::floor(v.y))});
                CHECK(t.x >= 0);
                CHECK(t.y >= 0);
                CHECK(t.x < size.x);
                CHECK(t.y < size.y);
                // Die Rautenmitte dieses Welt-Tiles liegt hoechstens eine halbe Raute vom Pixel entfernt
                const Vec2 c = vr.toViewF({static_cast<f32>(t.x) + 0.5f, static_cast<f32>(t.y) + 0.5f});
                const Vec2 q = cam.worldToScreen(gfx::tileToWorld(c.x, c.y), org);
                CHECK(std::abs(q.x - p.x) <= gfx::kTileW * 0.5f * cam.scale() + 1e-3f);
                CHECK(std::abs(q.y - p.y) <= gfx::kTileH * 0.5f * cam.scale() + 1e-3f);
                // und der Pixel liegt wirklich in der Raute dieses Tiles (Rautentest um die Mitte)
                const f32 dx = std::abs(p.x - q.x) / (gfx::kTileW * 0.5f * cam.scale());
                const f32 dy = std::abs(p.y - q.y) / (gfx::kTileH * 0.5f * cam.scale());
                CHECK(dx + dy <= 1.f + 1e-3f);
            }
        }
    }
}

TEST_CASE("drehung: drehen haelt den weltpunkt unter der viewport-mitte fest") {
    // Nachbau von Game::rotateView/centerOn: Framebuffer 1600x900, Seitenleiste 300 px rechts -> freier Viewport
    // 1300x900, seine Mitte (650,450) liegt nicht in der Framebuffer-Mitte.
    const IVec2 size{64, 48};
    const Vec2 fbMid{800.f, 450.f}, viewMid{650.f, 450.f};
    gfx::Camera cam;
    cam.zoomLevel = 3;
    cam.dpiScale = 1.5f;
    auto centerOnTile = [&](Vec2 worldTile) {
        const Vec2 v = gfx::ViewRot{cam.rot, size}.toViewF(worldTile);
        cam.center = gfx::tileToWorld(v.x, v.y) + (fbMid - viewMid) / cam.scale();
    };
    auto worldUnderViewMid = [&]() {
        const Vec2 org = cam.origin(1600, 900);
        return gfx::ViewRot{cam.rot, size}.fromViewF(gfx::worldToTile(cam.screenToWorld(viewMid, org)));
    };
    auto rotate = [&](int delta) {
        const Vec2 pivot = worldUnderViewMid();
        cam.rot = (cam.rot + delta) & 3;
        centerOnTile(pivot);
    };
    centerOnTile({17.25f, 30.75f});
    const Vec2 start = worldUnderViewMid();
    CHECK(start.x == doctest::Approx(17.25f).epsilon(0.01));
    CHECK(start.y == doctest::Approx(30.75f).epsilon(0.01));
    const f32 tol = 1.f / cam.scale() / 16.f + 1e-3f; // origin() rundet auf ganze Pixel
    for (int step = 0; step < 4; ++step) {
        rotate(+1);
        const Vec2 now = worldUnderViewMid();
        CHECK(std::abs(now.x - start.x) <= tol);
        CHECK(std::abs(now.y - start.y) <= tol);
    }
    CHECK(cam.rot == 0); // viermal rechts = Ausgangslage
    rotate(-1);
    CHECK(cam.rot == 3);
    rotate(-1);
    rotate(+1);
    rotate(+1);
    CHECK(cam.rot == 0);
    const Vec2 end = worldUnderViewMid();
    CHECK(std::abs(end.x - start.x) <= tol);
    CHECK(std::abs(end.y - start.y) <= tol);
}

