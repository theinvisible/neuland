#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "data/defs.h"
#include "data/save.h"
#include "gfx/anim.h"
#include "gfx/footprint_draw.h"
#include "gfx/iso.h"
#include "gfx/sprite_library.h"
#include "gfx/raster_worker.h"
#include "gfx/sprite_sort.h"
#include "sim/buildings.h"
#include "sim/layout.h"
#include "sim/trade.h"
#include "sim/commands.h"
#include "sim/economy.h"
#include "sim/logistics.h"
#include "sim/mapgen.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/roads.h"
#include "sim/scenario.h"
#include "sim/ai.h"
#include "sim/snapshot.h"
#include "sim/ship.h"
#include "sim/pathfind.h"
#include "sim/route.h"
#include "sim/stats.h"
#include "sim/world.h"
#include "core/rng.h"
#include "core/utf8.h"
#include "audio/soundscape.h"
#include "ui/info_model.h"
#include "ui/party_colors.h"
#include "ui/minimap_image.h"
#include "game/anim.h"
#include "game/build_mode.h"
#include "game/sim_runner.h"
#include "platform/keymap.h"
#include "platform/settings.h"
#include "ui/ui_layout.h"
#include "ui/text_edit.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iterator>
#include <limits>
#include <nlohmann/json.hpp>
#include <cmath>
#include <vector>

using namespace anno;

namespace {
// Zeitbudgets (CHECK(sec < ...)) sind Regressionswaechter fuer den normalen Build. Unter einem Sanitizer
// laeuft derselbe Code 3-15x langsamer (TSan-Lauf M23: 6000 Ticks 1,24 s statt 0,3 s) — dort wird nur
// noch grob geprueft, damit der Preset `linux-gcc-tsan` gruen bleibt, ohne die Grenze im Normalbuild zu lockern.
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
constexpr f64 kTimeBudgetScale = 10.0;
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
constexpr f64 kTimeBudgetScale = 10.0;
#else
constexpr f64 kTimeBudgetScale = 1.0;
#endif
#else
constexpr f64 kTimeBudgetScale = 1.0;
#endif
const std::string kDefsDir = std::string(ANNO_SOURCE_DIR) + "/assets/defs";

// M12: fast alle Tests spielen Partei 1. Diese beiden Helfer halten die alte Aufrufform; Tests, die Besitz
// oder Territorium pruefen, rufen sim::canPlace / sim::placeBuilding direkt mit der gewuenschten Partei auf.
constexpr u8 kP1 = 1;
sim::PlaceError canPlace1(const sim::World& w, sim::BuildingDefs d, u16 def, IVec2 o, bool unbuildable = false,
                          u8* islandOut = nullptr) {
    return sim::canPlace(w, d, def, o, kP1, unbuildable, islandOut);
}
sim::BuildingHandle place1(sim::World& w, sim::BuildingDefs d, u16 def, IVec2 o, u8 island) {
    return sim::placeBuilding(w, d, def, o, island, kP1);
}
} // namespace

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

// --- M23.3: exaktes Sichtband der Kachelschleife (gfx/iso.h, Devlog 050) ---------------------------------------

namespace {
// Der Kachel-Cull aus Game::prepare, mit dem groessten Terrain-Sprite (maxW x maxH, Anker Rauten-Unterkante).
bool tileVisibleOracle(const gfx::Camera& cam, Vec2 org, f32 vw, f32 vh, f32 maxW, f32 maxH, i32 vx, i32 vy) {
    const f32 A = static_cast<f32>(gfx::kTileH) * cam.scale();
    const Vec2 top = cam.worldToScreen(gfx::tileToWorld(static_cast<f32>(vx), static_cast<f32>(vy)), org);
    const f32 x = top.x - A, y = top.y + A - maxH;
    return !(x + maxW < 0 || x > vw || y + maxH < 0 || y > vh);
}
} // namespace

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

// ---------------------------------------------------------------------------------------------------
// M3: Gebaeude, Commands, Footprints
// ---------------------------------------------------------------------------------------------------

namespace {

// Kleine synthetische Welt: flaches Terrain, linke Haelfte Insel 1, rechte Haelfte Insel 2 (direkt angrenzend).
sim::World makeFlatWorld(i32 w, i32 h, sim::Terrain t = sim::Terrain::Grass) {
    sim::World world;
    world.size = {w, h};
    world.tiles.assign(static_cast<usize>(w) * h, sim::Tile{});
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) {
            sim::Tile& tile = world.at(x, y);
            tile.terrain = t;
            tile.island = sim::isLand(t) ? static_cast<u8>(x < w / 2 ? 1 : 2) : 0;
        }
    for (u8 id = 1; id <= 2; ++id) {
        sim::Island isl;
        isl.id = id;
        isl.name = id == 1 ? "A" : "B";
        isl.bbox = {id == 1 ? 0 : w / 2, 0, w / 2, h};
        isl.fertilityMask = id == 1 ? (1u << 4) : ((1u << 8) | (1u << 9)); // A: Getreide (4), B: Tabak (8) + Zucker (9)
        world.islands.push_back(isl);
    }
    return world;
}

// Minimale Defs ohne JSON. Good-Indizes wie goods.json: wood 0, food 3, grain 4, flour 5.
//  0 house 2x2 · 1 fisher (Kueste) · 2 farm (Fruchtbarkeit grain, grain/80) · 3 road ·
//  4 kontor 3x3 (hub, radius 12, storage 100; nicht baubar, unzerstoerbar) · 5 pier (Wasser) ·
//  6 woodcutter (resource forest, radius 3, tiles 1, wood/60) · 7 mill (grain -> flour /40) ·
//  8 bakery (flour -> 2 food /60) · 9 markthaus (hub, radius 10, storage 0) · 10 field (1x1, fuer farm: 2 Felder in r3 = 100 %)
//  M7: 11 tobaccoFarm (Fruchtbarkeit tobacco 8, Felder 12) · 12 tobaccoField · 13 sugarFarm (9, Felder 14) · 14 sugarField ·
//  15 distillery (sugar -> alcohol 10 /150). Kontor kostet 100 Gold + 20 Holz + 5 Werkzeug (nur FoundKontor bezahlt).
enum TestDef : u16 { kHouse, kFisher, kFarm, kRoad, kKontor, kPier, kWoodcutter, kMill, kBakery, kMarkthaus, kField,
                     kTobaccoFarm, kTobaccoField, kSugarFarm, kSugarField, kDistillery };
enum TestGood : i32 { gWood = 0, gTools = 1, gFood = 3, gGrain = 4, gFlour = 5, gCloth = 7, gTobacco = 8, gSugar = 9, gAlcohol = 10 };

std::vector<sim::BuildingDef> makeTestDefs() {
    const u32 land = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    std::vector<sim::BuildingDef> d(16);
    for (sim::BuildingDef& b : d) { b.footprint = {2, 2}; b.terrainMask = land; }
    d[kHouse].id = "house"; d[kHouse].residence = true; // Einwohner-Karren: siehe makeTestPop (carts 1 unten)
    d[kFisher].id = "fisher"; d[kFisher].coast = true;
    d[kFarm].id = "farm"; d[kFarm].fertilityGood = gGrain;
    d[kFarm].resource.buildingDefs = {kField}; d[kFarm].resource.radius = 3; d[kFarm].resource.tiles = 2;
    d[kField].id = "field"; d[kField].footprint = {1, 1}; d[kField].field = true; d[kField].fieldFor = kFarm;
    d[kFarm].production.outputGood = gGrain; d[kFarm].production.outputAmount = 1; d[kFarm].production.cycleTicks = 80;
    d[kRoad].id = "road"; d[kRoad].footprint = {1, 1}; d[kRoad].road = true;
    d[kKontor].id = "kontor"; d[kKontor].footprint = {3, 3}; d[kKontor].coast = true; d[kKontor].kontor = true;
    d[kKontor].hub = true; d[kKontor].radius = 12; d[kKontor].storage = 100;
    d[kKontor].indestructible = true; d[kKontor].buildable = false;
    d[kPier].id = "pier"; d[kPier].footprint = {1, 1}; d[kPier].terrainMask = sim::terrainBit(sim::Terrain::Water);
    d[kPier].indestructible = true; d[kPier].buildable = false; d[kPier].pier = true;
    d[kWoodcutter].id = "woodcutter"; d[kWoodcutter].resource.terrainMask = sim::terrainBit(sim::Terrain::Forest);
    d[kWoodcutter].resource.radius = 3; d[kWoodcutter].resource.tiles = 1;
    d[kWoodcutter].production.outputGood = gWood; d[kWoodcutter].production.outputAmount = 1; d[kWoodcutter].production.cycleTicks = 60;
    d[kMill].id = "mill"; d[kMill].production.inputs = {{gGrain, 1}};
    d[kMill].production.outputGood = gFlour; d[kMill].production.outputAmount = 1; d[kMill].production.cycleTicks = 40;
    d[kBakery].id = "bakery"; d[kBakery].production.inputs = {{gFlour, 1}};
    d[kBakery].production.outputGood = gFood; d[kBakery].production.outputAmount = 2; d[kBakery].production.cycleTicks = 60;
    d[kMarkthaus].id = "markthaus"; d[kMarkthaus].hub = true; d[kMarkthaus].radius = 10; d[kMarkthaus].storage = 0;
    d[kKontor].cost.money = 100; d[kKontor].cost.materials = {{gWood, 20}, {gTools, 5}};
    d[kTobaccoFarm].id = "farm_tobacco"; d[kTobaccoFarm].fertilityGood = gTobacco; d[kTobaccoFarm].cost.materials = {{gWood, 4}};
    d[kTobaccoFarm].resource.buildingDefs = {kTobaccoField}; d[kTobaccoFarm].resource.radius = 3; d[kTobaccoFarm].resource.tiles = 2;
    d[kTobaccoFarm].production.outputGood = gTobacco; d[kTobaccoFarm].production.outputAmount = 1; d[kTobaccoFarm].production.cycleTicks = 80;
    d[kTobaccoField].id = "field_tobacco"; d[kTobaccoField].footprint = {1, 1}; d[kTobaccoField].field = true; d[kTobaccoField].fieldFor = kTobaccoFarm;
    d[kSugarFarm].id = "farm_sugar"; d[kSugarFarm].fertilityGood = gSugar; d[kSugarFarm].cost.materials = {{gWood, 4}};
    d[kSugarFarm].resource.buildingDefs = {kSugarField}; d[kSugarFarm].resource.radius = 3; d[kSugarFarm].resource.tiles = 2;
    d[kSugarFarm].production.outputGood = gSugar; d[kSugarFarm].production.outputAmount = 1; d[kSugarFarm].production.cycleTicks = 80;
    d[kSugarField].id = "field_sugar"; d[kSugarField].footprint = {1, 1}; d[kSugarField].field = true; d[kSugarField].fieldFor = kSugarFarm;
    d[kDistillery].id = "distillery"; d[kDistillery].production.inputs = {{gSugar, 1}};
    d[kDistillery].production.outputGood = gAlcohol; d[kDistillery].production.outputAmount = 1; d[kDistillery].production.cycleTicks = 40;
    // Logistik: retryTicks 1 macht die Karren-Zeiten exakt (Dispatch im Tick der Fertigstellung), Speed 20 = 10 Ticks/Tile,
    // Kapazitaet 2, Puffer 4. Kontor 2 Karren, Markthaus 1, Verarbeiter 1.
    for (sim::BuildingDef& b : d) { b.retryTicks = 1; b.cartSpeed = 20; b.cartCapacity = 2; b.buffer = 4; b.inputBuffer = 4; b.fetchRadius = 10; }
    d[kKontor].carts = 2; d[kMarkthaus].carts = 1; d[kMill].carts = 1; d[kBakery].carts = 1; d[kHouse].carts = 1; d[kDistillery].carts = 1;
    return d;
}

// Test-Bevoelkerung: 2 Stufen. Pioniere max 8, Steuer 2 Gold/Einwohner/min, Nahrung 0,25/Einwohner/min (Raten in Tausendsteln)
// (8 Einwohner -> 1 Ware je 300 Ticks), Stoff 0,25 fuer den Aufstieg; Siedler max 12, Steuer 3, Nahrung + Stoff.
sim::PopulationDef makeTestPop() {
    sim::PopulationDef p;
    p.startMoney = 1000; p.moveInTicks = 100; p.moveOutTicks = 200; p.advanceTicks = 900; p.declineTicks = 1200;
    p.houseBuffer = 4; p.growthMaxTax = 120; p.stayMaxTax = 160;
    sim::PopulationDef::Tier t0; t0.id = "pioneer"; t0.name = "Pioniere"; t0.maxResidents = 8; t0.taxH = 200;
    t0.needs.push_back({{gFood}, 250, false});
    t0.needs.push_back({{gCloth}, 250, true});
    sim::PopulationDef::Tier t1; t1.id = "settler"; t1.name = "Siedler"; t1.maxResidents = 12; t1.taxH = 300;
    t1.needs.push_back({{gFood}, 250, false});
    t1.needs.push_back({{gCloth}, 250, false});
    p.tiers = {t0, t1};
    return p;
}

void run(sim::World& w, const sim::SimDefs& sd, int ticks) {
    for (int i = 0; i < ticks; ++i) sim::step(w, sd, sim::kNoCommands);
}

// Karren eines Gebaeudes (Index in w.carts), -1 wenn keiner
int cartOf(const sim::World& w, sim::BuildingHandle home, int nth = 0) {
    for (usize i = 0; i < w.carts.size(); ++i)
        if (w.carts[i].home == home && nth-- == 0) return static_cast<int>(i);
    return -1;
}

// N Ticks ohne Commands
void run(sim::World& w, sim::BuildingDefs defs, int ticks) {
    for (int i = 0; i < ticks; ++i) sim::step(w, defs, sim::kNoCommands);
}

// Strasse direkt setzen (Partei 1). Seit M19 ein Tile-Byte, kein Handle — die Defs bleiben als Parameter, damit die
// ~90 Aufrufer nicht angefasst werden muessen.
bool placeRoad(sim::World& w, sim::BuildingDefs, IVec2 t) { return sim::placeRoad(w, t, kP1); }

// Zwei Felder ueber einer Farm (100 % bei tiles = 2), direkt gesetzt (Insel 1)
void placeFields(sim::World& w, sim::BuildingDefs defs, IVec2 farmOrigin) {
    place1(w, defs, kField, {farmOrigin.x, farmOrigin.y - 1}, 1);
    place1(w, defs, kField, {farmOrigin.x + 1, farmOrigin.y - 1}, 1);
}

// Erster Ursprung auf der Insel, an dem Def `def` gesetzt werden kann (Zeilenreihenfolge).
IVec2 findSpot(const sim::World& w, sim::BuildingDefs defs, u16 def, u8 island) {
    const sim::Island& isl = w.islands[island - 1];
    for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y)
        for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x) {
            u8 found = 0;
            if (canPlace1(w, defs, def, {x, y}, false, &found) == sim::PlaceError::None && found == island)
                return {x, y};
        }
    return {-1, -1};
}

} // namespace

TEST_CASE("defs: buildings laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.buildings().size() >= 10);
    CHECK(defs.categories().size() == 4);
    const int kontor = defs.buildingIndex("kontor");
    const int fisher = defs.buildingIndex("fisher");
    const int farm = defs.buildingIndex("farm_grain");
    const int road = defs.buildingIndex("road");
    const int pier = defs.buildingIndex("pier");
    REQUIRE(kontor >= 0);
    REQUIRE(fisher >= 0);
    REQUIRE(farm >= 0);
    REQUIRE(road >= 0);
    REQUIRE(pier >= 0);
    CHECK(defs.buildingIndex("gibtsnicht") == -1);
    const auto& b = defs.buildings();
    CHECK(b[static_cast<usize>(kontor)].footprint == IVec2{3, 3});
    CHECK(b[static_cast<usize>(kontor)].kontor);
    CHECK(b[static_cast<usize>(kontor)].coast);
    CHECK_FALSE(b[static_cast<usize>(kontor)].buildable);
    CHECK(b[static_cast<usize>(fisher)].coast);
    CHECK(b[static_cast<usize>(farm)].fertilityGood == defs.goodIndex("grain"));
    CHECK(b[static_cast<usize>(farm)].production.outputGood == defs.goodIndex("grain"));
    CHECK(b[static_cast<usize>(road)].road);
    CHECK(b[static_cast<usize>(road)].footprint == IVec2{1, 1});
    CHECK(b[static_cast<usize>(pier)].terrainMask == sim::terrainBit(sim::Terrain::Water));
    // Default-Terrain: Gras + Strand, kein Wald
    const u32 house = b[static_cast<usize>(defs.buildingIndex("house"))].terrainMask;
    CHECK((house & sim::terrainBit(sim::Terrain::Grass)) != 0);
    CHECK((house & sim::terrainBit(sim::Terrain::Beach)) != 0);
    CHECK((house & sim::terrainBit(sim::Terrain::Forest)) == 0);
    // Anzeigenamen sind gueltiges UTF-8 (seit M8/M9 mit Umlauten; das HUD-Font rendert sie, ImGui faltet per asciiFold)
    for (const sim::BuildingDef& d : b) {
        usize i = 0;
        while (i < d.name.size()) CHECK(utf8Next(d.name, i) != kReplacementChar);
        CHECK_FALSE(d.name.empty());
    }
    CHECK(b[static_cast<usize>(road)].name == "Straße");
    CHECK(asciiFold(b[static_cast<usize>(road)].name) == "Strasse");
}

TEST_CASE("buildings: canPlace prueft Terrain, Belegung, Inseln, Fruchtbarkeit, Kueste") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(12, 8);
    // Wasser-Streifen ganz oben (y = 0) auf Insel A: Kueste bei y = 1
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    w.at(0, 4).terrain = sim::Terrain::Forest;   // Wald: seit Rodung bebaubar (Footprint wird Gras)
    w.at(0, 6).terrain = sim::Terrain::Mountain; // Berg bleibt gesperrt
    // Bauradius: ohne Hub ist auf Insel A nichts baubar; Kontor (3..5 / 4..6) deckt alle geprueften Plaetze ab
    CHECK(canPlace1(w, defs, 0, {0, 2}) == sim::PlaceError::OutOfReach);
    REQUIRE(place1(w, defs, kKontor, {3, 4}, 1) != 0);

    CHECK(canPlace1(w, defs, 0, {0, 2}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, 0, {7, 2}) == sim::PlaceError::OutOfReach); // Insel B hat keinen Hub
    CHECK(canPlace1(w, defs, 0, {0, 0}) == sim::PlaceError::BadTerrain);   // Wasser
    CHECK(canPlace1(w, defs, 0, {0, 4}) == sim::PlaceError::None);         // Wald: Rodung beim Setzen
    CHECK(canPlace1(w, defs, 0, {0, 6}) == sim::PlaceError::BadTerrain);   // Berg
    CHECK(canPlace1(w, defs, 0, {11, 2}) == sim::PlaceError::OutOfBounds); // ragt ueber den Rand
    CHECK(canPlace1(w, defs, 0, {5, 2}) == sim::PlaceError::MixedIsland);  // x=5 Insel A, x=6 Insel B
    CHECK(canPlace1(w, defs, 99, {0, 2}) == sim::PlaceError::BadDef);
    CHECK(canPlace1(w, defs, 4, {0, 2}) == sim::PlaceError::NotBuildable);
    CHECK(canPlace1(w, defs, 4, {0, 1}, true) == sim::PlaceError::None); // 3x3 an der Kueste

    // Kueste: Fischer bei y=1 hat Wasser-Nachbarn, bei y=3 nicht
    CHECK(canPlace1(w, defs, 1, {0, 1}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, 1, {0, 3}) == sim::PlaceError::NoCoast);

    // Fruchtbarkeit: Farm braucht Good 4 -> nur Insel A
    u8 isl = 0;
    CHECK(canPlace1(w, defs, 2, {0, 2}, false, &isl) == sim::PlaceError::None);
    CHECK(isl == 1);
    CHECK(canPlace1(w, defs, 2, {7, 2}) == sim::PlaceError::NoFertility);

    // Anleger: nur auf Wasser mit Land-Nachbar
    isl = 0;
    CHECK(canPlace1(w, defs, 5, {1, 0}, true, &isl) == sim::PlaceError::None);
    CHECK(isl == 1);
    CHECK(canPlace1(w, defs, 5, {1, 2}, true) == sim::PlaceError::BadTerrain);

    // Belegung
    const sim::BuildingHandle h = place1(w, defs, 0, {0, 2}, 1);
    REQUIRE(h != 0);
    CHECK(canPlace1(w, defs, 0, {1, 3}) == sim::PlaceError::Occupied);
    CHECK(canPlace1(w, defs, 0, {2, 2}) == sim::PlaceError::None);
}

TEST_CASE("buildings: demolish gibt tiles frei, free-list recycelt handles") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }

    const sim::BuildingHandle house = place1(w, defs, 0, {0, 2}, 1);
    const sim::BuildingHandle kontor = place1(w, defs, 4, {2, 1}, 1);
    REQUIRE(house != 0);
    REQUIRE(kontor != 0);
    CHECK(w.islands[0].city(1).kontor == kontor);
    CHECK(w.at(0, 2).building == house);
    CHECK(w.at(1, 3).building == house);
    CHECK(w.at(4, 3).building == kontor);
    CHECK(w.building(house) != nullptr);
    CHECK(w.buildingAt(1, 3) == w.building(house));

    CHECK_FALSE(sim::demolish(w, defs, kontor)); // unzerstoerbar
    CHECK(w.islands[0].city(1).kontor == kontor);

    CHECK(sim::demolish(w, defs, house));
    CHECK(w.at(0, 2).building == 0);
    CHECK(w.at(1, 2).building == 0);
    CHECK(w.at(0, 3).building == 0);
    CHECK(w.at(1, 3).building == 0);
    CHECK(w.building(house) == nullptr);
    CHECK_FALSE(sim::demolish(w, defs, house)); // schon weg
    CHECK(canPlace1(w, defs, 0, {0, 2}) == sim::PlaceError::None);

    const sim::BuildingHandle again = place1(w, defs, 0, {0, 2}, 1);
    CHECK(again == house); // Slot wiederverwendet
    CHECK(w.buildings.size() == 3);
}

TEST_CASE("buildings: startkontor steht an der kueste von nordland, anleger im wasser") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const int kontorDef = defs.buildingIndex("kontor");
    const int pierDef = defs.buildingIndex("pier");
    REQUIRE(kontorDef >= 0);
    REQUIRE(pierDef >= 0);

    REQUIRE(sim::placeStartKontor(w, defs.buildingDefs(), static_cast<u16>(kontorDef), static_cast<u16>(pierDef), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    const sim::BuildingHandle h = w.islands[0].city(1).kontor;
    REQUIRE(h != 0);
    const sim::Building* k = w.building(h);
    REQUIRE(k != nullptr);
    CHECK(k->island == 1);
    CHECK(k->def == kontorDef);

    bool beachWithWater = false;
    bool pierFound = false;
    for (i32 dy = 0; dy < 3; ++dy)
        for (i32 dx = 0; dx < 3; ++dx) {
            const IVec2 p = k->origin + IVec2{dx, dy};
            const sim::Tile& t = w.at(p.x, p.y);
            REQUIRE(sim::isLand(t.terrain));
            REQUIRE(t.island == 1);
            REQUIRE(t.building == h);
            const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const IVec2 n : n4) {
                const IVec2 q = p + n;
                if (!w.inBounds(q.x, q.y)) continue;
                const sim::Tile& nt = w.at(q.x, q.y);
                if (t.terrain == sim::Terrain::Beach && sim::isWater(nt.terrain)) beachWithWater = true;
                if (const sim::Building* b = w.buildingAt(q.x, q.y); b && b->def == pierDef) {
                    pierFound = true;
                    CHECK(sim::isWater(nt.terrain));
                    CHECK(b->island == 1);
                }
            }
        }
    CHECK(beachWithWater);
    CHECK(pierFound);
    CHECK(w.islands[1].city(1).kontor == 0);
    CHECK(sim::terrainHash(w) != sim::worldHash(w));
}

TEST_CASE("commands: replay ist deterministisch, reihenfolge zaehlt, teil-strassen") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    // Ohne Unterhalt: wer frueher baut, zahlt sonst mehr Unterhalt — hier geht es um die Command-Determinismus
    std::vector<sim::BuildingDef> noUpkeep(defs.buildings());
    for (sim::BuildingDef& d : noUpkeep) d.upkeepH = 0;
    const sim::BuildingDefs bd = noUpkeep;
    const u16 house = static_cast<u16>(defs.buildingIndex("house"));
    const u16 road = static_cast<u16>(defs.buildingIndex("road"));
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor"));
    const u16 fisher = static_cast<u16>(defs.buildingIndex("fisher"));

    sim::World base;
    sim::generateWorld(base, defs.mapgen());
    REQUIRE(sim::placeStartKontor(base, bd, kontor, static_cast<u16>(defs.buildingIndex("pier")), 1, kP1)); // Bauradius
    sim::giveStartStock(base, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    // Ein Platz, an dem 4x2 Tiles frei sind (Haus + zwei Strassen-Tiles rechts davon garantiert gueltig)
    IVec2 spot{-1, -1};
    for (i32 y = 0; y < base.size.y && spot.x < 0; ++y)
        for (i32 x = 0; x < base.size.x - 4 && spot.x < 0; ++x) {
            u8 isl = 0;
            // Strassen-Tiles einzeln pruefen: ein 1x1 am selben Ursprung liegt weiter vom Kontor weg als ein 2x2 (Bauradius)
            if (canPlace1(base, bd, house, {x, y}, false, &isl) == sim::PlaceError::None && isl == 1 &&
                canPlace1(base, bd, house, {x + 1, y}) == sim::PlaceError::None &&
                canPlace1(base, bd, road, {x + 2, y}) == sim::PlaceError::None &&
                canPlace1(base, bd, road, {x + 3, y}) == sim::PlaceError::None)
                spot = {x, y};
        }
    REQUIRE(spot.x >= 0);
    sim::World tmp = base;
    place1(tmp, bd, house, spot, 1);
    // placeRoad, nicht place1: placeBuilding lehnt Strassen-Defs ab (M19) — bis Devlog 029 fiel das nicht auf, weil der
    // erste Fischerplatz der Insel nie auf dieser Zeile lag; mit dem Fluss auf Nordland tat er es.
    REQUIRE(placeRoad(tmp, bd, spot + IVec2{2, 0}));
    REQUIRE(placeRoad(tmp, bd, spot + IVec2{3, 0}));
    const IVec2 fisherSpot = findSpot(tmp, bd, fisher, 1); // ueberlappt weder Haus noch die sicheren Strassen-Tiles
    REQUIRE(fisherSpot.x >= 0);

    // Hausblock + eine Strasse quer darueber (Teil-Strasse: die Haus-Tiles fallen aus) + Ungueltiges + Abriss
    std::vector<sim::Command> cmds;
    cmds.push_back(sim::PlaceBuilding{house, spot});
    cmds.push_back(sim::PlaceBuilding{house, spot});                  // belegt -> ignoriert
    cmds.push_back(sim::PlaceBuilding{kontor, spot + IVec2{4, 4}});   // nicht baubar -> ignoriert
    cmds.push_back(sim::PlaceBuilding{house, {0, 0}});                // Wasser -> ignoriert
    cmds.push_back(sim::PlaceBuilding{fisher, fisherSpot});
    for (i32 x = spot.x - 2; x < spot.x + 4; ++x) cmds.push_back(sim::PlaceBuilding{road, {x, spot.y}});
    cmds.push_back(sim::Demolish{fisherSpot + IVec2{1, 1}});
    cmds.push_back(sim::Demolish{{0, 0}});                            // nichts da -> ignoriert

    sim::World w1 = base, w2 = base;
    for (const sim::Command& c : cmds) {
        const sim::Command one[1] = {c};
        sim::step(w1, bd, one);
    }
    sim::step(w2, bd, cmds);
    for (usize i = 1; i < cmds.size(); ++i) sim::step(w2, bd, sim::kNoCommands); // gleiche Tick-Zahl
    CHECK(w1.tick == w2.tick);
    CHECK(sim::worldHash(w1) == sim::worldHash(w2));
    CHECK(sim::terrainHash(w1) == sim::terrainHash(base));

    // Ergebnis pruefen: Haus steht, Fischer weg, Strassen nur ausserhalb des Hauses
    REQUIRE(w1.buildingAt(spot.x, spot.y) != nullptr);
    CHECK(w1.buildingAt(spot.x, spot.y)->def == house);
    CHECK(w1.buildingAt(fisherSpot.x, fisherSpot.y) == nullptr);
    int roads = 0;
    for (i32 x = spot.x - 2; x < spot.x + 4; ++x)
        if (sim::isRoadAt(w1, x, spot.y)) ++roads;
    CHECK(roads >= 1);
    CHECK(roads <= 4);
    CHECK_FALSE(sim::isRoadAt(w1, spot.x, spot.y));

    // Reihenfolge: zwei ueberlappende Haeuser — wer zuerst kommt, steht
    sim::World a = base, b = base;
    const sim::Command ab[2] = {sim::PlaceBuilding{house, spot}, sim::PlaceBuilding{house, spot + IVec2{1, 0}}};
    const sim::Command ba[2] = {ab[1], ab[0]};
    sim::step(a, bd, ab);
    sim::step(b, bd, ba);
    CHECK(sim::worldHash(a) != sim::worldHash(b));
    CHECK(a.buildingAt(spot.x, spot.y)->origin == spot);
    CHECK(b.buildingAt(spot.x + 1, spot.y)->origin == spot + IVec2{1, 0});
}

TEST_CASE("iso: footprint-anker und streifen-tiefen") {
    // 1x1 entspricht der Tile-Unterkante
    const Vec2 top = gfx::tileToWorld(7.f, 3.f);
    const Vec2 a11 = gfx::footprintAnchor({7, 3}, {1, 1});
    CHECK(a11.x == top.x);
    CHECK(a11.y == top.y + gfx::kTileH);
    CHECK(gfx::footprintLeft({7, 3}, {1, 1}) == top.x - gfx::kTileW / 2);
    CHECK(gfx::footprintStripDepth({7, 3}, {1, 1}, 0) == doctest::Approx(10.5f));
    CHECK(gfx::footprintStripDepth({7, 3}, {1, 1}, 1) == doctest::Approx(10.5f));

    // 3x3 @ (5,5): Raute 192 breit, untere Ecke = Unterkante von (7,7), linker Rand = linke Ecke von (5,7)
    const IVec2 o{5, 5}, fp{3, 3};
    const Vec2 anchor = gfx::footprintAnchor(o, fp);
    const Vec2 bottomTile = gfx::tileToWorld(7.f, 7.f);
    CHECK(anchor.x == bottomTile.x);
    CHECK(anchor.y == bottomTile.y + gfx::kTileH);
    CHECK(gfx::footprintLeft(o, fp) == gfx::tileToWorld(5.f, 7.f).x - gfx::kTileW / 2);
    CHECK(gfx::footprintStrips(fp) == 6);
    // Streifen 5 (x in [64,96) relativ zum Ursprung) liegt zwischen Spalte 2 = Tile (7,5) und Spalte 3 (leer):
    // Tiefe 12.5 — nach Terrain (7,4) [11] und (7,5) [12], vor Wald (8,5) [13] an der rechten Flanke.
    CHECK(gfx::footprintStripDepth(o, fp, 5) == doctest::Approx(12.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 5) > gfx::tileDepth({7, 5}));
    CHECK(gfx::footprintStripDepth(o, fp, 5) < gfx::tileDepth({8, 5}));
    // Mittlere Streifen: vor dem Boden-Tile (7,7) [14], hinter (8,7) [15]
    CHECK(gfx::footprintStripDepth(o, fp, 2) == doctest::Approx(14.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 3) == doctest::Approx(14.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 0) == doctest::Approx(12.5f)); // linke Flanke: (5,7) [12]
    // Tiefen sind monoton zur Mitte hin
    CHECK(gfx::footprintStripDepth(o, fp, 1) == doctest::Approx(13.5f));
    CHECK(gfx::footprintStripDepth(o, fp, 4) == doctest::Approx(13.5f));

    // Gebaeude gegeneinander: B 2x2 @ (8,4) steht rechts-vorne neben A; im gemeinsamen x-Bereich [64,96)
    // muss B (13.5) nach A (12.5) gezeichnet werden.
    const IVec2 ob{8, 4}, fpb{2, 2};
    CHECK(gfx::footprintLeft(ob, fpb) == 64.f);
    CHECK(gfx::footprintStripDepth(ob, fpb, 0) == doctest::Approx(13.5f));
    CHECK(gfx::footprintStripDepth(ob, fpb, 0) > gfx::footprintStripDepth(o, fp, 5));
}

// ---------------------------------------------------------------------------------------------------
// M4: Produktion, Insellager, Szenario
// ---------------------------------------------------------------------------------------------------

TEST_CASE("defs: production, hub, storage, needsTerrain, startStock, scenario") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const auto& b = defs.buildings();
    const auto def = [&](const char* id) -> const sim::BuildingDef& {
        const int i = defs.buildingIndex(id);
        REQUIRE(i >= 0);
        return b[static_cast<usize>(i)];
    };
    CHECK(def("kontor").hub);
    CHECK(def("kontor").storage == 100);
    CHECK(def("kontor").radius == 12);
    CHECK(def("markthaus").hub);
    CHECK(def("markthaus").radius == 10);
    CHECK_FALSE(def("house").hub);
    CHECK(def("woodcutter").resource.terrainMask == sim::terrainBit(sim::Terrain::Forest));
    CHECK(def("woodcutter").resource.tiles == 20);
    CHECK(def("fisher").resource.terrainMask == (sim::terrainBit(sim::Terrain::Water) | sim::terrainBit(sim::Terrain::DeepWater)));
    CHECK(def("woodcutter").resource.radius == 3);
    CHECK(def("woodcutter").production.active());
    CHECK(def("woodcutter").production.outputGood == defs.goodIndex("wood"));
    CHECK(def("woodcutter").production.cycleTicks == 300);
    CHECK(def("woodcutter").production.inputs.empty());
    // Logistik-Defaults aus dem "logistics"-Block + Overrides
    CHECK(def("kontor").carts == 2);
    CHECK(def("markthaus").carts == 2); // Devlog 044: 1 -> 2, der Abholdurchsatz je Hub war der Engpass
    CHECK(def("mill").carts == 1);
    CHECK(def("woodcutter").carts == 0);
    CHECK(def("house").carts == 1); // Wohnhaus: der Einwohner
    CHECK(def("woodcutter").cartSpeed == 20); // 2 Tiles/s = 20 Hundertstel pro Tick
    CHECK(def("woodcutter").cartCapacity == 4); // M9-Tuning: Karren-Kapazitaet 4
    CHECK(def("woodcutter").buffer == 4);
    CHECK(def("mill").inputBuffer == 4);
    CHECK(def("mill").fetchRadius == 10);
    CHECK(def("mill").retryTicks == 10);
    CHECK(def("mill").production.processor());
    CHECK_FALSE(def("woodcutter").production.processor());
    REQUIRE(def("mill").production.inputs.size() == 1);
    CHECK(def("mill").production.inputs[0].first == defs.goodIndex("grain"));
    CHECK(def("mill").production.inputs[0].second == 1);
    CHECK(def("mill").production.cycleTicks == 150);
    CHECK(def("bakery").production.cycleTicks == 100);
    CHECK(def("farm_grain").production.cycleTicks == 150); // M9-Tuning: Getreidekette war der Nahrungs-Flaschenhals
    // Felder/Weiden: flache 1x1-Defs, an ihren Hof gebunden, zaehlen fuer dessen Effizienz
    CHECK(def("field_grain").field);
    CHECK(def("field_grain").footprint == IVec2{1, 1});
    CHECK(def("field_grain").fieldFor == defs.buildingIndex("farm_grain"));
    CHECK(def("pasture").fieldFor == defs.buildingIndex("farm_sheep"));
    REQUIRE(def("farm_grain").resource.buildingDefs.size() == 1);
    CHECK(def("farm_grain").resource.buildingDefs[0] == static_cast<u16>(defs.buildingIndex("field_grain")));
    CHECK(def("farm_grain").resource.active());
    CHECK(def("farm_grain").resource.radius == 3);
    CHECK(def("farm_grain").resource.tiles == 12);
    CHECK(def("farm_sheep").resource.buildingDefs[0] == static_cast<u16>(defs.buildingIndex("pasture")));
    CHECK_FALSE(def("field_grain").production.active());
    CHECK(def("bakery").production.outputAmount == 2);
    CHECK_FALSE(def("house").production.active());
    CHECK(def("house").cost.money == 50);
    REQUIRE(def("house").cost.materials.size() == 1);
    CHECK(def("house").cost.materials[0].first == defs.goodIndex("wood"));
    CHECK(def("house").cost.materials[0].second == 3);
    // Waren-Namen ASCII (werden im Lager-Panel gezeigt)
    for (const data::GoodDef& g : defs.goods())
        for (const char c : g.name) CHECK(static_cast<unsigned char>(c) < 128);

    // Startpaket je Partei (M20): steht in population.json; die 160er-Karte ueberschreibt es nicht, die Welt startet leer
    REQUIRE(defs.mapgen().islands.size() == 3);
    CHECK(defs.mapgen().startStock.empty());
    REQUIRE(defs.population().startStock.size() == 3);
    CHECK(std::count(defs.population().startStock.begin(), defs.population().startStock.end(), sim::GoodAmount{defs.goodIndex("wood"), 100}) == 1);
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    CHECK(w.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 0);
    CHECK(w.islands[1].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 0);
    sim::giveStartStock(w, 1, 1, defs.population().startStock);
    CHECK(w.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] == 100);

    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    CHECK(sc.island == 1);
    CHECK(sc.roads);
    CHECK(sc.items.size() >= 5);
}

TEST_CASE("production: woodcutter liefert exakt, ohne wald kein rohstoff") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1); // Wald (5,8) in Radius 6
    placeRoad(w, defs, {4, 3}); // 4er-Nachbar von Kontor (3,3) und Holzfaeller (4,4)
    REQUIRE(wc == 2);
    CHECK(w.buildings[wc].efficiency == 100);
    CHECK(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 100);

    // Holz bei 60/120/180 im Puffer; der Kontor-Karren (Pfad 1 Tile = 10 Ticks je Richtung) bringt es bei 80/140/200
    run(w, defs, 179);
    CHECK(w.islands[0].city(1).stock[gWood] == 2);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    run(w, defs, 1);
    CHECK(w.islands[0].city(1).stock[gWood] == 2);
    CHECK(w.buildings[wc].outStock == 1);
    CHECK(w.buildings[wc].progress == 0);
    CHECK(w.buildings[1].status == sim::WorkStatus::None); // Kontor (Handle 1) produziert nichts
    run(w, defs, 20);
    CHECK(w.islands[0].city(1).stock[gWood] == 3);
    CHECK(w.buildings[wc].outStock == 0);

    // Ohne Wald im Radius: NoResource, nichts produziert
    sim::World w2 = makeFlatWorld(40, 12);
    place1(w2, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc2 = place1(w2, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w2, defs, {4, 3});
    CHECK(w2.buildings[wc2].efficiency == 0);
    run(w2, defs, 120);
    CHECK(w2.buildings[wc2].status == sim::WorkStatus::NoResource);
    CHECK(w2.islands[0].city(1).stock[gWood] == 0);
}

TEST_CASE("logistics: muehle holt direkt bei der farm, baeckerei bei der muehle (exakte fahrten)") {
    // Ohne Kontor-Karren (carts 0): die Kette laeuft nur ueber die Verarbeiter-Karren.
    // farm(80): Getreide bei 80 im Puffer. Muehle {9,1} -> Farm {6,1}: Pfad (9,3),(8,3),(7,3) = 3 Tiles = 400 -> 20 Ticks
    // je Richtung: Dispatch 80, laden 100, zu Hause 120 -> Intake 121, Mehl bei 160 im Muehlen-Puffer.
    // Baeckerei {12,1} -> Muehle: 3 Tiles: Dispatch 160, laden 180, zu Hause 200 -> Intake 201, 2 Nahrung bei 260.
    auto defs = makeTestDefs();
    defs[kKontor].carts = 0;
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); placeFields(w, defs, {6, 1});
    const sim::BuildingHandle mill = place1(w, defs, kMill, {9, 1}, 1);
    const sim::BuildingHandle bakery = place1(w, defs, kBakery, {12, 1}, 1);
    for (i32 x = 4; x <= 13; ++x) placeRoad(w, defs, {x, 3}); // Strasse laengs unter Kontor, Farm, Muehle, Baeckerei
    REQUIRE(w.carts.size() == 2);
    const int mc = cartOf(w, mill), bc = cartOf(w, bakery);
    REQUIRE(mc >= 0);
    REQUIRE(bc >= 0);

    run(w, defs, 79);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::Idle);
    CHECK(w.buildings[mill].status == sim::WorkStatus::MissingInput);
    run(w, defs, 1); // 80
    CHECK(w.buildings[farm].outStock == 1);
    CHECK(w.buildings[farm].outReserved == 1);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
    CHECK(w.carts[static_cast<usize>(mc)].source == farm);
    CHECK(w.carts[static_cast<usize>(mc)].path.size() == 3);
    run(w, defs, 20); // 100
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToHome);
    CHECK(w.carts[static_cast<usize>(mc)].amount == 1);
    CHECK(w.buildings[farm].outStock == 0);
    CHECK(w.buildings[farm].outReserved == 0);
    run(w, defs, 20); // 120
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::Idle);
    CHECK(w.buildings[mill].inStock[0] == 1);
    run(w, defs, 40); // 160
    CHECK(w.buildings[mill].inStock[0] == 0);
    CHECK(w.buildings[mill].outStock == 1);
    CHECK(w.carts[static_cast<usize>(bc)].state == sim::CartState::ToSource);
    CHECK(w.carts[static_cast<usize>(bc)].source == mill);
    run(w, defs, 40); // 200
    CHECK(w.buildings[bakery].inStock[0] == 1);
    CHECK(w.buildings[mill].outStock == 0);
    run(w, defs, 60); // 260
    CHECK(w.buildings[bakery].outStock == 2);
    // Ohne Hub-Karren erreicht nichts das Insel-Lager
    CHECK(w.islands[0].city(1).stock[gGrain] == 0);
    CHECK(w.islands[0].city(1).stock[gFlour] == 0);
    CHECK(w.islands[0].city(1).stock[gFood] == 0);
}

TEST_CASE("logistics: fallback insel-lager, wenn kein produzent liefert") {
    // Muehle {9,1}, Kontor mit 5 Getreide im Lager, keine Farm. Pfad Muehle -> Kontor: (9,3)..(4,3) = 6 Tiles = 700
    // -> 35 Ticks je Richtung: Dispatch 1, laden 36 (2 Stueck), zu Hause 71 -> Intake 72, Mehl bei 111.
    auto defs = makeTestDefs();
    defs[kKontor].carts = 0;
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.islands[0].city(1).stock[gGrain] = 5;
    const sim::BuildingHandle mill = place1(w, defs, kMill, {9, 1}, 1);
    for (i32 x = 4; x <= 10; ++x) placeRoad(w, defs, {x, 3});
    const int mc = cartOf(w, mill);
    REQUIRE(mc >= 0);
    run(w, defs, 1);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
    CHECK(w.carts[static_cast<usize>(mc)].fromStock);
    CHECK(w.carts[static_cast<usize>(mc)].source == 1);
    CHECK(w.carts[static_cast<usize>(mc)].path.size() == 6);
    run(w, defs, 35); // 36
    CHECK(w.carts[static_cast<usize>(mc)].amount == 2);
    CHECK(w.islands[0].city(1).stock[gGrain] == 3);
    run(w, defs, 35); // 71
    CHECK(w.buildings[mill].inStock[0] == 2);
    run(w, defs, 40); // 111
    CHECK(w.buildings[mill].outStock == 1);
    CHECK(w.buildings[mill].inStock[0] == 1);
    CHECK(w.islands[0].city(1).stock[gGrain] == 1); // zweite Fahrt (Dispatch 72) hat bei 107 wieder 2 geladen
}

TEST_CASE("production: nicht verbunden produziert nichts, markthaus bindet an") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12); // Insel A: x 0..19
    w.at(18, 8).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {17, 4}, 1); // Abstand 14 > 12
    placeRoad(w, defs, {17, 6}); placeRoad(w, defs, {16, 6}); placeRoad(w, defs, {16, 7}); // Strasse zum spaeteren Markthaus
    // ... und weiter zum Kontor: ein Markthaus zaehlt nur mit Strassenverbindung zum Kontor
    for (i32 y = 3; y <= 6; ++y) placeRoad(w, defs, {4, y});
    for (i32 x = 5; x <= 15; ++x) placeRoad(w, defs, {x, 6});
    CHECK(sim::footprintDistance({1, 1}, {3, 3}, {17, 4}, {2, 2}) == 14);
    CHECK_FALSE(sim::isConnected(w, defs, w.buildings[wc]));
    run(w, defs, 120);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);

    const sim::BuildingHandle mh = place1(w, defs, kMarkthaus, {14, 7}, 1); // Abstand 2 <= 10
    CHECK(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(sim::islandCapacity(w, defs, 1, kP1) == 100); // Markthaus gibt keine Kapazitaet
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc].outStock == 1);
    // Nur der Markthaus-Karren kann abholen (Kontor-Radius reicht nicht): Pfad (15,6),(16,6),(17,6) = 20 Ticks je Richtung
    const int mc = cartOf(w, mh);
    REQUIRE(mc >= 0);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::ToSource);
    run(w, defs, 40);
    CHECK(w.islands[0].city(1).stock[gWood] == 1);
    CHECK(w.carts[static_cast<usize>(mc)].state == sim::CartState::Idle);

    REQUIRE(sim::demolish(w, defs, mh));
    CHECK(cartOf(w, mh) == -1); // Karren des Markthauses sind weg
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.islands[0].city(1).stock[gWood] == 1); // kein Recompute noetig: Anbindung wird pro Tick berechnet
}

TEST_CASE("production: lager voll stoppt und ueberschreitet die kapazitaet nie") {
    auto defs = makeTestDefs();
    defs[kKontor].storage = 2;
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    // Lager 2 ist bei 140 voll (Holz 60 -> 80, 120 -> 140); danach holt kein Karren mehr ab, der Puffer (4) fuellt sich
    // bei 180/240/300/360, bei 420 ist er voll -> StorageFull
    for (int t = 1; t <= 480; ++t) {
        sim::step(w, defs, sim::kNoCommands);
        REQUIRE(w.islands[0].city(1).stock[gWood] <= 2);
        REQUIRE(w.buildings[wc].outStock <= 4);
        if (t >= 420) REQUIRE(w.buildings[wc].status == sim::WorkStatus::StorageFull);
        else if (t >= 140) REQUIRE(w.buildings[wc].status == sim::WorkStatus::Working);
    }
    CHECK(w.islands[0].city(1).stock[gWood] == 2);
    CHECK(w.buildings[wc].outStock == 4);
    CHECK(w.buildings[wc].progress == 60 * sim::kProgressScale);
    for (const sim::Cart& c : w.carts) CHECK(c.state == sim::CartState::Idle);
    CHECK(sim::worldHash(w) != 0);
}

TEST_CASE("scenario: buildSettlement liefert gueltige, nicht ueberlappende commands") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")),
                                  static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    const std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);

    int wanted = 0, placedCmds = 0;
    for (const sim::ScenarioItem& it : sc.items) wanted += it.count;
    for (const sim::Command& c : cmds)
        if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && !bd[p->def].road) ++placedCmds;
    CHECK(placedCmds >= wanted / 2); // Platz um das Kontor ist begrenzt, aber der Grossteil muss passen
    CHECK(placedCmds <= wanted);

    const usize before = w.buildings.size();
    sim::step(w, bd, cmds);
    usize alive = 0;
    for (usize i = 1; i < w.buildings.size(); ++i)
        if (w.buildings[i].alive && !bd[w.buildings[i].def].road) ++alive;
    // Kontor + Pier + alle Nicht-Strassen-Commands wurden gesetzt (keine Ueberlappung/Ablehnung)
    CHECK(alive == before - 1 + static_cast<usize>(placedCmds));
}

TEST_CASE("production: deterministisch auf echter karte, 6000 ticks headless < 1 s") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World base;
    sim::generateWorld(base, defs.mapgen());
    REQUIRE(sim::placeStartKontor(base, bd, static_cast<u16>(defs.buildingIndex("kontor")),
                                  static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(base, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    const std::vector<sim::Command> cmds = sim::buildSettlement(base, bd, sc);

    sim::World a = base, b = base;
    sim::step(a, bd, cmds);
    sim::step(b, bd, cmds);
    run(a, bd, 599);
    run(b, bd, 599);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(a.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("food"))] > 30); // Fischer + Startlager 30

    // Nur die Tick-Schleife messen (ohne Defs/Mapgen/Szenario)
    sim::World t = base;
    sim::step(t, bd, cmds);
    const auto t0 = std::chrono::steady_clock::now();
    run(t, bd, 6000 - 1);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    CHECK_MESSAGE(sec < 1.0 * kTimeBudgetScale, "6000 Ticks dauerten ", sec, " s");
    CHECK(t.tick == 6000);
}

// ---------------------------------------------------------------------------------------------------
// M4-Nachschliff: Strassenpflicht, Effizienz, Einheiten-Tiefe
// ---------------------------------------------------------------------------------------------------

TEST_CASE("roads: reach markiert nur hub-verbundene strassen, pfad findet den naechsten hub") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    // Strasse vom Kontor (rechts von (3,3)) nach Osten bis x=9, und eine isolierte Strasse bei (12,8)
    for (i32 x = 4; x <= 9; ++x) placeRoad(w, defs, {x, 3});
    placeRoad(w, defs, {12, 8});

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    REQUIRE(rs.reach.size() == w.tiles.size());
    auto reachAt = [&](i32 x, i32 y) { return rs.reach[static_cast<usize>(y) * w.size.x + x]; };
    CHECK(reachAt(4, 3) == 1);
    CHECK(reachAt(9, 3) == 1);
    CHECK(reachAt(12, 8) == 0); // nicht verbunden
    CHECK(reachAt(5, 5) == 0);  // keine Strasse

    // Holzfaeller bei (8,4): Tile (8,3) grenzt an -> Zugang; bei (12,9): nur die isolierte Strasse -> kein Zugang
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, kP1, {8, 4}, {2, 2}));
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, kP1, {12, 9}, {2, 2}));
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 2, kP1, {8, 4}, {2, 2})); // andere Insel

    std::vector<IVec2> path;
    sim::BuildingHandle hub = 0;
    REQUIRE(sim::roadPathToHub(w, defs, {8, 4}, {2, 2}, 1, kP1, rs, path, &hub));
    CHECK(hub == 1);
    REQUIRE(path.size() == 5); // (8,3) -> (4,3)
    CHECK(path.front() == IVec2{8, 3});
    CHECK(path.back() == IVec2{4, 3});
    CHECK_FALSE(sim::roadPathToHub(w, defs, {12, 9}, {2, 2}, 1, kP1, rs, path, &hub));
}

TEST_CASE("production: ohne strasse keine lieferung, strasse legen und abreissen") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    run(w, defs, 120);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);
    CHECK(w.buildings[wc].progress == 0);

    REQUIRE(placeRoad(w, defs, {4, 3}));
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc].outStock == 1);
    run(w, defs, 20); // Kontor-Karren: 10 Ticks hin, 10 zurueck
    CHECK(w.islands[0].city(1).stock[gWood] == 1);

    REQUIRE(sim::removeRoad(w, {4, 3}));
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    CHECK(w.islands[0].city(1).stock[gWood] == 1);

    // Strasse, die nicht bis zum Kontor reicht, zaehlt nicht
    placeRoad(w, defs, {6, 4}); // grenzt an den Holzfaeller (5,4), aber nicht an den Kontor
    run(w, defs, 10);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    placeRoad(w, defs, {4, 3});
    placeRoad(w, defs, {6, 3}); placeRoad(w, defs, {5, 3});
    run(w, defs, 60);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
}

TEST_CASE("production: effizienz skaliert den ausstoss") {
    auto defs = makeTestDefs();
    defs[kWoodcutter].resource.tiles = 2; // 2 Waldtiles = 100 %
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest; // genau ein Tile im Radius -> 50 %
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    CHECK(w.buildings[wc].efficiency == 50);
    run(w, defs, 119);
    CHECK(w.buildings[wc].outStock == 0);
    CHECK(w.buildings[wc].progress == 119 * 50);
    run(w, defs, 1); // Tick 120: 6000 erreicht
    CHECK(w.buildings[wc].outStock == 1);
    CHECK(w.buildings[wc].progress == 0);
    run(w, defs, 120); // 240: zweite Einheit im Puffer, erste laengst im Lager (140)
    CHECK(w.islands[0].city(1).stock[gWood] == 1);
    CHECK(w.buildings[wc].outStock == 1);

    // Drei Waldtiles -> 100 % (geclampt); kein Wald -> 0 % und NoResource
    sim::World w3 = makeFlatWorld(40, 12);
    w3.at(5, 8).terrain = w3.at(6, 8).terrain = w3.at(7, 8).terrain = sim::Terrain::Forest;
    place1(w3, defs, kKontor, {1, 1}, 1);
    CHECK(w3.buildings[place1(w3, defs, kWoodcutter, {4, 4}, 1)].efficiency == 100);
    sim::World w0 = makeFlatWorld(40, 12);
    place1(w0, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc0 = place1(w0, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w0, defs, {4, 3});
    CHECK(w0.buildings[wc0].efficiency == 0);
    run(w0, defs, 120);
    CHECK(w0.buildings[wc0].status == sim::WorkStatus::NoResource);
    CHECK(w0.islands[0].city(1).stock[gWood] == 0);
    // Vorschau-Helfer liefert dasselbe wie das gesetzte Gebaeude — fuer den Betrieb selbst gefragt, sonst
    // gilt der Holzfaeller, der dort schon steht, als aelterer Anspruchsteller (Devlog 031).
    CHECK(sim::resourceEfficiencyOf(w, defs, wc) == 50);
    // Und genau das ist die neue Regel: ein *Neubau* daneben bekommt nichts mehr, das Tile ist weg.
    CHECK(sim::resourceEfficiency(w, defs, kWoodcutter, {4, 4}, kP1) == 0);
}

TEST_CASE("buildings: felder nur im radius des hofs, effizienz folgt den feldern pro tick") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    CHECK(canPlace1(w, defs, kField, {6, 0}) == sim::PlaceError::NoResourceOwner); // kein Hof
    const sim::BuildingHandle farm = place1(w, defs, kFarm, {6, 1}, 1); // 6..7 x 1..2, Radius 3 -> x 3..10, y 0..5
    placeRoad(w, defs, {4, 3}); placeRoad(w, defs, {5, 3}); placeRoad(w, defs, {6, 3});
    CHECK(canPlace1(w, defs, kField, {6, 0}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kField, {10, 5}) == sim::PlaceError::None);           // Abstand 3
    CHECK(canPlace1(w, defs, kField, {11, 1}) == sim::PlaceError::NoResourceOwner); // Abstand 4
    CHECK(w.buildings[farm].efficiency == 0);
    run(w, defs, 1);
    CHECK(w.buildings[farm].status == sim::WorkStatus::NoResource);

    const sim::Command one[1] = {sim::PlaceBuilding{kField, {6, 0}}};
    sim::step(w, defs, one);
    CHECK(w.buildings[farm].efficiency == 50); // 1/2 Felder, im selben Tick neu berechnet
    CHECK(w.buildings[farm].status == sim::WorkStatus::Working);
    const sim::Command two[1] = {sim::PlaceBuilding{kField, {7, 0}}};
    sim::step(w, defs, two);
    CHECK(w.buildings[farm].efficiency == 100);
    CHECK(sim::countResourceTiles(w, defs, {6, 1}, {2, 2}, defs[kFarm].resource, kP1) == 2);
    const sim::Building* field = w.buildingAt(6, 0);
    REQUIRE(field != nullptr);
    CHECK(field->status == sim::WorkStatus::None);
    const sim::Command gone[1] = {sim::Demolish{{6, 0}}};
    sim::step(w, defs, gone);
    CHECK(w.buildings[farm].efficiency == 50);
    // Feld ausserhalb per Command wird abgelehnt
    const sim::Command outside[1] = {sim::PlaceBuilding{kField, {11, 1}}};
    sim::step(w, defs, outside);
    CHECK(w.buildingAt(11, 1) == nullptr);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::NoResourceOwner)) == "kein passender Betrieb im Radius");
}

TEST_CASE("commands: wald pflanzen nur auf gras im holzfaeller-radius, effizienz steigt") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1); // 4..5 x 4..5, Radius 3
    placeRoad(w, defs, {4, 3});
    CHECK(w.buildings[wc].efficiency == 0);
    CHECK(sim::canPlantForest(w, defs, {5, 8}, kP1) == sim::PlaceError::None);            // Abstand 3
    CHECK(sim::canPlantForest(w, defs, {5, 9}, kP1) == sim::PlaceError::NoResourceOwner);  // Abstand 4
    CHECK(sim::canPlantForest(w, defs, {4, 3}, kP1) == sim::PlaceError::Occupied);         // Strasse
    CHECK(sim::canPlantForest(w, defs, {4, 4}, kP1) == sim::PlaceError::Occupied);         // Holzfaeller selbst
    CHECK(sim::canPlantForest(w, defs, {-1, 0}, kP1) == sim::PlaceError::OutOfBounds);

    const u64 th = sim::terrainHash(w);
    const sim::Command cmds[2] = {sim::PlantForest{{5, 8}}, sim::PlantForest{{5, 9}}};
    sim::step(w, defs, cmds);
    CHECK(w.at(5, 8).terrain == sim::Terrain::Forest);
    CHECK(w.at(5, 9).terrain == sim::Terrain::Grass); // abgelehnt
    CHECK(sim::terrainHash(w) != th);
    CHECK(w.buildings[wc].efficiency == 100); // tiles = 1
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(sim::canPlantForest(w, defs, {5, 8}, kP1) == sim::PlaceError::BadTerrain); // schon Wald
    run(w, defs, 59);
    CHECK(w.buildings[wc].outStock == 1);
}

TEST_CASE("scenario: demo-siedlung ist komplett per strasse angebunden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")),
                                  static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    sim::step(w, bd, sim::buildSettlement(w, bd, sc));
    int producers = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || !bd[b.def].production.active()) continue;
        ++producers;
        CHECK(b.status != sim::WorkStatus::NoRoad);
        CHECK(b.status != sim::WorkStatus::NotConnected);
    }
    CHECK(producers >= 5);

    // Ohne Strassen: alle Produzenten melden "Keine Strasse"
    sim::World w2;
    sim::generateWorld(w2, defs.mapgen());
    sim::placeStartKontor(w2, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1);
    sim::giveStartStock(w2, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    sc.roads = false;
    sim::step(w2, bd, sim::buildSettlement(w2, bd, sc));
    for (usize i = 1; i < w2.buildings.size(); ++i)
        if (w2.buildings[i].alive && bd[w2.buildings[i].def].production.active())
            CHECK(w2.buildings[i].status == sim::WorkStatus::NoRoad);
}

TEST_CASE("iso: entityDepth liegt zwischen den nachbar-streifen") {
    // Einheit im Tile (5,5): Tiefe in [10.25, 10.75]
    CHECK(gfx::entityDepth({5.f, 5.f}) == doctest::Approx(10.25f));
    CHECK(gfx::entityDepth({5.999f, 5.999f}) == doctest::Approx(10.75f).epsilon(0.01));
    CHECK(gfx::entityDepth({5.5f, 5.5f}) == doctest::Approx(10.5f));
    // 1x1-Streifen eines Gebaeudes bei (6,5) (Summe 11) hat Tiefe 11.5 -> immer nach der Einheit;
    // bei (4,5) (Summe 9) Tiefe 9.5 -> immer davor; seitlich (6,4) (Summe 10) Tiefe 10.5 -> hinter der
    // Einheit, sobald diese in der vorderen Tile-Haelfte steht
    CHECK(gfx::footprintStripDepth({6, 5}, {1, 1}, 0) > gfx::entityDepth({5.999f, 5.999f}));
    CHECK(gfx::footprintStripDepth({4, 5}, {1, 1}, 0) < gfx::entityDepth({5.f, 5.f}));
    CHECK(gfx::footprintStripDepth({6, 4}, {1, 1}, 0) < gfx::entityDepth({5.75f, 5.75f}));
    CHECK(gfx::footprintStripDepth({6, 4}, {1, 1}, 0) > gfx::entityDepth({5.25f, 5.25f}));
    // Einheit *auf* dem Gebaeude-Tile: exakter Gleichstand (beide s + 0.5). Das ist der Normalfall
    // "Schiff am Anleger" — der Anleger ist 1x1 auf Wasser und blockiert die Navigation nicht, das Schiff
    // haelt auf der Tile-Mitte (tileCenterQ, s.u.). Der Gleichstand gehoert dem Schiff: SpriteBatch::upload
    // sortiert stabil und ships_.draw fuellt den Batch nach prepareBuildings. Genau deshalb prueft der
    // Klickpfad (game_hud.cpp) shipDepth >= buildingDepth und nicht >.
    CHECK(gfx::entityDepth({5.5f, 5.5f}) == doctest::Approx(gfx::footprintStripDepth({5, 5}, {1, 1}, 0)));
    // Die Praemisse dazu: ein angedocktes Schiff steht exakt auf der Tile-Mitte, der Gleichstand ist also
    // deterministisch und nicht dem Zufall der Sub-Tile-Position geschuldet.
    const IVec2 q = sim::tileCenterQ({5, 5});
    CHECK(static_cast<f32>(q.x) / sim::kPosScale == doctest::Approx(5.5f));
    CHECK(static_cast<f32>(q.y) / sim::kPosScale == doctest::Approx(5.5f));
    // Boden-Layer liegt vor allem
    CHECK(gfx::kGroundDepth < gfx::entityDepth({0.f, 0.f}));
    CHECK(gfx::kRoadDepth < gfx::tileDepth({0, 0}));
    // Radius-Overlay liegt auf dem Boden: nach Strassen, vor dem Terrain-Tile gleicher Summe und allen Streifen
    CHECK(gfx::overlayDepth({5, 5}) > gfx::kRoadDepth);
    CHECK(gfx::overlayDepth({5, 5}) < gfx::tileDepth({5, 5}));
    CHECK(gfx::overlayDepth({5, 5}) < gfx::footprintStripDepth({5, 5}, {1, 1}, 0)); // Footprint-Tile unter dem Gebaeude
    CHECK(gfx::overlayDepth({6, 5}) > gfx::footprintStripDepth({5, 5}, {1, 1}, 0)); // vorderer Nachbar: ueberlappt am Bildschirm nicht
}

TEST_CASE("drehung: gespiegelte streifen lesen die quelle rueckwaerts und decken das rechteck luecken los") {
    // 3x2-Werft bei Scale 1.25: 160 * 1.25 = 200 px, 5 Streifen a 40 px. Gespiegelt liest Ziel-Streifen k den
    // Quell-Streifen n-1-k und landet bei w - px1 — die Streifen pflastern das Rechteck weiterhin ohne Luecke.
    for (const bool mirror : {false, true}) {
        const u32 w = 200;
        const int n = 5;
        std::vector<int> covered(w, 0);
        for (int k = 0; k < n; ++k) {
            const gfx::StripSpan s = gfx::footprintStripSpan(w, n, k, mirror);
            CHECK(s.px1 - s.px0 == 40u);
            const u32 dst = gfx::footprintStripDst(w, s, mirror);
            CHECK(dst == static_cast<u32>(k) * 40u); // Ziel laeuft immer von links nach rechts
            CHECK(s.px0 == (mirror ? static_cast<u32>(n - 1 - k) * 40u : static_cast<u32>(k) * 40u));
            for (u32 x = dst; x < dst + (s.px1 - s.px0); ++x) covered[x]++;
        }
        for (const int c : covered) CHECK(c == 1);
    }
    // Restbreite (w nicht durch n teilbar) haengt am letzten *Quell*-Streifen, gespiegelt also am ersten Ziel-Streifen
    const gfx::StripSpan last = gfx::footprintStripSpan(203, 5, 4, false);
    CHECK(last.px1 == 203u);
    const gfx::StripSpan firstMirrored = gfx::footprintStripSpan(203, 5, 0, true);
    CHECK(firstMirrored.px0 == 160u);
    CHECK(firstMirrored.px1 == 203u);
    CHECK(gfx::footprintStripDst(203, firstMirrored, true) == 0u);
    // sliceX + u-Tausch: der gespiegelte Streifen zeigt denselben Atlas-Ausschnitt, nur mit u0 > u1
    gfx::SpriteRegion r;
    r.x = 100; r.y = 0; r.w = 200; r.h = 100;
    r.u0 = 0.25f; r.u1 = 0.75f; r.v0 = 0.f; r.v1 = 1.f;
    gfx::SpriteRegion a = gfx::sliceX(r, 160, 200);
    gfx::SpriteRegion b = a;
    std::swap(b.u0, b.u1);
    CHECK(a.u0 == doctest::Approx(0.25f + 0.5f * 0.8f));
    CHECK(a.u1 == doctest::Approx(0.75f));
    CHECK(b.u0 == a.u1);
    CHECK(b.u1 == a.u0);
    // Der transponierte Footprint hat denselben Streifen-Anker: linker Rand = Anker - fp.x*32, Breite (w+h)*32 bleibt
    const gfx::ViewRot vr{1, {20, 20}};
    const gfx::ViewRot::Rect2 v = vr.toViewRect({4, 6}, {3, 2});
    CHECK(gfx::footprintStrips(v.fp) == gfx::footprintStrips({3, 2}));
    CHECK(gfx::footprintAnchor(v.origin, v.fp).x - gfx::footprintLeft(v.origin, v.fp) == 2 * 32); // Ecke bei h*32 = 64
}

// ---------------------------------------------------------------------------------------------------
// Picking: der Treffertest muss exakt umkehren, was drawFootprint zeichnet (Devlog 038)
// ---------------------------------------------------------------------------------------------------

TEST_CASE("picking: footprintStripAt kehrt die Streifenabbildung exakt um") {
    // Gegenprobe zur Vorwaertsabbildung: erst hinschreiben, welcher Ziel-Pixel zu welchem Streifen und
    // welchem Quell-Pixel gehoert, dann pruefen, dass footprintStripAt genau das zurueckliefert.
    for (const bool mirror : {false, true}) {
        for (int n = 1; n <= 8; ++n) {
            const auto un = static_cast<u32>(n);
            for (const u32 w : {un * 40u, un * 40u + 3u, un * 16u}) { // teilbar, Restbreite, kleinste Zoomstufe
                std::vector<int> owner(w, -1);
                std::vector<u32> srcPx(w, 0u);
                for (int k = 0; k < n; ++k) {
                    const gfx::StripSpan sp = gfx::footprintStripSpan(w, n, k, mirror);
                    const u32 dst = gfx::footprintStripDst(w, sp, mirror);
                    for (u32 i = 0; i < sp.px1 - sp.px0; ++i) {
                        owner[dst + i] = k;
                        srcPx[dst + i] = mirror ? sp.px1 - 1 - i : sp.px0 + i; // gespiegelt liest der Streifen rueckwaerts
                    }
                }
                for (u32 dx = 0; dx < w; ++dx) {
                    const gfx::StripHit h = gfx::footprintStripAt(w, n, dx, mirror);
                    CHECK(h.strip == owner[dx]);
                    CHECK(h.px == srcPx[dx]);
                }
            }
        }
    }
    // Restbreite gespiegelt: sie haengt am letzten *Quell*-Streifen, also am ersten *Ziel*-Streifen — dort ist
    // Ziel 0 um rem breiter und alle folgenden Ziel-Offsets sind um rem verschoben. Der teilbare Fall oben
    // wuerde eine Regression hier nicht sehen.
    const u32 w = 203, stripPx = 40, rem = 3;
    CHECK(gfx::footprintStripDst(w, gfx::footprintStripSpan(w, 5, 0, true), true) == 0u);
    for (int k = 1; k < 5; ++k)
        CHECK(gfx::footprintStripDst(w, gfx::footprintStripSpan(w, 5, k, true), true) == static_cast<u32>(k) * stripPx + rem);
    CHECK(gfx::footprintStripAt(w, 5, 42, true).strip == 0);   // letzter Pixel des breiten ersten Ziel-Streifens
    CHECK(gfx::footprintStripAt(w, 5, 43, true).strip == 1);
}

TEST_CASE("picking: footprintHitTest trifft den Streifen, den drawFootprint zeichnet") {
    gfx::Camera cam;
    cam.zoomLevel = 2; // Scale 1.0
    cam.dpiScale = 1.f;
    const Vec2 org{500.f, 300.f};
    const IVec2 origin{7, 3}, fp{3, 2}; // Werft: viewBox 160x112 bei Scale 1.0
    const int n = gfx::footprintStrips(fp);
    gfx::SpriteRegion r;
    r.w = 160;
    r.h = 112;
    r.u0 = 0.f;
    r.v0 = 0.f;
    r.u1 = 1.f;
    r.v1 = 1.f;
    const Rect rc = gfx::footprintScreenRect(r, cam, org, origin, fp);
    const f32 x0 = std::round(rc.x), y0 = std::round(rc.y);
    for (const bool mirror : {false, true}) {
        for (int k = 0; k < n; ++k) {
            const gfx::StripSpan sp = gfx::footprintStripSpan(r.w, n, k, mirror);
            const u32 dst = gfx::footprintStripDst(r.w, sp, mirror);
            const gfx::FootprintHit h = gfx::footprintHitTest(r, cam, org, origin, fp, mirror,
                                                              {x0 + static_cast<f32>(dst) + 0.5f, y0 + 10.5f});
            CHECK(h.hit);
            CHECK(h.strip == k); // dieselbe Tiefe, mit der der Renderer diesen Streifen sortiert
            CHECK(h.depth == doctest::Approx(gfx::footprintStripDepth(origin, fp, k)));
            CHECK(h.sy == 10u); // y ist 1:1, nie gespiegelt
            CHECK(h.sx >= sp.px0);
            CHECK(h.sx < sp.px1);
        }
        // Ecken: das gerundete Rechteck gehoert dazu, ein Pixel daneben nicht mehr
        CHECK(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0, y0}).hit);
        CHECK(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0 + 159.f, y0 + 111.f}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0 - 1.f, y0}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0 + 160.f, y0}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0, y0 - 1.f}).hit);
        CHECK_FALSE(gfx::footprintHitTest(r, cam, org, origin, fp, mirror, {x0, y0 + 112.f}).hit);
    }
}

TEST_CASE("picking: inflate zieht Rand und UV nach allen Seiten mit") {
    gfx::SpriteRegion r;
    r.x = 10;
    r.y = 20;
    r.w = 100;
    r.h = 50;
    const f32 inv = 1.f / 4096.f;
    r.u0 = 10 * inv;
    r.v0 = 20 * inv;
    r.u1 = 110 * inv;
    r.v1 = 70 * inv;
    const gfx::SpriteRegion big = gfx::inflate(r, gfx::kOutlineRadius);
    const auto t = gfx::kOutlineRadius;
    CHECK(big.x == r.x - t);
    CHECK(big.y == r.y - t);
    CHECK(big.w == r.w + 2 * t);
    CHECK(big.h == r.h + 2 * t);
    CHECK(big.u0 == doctest::Approx(static_cast<f32>(10 - t) * inv)); // UV bleibt auf Texelkanten -> Taps auf Texelmitten
    CHECK(big.u1 == doctest::Approx(static_cast<f32>(110 + t) * inv));
    CHECK(big.v0 == doctest::Approx(static_cast<f32>(20 - t) * inv));
    CHECK(big.v1 == doctest::Approx(static_cast<f32>(70 + t) * inv));
    // Zu nah am Seitenrand (Minimap-Atlas hat Padding 0): unveraendert statt Underflow
    gfx::SpriteRegion tight = r;
    tight.x = 1;
    CHECK(gfx::inflate(tight, gfx::kOutlineRadius).x == 1u);
}

// ---------------------------------------------------------------------------------------------------
// Bauradius: Kontor/Markthaus bestimmen, wo gebaut werden darf
// ---------------------------------------------------------------------------------------------------

TEST_CASE("buildings: bauradius von kontor und markthaus, erweiterung nur per markthaus") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(60, 12); // Insel A: x 0..29, Insel B: x 30..59
    for (i32 x = 0; x < 30; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; } // Kueste bei y=1

    // Ohne Hub ist nichts baubar — Kontor und Anleger (buildable=false) sind ausgenommen
    CHECK(canPlace1(w, defs, kHouse, {2, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kRoad, {2, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kMarkthaus, {2, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kKontor, {1, 1}, true) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kPier, {1, 0}, true) == sim::PlaceError::None);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::OutOfReach)) == "außerhalb des Bauradius");

    // reachRect: Chebyshev-Rechteck um den Footprint
    const IRect rr = sim::reachRect({1, 1}, {3, 3}, 12);
    CHECK(rr.x == -11); CHECK(rr.y == -11); CHECK(rr.w == 27); CHECK(rr.h == 27);
    CHECK(rr.right() == 16); CHECK(rr.bottom() == 16);

    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1); // Footprint x 1..3
    CHECK(sim::inHubReach(w, defs, 1, kP1, {15, 2}, {2, 2}));
    CHECK_FALSE(sim::inHubReach(w, defs, 1, kP1, {16, 2}, {2, 2}));
    CHECK_FALSE(sim::inHubReach(w, defs, 2, kP1, {15, 2}, {2, 2})); // andere Insel
    CHECK(canPlace1(w, defs, kHouse, {15, 2}) == sim::PlaceError::None);       // Abstand 12
    CHECK(canPlace1(w, defs, kHouse, {16, 2}) == sim::PlaceError::OutOfReach); // Abstand 13
    CHECK(canPlace1(w, defs, kRoad, {15, 2}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kRoad, {16, 2}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kHouse, {32, 2}) == sim::PlaceError::OutOfReach); // Insel B ohne Hub

    // Markthaus muss selbst im Radius stehen und per Strasse am Kontor haengen, dann erweitert es den Bauradius
    for (i32 x = 4; x <= 14; ++x) placeRoad(w, defs, {x, 2}); // (4,2) neben dem Kontor ... (14,5) neben dem Markthaus
    for (i32 y = 3; y <= 5; ++y) placeRoad(w, defs, {14, y});
    CHECK(canPlace1(w, defs, kMarkthaus, {16, 5}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kMarkthaus, {15, 5}) == sim::PlaceError::None);
    const sim::BuildingHandle mh = place1(w, defs, kMarkthaus, {15, 5}, 1); // Footprint x 15..16, y 5..6
    REQUIRE(mh != 0);
    CHECK(canPlace1(w, defs, kHouse, {16, 2}) == sim::PlaceError::None);       // nur im Markthaus-Radius
    CHECK(canPlace1(w, defs, kHouse, {26, 5}) == sim::PlaceError::None);       // Abstand 10 zum Markthaus
    CHECK(canPlace1(w, defs, kHouse, {27, 5}) == sim::PlaceError::OutOfReach); // Abstand 11

    // Commands: ausserhalb wird abgelehnt (Welt wie ein Leerlauf-Tick), innerhalb gesetzt
    sim::World idle = w;
    const sim::Command rejected[1] = {sim::PlaceBuilding{kHouse, {27, 5}}};
    sim::step(w, defs, rejected);
    sim::step(idle, defs, sim::kNoCommands);
    CHECK(w.buildingAt(27, 5) == nullptr);
    CHECK(sim::worldHash(w) == sim::worldHash(idle));
    const sim::Command accepted[1] = {sim::PlaceBuilding{kFarm, {16, 2}}};
    sim::step(w, defs, accepted);
    const sim::Building* farm = w.buildingAt(16, 2);
    REQUIRE(farm != nullptr);
    CHECK(sim::isConnected(w, defs, *farm)); // Anbindung = derselbe Radius

    // Markthaus weg: Bauradius schrumpft, bestehende Gebaeude bleiben, Anbindung faellt weg
    REQUIRE(sim::demolish(w, defs, mh));
    CHECK(canPlace1(w, defs, kHouse, {26, 5}) == sim::PlaceError::OutOfReach);
    CHECK(w.buildingAt(16, 2) != nullptr);
    CHECK_FALSE(sim::isConnected(w, defs, *w.buildingAt(16, 2)));
    CHECK_FALSE(sim::inHubReach(w, defs, 1, kP1, {16, 2}, {2, 2}));
}

TEST_CASE("roads: markthaus zaehlt nur mit strassenverbindung zum kontor, kette ueber markthaeuser") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(60, 12); // Insel A: x 0..29
    w.at(20, 10).terrain = sim::Terrain::Forest;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle mh1 = place1(w, defs, kMarkthaus, {12, 5}, 1); // im Kontor-Radius (Abstand 9), ohne Strasse
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {20, 7}, 1);  // nur im Markthaus-Radius (7), Kontor 17
    // Strassennetz Markthaus <-> Holzfaeller, aber ohne Kontor-Anschluss
    placeRoad(w, defs, {14, 5}); placeRoad(w, defs, {14, 6});
    for (i32 x = 15; x <= 19; ++x) placeRoad(w, defs, {x, 6});
    placeRoad(w, defs, {19, 7});
    const usize road156 = static_cast<usize>(6) * w.size.x + 15;

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[1] == 1);
    CHECK(rs.hubActive[mh1] == 0);
    CHECK(rs.reach[road156] == 0); // Netz ohne Kontor ist nicht erreichbar
    CHECK_FALSE(sim::isConnected(w, defs, w.buildings[mh1]));
    CHECK_FALSE(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(canPlace1(w, defs, kHouse, {23, 5}) == sim::PlaceError::OutOfReach); // nur im Radius des inaktiven Markthauses
    run(w, defs, 120);
    CHECK(w.buildings[mh1].status == sim::WorkStatus::NoRoad);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);

    // Strasse Kontor -> Markthaus: (4,3) neben dem Kontor, (11,5) neben dem Markthaus
    placeRoad(w, defs, {4, 3}); placeRoad(w, defs, {4, 4}); placeRoad(w, defs, {4, 5});
    for (i32 x = 5; x <= 11; ++x) placeRoad(w, defs, {x, 5});
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[mh1] == 1);
    CHECK(rs.reach[road156] == 1); // ueber das Markthaus erreichbar
    CHECK(sim::isConnected(w, defs, w.buildings[mh1]));
    CHECK(sim::isConnected(w, defs, w.buildings[wc]));
    CHECK(canPlace1(w, defs, kHouse, {23, 5}) == sim::PlaceError::None);
    run(w, defs, 60);
    CHECK(w.buildings[mh1].status == sim::WorkStatus::None);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc].outStock + w.buildings[wc].outReserved >= 1); // Holz im Puffer, Markthaus-Karren unterwegs

    // Kette: zweites Markthaus haengt nur ueber das erste am Netz
    CHECK(canPlace1(w, defs, kHouse, {28, 7}) == sim::PlaceError::OutOfReach);
    const sim::BuildingHandle mh2 = place1(w, defs, kMarkthaus, {23, 7}, 1); // Abstand 10 zu mh1
    for (i32 x = 20; x <= 22; ++x) placeRoad(w, defs, {x, 6});             // am Holzfaeller vorbei ...
    placeRoad(w, defs, {22, 7});                                            // ... neben mh2 (23,7)
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[mh2] == 1);
    CHECK(canPlace1(w, defs, kHouse, {28, 7}) == sim::PlaceError::None);

    // Netz unterbrechen: alles hinter der Luecke faellt ab, Gebaeude bleiben stehen
    REQUIRE(sim::removeRoad(w, {4, 4}));
    sim::roadReach(w, defs, rs);
    CHECK(rs.hubActive[mh1] == 0);
    CHECK(rs.hubActive[mh2] == 0);
    CHECK(canPlace1(w, defs, kHouse, {28, 7}) == sim::PlaceError::OutOfReach);
    CHECK(canPlace1(w, defs, kHouse, {23, 5}) == sim::PlaceError::OutOfReach);
    run(w, defs, 1);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NotConnected);
    CHECK(w.buildings[mh1].status == sim::WorkStatus::NoRoad);
    CHECK(w.buildings[mh2].status == sim::WorkStatus::NoRoad);
    CHECK(w.building(wc) != nullptr);
}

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

TEST_CASE("logistics: kette bis nahrung im lager mit kontor-karren, puffer-grenzen") {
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
        REQUIRE(w.islands[0].city(1).stock[gFood] <= 100);
    }
    CHECK(w.islands[0].city(1).stock[gFood] > 0);
    CHECK(w.buildings[bakery].progress + w.buildings[bakery].outStock + w.islands[0].city(1).stock[gFood] > 0);
    // Kontor-Karren konkurrieren um Getreide/Mehl: was sie holen, landet im Lager und dient der Muehle als Fallback
    CHECK(w.islands[0].city(1).stock[gFood] >= 4);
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
    REQUIRE(p.tiers[0].needs.size() == 2);
    CHECK(p.tiers[0].needs[0].goods == std::vector<i32>{defs.goodIndex("food")});
    CHECK(p.tiers[0].needs[0].rateM == 40);
    CHECK_FALSE(p.tiers[0].needs[0].forAdvance);
    CHECK(p.tiers[0].needs[1].forAdvance);
    REQUIRE(p.tiers[1].needs.size() == 3);
    CHECK(p.tiers[1].needs[2].goods == std::vector<i32>{defs.goodIndex("alcohol"), defs.goodIndex("tobacco")});
    CHECK(p.tiers[2].sprite == "buildings/house_citizen");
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
    w.islands[0].city(1).stock[gFood] = 10;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1); // Pfad (4,3) = 1 Tile = 10 Ticks je Richtung
    placeRoad(w, defs, {4, 3});
    const int hc = cartOf(w, house);
    REQUIRE(hc >= 0);
    const sim::Cart& c = w.carts[static_cast<usize>(hc)];
    run(w, sd, 1);
    CHECK(c.state == sim::CartState::ToSource);
    CHECK(c.fromStock);
    CHECK(c.source == 1);
    CHECK(c.good == gFood);
    CHECK(c.inputSlot == 0);
    CHECK(c.path.size() == 1);
    run(w, sd, 10); // 11: geladen
    CHECK(c.amount == 2);
    CHECK(w.islands[0].city(1).stock[gFood] == 8);
    run(w, sd, 10); // 21: zu Hause
    CHECK(w.buildings[house].inStock[0] == 2);
    run(w, sd, 21); // 42: zweiter Gang, Vorrat voll
    CHECK(w.buildings[house].inStock[0] == 4);
    CHECK(w.islands[0].city(1).stock[gFood] == 6);
    run(w, sd, 1); // 43: nichts mehr zu holen
    CHECK(c.state == sim::CartState::Idle);
    CHECK(w.buildings[house].status == sim::WorkStatus::Working);
    // Zuzug: +1 alle 100 Ticks (ab Tick 1), 8 Einwohner bei 800
    run(w, sd, 57); // 100
    CHECK(w.buildings[house].residents == 1);
    run(w, sd, 700); // 800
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
    w.islands[0].city(1).stock[gFood] = 20;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
    REQUIRE(house != 0);
    placeRoad(w, defs, {4, 3});

    run(w, sd, 21);
    CHECK(w.buildings[house].inStock[0] == 4);        // erste Ladung voll
    run(w, sd, 21);
    CHECK(w.buildings[house].inStock[0] == 6);        // zweite nur noch 2 — vorher 8, mit der dritten 9
    CHECK(w.islands[0].city(1).stock[gFood] == 14);   // exakt 6 aus dem Lager, kein Schwund
    // Ueber die ganze Zuzugs- und Verbrauchsphase: der Vorrat bleibt unter der Grenze, und er wird auch erreicht.
    i32 seenMax = 0;
    for (int t = 0; t < 3000; ++t) {
        sim::step(w, sd, sim::kNoCommands);
        for (usize k = 0; k < 2; ++k) REQUIRE(w.buildings[house].inStock[k] <= pop.houseBuffer);
        seenMax = std::max(seenMax, w.buildings[house].inStock[0]);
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
    w.islands[0].city(1).stock[gFood] = 9;
    run(w, sd, 600);
    i32 lo = 1000, hi = 0, sum = 0;
    for (const sim::BuildingHandle hh : h) {
        const i32 v = w.buildings[hh].inStock[0];
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        sum += v;
    }
    CHECK(sum + w.islands[0].city(1).stock[gFood] == 9); // Erhaltung: nichts entsteht, nichts verfaellt
    CHECK(hi - lo <= pop.houseShareStep);                // die Spanne ist die Aussage (vorher: 6 gegen 0)
    CHECK(lo >= 2);                                      // auch das fernste Haus wurde bedient

    // Block 2: Dauerbetrieb mit Verbrauch und knappem Zufluss — niemand darf abrutschen.
    for (const sim::BuildingHandle hh : h) w.buildings[hh].residents = 8; // 1 Nahrung je 300 Ticks je Haus
    for (int t = 0; t < 3000; ++t) {
        if (t % 80 == 0) w.islands[0].city(1).stock[gFood] += 1; // ~94 % Deckung: knapp, aber tragbar
        sim::step(w, sd, sim::kNoCommands);
        for (const sim::BuildingHandle hh : h) REQUIRE(w.buildings[hh].inStock[0] <= pop.houseBuffer);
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
    w.buildings[house].inStock[0] = 4; // Lager leer -> kein Nachschub
    // 8 Einwohner * 25 Hundertstel = 200 je Tick -> 1 Ware je 300 Ticks
    run(w, sd, 299);
    CHECK(w.buildings[house].inStock[0] == 4);
    CHECK(w.buildings[house].status == sim::WorkStatus::Working);
    run(w, sd, 1); // 300
    CHECK(w.buildings[house].inStock[0] == 3);
    run(w, sd, 899); // 1199
    CHECK(w.buildings[house].inStock[0] == 1);
    CHECK(w.buildings[house].status == sim::WorkStatus::Working);
    run(w, sd, 1); // 1200: letzte Einheit verbraucht -> Grundbedarf fehlt
    CHECK(w.buildings[house].inStock[0] == 0);
    CHECK(w.buildings[house].status == sim::WorkStatus::MissingInput);
    CHECK(w.buildings[house].residents == 8);
    run(w, sd, 198); // 1398
    CHECK(w.buildings[house].residents == 8);
    run(w, sd, 1); // 1399: 200 Ticks unerfuellt -> einer geht
    CHECK(w.buildings[house].residents == 7);
    CHECK(w.buildings[house].unmet == 200);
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
        w.islands[0].city(1).stock[gFood] = 100;
        const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
        placeRoad(w, defs, {4, 3});
        w.buildings[house].residents = residents;
        w.buildings[house].inStock[0] = 4;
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
    w.islands[0].city(1).stock[gFood] = 100;
    w.islands[0].city(1).stock[gCloth] = 100;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    w.buildings[house].residents = 8; // voll
    // Einwohner: Nahrung bei 21 zu Hause, Stoff bei 42 -> ab Tick 42 alles erfuellt -> Aufstieg bei 42 + 899 = 941
    run(w, sd, 42);
    CHECK(w.buildings[house].inStock[0] == 2);
    CHECK(w.buildings[house].inStock[1] == 2);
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

    // Nahrung kappen: Lager und Vorrat leer, unterwegs nichts mehr
    w.islands[0].city(1).stock[gFood] = 0;
    w.buildings[house].inStock[0] = 0;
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
    w.islands[0].city(1).stock[gFood] = 100;
    const sim::BuildingHandle house = place1(w, defs, kHouse, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    w.buildings[house].residents = 8;
    w.buildings[house].inStock[0] = 4;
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
        w.islands[island - 1].city(1).stock[gFood] = 100;
        const sim::BuildingHandle house = place1(w, defs, kHouse, {x + 4, 4}, island);
        placeRoad(w, defs, {x + 4, 3});
        w.buildings[house].residents = 8;
        w.buildings[house].inStock[0] = 4;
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
    CHECK(w.islands[0].city(1).stock[wood] == 100);

    const IVec2 spot = findSpot(w, bd, house, 1);
    REQUIRE(spot.x >= 0);
    const sim::Command build[1] = {sim::PlaceBuilding{house, spot}};
    sim::step(w, sd, build);
    REQUIRE(w.buildingAt(spot.x, spot.y) != nullptr);
    CHECK(w.player(1).money == 4950);
    CHECK(w.islands[0].city(1).stock[wood] == 97);

    // Ohne Holz kein Haus, Strasse (nur Geld) geht weiter. Der Platz wird als Hausplatz gesucht, solange Holz da ist:
    // der erste Strassenplatz der Insel kann seit Devlog 029 neben einem Fluss liegen, wo kein 2x2-Haus hinpasst.
    IVec2 spot2{-1, -1};
    for (i32 y = 0; y < w.size.y && spot2.x < 0; ++y)
        for (i32 x = 0; x < w.size.x && spot2.x < 0; ++x) // Haus und Strasse am selben Ursprung (der 1x1 liegt weiter vom Kontor weg)
            if (canPlace1(w, bd, house, {x, y}) == sim::PlaceError::None && canPlace1(w, bd, road, {x, y}) == sim::PlaceError::None) spot2 = {x, y};
    REQUIRE(spot2.x >= 0);
    w.islands[0].city(1).stock[wood] = 2;
    CHECK(canPlace1(w, bd, house, spot2) == sim::PlaceError::NoMaterials);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::NoMaterials)) == "Material fehlt");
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
    REQUIRE(defs.loadScenario(std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json", sc));
    sim::World a = make(), b = make();
    const std::vector<sim::Command> cmds = sim::buildSettlement(a, bd, sc);
    const auto t0 = std::chrono::steady_clock::now();
    sim::step(a, sd, cmds);
    run(a, sd, 18000 - 1);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    sim::step(b, sd, cmds);
    run(b, sd, 18000 - 1);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK_MESSAGE(sec < 5.0, "30 Minuten dauerten ", sec, " s");

    int houses = 0, residents = 0;
    for (usize i = 1; i < a.buildings.size(); ++i) {
        const sim::Building& h = a.buildings[i];
        if (!h.alive || !bd[h.def].residence) continue;
        ++houses;
        residents += h.residents;
        CHECK(h.residents > 0);
    }
    CHECK(houses == 4);
    CHECK(residents >= 20);
    CHECK(a.player(1).money > 3000);                                          // Baukosten ~1300, danach positive Bilanz
    CHECK(sim::taxPerMinuteH(a, sd) > sim::upkeepPerMinuteH(a, bd)); // laufende Bilanz positiv
    const i32 cap = sim::islandCapacity(a, bd, 1, kP1);
    for (usize g = 0; g < sim::kMaxGoods; ++g) CHECK(a.islands[0].city(1).stock[g] <= cap);
}

// ---------------------------------------------------------------------------------------------------------------
// M6: Schiffe — Pfadsuche, Bewegung, Docking, Determinismus
// ---------------------------------------------------------------------------------------------------------------

namespace {

std::vector<sim::ShipDef> makeTestShipDefs() {
    sim::ShipDef s;
    s.id = "schooner"; s.name = "Schoner"; s.sprite = "units/ship";
    s.speedQ = 300; s.turnTicks = 2; // 3 Tiles/s, 45 Grad je 2 Ticks
    return {s};
}
const sim::NavDef kTestNav{3};

// Laeuft den Wegpunktpfad tileweise ab (8er-Schritte) und prueft: nur Wasser, keine Ecke geschnitten. Gibt Schritte zurueck.
int walkPath(const sim::World& w, IVec2 from, const std::vector<IVec2>& path) {
    int steps = 0;
    IVec2 cur = from;
    for (const IVec2 wp : path) {
        const IVec2 d = wp - cur;
        REQUIRE((d.x == 0 || d.y == 0 || std::abs(d.x) == std::abs(d.y))); // 8-Richtungs-Segment
        const i32 sx = (d.x > 0) - (d.x < 0), sy = (d.y > 0) - (d.y < 0);
        while (!(cur == wp)) {
            if (sx && sy) {
                CHECK(sim::isNavigable(w, cur.x + sx, cur.y));
                CHECK(sim::isNavigable(w, cur.x, cur.y + sy));
            }
            cur = {cur.x + sx, cur.y + sy};
            CHECK(sim::isNavigable(w, cur.x, cur.y));
            ++steps;
        }
    }
    return steps;
}

void landBlock(sim::World& w, IRect r, u8 island = 1) {
    for (i32 y = r.y; y < r.bottom(); ++y)
        for (i32 x = r.x; x < r.right(); ++x) { w.at(x, y).terrain = sim::Terrain::Grass; w.at(x, y).island = island; }
}

} // namespace

TEST_CASE("defs: ships laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    REQUIRE(defs.ships().size() == 1);
    CHECK(defs.ships()[0].id == "schooner");
    CHECK(defs.shipIndex("schooner") == 0);
    CHECK(defs.ships()[0].speedQ == 300); // 3 Tiles/s
    CHECK(defs.ships()[0].turnTicks == 2);
    CHECK(defs.ships()[0].holdSlots == 4);
    CHECK(defs.nav().coastPenalty == 3);
    CHECK(defs.simDefs().ships.size() == 1);
    const int pier = defs.buildingIndex("pier");
    REQUIRE(pier >= 0);
    CHECK(defs.buildings()[static_cast<usize>(pier)].pier);
}

TEST_CASE("pathfind: geradeaus, diagonal, um eine insel herum, binnensee, ziel auf land") {
    sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
    sim::NavScratch s;
    std::vector<IVec2> path;

    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 15}, {20, 15}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{20, 15});
    CHECK(walkPath(w, {2, 15}, path) == 18);

    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 2}, {12, 12}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{12, 12});

    REQUIRE(sim::findWaterPath(w, kTestNav, {5, 5}, {5, 5}, s, path));
    CHECK(path.empty());

    // Landblock x 10..14, y 8..22 zwischen Start und Ziel
    landBlock(w, {10, 8, 5, 15});
    REQUIRE(sim::findWaterPath(w, kTestNav, {5, 15}, {20, 15}, s, path));
    CHECK(path.size() >= 3); // ausweichen, vorbei, zurueck
    for (const IVec2 p : path) CHECK(sim::isNavigable(w, p.x, p.y));
    const int steps = walkPath(w, {5, 15}, path);
    CHECK(steps > 15);  // laenger als die Luftlinie
    CHECK(steps <= 40); // aber kein Irrweg
    CHECK(path.back() == IVec2{20, 15});

    // Ziel auf Land: naechstes Wasser-Tile wird angefahren
    REQUIRE(sim::findWaterPath(w, kTestNav, {5, 15}, {12, 15}, s, path));
    REQUIRE(!path.empty());
    CHECK(sim::isNavigable(w, path.back().x, path.back().y));
    CHECK(std::max(std::abs(path.back().x - 12), std::abs(path.back().y - 15)) == 3); // Blockrand (x 9 oder 15)

    // Binnensee: Wasser (25,25) rundum von Land umschlossen
    landBlock(w, {24, 24, 3, 3});
    w.at(25, 25).terrain = sim::Terrain::Water; w.at(25, 25).island = 0;
    CHECK_FALSE(sim::findWaterPath(w, kTestNav, {2, 2}, {25, 25}, s, path));
    CHECK_FALSE(sim::findWaterPath(w, kTestNav, {25, 25}, {2, 2}, s, path));
    // Start auf Land ist ungueltig
    CHECK_FALSE(sim::findWaterPath(w, kTestNav, {12, 15}, {2, 2}, s, path));
    CHECK(sim::nearestWater(w, {12, 15}, 4096) == IVec2{9, 15});
}

TEST_CASE("pathfind: kuestenabstand als kosten — offenes wasser bevorzugt, enge kanaele befahrbar") {
    // Kuestenstreifen y 0..1: der direkte Weg entlang y = 2 kostet 3x, der Umweg ueber y = 3 ist billiger
    sim::World w = makeFlatWorld(40, 12, sim::Terrain::Water);
    landBlock(w, {0, 0, 40, 2});
    sim::NavScratch s;
    std::vector<IVec2> path;
    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 2}, {37, 2}, s, path));
    REQUIRE(path.size() == 3);
    CHECK(path[0] == IVec2{3, 3});
    CHECK(path[1] == IVec2{37, 3}); // orthogonal in das Penalty-Tile (30) ist billiger als diagonal (42)
    CHECK(path[2] == IVec2{37, 2});
    // Ohne Penalty: geradeaus
    REQUIRE(sim::findWaterPath(w, sim::NavDef{1}, {2, 2}, {37, 2}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{37, 2});

    // Kanal 3 breit (y 2..4): Mitte ohne Penalty -> gerade Linie in der Mitte
    sim::World c = makeFlatWorld(40, 7, sim::Terrain::Grass);
    for (i32 y = 2; y <= 4; ++y)
        for (i32 x = 0; x < 40; ++x) { c.at(x, y).terrain = sim::Terrain::Water; c.at(x, y).island = 0; }
    REQUIRE(sim::findWaterPath(c, kTestNav, {1, 3}, {38, 3}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{38, 3});
    // Kanal 1 breit: trotz Penalty befahrbar
    for (i32 x = 0; x < 40; ++x) { c.at(x, 2).terrain = sim::Terrain::Grass; c.at(x, 2).island = 1; c.at(x, 4).terrain = sim::Terrain::Grass; c.at(x, 4).island = 1; }
    REQUIRE(sim::findWaterPath(c, kTestNav, {1, 3}, {38, 3}, s, path));
    REQUIRE(path.size() == 1);
    CHECK(path[0] == IVec2{38, 3});
}

TEST_CASE("ship: bewegung exakt, ankunft ohne oszillieren, heading dreht schrittweise") {
    const std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
    const u16 ship = sim::spawnShip(w, sdefs, 0, {2, 15}, 0);
    REQUIRE(ship == 1);
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.ships[0].pos == IVec2{2500, 15500});

    // 10 Tiles geradeaus (+x): 10000 / 300 -> 34 Ticks, Position linear
    std::vector<sim::Command> cmds{sim::MoveShip{ship, {12, 15}}};
    sim::step(w, sd, cmds);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    CHECK(w.ships[0].target == IVec2{12, 15});
    CHECK(w.ships[0].pos == IVec2{2800, 15500}); // Tick 1 faehrt schon
    run(w, sd, 9);
    CHECK(w.ships[0].pos == IVec2{5500, 15500});
    run(w, sd, 23);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    CHECK(w.ships[0].pos == IVec2{12400, 15500});
    run(w, sd, 1);
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.ships[0].pos == IVec2{12500, 15500});
    CHECK(w.ships[0].path.empty());
    CHECK(w.ships[0].target == IVec2{-1, -1});
    run(w, sd, 10);
    CHECK(w.ships[0].pos == IVec2{12500, 15500}); // steht

    // Diagonal 10 Tiles: isqrt(2 * 10000^2) = 14142 -> 48 Ticks, bleibt auf der Diagonale
    sim::World d = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(d, sdefs, 0, {2, 2}, 1) == 1);
    cmds = {sim::MoveShip{1, {12, 12}}};
    sim::step(d, sd, cmds);
    run(d, sd, 46);
    CHECK(d.ships[0].state == sim::ShipState::Moving);
    CHECK(d.ships[0].pos.x == d.ships[0].pos.y);
    CHECK(d.ships[0].pos.x < 12500);
    run(d, sd, 1);
    CHECK(d.ships[0].state == sim::ShipState::Idle);
    CHECK(d.ships[0].pos == IVec2{12500, 12500});

    // Heading: 0 -> 4 (Gegenrichtung) in 4 Schritten je 2 Ticks; 1 -> 7 ueber den kuerzeren Weg (2 Schritte)
    sim::World h = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(h, sdefs, 0, {20, 15}, 0) == 1);
    cmds = {sim::MoveShip{1, {5, 15}}};
    sim::step(h, sd, cmds);
    CHECK(h.ships[0].targetHeading == 4);
    CHECK(h.ships[0].heading == 0);
    run(h, sd, 6); // Tick 7
    CHECK(h.ships[0].heading == 3);
    run(h, sd, 1); // Tick 8
    CHECK(h.ships[0].heading == 4);
    sim::World h2 = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(h2, sdefs, 0, {5, 15}, 1) == 1);
    cmds = {sim::MoveShip{1, {15, 5}}}; // +x -y = Richtung 7
    sim::step(h2, sd, cmds);
    CHECK(h2.ships[0].targetHeading == 7);
    run(h2, sd, 1);
    CHECK(h2.ships[0].heading == 0);
    run(h2, sd, 2);
    CHECK(h2.ships[0].heading == 7);
}

TEST_CASE("ship: neues ziel unterwegs, stopp auf eigenem tile, kein weg") {
    const std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(w, sdefs, 0, {2, 15}, 0) == 1);
    std::vector<sim::Command> cmds{sim::MoveShip{1, {22, 15}}};
    sim::step(w, sd, cmds);
    run(w, sd, 14); // Tick 15: x = 2500 + 15 * 300 = 7000, Tile 7 (Mitte 7500)
    CHECK(w.ships[0].pos == IVec2{7000, 15500});

    // Neues Ziel quer zur Fahrt: erst zurueck zur Tile-Mitte (500), dann 10 Tiles -> 10500 / 300 = 35 Ticks
    cmds = {sim::MoveShip{1, {7, 25}}};
    sim::step(w, sd, cmds); // Tick 16
    REQUIRE(w.ships[0].path.size() == 2);
    CHECK(w.ships[0].path[0] == IVec2{7, 15});
    CHECK(w.ships[0].path[1] == IVec2{7, 25});
    CHECK(w.ships[0].pos == IVec2{7300, 15500});
    run(w, sd, 33); // Tick 49
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    run(w, sd, 1); // Tick 50
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.ships[0].pos == IVec2{7500, 25500});

    // Neues Ziel in Fahrtrichtung: kein Zwischenstopp an der Mitte noetig (Schiff liegt auf der Linie)
    sim::World v = makeFlatWorld(30, 30, sim::Terrain::Water);
    REQUIRE(sim::spawnShip(v, sdefs, 0, {2, 15}, 0) == 1);
    cmds = {sim::MoveShip{1, {22, 15}}};
    sim::step(v, sd, cmds);
    run(v, sd, 15); // Tick 16: x = 2500 + 16 * 300 = 7300 (vor der Mitte 7500, auf der Linie)
    cmds = {sim::MoveShip{1, {25, 15}}};
    sim::step(v, sd, cmds);
    REQUIRE(v.ships[0].path.size() == 1); // auf der Linie -> direkt weiter, kein Zwischenwegpunkt
    run(v, sd, 3); // 7300 + 4*300 = 8500 (Mitte 7500 wurde ohne Halt passiert)
    CHECK(v.ships[0].pos == IVec2{8500, 15500});
    // Gegenrichtung von jenseits der Mitte (8800): Linie stimmt, kein Rueckweg zur Mitte noetig
    run(v, sd, 1); // 8800
    cmds = {sim::MoveShip{1, {2, 15}}};
    sim::step(v, sd, cmds);
    REQUIRE(v.ships[0].path.size() == 1);
    CHECK(v.ships[0].path[0] == IVec2{2, 15});
    CHECK(v.ships[0].pos == IVec2{8500, 15500});

    // Stopp: Ziel = eigenes Tile
    cmds = {sim::MoveShip{1, sim::posTile(v.ships[0].pos)}};
    sim::step(v, sd, cmds);
    CHECK(v.ships[0].state == sim::ShipState::Idle);
    CHECK(v.ships[0].path.empty());
    CHECK(v.ships[0].pos == IVec2{8500, 15500});

    // Kein Weg: Binnensee -> Schiff bleibt, noPath gesetzt; naechster gueltiger Befehl loescht das Flag
    landBlock(v, {24, 24, 3, 3});
    v.at(25, 25).terrain = sim::Terrain::Water; v.at(25, 25).island = 0;
    cmds = {sim::MoveShip{1, {25, 25}}};
    sim::step(v, sd, cmds);
    CHECK(v.ships[0].state == sim::ShipState::Idle);
    CHECK(v.ships[0].noPath);
    cmds = {sim::MoveShip{1, {20, 20}}};
    sim::step(v, sd, cmds);
    CHECK(v.ships[0].state == sim::ShipState::Moving);
    CHECK_FALSE(v.ships[0].noPath);
    // Ungueltige Schiffs-Nr. wird ignoriert
    cmds = {sim::MoveShip{7, {20, 20}}};
    sim::step(v, sd, cmds);
    CHECK(v.ships.size() == 1);
}

TEST_CASE("ship: startschiff am anleger, docking bei ankunft") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    const sim::BuildingHandle kontor = place1(w, bdefs, kKontor, {2, 1}, 1); // 3x3, Kueste bei y = 0
    REQUIRE(kontor != 0);
    const sim::BuildingHandle pier = place1(w, bdefs, kPier, {3, 0}, 1);
    REQUIRE(pier != 0);

    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    const sim::Ship& s = w.ships[0];
    CHECK(s.state == sim::ShipState::Docked);
    CHECK(s.dockedAt == pier);
    CHECK(s.pos == sim::tileCenterQ({3, 0}));
    CHECK(s.heading == 6); // vom Kontor weg = -y
    CHECK(sim::pierNear(w, bdefs, {4, 0}) == pier);
    CHECK(sim::pierNear(w, bdefs, {0, 0}) == 0);

    // Wegfahren (3 Tiles nach -x: 3000 / 300 = 10 Ticks) -> Idle, kein Anleger in der Naehe
    std::vector<sim::Command> cmds{sim::MoveShip{1, {0, 0}}};
    sim::step(w, sd, cmds);
    CHECK(s.state == sim::ShipState::Moving);
    CHECK(s.dockedAt == 0);
    run(w, sd, 9);
    CHECK(s.state == sim::ShipState::Idle);
    CHECK(s.pos == sim::tileCenterQ({0, 0}));
    // Zurueck neben den Anleger -> Docked
    cmds = {sim::MoveShip{1, {2, 0}}};
    sim::step(w, sd, cmds);
    run(w, sd, 6);
    CHECK(s.state == sim::ShipState::Docked);
    CHECK(s.dockedAt == pier);
    // Insel ohne Kontor: kein Startschiff
    CHECK(sim::placeStartShip(w, bdefs, sdefs, 0, 2) == 0);
    // Kontor ohne Anleger: Wasser neben dem Kontor, Idle
    sim::World k = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { k.at(x, 0).terrain = sim::Terrain::Water; k.at(x, 0).island = 0; }
    REQUIRE(place1(k, bdefs, kKontor, {2, 1}, 1) != 0);
    REQUIRE(sim::placeStartShip(k, bdefs, sdefs, 0, 1) == 1);
    CHECK(k.ships[0].state == sim::ShipState::Idle);
    CHECK(sim::isNavigable(k, sim::posTile(k.ships[0].pos).x, sim::posTile(k.ships[0].pos).y));
}

TEST_CASE("ship: strandet nie — zufaellige ziele auf der echten karte (property)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const int kontor = defs.buildingIndex("kontor"), pier = defs.buildingIndex("pier");
    REQUIRE(sim::placeStartKontor(w, sd.buildings, static_cast<u16>(kontor), static_cast<u16>(pier), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    REQUIRE(sim::placeStartShip(w, sd.buildings, sd.ships, 0, 1) == 1);
    CHECK(w.ships[0].state == sim::ShipState::Docked);

    Rng rng(42);
    int trips = 0, unreachable = 0, landTargets = 0;
    u64 totalTicks = 0;
    for (int i = 0; i < 200; ++i) {
        const IVec2 target{rng.range(0, w.size.x), rng.range(0, w.size.y)};
        if (!sim::isNavigable(w, target.x, target.y)) ++landTargets;
        std::vector<sim::Command> cmds{sim::MoveShip{1, target}};
        sim::step(w, sd, cmds);
        const sim::Ship& s = w.ships[0];
        if (s.noPath) { ++unreachable; continue; }
        // Schranke: Pfadlaenge / Geschwindigkeit + Reserve (Ankunft, sonst "haengt")
        i64 lenQ = 0;
        IVec2 prev = sim::posTile(s.pos);
        for (const IVec2 wp : s.path) {
            const i64 dx = static_cast<i64>(wp.x - prev.x) * sim::kPosScale, dy = static_cast<i64>(wp.y - prev.y) * sim::kPosScale;
            lenQ += sim::isqrt(dx * dx + dy * dy);
            prev = wp;
        }
        const u64 bound = static_cast<u64>(lenQ / 300) + 8;
        walkPath(w, sim::posTile(w.ships[0].pos), s.path); // nur Wasser, keine Ecke geschnitten
        u64 t = 0;
        for (; t < bound && s.state == sim::ShipState::Moving; ++t) {
            sim::step(w, sd, sim::kNoCommands);
            const IVec2 tile = sim::posTile(s.pos);
            REQUIRE(sim::isNavigable(w, tile.x, tile.y));
        }
        REQUIRE(s.state != sim::ShipState::Moving); // angekommen innerhalb der Schranke
        CHECK(sim::posTile(s.pos) == sim::nearestWater(w, target, sd.navDef().waterSearchRadius));
        totalTicks += t;
        ++trips;
    }
    CHECK(trips + unreachable == 200);
    CHECK(trips >= 150);       // die Karte ist ueberwiegend offenes Meer
    CHECK(landTargets > 0);    // Land-Ziele kamen vor und wurden umgelenkt
    CHECK(unreachable <= 10);  // hoechstens ein paar eingeschlossene Wasser-Tiles
    CHECK(totalTicks > 0);
}

TEST_CASE("ship: determinismus und hash") {
    const std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    auto make = [&]() {
        sim::World w = makeFlatWorld(30, 30, sim::Terrain::Water);
        landBlock(w, {12, 10, 4, 10});
        return w;
    };
    sim::World a = make(), b = make();
    const u64 h0 = sim::worldHash(a);
    REQUIRE(sim::spawnShip(a, sdefs, 0, {2, 15}, 0) == 1);
    REQUIRE(sim::spawnShip(b, sdefs, 0, {2, 15}, 0) == 1);
    CHECK(sim::worldHash(a) != h0); // Schiffe sind Sim-Zustand
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    const std::vector<sim::Command> c1{sim::MoveShip{1, {25, 15}}}, c2{sim::MoveShip{1, {5, 5}}};
    sim::step(a, sd, c1); sim::step(b, sd, c1);
    run(a, sd, 20); run(b, sd, 20);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    const u64 mid = sim::worldHash(a);
    sim::step(a, sd, c2); sim::step(b, sd, c2);
    run(a, sd, 100); run(b, sd, 100);
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(sim::worldHash(a) != mid);
    CHECK(a.ships[0].state == sim::ShipState::Idle);
    CHECK(a.ships[0].pos == sim::tileCenterQ({5, 5}));
    CHECK(b.ships[0].pos == a.ships[0].pos);
    CHECK(b.ships[0].heading == a.ships[0].heading);
}

// ---------------------------------------------------------------------------------------------------------------
// M7: Laderaum/Transfer, Kontor gruenden, Zeitleiste, Demo bis zum ersten Buerger
// ---------------------------------------------------------------------------------------------------------------

namespace {
const std::string kDemoScenario = std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json";

// Zwei Inseln als Landbloecke in einer Wasserwelt 40x20: A (Insel 1) x 2..12, B (Insel 2, unbesiedelt) x 26..36, y 6..14.
sim::World makeTwoIslands() {
    sim::World w = makeFlatWorld(40, 20, sim::Terrain::Water);
    landBlock(w, {2, 6, 11, 9}, 1);
    landBlock(w, {26, 6, 11, 9}, 2);
    return w;
}

template <class T> const T* cmdAs(const sim::Command& c) { return std::get_if<T>(&c); }
} // namespace

TEST_CASE("defs: m7 defs laden (tabak, zucker, brennerei, kontor-kosten, zeitleiste)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const int tf = defs.buildingIndex("farm_tobacco"), tfield = defs.buildingIndex("field_tobacco");
    const int sf = defs.buildingIndex("farm_sugar"), sfield = defs.buildingIndex("field_sugar");
    const int di = defs.buildingIndex("distillery"), k = defs.buildingIndex("kontor");
    REQUIRE(tf >= 0); REQUIRE(tfield >= 0); REQUIRE(sf >= 0); REQUIRE(sfield >= 0); REQUIRE(di >= 0); REQUIRE(k >= 0);
    const auto& b = defs.buildings();
    CHECK(b[static_cast<usize>(tf)].fertilityGood == defs.goodIndex("tobacco"));
    CHECK(b[static_cast<usize>(sf)].fertilityGood == defs.goodIndex("sugar"));
    CHECK(b[static_cast<usize>(tfield)].field);
    CHECK(b[static_cast<usize>(tfield)].fieldFor == tf);
    CHECK(b[static_cast<usize>(sfield)].fieldFor == sf);
    REQUIRE(b[static_cast<usize>(tf)].resource.buildingDefs.size() == 1);
    CHECK(b[static_cast<usize>(tf)].resource.buildingDefs[0] == static_cast<u16>(tfield));
    CHECK(b[static_cast<usize>(tf)].production.outputGood == defs.goodIndex("tobacco"));
    CHECK(b[static_cast<usize>(tf)].production.cycleTicks == 200); // M9-Tuning
    REQUIRE(b[static_cast<usize>(di)].production.inputs.size() == 1);
    CHECK(b[static_cast<usize>(di)].production.inputs[0].first == defs.goodIndex("sugar"));
    CHECK(b[static_cast<usize>(di)].production.outputGood == defs.goodIndex("alcohol"));
    CHECK(b[static_cast<usize>(di)].production.cycleTicks == 150);
    CHECK(b[static_cast<usize>(di)].carts == 1);
    CHECK(b[static_cast<usize>(k)].cost.money == 500);
    REQUIRE(b[static_cast<usize>(k)].cost.materials.size() == 2);
    auto hasAmount = [](const std::vector<sim::GoodAmount>& v, sim::GoodAmount g) { return std::find(v.begin(), v.end(), g) != v.end(); }; // JSON-Objekte kommen alphabetisch
    CHECK(hasAmount(b[static_cast<usize>(k)].cost.materials, {defs.goodIndex("wood"), 20}));
    CHECK(hasAmount(b[static_cast<usize>(k)].cost.materials, {defs.goodIndex("tools"), 5}));
    CHECK_FALSE(b[static_cast<usize>(k)].buildable);
    CHECK(defs.nav().foundRadius == 4);
    CHECK(sim::kontorDefIndex(defs.buildingDefs()) == k);
    CHECK(sim::pierDefIndex(defs.buildingDefs()) == defs.buildingIndex("pier"));

    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    REQUIRE(sc.timeline.size() >= 5);
    for (usize i = 1; i < sc.timeline.size(); ++i) CHECK(sc.timeline[i - 1].tick <= sc.timeline[i].tick);
    using K = sim::TimelineStep::Kind;
    CHECK(sc.timeline[0].kind == K::Load);
    REQUIRE(sc.timeline[0].goods.size() == 2);
    CHECK(hasAmount(sc.timeline[0].goods, {defs.goodIndex("wood"), 40}));
    CHECK(hasAmount(sc.timeline[0].goods, {defs.goodIndex("tools"), 8}));
    CHECK(sc.timeline[1].kind == K::Sail);
    CHECK(sc.timeline[1].island == 2);
    CHECK(sc.timeline[2].kind == K::Found);
    CHECK(sc.timeline[2].island == 2);
    CHECK(sc.timeline[3].kind == K::Unload);
    CHECK(sc.timeline[4].kind == K::Build);
    CHECK(sc.timeline[4].island == 2);
    CHECK(sc.timeline[4].items.size() == 5);
}

TEST_CASE("ship: laderaum transfer round-trip am kontor-anleger") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeFlatWorld(12, 8);
    for (i32 x = 0; x < 6; ++x) { w.at(x, 0).terrain = sim::Terrain::Water; w.at(x, 0).island = 0; }
    REQUIRE(place1(w, bdefs, kKontor, {2, 1}, 1) != 0);
    REQUIRE(place1(w, bdefs, kPier, {3, 0}, 1) != 0);
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    sim::World w2 = w; // Determinismus
    auto& stock = w.islands[0].city(1).stock;
    stock[gWood] = 100; stock[gTools] = 20; stock[gFood] = 30; stock[gGrain] = 20;
    w2.islands[0].city(1).stock = stock;
    const sim::Ship& s = w.ships[0];
    REQUIRE(sim::dockedIsland(w, bdefs, s) == 1);
    CHECK(sim::holdFree(s, sdefs[0], gWood) == 200); // 4 leere Slots x 50

    std::vector<sim::Command> cmds{sim::Transfer{1, gWood, 30}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(s.hold[0].good == gWood); CHECK(s.hold[0].amount == 30); CHECK(stock[gWood] == 70);
    cmds = {sim::Transfer{1, gWood, 30}}; // fuellt Slot 0 auf 50, Rest 10 in Slot 1
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(s.hold[0].amount == 50); CHECK(s.hold[1].good == gWood); CHECK(s.hold[1].amount == 10); CHECK(stock[gWood] == 40);
    CHECK(sim::holdTotal(s, gWood) == 60);
    cmds = {sim::Transfer{1, gTools, 10}, sim::Transfer{1, gFood, 5}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(s.hold[2].good == gTools); CHECK(s.hold[2].amount == 10); CHECK(stock[gTools] == 10);
    CHECK(s.hold[3].good == gFood); CHECK(s.hold[3].amount == 5); CHECK(stock[gFood] == 25);
    cmds = {sim::Transfer{1, gGrain, 5}}; // kein freier Slot
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(sim::holdTotal(s, gGrain) == 0); CHECK(stock[gGrain] == 20);
    cmds = {sim::Transfer{1, gWood, 40}}; // Holz-Slots voll? Slot 1 hat noch 40 Platz
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(sim::holdTotal(s, gWood) == 100); CHECK(stock[gWood] == 0);
    cmds = {sim::Transfer{1, gWood, 10}}; // Lager leer -> nichts
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(sim::holdTotal(s, gWood) == 100);

    // Entladen: alles Holz zurueck, Slots werden frei; Werkzeug ueber Bestand -> nur 10; Nahrung ueber Kapazitaet -> geclampt
    cmds = {sim::Transfer{1, gWood, -100}, sim::Transfer{1, gTools, -100}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(stock[gWood] == 100); CHECK(stock[gTools] == 20);
    CHECK(s.hold[0].good == -1); CHECK(s.hold[1].good == -1); CHECK(s.hold[2].good == -1);
    CHECK(sim::holdTotal(s, gTools) == 0);
    stock[gFood] = 98; w2.islands[0].city(1).stock[gFood] = 98;
    cmds = {sim::Transfer{1, gFood, -5}};
    sim::step(w, sd, cmds); sim::step(w2, sd, cmds);
    CHECK(stock[gFood] == 100); CHECK(sim::holdTotal(s, gFood) == 3);
    CHECK(sim::worldHash(w) == sim::worldHash(w2));

    // Nicht gedockt: Transfer wird ignoriert
    cmds = {sim::MoveShip{1, {0, 0}}};
    sim::step(w, sd, cmds);
    run(w, sd, 12);
    REQUIRE(s.state == sim::ShipState::Idle);
    cmds = {sim::Transfer{1, gWood, 10}};
    sim::step(w, sd, cmds);
    CHECK(sim::holdTotal(s, gWood) == 0); CHECK(stock[gWood] == 100);
    // Ungueltige Ware / Menge 0 / falsche Schiffs-Nr.: ignoriert, kein Absturz
    cmds = {sim::Transfer{1, -1, 10}, sim::Transfer{1, gWood, 0}, sim::Transfer{9, gWood, 10}};
    sim::step(w, sd, cmds);
    CHECK(stock[gWood] == 100);
}

TEST_CASE("ship: kontor gruenden auf der zweiten insel") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    w.islands[0].city(1).stock[gWood] = 100; w.islands[0].city(1).stock[gTools] = 20;
    const sim::Ship& s = w.ships[0];
    CHECK(s.state == sim::ShipState::Docked);

    IVec2 originB, pierB;
    REQUIRE(sim::kontorSpot(w, bdefs, 2, kP1, originB, pierB));
    CHECK(pierB.x >= 0);
    CHECK(sim::isNavigable(w, pierB.x, pierB.y));
    CHECK(w.at(originB.x, originB.y).island == 2);
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::ShipTooFar); // Schiff liegt an A
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, {0, 0}) == sim::PlaceError::BadTerrain);   // Wasser
    // Auf A (besiedelt) an einem gueltigen Platz: IslandSettled hat Vorrang vor der Distanz
    IVec2 originA, pierA;
    REQUIRE(sim::kontorSpot(w, bdefs, 1, kP1, originA, pierA)); // findet einen anderen Platz (der erste ist belegt)
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originA) == sim::PlaceError::IslandSettled);

    // Hinfahren (Wasserstrasse y = 5 zwischen den Inseln), ohne Material
    std::vector<sim::Command> cmds{sim::MoveShip{1, pierB}};
    sim::step(w, sd, cmds);
    for (int t = 0; t < 300 && s.state == sim::ShipState::Moving; ++t) run(w, sd, 1);
    REQUIRE(s.state == sim::ShipState::Idle);
    CHECK(sim::posTile(s.pos) == pierB);
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::NoMaterials);
    sim::loadHold(w.ships[0], sdefs[0], gWood, 30);
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::NoMaterials); // Werkzeug fehlt
    sim::loadHold(w.ships[0], sdefs[0], gTools, 5);
    u8 isl = 0;
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB, &isl) == sim::PlaceError::None);
    CHECK(isl == 2);
    // Zu weit: Platz am anderen Ende von B waere > foundRadius -> ShipTooFar (falls dort ueberhaupt Kueste ist)
    CHECK(sim::footprintDistance(pierB, {1, 1}, originB, {3, 3}) <= kTestNav.foundRadius);

    const i64 moneyBefore = w.player(1).money;
    cmds = {sim::FoundKontor{1, originB}};
    sim::step(w, sd, cmds);
    const sim::Building* kB = w.building(w.islands[1].city(1).kontor);
    REQUIRE(kB != nullptr);
    CHECK(kB->origin == originB);
    CHECK(kB->def == kKontor);
    CHECK(kB->island == 2);
    CHECK(w.player(1).money == moneyBefore - bdefs[kKontor].cost.money);
    CHECK(sim::holdTotal(s, gWood) == 10);
    CHECK(sim::holdTotal(s, gTools) == 0);
    const sim::BuildingHandle pierHandle = sim::pierNear(w, bdefs, pierB);
    REQUIRE(pierHandle != 0);
    CHECK(w.buildings[pierHandle].origin == pierB);
    CHECK(s.state == sim::ShipState::Docked);
    CHECK(s.dockedAt == pierHandle);
    CHECK(sim::dockedIsland(w, bdefs, s) == 2);
    CHECK(sim::islandCapacity(w, bdefs, 2, kP1) == 100);
    // Nochmal gruenden: Insel schon besiedelt (auch an einem anderen Platz)
    CHECK(sim::canFoundKontor(w, bdefs, sdefs, kTestNav, 1, originB) == sim::PlaceError::Occupied);
    cmds = {sim::FoundKontor{1, {originB.x + 4, originB.y}}};
    const u64 hBefore = sim::worldHash(w);
    sim::step(w, sd, cmds);
    CHECK(w.islands[1].city(1).kontor == w.at(originB.x, originB.y).building);
    CHECK(sim::worldHash(w) != hBefore); // ein Tick ist vergangen, aber kein zweites Kontor
    int kontors = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) if (w.buildings[i].alive && w.buildings[i].def == kKontor) ++kontors;
    CHECK(kontors == 2);

    // Bauen auf B: Material muss im B-Lager liegen -> per Transfer entladen
    const IVec2 farmAt{originB.x, originB.y + 4}; // suedlich des Kontors im Landblock
    REQUIRE(w.at(farmAt.x, farmAt.y).island == 2);
    CHECK(canPlace1(w, bdefs, kTobaccoFarm, farmAt) == sim::PlaceError::NoMaterials);
    cmds = {sim::Transfer{1, gWood, -10}};
    sim::step(w, sd, cmds);
    CHECK(w.islands[1].city(1).stock[gWood] == 10);
    CHECK(canPlace1(w, bdefs, kTobaccoFarm, farmAt) == sim::PlaceError::None);
    CHECK(canPlace1(w, bdefs, kSugarFarm, farmAt) == sim::PlaceError::None); // Insel B: Tabak + Zucker
    cmds = {sim::PlaceBuilding{kTobaccoFarm, farmAt}};
    sim::step(w, sd, cmds);
    REQUIRE(w.buildingAt(farmAt.x, farmAt.y) != nullptr);
    CHECK(w.islands[1].city(1).stock[gWood] == 6);
    CHECK(canPlace1(w, bdefs, kTobaccoField, {farmAt.x - 2, farmAt.y}) == sim::PlaceError::None);        // im Radius 3
    CHECK(canPlace1(w, bdefs, kTobaccoField, {farmAt.x + 7, farmAt.y}) == sim::PlaceError::NoResourceOwner); // ausserhalb
    // Fruchtbarkeit: Tabakfarm auf A geht nicht
    CHECK(canPlace1(w, bdefs, kTobaccoFarm, {originA.x, originA.y}) == sim::PlaceError::NoFertility);
}

TEST_CASE("scenario: zeitleiste mit symbolischen zielen") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    IVec2 originB, pierB;
    REQUIRE(sim::kontorSpot(w, bdefs, 2, kP1, originB, pierB));

    using K = sim::TimelineStep::Kind;
    sim::Scenario sc;
    auto step = [&](u64 tick, K kind, u8 island) { sim::TimelineStep st; st.tick = tick; st.kind = kind; st.island = island; sc.timeline.push_back(st); return &sc.timeline.back(); };
    step(5, K::Sail, 2);
    step(7, K::Found, 2);
    step(9, K::Load, 0)->goods = {{gWood, 10}};
    step(11, K::Unload, 0)->goods = {{gWood, 10}, {gTools, 2}};
    step(13, K::Build, 2)->items = {{kTobaccoFarm, 1}};
    step(15, K::Sail, 1);
    sim::TimelineStep tileStep; tileStep.tick = 17; tileStep.kind = K::Sail; tileStep.tile = {20, 3}; sc.timeline.push_back(tileStep);

    std::vector<sim::Command> out;
    sim::timelineCommands(w, sd, sc, 4, 1, out);
    CHECK(out.empty());
    sim::timelineCommands(w, sd, sc, 5, 1, out);
    REQUIRE(out.size() == 1);
    REQUIRE(cmdAs<sim::MoveShip>(out[0]) != nullptr);
    CHECK(cmdAs<sim::MoveShip>(out[0])->target == pierB); // unbesiedelt: prospektiver Anleger
    CHECK(cmdAs<sim::MoveShip>(out[0])->ship == 1);
    out.clear();
    sim::timelineCommands(w, sd, sc, 7, 1, out);
    REQUIRE(out.size() == 1);
    REQUIRE(cmdAs<sim::FoundKontor>(out[0]) != nullptr);
    CHECK(cmdAs<sim::FoundKontor>(out[0])->origin == originB);
    out.clear();
    sim::timelineCommands(w, sd, sc, 9, 1, out);
    REQUIRE(out.size() == 1);
    CHECK(cmdAs<sim::Transfer>(out[0])->good == gWood);
    CHECK(cmdAs<sim::Transfer>(out[0])->amount == 10);
    out.clear();
    sim::timelineCommands(w, sd, sc, 11, 1, out);
    REQUIRE(out.size() == 2);
    CHECK(cmdAs<sim::Transfer>(out[0])->amount == -10);
    CHECK(cmdAs<sim::Transfer>(out[1])->good == gTools);
    CHECK(cmdAs<sim::Transfer>(out[1])->amount == -2);
    out.clear();
    sim::timelineCommands(w, sd, sc, 13, 1, out);
    CHECK(out.empty()); // Insel B hat noch kein Kontor -> buildSettlement liefert nichts
    out.clear();
    sim::timelineCommands(w, sd, sc, 15, 1, out);
    REQUIRE(out.size() == 1);
    IVec2 originA, pierA;
    (void)originA; (void)pierA;
    const sim::Building* kA = w.building(w.islands[0].city(1).kontor);
    REQUIRE(kA != nullptr);
    CHECK(sim::pierNear(w, bdefs, cmdAs<sim::MoveShip>(out[0])->target) != 0); // besiedelt: echter Anleger
    out.clear();
    sim::timelineCommands(w, sd, sc, 17, 1, out);
    REQUIRE(out.size() == 1);
    CHECK(cmdAs<sim::MoveShip>(out[0])->target == IVec2{20, 3});

    // Nach der Gruendung: Sail 2 zielt auf den echten Anleger, Build liefert Bauten (Material im B-Lager)
    REQUIRE(place1(w, bdefs, kKontor, originB, 2) != 0);
    REQUIRE(sim::placePierNextTo(w, bdefs, originB, {3, 3}, 2, kPier, kP1) != 0);
    w.islands[1].city(1).stock[gWood] = 20;
    out.clear();
    sim::timelineCommands(w, sd, sc, 5, 1, out);
    REQUIRE(out.size() == 1);
    CHECK(sim::pierNear(w, bdefs, cmdAs<sim::MoveShip>(out[0])->target) == w.at(cmdAs<sim::MoveShip>(out[0])->target.x, cmdAs<sim::MoveShip>(out[0])->target.y).building);
    out.clear();
    sim::timelineCommands(w, sd, sc, 13, 1, out);
    REQUIRE(!out.empty());
    bool farm = false;
    for (const sim::Command& c : out)
        if (const auto* p = cmdAs<sim::PlaceBuilding>(c); p && p->def == kTobaccoFarm) farm = true;
    CHECK(farm);
}

TEST_CASE("demo: bis zum ersten buerger in <= 25 spielminuten (zeitleiste, deterministisch)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    REQUIRE(!sc.timeline.empty());
    const int tobacco = defs.goodIndex("tobacco"), alcohol = defs.goodIndex("alcohol");

    auto play = [&](u64 ticks, u64& firstCitizen, i32& maxImport, u64& kontorBTick) {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::placeStartKontor(w, sd.buildings, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
        sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
        REQUIRE(sim::placeStartShip(w, sd.buildings, sd.ships, 0, 1) == 1);
        std::vector<sim::Command> cmds = sim::buildSettlement(w, sd.buildings, sc);
        firstCitizen = 0; maxImport = 0; kontorBTick = 0;
        for (u64 t = 0; t < ticks; ++t) {
            sim::timelineCommands(w, sd, sc, w.tick, 1, cmds);
            sim::step(w, sd, cmds);
            cmds.clear();
            if (!kontorBTick && w.islands[1].city(1).kontor) kontorBTick = w.tick;
            maxImport = std::max(maxImport, w.islands[0].city(1).stock[static_cast<usize>(tobacco)] + w.islands[0].city(1).stock[static_cast<usize>(alcohol)]);
            if (!firstCitizen)
                for (usize i = 1; i < w.buildings.size(); ++i)
                    if (w.buildings[i].alive && w.buildings[i].tier >= 2 && w.buildings[i].residents > 0) { firstCitizen = w.tick; break; }
        }
        return w;
    };
    const auto t0 = std::chrono::steady_clock::now();
    u64 first1 = 0, first2 = 0, kb1 = 0, kb2 = 0;
    i32 imp1 = 0, imp2 = 0;
    const sim::World a = play(25 * sim::kTicksPerMinute, first1, imp1, kb1);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    const sim::World b = play(25 * sim::kTicksPerMinute, first2, imp2, kb2);
    INFO("Kontor B bei Tick ", kb1, ", Import max ", imp1, ", erster Buerger bei Tick ", first1, ", Geld ", a.player(1).money);
    CHECK(kb1 > 0);
    CHECK(kb1 < 2500);
    CHECK(imp1 > 0);
    CHECK(first1 > 0);
    CHECK(first1 <= 25 * sim::kTicksPerMinute);
    CHECK(a.player(1).money > 0);
    CHECK(a.ships[0].route.active); // Zeitleiste endet mit einer Handelsroute (M9): das Schiff pendelt weiter
    CHECK(sim::worldHash(a) == sim::worldHash(b));
    CHECK(first1 == first2);
    CHECK(sec < 5.0 * kTimeBudgetScale);
}

// ---------------------------------------------------------------------------------------------------------------
// M8: Save/Load (data/save.h)
// ---------------------------------------------------------------------------------------------------------------

namespace {
// SaveDefs fuer die synthetischen Test-Defs: Waren-IDs wie goods.json (Index = Good)
data::SaveDefs makeTestSaveDefs(const std::vector<sim::BuildingDef>& bdefs, const std::vector<sim::ShipDef>& sdefs, const sim::PopulationDef* pop) {
    data::SaveDefs sd;
    sd.buildings = bdefs;
    sd.ships = sdefs;
    sd.population = pop;
    sd.goodIds = {"wood", "tools", "bricks", "food", "grain", "flour", "wool", "cloth", "tobacco", "sugar", "alcohol"};
    return sd;
}

// Tile::building beider Welten vergleichen (nicht gehasht, aber spielrelevant)
bool sameTileBuildings(const sim::World& a, const sim::World& b) {
    if (a.tiles.size() != b.tiles.size()) return false;
    for (usize i = 0; i < a.tiles.size(); ++i)
        if (a.tiles[i].building != b.tiles[i].building) return false;
    return true;
}
} // namespace

TEST_CASE("save: round-trip auf der echten karte (demo, abriss, karren, schiff unterwegs)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    const data::SaveDefs saveDefs = defs.saveDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // M20: Startpaket je Partei
    REQUIRE(sim::placeStartShip(w, bd, defs.shipDefs(), 0, 1) == 1);
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);
    auto stepTimeline = [&](sim::World& world, std::vector<sim::Command>& c) {
        sim::timelineCommands(world, sd, sc, world.tick, 1, c);
        sim::step(world, sd, c);
        c.clear();
    };
    const auto t0 = std::chrono::steady_clock::now();
    stepTimeline(w, cmds);
    // Bis kurz nach der Abfahrt nach Suedgold (Zeitleiste: laden 1500, sail 1600): Schiff unterwegs, Karren fahren
    while (w.tick < 1700) stepTimeline(w, cmds);
    REQUIRE(w.ships[0].state == sim::ShipState::Moving);
    // Einen Betrieb abreissen -> Free-List nicht leer, tote Slots im Vektor
    u16 victim = 0;
    for (usize h = 1; h < w.buildings.size() && !victim; ++h)
        if (w.buildings[h].alive && bd[w.buildings[h].def].production.active() && !bd[w.buildings[h].def].indestructible) victim = static_cast<u16>(h);
    REQUIRE(victim != 0);
    cmds.push_back(sim::Demolish{w.buildings[victim].origin});
    stepTimeline(w, cmds);
    REQUIRE(w.freeHead == victim);
    bool cartsMoving = false;
    for (const sim::Cart& c : w.carts) cartsMoving |= c.state != sim::CartState::Idle;
    CHECK(cartsMoving);

    const u64 h0 = sim::worldHash(w);
    const data::SaveMeta metaIn{true, 2, 123.5f, -40.f, 3, 2.f};
    const nlohmann::json doc = data::worldToJson(w, saveDefs, metaIn);
    CHECK(doc["magic"] == data::kSaveMagic);
    CHECK(doc["version"] == data::kSaveVersion);
    CHECK(doc["world"]["buildings"].size() == w.buildings.size());
    CHECK(doc["world"]["buildings"][victim].contains("next")); // toter Slot bleibt Platzhalter
    CHECK_FALSE(doc["world"]["buildings"][victim].contains("def"));
    CHECK(doc["world"]["buildings"][w.islands[0].city(1).kontor]["def"] == "kontor");

    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(sim::worldHash(r) == h0);
    CHECK(r.freeHead == w.freeHead);
    CHECK(r.buildings.size() == w.buildings.size());
    CHECK(r.carts.size() == w.carts.size());
    CHECK(sameTileBuildings(w, r));
    CHECK(r.islands[0].name == w.islands[0].name);
    CHECK(r.islands[1].fertilityMask == w.islands[1].fertilityMask);
    CHECK(r.islands[1].bbox.x == w.islands[1].bbox.x);
    CHECK(r.islands[0].landTiles == w.islands[0].landTiles);
    CHECK(metaOut.demoActive == true);
    CHECK(metaOut.stockIsland == 2);
    CHECK(metaOut.camX == doctest::Approx(123.5f));
    CHECK(metaOut.camY == doctest::Approx(-40.f));
    CHECK(metaOut.zoomLevel == 3);
    CHECK(metaOut.timeScale == doctest::Approx(2.f));

    // Beide Welten 600 Ticks weiter (mit Zeitleiste: Kontor B wird gegruendet) -> Hash bleibt gleich,
    // ein neues Gebaeude bekommt in beiden denselben (recycelten) Handle
    std::vector<sim::Command> c2;
    for (int i = 0; i < 600; ++i) { stepTimeline(w, cmds); stepTimeline(r, c2); }
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(w.islands[1].city(1).kontor != 0);
    CHECK(r.islands[1].city(1).kontor == w.islands[1].city(1).kontor);
    CHECK(sameTileBuildings(w, r));
    // Binaer-Container: encode/decode liefert dasselbe Dokument, Manipulation faellt auf
    const std::vector<u8> bytes = data::encodeSave(doc);
    CHECK(bytes.size() > 28);
    CHECK(std::string(bytes.begin(), bytes.begin() + 8) == "ANNOSAVE");
    nlohmann::json back;
    REQUIRE(data::decodeSave(bytes, back) == data::LoadError::None);
    CHECK(back == doc);
    std::vector<u8> tampered = bytes;
    tampered[tampered.size() / 2] ^= 0x55;
    CHECK(data::decodeSave(tampered, back) == data::LoadError::Checksum);
    std::vector<u8> badMagic = bytes;
    badMagic[0] = 'X';
    CHECK(data::decodeSave(badMagic, back) == data::LoadError::BadMagic);
    std::vector<u8> badVersion = bytes;
    badVersion[8] = static_cast<u8>(data::kSaveVersion + 1);
    CHECK(data::decodeSave(badVersion, back) == data::LoadError::Version);
    badVersion[8] = static_cast<u8>(data::kMinReadableVersion - 1);
    CHECK(data::decodeSave(badVersion, back) == data::LoadError::Version);
    int ver = 0; // M18: die Container-Version wird durchgereicht; im lesbaren Bereich entscheidet erst worldFromJson/loadGame
    badVersion[8] = static_cast<u8>(data::kMinReadableVersion);
    CHECK(data::decodeSave(badVersion, back, &ver) == data::LoadError::None);
    CHECK(ver == data::kMinReadableVersion);
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    CHECK(sec < 3.0 * kTimeBudgetScale);
}

TEST_CASE("save: schiff auf halbem pfad, geladene welt faehrt identisch weiter") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    w.islands[0].city(1).stock[gWood] = 30;
    std::vector<sim::Command> cmds{sim::Transfer{1, gWood, 25}, sim::MoveShip{1, {34, 10}}};
    sim::step(w, sd, cmds);
    run(w, sd, 15);
    const sim::Ship& s = w.ships[0];
    REQUIRE(s.state == sim::ShipState::Moving);
    REQUIRE(s.path.size() >= 2);
    CHECK(s.pos != sim::tileCenterQ(sim::posTile(s.pos))); // zwischen zwei Tile-Mitten
    CHECK(s.hold[0].amount == 25);

    const u64 h0 = sim::worldHash(w);
    const nlohmann::json doc = data::worldToJson(w, saveDefs, {});
    CHECK(doc["world"]["ships"][0]["def"] == sdefs[0].id);
    CHECK(doc["world"]["ships"][0]["hold"][0]["good"] == "wood");
    CHECK(doc["world"]["ships"][0]["hold"][1].is_null());
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == h0);
    CHECK(r.ships[0].pathIdx == s.pathIdx);
    CHECK(r.ships[0].path == s.path);
    run(w, sd, 200);
    run(r, sd, 200);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(r.ships[0].state == w.ships[0].state);
    CHECK(r.ships[0].pos == w.ships[0].pos);
    CHECK(r.ships[0].heading == w.ships[0].heading);
}

TEST_CASE("save: version, magic, unbekannte ids und manipulation werden abgelehnt") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{bdefs, &pop, sdefs, &kTestNav};
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(20, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, bdefs, kKontor, {2, 2}, 1) != 0);
    REQUIRE(place1(w, bdefs, kHouse, {6, 2}, 1) != 0);
    w.islands[0].city(1).taxRate[0] = 130;
    w.player(1).money = -250;
    run(w, sd, 50);
    const u64 h0 = sim::worldHash(w);
    const nlohmann::json good = data::worldToJson(w, saveDefs, {});

    sim::World target = makeFlatWorld(4, 4); // darf bei Fehlern unveraendert bleiben
    const u64 ht = sim::worldHash(target);
    data::SaveMeta meta;
    auto expectError = [&](nlohmann::json j, data::LoadError e) {
        CHECK(data::worldFromJson(j, saveDefs, target, meta) == e);
        CHECK(sim::worldHash(target) == ht);
    };
    nlohmann::json j = good; j["version"] = data::kSaveVersion + 1; expectError(j, data::LoadError::Version);
    j = good; j["magic"] = "other-game"; expectError(j, data::LoadError::BadMagic);
    j = good; j.erase("magic"); expectError(j, data::LoadError::BadMagic);
    expectError(nlohmann::json::array(), data::LoadError::Parse);
    j = good; j["world"]["buildings"][1]["def"] = "burgtor"; expectError(j, data::LoadError::UnknownId);
    j = good; j["world"]["islands"][0]["cities"][0]["stock"]["gold"] = 5; expectError(j, data::LoadError::UnknownId);
    j = good; j["world"]["buildings"][2]["tier"] = "adel"; expectError(j, data::LoadError::UnknownId);
    j = good; j["world"]["players"][0]["money"] = 999999; expectError(j, data::LoadError::HashMismatch);   // Wert manipuliert
    j = good; j["world"]["islands"][0]["cities"][0]["taxRate"][0] = 100; expectError(j, data::LoadError::HashMismatch);
    j = good; j["world"]["buildings"][2]["residents"] = 99; expectError(j, data::LoadError::HashMismatch);
    j = good; j["world"]["tiles"] = nlohmann::json::array({"grass", 1, 5}); expectError(j, data::LoadError::Corrupt); // Karte unvollstaendig
    j = good; j["world"]["freeHead"] = 4000; expectError(j, data::LoadError::Corrupt);
    j = good; j["world"].erase("carts"); expectError(j, data::LoadError::Corrupt);
    j = good; j["world"]["buildings"][1]["origin"] = nlohmann::json::array({19, 11}); expectError(j, data::LoadError::Corrupt); // Footprint ausserhalb
    j = good; j["worldHash"] = "0000000000000000"; expectError(j, data::LoadError::HashMismatch);

    // Das unveraenderte Dokument laedt: Steuer, negatives Geld, Stufen-ID, Bewohner kommen zurueck
    REQUIRE(data::worldFromJson(good, saveDefs, target, meta) == data::LoadError::None);
    CHECK(sim::worldHash(target) == h0);
    CHECK(target.islands[0].city(1).taxRate[0] == 130);
    CHECK(target.player(1).money == w.player(1).money);
    CHECK(good["world"]["buildings"][2]["tier"] == "pioneer");
    CHECK(target.buildings[2].residents == w.buildings[2].residents);
    CHECK(target.carts.size() == w.carts.size());
    run(w, sd, 300);
    run(target, sd, 300);
    CHECK(sim::worldHash(target) == sim::worldHash(w));
}

TEST_CASE("save: datei schreiben und lesen (binaer, kein klartext)") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    w.islands[0].city(1).stock[gWood] = 77;
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_quick.sav";
    data::SaveMeta metaIn;
    metaIn.stockIsland = 1;
    metaIn.zoomLevel = 5;
    REQUIRE(data::saveGame(path, w, saveDefs, metaIn));
    {
        std::ifstream f(path, std::ios::binary);
        REQUIRE(f.good());
        const std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        CHECK(bytes.substr(0, 8) == "ANNOSAVE");
        CHECK(bytes.find("\"stock\"") == std::string::npos); // kein JSON-Klartext in der Datei
        CHECK(bytes.find("worldHash\":") == std::string::npos);
    }
    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::loadGame(path, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.islands[0].city(1).stock[gWood] == 77);
    CHECK(metaOut.zoomLevel == 5);
    CHECK(data::loadGame(path + ".gibtsnicht", saveDefs, r, metaOut) == data::LoadError::FileNotFound);
    std::remove(path.c_str());
}

TEST_CASE("save: querbezuege werden geprueft - kein index oder handle hinter dem array") {
    // readWorld prueft Form und Typen, validateLoaded die Werte, die die Sim spaeter blind als Index nimmt. Jeder Fall
    // unten waere ohne die Pruefung ein Zugriff ausserhalb (w.city(0, ..), pop.tiers[9], buildings[next] ...) oder
    // eine Free-List-Schleife. Migrierte Staende ueberspringen den Hash-Vergleich, deshalb zaehlt hier Corrupt.
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{bdefs, &pop, sdefs, &kTestNav};
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, &pop);

    sim::World target = makeFlatWorld(4, 4); // darf bei Fehlern unveraendert bleiben
    const u64 ht = sim::worldHash(target);
    data::SaveMeta meta;
    auto expectCorrupt = [&](const nlohmann::json& j) {
        CHECK(data::worldFromJson(j, saveDefs, target, meta) == data::LoadError::Corrupt);
        CHECK(sim::worldHash(target) == ht);
    };

    // Teil 1: Gebaeude, Free-List, Karren, Staedte, KI
    sim::World w = makeFlatWorld(24, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, bdefs, kKontor, {2, 2}, 1) == 1);
    REQUIRE(place1(w, bdefs, kHouse, {6, 2}, 1) == 2);
    const sim::BuildingHandle h3 = place1(w, bdefs, kHouse, {10, 2}, 1), h4 = place1(w, bdefs, kHouse, {14, 2}, 1);
    REQUIRE((h3 != 0 && h4 != 0));
    run(w, sd, 30);
    REQUIRE(sim::demolish(w, bdefs, h3));
    REQUIRE(sim::demolish(w, bdefs, h4));
    REQUIRE(w.freeHead != 0); // zwei tote Slots in der Free-List
    REQUIRE(!w.carts.empty());
    const nlohmann::json good = data::worldToJson(w, saveDefs, {});
    REQUIRE(data::worldFromJson(good, saveDefs, target, meta) == data::LoadError::None); // Gegenprobe: laedt
    target = makeFlatWorld(4, 4);

    nlohmann::json j = good;
    const u32 head = good["world"]["freeHead"].get<u32>();
    j["world"]["freeHead"] = 1; expectCorrupt(j);                                        // zeigt auf das lebende Kontor
    j = good; j["world"]["buildings"][head]["next"] = head; expectCorrupt(j);            // Schleife
    j = good; j["world"]["buildings"][head]["next"] = 4000; expectCorrupt(j);            // hinter dem Vektorende
    j = good; j["world"]["buildings"][1]["island"] = 0; expectCorrupt(j);                // w.city(0, ..)
    j = good; j["world"]["buildings"][1]["island"] = 7; expectCorrupt(j);
    j = good; j["world"]["buildings"][1]["owner"] = 0; expectCorrupt(j);
    j = good; j["world"]["buildings"][1]["owner"] = 257; expectCorrupt(j);              // frueher still zu 1 abgeschnitten
    j = good; j["world"]["buildings"][1]["rot"] = 4; expectCorrupt(j);
    j = good; j["world"]["buildings"][2]["tier"] = 9; expectCorrupt(j);                 // pop.tiers[9]
    j = good; j["world"]["buildings"][2]["residents"] = 70000; expectCorrupt(j);        // passt nicht in u16
    j = good; j["world"]["buildings"][2]["inStock"][0] = 1.5; expectCorrupt(j);         // Bruch statt Ganzzahl
    j = good; j["world"]["islands"][0]["cities"][0]["taxRate"][0] = 300; expectCorrupt(j);
    j = good; j["world"]["islands"][0]["cities"][0]["trade"]["wood"] = std::numeric_limits<i32>::min(); expectCorrupt(j);
    j = good; j["world"]["islands"][0]["bbox"] = nlohmann::json::array({20, 0, 10, 5}); expectCorrupt(j);
    j = good; j["world"]["carts"][0]["good"] = 40; expectCorrupt(j);                    // stock[40]
    j = good; j["world"]["carts"][0]["inputSlot"] = 3; expectCorrupt(j);                // inStock[3]
    j = good; j["world"]["carts"][0]["home"] = 99999; expectCorrupt(j);
    j = good; j["world"]["carts"][0]["path"] = nlohmann::json::array({50, 50}); expectCorrupt(j);
    j = good; j["world"]["ai"][0]["sea"]["island"] = 9; expectCorrupt(j);
    j = good; j["world"]["ai"][1]["sea"]["phase"] = "sailing"; expectCorrupt(j);         // Phase ohne Zielinsel
    j = good; j["world"]["ai"][0]["goalDef"] = 60000; expectCorrupt(j);
    j = good; j["world"]["ai"][0]["profile"][0] = 7; expectCorrupt(j);

    // Teil 2: Schiffe
    sim::World ws = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(ws, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(ws, bdefs, sdefs, 0, 1) == 1);
    const nlohmann::json goodShip = data::worldToJson(ws, saveDefs, {});
    REQUIRE(data::worldFromJson(goodShip, saveDefs, target, meta) == data::LoadError::None);
    target = makeFlatWorld(4, 4);
    j = goodShip; j["world"]["ships"][0]["heading"] = 8; expectCorrupt(j);             // Sprite-/kDir8-Index
    j = goodShip; j["world"]["ships"][0]["owner"] = 0; expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["pos"] = nlohmann::json::array({-5, 0}); expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["path"] = nlohmann::json::array({999, 999}); expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["target"] = nlohmann::json::array({999, 3}); expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["hold"][0] = nlohmann::json{{"good", 50}, {"amount", 1}}; expectCorrupt(j);
    j = goodShip; j["world"]["ships"][0]["route"]["stops"][0]["island"] = 9; expectCorrupt(j);
}

TEST_CASE("save: speichern ist atomar - temp-datei, dann umbenennen") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_atomic.sav";
    const std::string tmp = path + ".tmp";
    {
        std::ofstream stale(tmp, std::ios::binary); // Rest eines abgebrochenen Laufs: stoert nicht
        stale << "halb";
    }
    REQUIRE(data::saveGame(path, w, saveDefs, {}));
    CHECK(!std::filesystem::exists(tmp));
    w.islands[0].city(1).stock[gWood] = 42;
    REQUIRE(data::saveGame(path, w, saveDefs, {})); // ueberschreibt den vorhandenen Stand
    CHECK(!std::filesystem::exists(tmp));
    sim::World r;
    data::SaveMeta m;
    REQUIRE(data::loadGame(path, saveDefs, r, m) == data::LoadError::None);
    CHECK(r.islands[0].city(1).stock[gWood] == 42);
    // Verzeichnis gibt es nicht: false, und nichts bleibt liegen
    const std::string nowhere = std::string(ANNO_SOURCE_DIR) + "/build/gibtsnicht/x.sav";
    CHECK(!data::saveGame(nowhere, w, saveDefs, {}));
    CHECK(!std::filesystem::exists(nowhere + ".tmp"));
    std::remove(path.c_str());
}

TEST_CASE("defs: ein typfehler im json ist eine logzeile, kein absturz") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(ANNO_SOURCE_DIR) / "build" / "test_defs_typo";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    for (const fs::directory_entry& e : fs::directory_iterator(kDefsDir))
        if (e.is_regular_file()) fs::copy_file(e.path(), dir / e.path().filename(), fs::copy_options::overwrite_existing);
    const auto readJson = [&](const char* name) {
        std::ifstream f(dir / name);
        return nlohmann::json::parse(f);
    };
    const auto writeJson = [&](const fs::path& p, const nlohmann::json& j) {
        std::ofstream f(p);
        f << j.dump(2);
    };
    const nlohmann::json buildings = readJson("buildings.json"), ai = readJson("ai.json");

    // Pflichtdatei: load() meldet false statt std::terminate
    nlohmann::json j = buildings;
    j["logistics"]["cartCapacity"] = "vier";
    writeJson(dir / "buildings.json", j);
    {
        data::Defs d;
        CHECK(!d.load(dir.string()));
    }
    writeJson(dir / "buildings.json", buildings);

    // Optionale Datei: wirkt wie eine fehlende — das Spiel laeuft, nur ohne Gegner
    j = ai;
    j["thinkTicks"] = "40";
    writeJson(dir / "ai.json", j);
    data::Defs d;
    REQUIRE(d.load(dir.string()));
    CHECK(!d.hasAi());
    CHECK(d.buildings().size() > 0);

    // Laufzeit-Einstiege (Menue, --map, Szenario): false, und der vorige Stand bleibt
    const std::string mapName = d.mapgen().name;
    const u64 seed = d.mapgen().seed;
    const usize islands = d.mapgen().islands.size();
    writeJson(dir / "bad_map.json", nlohmann::json{{"name", "kaputt"}, {"seed", "abc"}, {"islands", nlohmann::json::array()}});
    CHECK(!d.loadIslands((dir / "bad_map.json").string()));
    CHECK(d.mapgen().name == mapName);
    CHECK(d.mapgen().seed == seed);
    CHECK(d.mapgen().islands.size() == islands);
    writeJson(dir / "bad_map2.json", nlohmann::json{{"map", {{"width", "breit"}}}, {"islands", nlohmann::json::array({nlohmann::json::object()})}});
    data::Defs::MapInfo info;
    CHECK(!data::Defs::peekMap((dir / "bad_map2.json").string(), info));
    writeJson(dir / "bad_scenario.json", nlohmann::json{{"island", "eins"}});
    sim::Scenario sc;
    sc.island = 3;
    CHECK(!d.loadScenario((dir / "bad_scenario.json").string(), sc));
    CHECK(sc.island == 3); // unveraendert
    fs::remove_all(dir, ec);
}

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
    std::vector<anno::usize> bounds{0};
    for (anno::usize i = 0; i < s.size();) {
        anno::utf8Next(s, i);
        bounds.push_back(i);
    }
    CHECK(bounds.size() == 6);
    CHECK(bounds.back() == s.size());
    // Rueckwaerts trifft dieselben Grenzen und dieselben Codepoints
    anno::usize back = s.size();
    for (anno::usize k = bounds.size() - 1; k > 0; --k) {
        anno::usize fwd = bounds[k - 1];
        const anno::u32 cpFwd = anno::utf8Next(s, fwd);
        const anno::u32 cpBack = anno::utf8Prev(s, back);
        CHECK(back == bounds[k - 1]);
        CHECK(cpBack == cpFwd);
    }
    CHECK(back == 0);
    CHECK(anno::utf8Prev(s, back) == 0); // an der 0 bleibt es stehen
    CHECK(back == 0);
    // Kaputte Folge: verirrte Fortsetzungsbytes -> genau ein Byte zurueck, Ersatzzeichen.
    // Wichtig, damit man sich nicht festhaengt und nicht ueber gueltige Zeichen hinwegrutscht.
    const std::string bad = "a\x80\x80";
    anno::usize i = bad.size();
    CHECK(anno::utf8Prev(bad, i) == anno::kReplacementChar);
    CHECK(i == 2);
    CHECK(anno::utf8Prev(bad, i) == anno::kReplacementChar);
    CHECK(i == 1);
    CHECK(anno::utf8Prev(bad, i) == 'a'); // das 'a' bleibt ein 'a'
    CHECK(i == 0);
}

TEST_CASE("m22: text_edit - einfuegen, loeschen, auswahl und wortsprung bleiben auf zeichengrenzen") {
    using namespace anno::ui;
    // Hilfsfunktion: liegt die Position auf einer Zeichengrenze?
    auto onBoundary = [](const TextEdit& t, anno::usize p) {
        return p == 0 || p == t.text.size() || (static_cast<anno::u8>(t.text[p]) & 0xC0) != 0x80;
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
    using namespace anno::ui;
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
    CHECK(data::kSaveVersion == 9); // M22 bricht das Format nicht: `name` ist optional angehaengt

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
    CHECK(data::kSaveVersion == 9); // optional angehaengt wie SaveMeta::name (M22): kein Versionssprung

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


TEST_CASE("m22: keymap - vorgabe ist konfliktfrei, jede aktion hat label und belegung") {
    using namespace anno::keymap;
    const Keymap km = defaults();
    for (anno::usize i = 0; i < kActionCount; ++i) {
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
    for (anno::usize i = 0; i < kActionCount; ++i) ids.push_back(actionId(static_cast<Action>(i)));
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
    using namespace anno::keymap;
    Keymap km = defaults();
    // keyName/keyFromName sind zueinander invers fuer alles Belegte
    for (anno::usize i = 0; i < kActionCount; ++i)
        for (int s = 0; s < kSlots; ++s)
            if (const anno::u32 k = km.key[s][i]; k != 0) {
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
    CHECK(keyName(SDLK_SPACE) == "Leertaste");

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
    using namespace anno::keymap;
    Keymap km = defaults();
    bind(km, 0, Action::Pause, SDLK_P);
    bind(km, 1, Action::Help, SDLK_F4);
    const nlohmann::json j = toJson(km);
    CHECK(j["pause"][0] == "P");
    CHECK(j["help"][1] == "F4");

    Keymap back = defaults();
    fromJson(j, back);
    for (anno::usize i = 0; i < kActionCount; ++i)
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
    for (anno::usize i = 0; i < kActionCount; ++i)
        for (int s = 0; s < kSlots; ++s) differs = differs || twisted.key[s][i] != def.key[s][i];
    CHECK(differs);
}

TEST_CASE("settings: autosave-stufen runden und klemmen") {
    using namespace anno::settings;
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

    // Datenblatt: jede baubare Def hat Titel = Name und eine Kostenzeile; Reihenfolge wie menuOrder-Kategorien
    for (usize i = 0; i < defs.buildings().size(); ++i) {
        const ui::InfoLines l = ui::buildingDatasheetLines(defs, static_cast<u16>(i));
        REQUIRE(l.size() >= 3);
        CHECK(l[0].tone == ui::Tone::Title);
        CHECK(l[0].text == defs.buildings()[i].name);
        CHECK(l[2].text.rfind("Kosten:", 0) == 0);
    }
    CHECK(ui::buildingDatasheetLines(defs, 999).empty());

    // Kontor: Hub-Zeilen, Lager
    const sim::BuildingHandle kontor = w.islands[0].city(1).kontor;
    const ui::InfoLines k = ui::buildingInfoLines(defs, snap, *w.building(kontor), kontor);
    REQUIRE(k.size() >= 4);
    CHECK(k[0].text == "Kontor");
    bool hasReach = false, hasStorage = false;
    for (const ui::InfoLine& l : k) { hasReach |= l.text.find("Bauradius") != std::string::npos; hasStorage |= l.text.find("Lager +") != std::string::npos; }
    CHECK(hasReach);
    CHECK(hasStorage);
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
    // Haus: Stufe + Beduerfnisse + Aufstiegsbalken
    bool sawHouse = false;
    for (usize h = 1; h < w.buildings.size() && !sawHouse; ++h) {
        const sim::Building& b = w.buildings[h];
        if (!b.alive || !bd[b.def].residence) continue;
        const ui::InfoLines l = ui::buildingInfoLines(defs, snap, b, static_cast<u16>(h));
        bool tier = false, advance = false;
        for (const ui::InfoLine& x : l) { tier |= x.text.rfind("Stufe:", 0) == 0; advance |= x.text.rfind("Aufstieg zu", 0) == 0 && x.progress >= 0.f; }
        CHECK(tier);
        CHECK(advance);
        sawHouse = true;
    }
    CHECK(sawHouse);

    // Schiff, Insel, Meer
    const ui::InfoLines s = ui::shipInfoLines(defs, snap, 1);
    REQUIRE(s.size() >= 3);
    CHECK(s[0].text.find("Schiff 1") != std::string::npos);
    CHECK(s[1].text.find(sim::shipStateName(w.ships[0].state)) != std::string::npos);
    CHECK(ui::shipInfoLines(defs, snap, 0).empty());
    const sim::Building* kb = w.building(kontor);
    const ui::InfoLines isl = ui::islandInfoLines(defs, snap, kb->origin, kP1);
    REQUIRE(isl.size() >= 4);
    CHECK(isl[0].text == w.islands[0].name);
    bool settled = false;
    for (const ui::InfoLine& l : isl) settled |= l.text.rfind("eigenes Kontor", 0) == 0 && l.tone == ui::Tone::Ok;
    CHECK(settled);
    const ui::InfoLines sea = ui::islandInfoLines(defs, snap, {0, 0}, kP1);
    REQUIRE(sea.size() == 2);
    CHECK(sea[0].text == "Offenes Meer");
    CHECK(ui::islandInfoLines(defs, snap, {-1, -1}, kP1).empty());

    // Platzierung: auf dem Kontor belegt (Warn), auf Wasser Tabakfarm -> Warn, Wald pflanzen im Meer -> Warn
    const u16 fisher = static_cast<u16>(defs.buildingIndex("fisher"));
    CHECK(ui::placeLine(defs, snap, fisher, kb->origin, kP1).tone == ui::Tone::Warn);
    CHECK(ui::placeLine(defs, snap, fisher, {-1, -1}, kP1).tone == ui::Tone::Dim);
    CHECK(ui::plantLine(defs, snap, {0, 0}, kP1).tone == ui::Tone::Warn);
    CHECK(ui::foundLine(defs, snap, 1, kb->origin).tone == ui::Tone::Warn);
    CHECK(ui::foundLine(defs, snap, 1, kb->origin).text.rfind("Kontor gründen: ", 0) == 0); // Kontor-Tile: "belegt" (canPlace vor IslandSettled)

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

// ---------------------------------------------------------------------------------------------------------------
// M9: Handelsroute, islandPier
// ---------------------------------------------------------------------------------------------------------------

namespace {
// Zwei besiedelte Inseln mit Anleger, Startschiff an A (gedockt), A hat Holz, B Tabak.
struct RouteWorld {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    RouteWorld() {
        REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
        REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 2, kP1));
        REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
        w.islands[0].city(1).stock[gWood] = 100;
        w.islands[1].city(1).stock[gTobacco] = 60;
    }
    sim::TradeRoute route(bool active = true) const {
        sim::TradeRoute r;
        r.active = active;
        r.stops[0] = {1, {{gWood, 50}, {gTobacco, -50}}};
        r.stops[1] = {2, {{gWood, -50}, {gTobacco, 50}}};
        return r;
    }
    // laeuft, bis das Schiff an `island` gedockt liegt (oder maxTicks), liefert die Tickzahl
    int runUntilDocked(u8 island, int maxTicks = 800) {
        for (int t = 0; t < maxTicks; ++t) {
            if (sim::dockedIsland(w, bdefs, w.ships[0]) == island && w.ships[0].state == sim::ShipState::Docked) return t;
            sim::step(w, sd, sim::kNoCommands);
        }
        return -1;
    }
};
} // namespace

TEST_CASE("route: islandPier findet den anleger, sonst 0") {
    RouteWorld rw;
    const sim::BuildingHandle pA = sim::islandPier(rw.w, rw.bdefs, 1, kP1), pB = sim::islandPier(rw.w, rw.bdefs, 2, kP1);
    REQUIRE(pA != 0);
    REQUIRE(pB != 0);
    CHECK(rw.bdefs[rw.w.buildings[pA].def].pier);
    CHECK(rw.w.buildings[pA].island == 1);
    CHECK(rw.w.buildings[pB].island == 2);
    CHECK(sim::islandPier(rw.w, rw.bdefs, 0, kP1) == 0);
    CHECK(sim::islandPier(rw.w, rw.bdefs, 3, kP1) == 0);
    CHECK(rw.w.ships[0].dockedAt == pA);
}

TEST_CASE("route: holz A->B, tabak B->A ueber zwei umlaeufe, deterministisch") {
    RouteWorld rw;
    sim::World& w = rw.w;
    sim::World w2 = w;
    const sim::Ship& s = w.ships[0];
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    sim::step(w2, rw.sd, cmds);
    // Schiff lag schon an Stop 1 -> Umschlag im selben Tick: 50 Holz an Bord, Liegezeit laeuft
    CHECK(s.route.active);
    CHECK(sim::holdTotal(s, gWood) == 50);
    CHECK(w.islands[0].city(1).stock[gWood] == 50);
    CHECK(s.route.next == 1);
    CHECK(s.route.timer == sim::kRouteDwellTicks);
    // Liegezeit: Schiff bleibt gedockt, dann Abfahrt
    run(w, rw.sd, sim::kRouteDwellTicks);
    CHECK(s.state == sim::ShipState::Docked);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(s.state == sim::ShipState::Moving);
    CHECK(s.target == w.buildings[sim::islandPier(w, rw.bdefs, 2, kP1)].origin);
    // Ankunft an B: Holz entladen, Tabak geladen
    REQUIRE(rw.runUntilDocked(2) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands); // Umschlag-Tick
    CHECK(w.islands[1].city(1).stock[gWood] == 50);
    CHECK(sim::holdTotal(s, gWood) == 0);
    CHECK(sim::holdTotal(s, gTobacco) == 50);
    CHECK(w.islands[1].city(1).stock[gTobacco] == 10);
    CHECK(s.route.next == 0);
    // Zurueck nach A: Tabak entladen, Holz nachgeladen (nur noch 50 im Lager)
    run(w, rw.sd, sim::kRouteDwellTicks + 1);
    REQUIRE(rw.runUntilDocked(1) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(w.islands[0].city(1).stock[gTobacco] == 50);
    CHECK(sim::holdTotal(s, gTobacco) == 0);
    CHECK(sim::holdTotal(s, gWood) == 50);
    CHECK(w.islands[0].city(1).stock[gWood] == 0);
    // Zweiter Umlauf: B bekommt weitere 50 Holz, Tabak reicht nur noch fuer 10
    run(w, rw.sd, sim::kRouteDwellTicks + 1);
    REQUIRE(rw.runUntilDocked(2) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(w.islands[1].city(1).stock[gWood] == 100);
    CHECK(sim::holdTotal(s, gTobacco) == 10);
    CHECK(w.islands[1].city(1).stock[gTobacco] == 0);
    // Determinismus: zweite Welt identisch fahren
    while (w2.tick < w.tick) sim::step(w2, rw.sd, sim::kNoCommands);
    CHECK(sim::worldHash(w) == sim::worldHash(w2));
}

TEST_CASE("route: manueller fahrbefehl stoppt die route, konfiguration bleibt") {
    RouteWorld rw;
    sim::World& w = rw.w;
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    run(w, rw.sd, sim::kRouteDwellTicks + 5);
    REQUIRE(w.ships[0].state == sim::ShipState::Moving);
    cmds = {sim::MoveShip{1, {20, 2}}};
    sim::step(w, rw.sd, cmds);
    CHECK_FALSE(w.ships[0].route.active);
    CHECK(w.ships[0].route.stops[1].island == 2); // Konfiguration erhalten
    const i32 woodA = w.islands[0].city(1).stock[gWood], woodB = w.islands[1].city(1).stock[gWood];
    run(w, rw.sd, 300);
    CHECK(w.ships[0].state == sim::ShipState::Idle);
    CHECK(w.islands[0].city(1).stock[gWood] == woodA);
    CHECK(w.islands[1].city(1).stock[gWood] == woodB);
    // Wieder starten: faehrt den naechsten Stop an
    cmds = {sim::SetRoute{1, w.ships[0].route}};
    std::get<sim::SetRoute>(cmds[0]).route.active = true;
    sim::step(w, rw.sd, cmds);
    CHECK(w.ships[0].route.active);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    // ClearRoute loescht alles
    cmds = {sim::ClearRoute{1}};
    sim::step(w, rw.sd, cmds);
    CHECK_FALSE(w.ships[0].route.active);
    CHECK(w.ships[0].route.stops[0].island == 0);
    CHECK(w.ships[0].route.stops[1].goods.empty());
}

TEST_CASE("route: save/load mitten auf der fahrt") {
    RouteWorld rw;
    sim::World& w = rw.w;
    const data::SaveDefs saveDefs = makeTestSaveDefs(rw.bdefs, rw.sdefs, nullptr);
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    run(w, rw.sd, sim::kRouteDwellTicks + 8);
    REQUIRE(w.ships[0].state == sim::ShipState::Moving);
    REQUIRE(w.ships[0].route.active);
    const nlohmann::json doc = data::worldToJson(w, saveDefs, {});
    CHECK(doc["version"] == data::kSaveVersion);
    CHECK(doc["world"]["ships"][0]["route"]["active"] == true);
    CHECK(doc["world"]["ships"][0]["route"]["next"] == 1);
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["island"] == 2);
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["goods"][1]["good"] == "tobacco");
    CHECK(doc["world"]["ships"][0]["route"]["stops"][1]["goods"][1]["amount"] == 50);
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.ships[0].route.stops[0].goods == w.ships[0].route.stops[0].goods);
    run(w, rw.sd, 400);
    run(r, rw.sd, 400);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(r.islands[1].city(1).stock[gWood] == w.islands[1].city(1).stock[gWood]);
    CHECK(r.islands[1].city(1).stock[gWood] >= 50); // mindestens eine Lieferung in 400 Ticks (tatsaechlich zwei)
    // Version 1 wird abgelehnt
    nlohmann::json old = doc;
    old["version"] = 1;
    CHECK(data::worldFromJson(old, saveDefs, r, meta) == data::LoadError::Version);
}

TEST_CASE("route: validierung lehnt ungueltige routen ab") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::SimDefs sd{bdefs, nullptr, sdefs, &kTestNav};
    sim::World w = makeTwoIslands();
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 1, kP1));
    REQUIRE(sim::placeStartShip(w, bdefs, sdefs, 0, 1) == 1);
    sim::TradeRoute r;
    r.active = true;
    r.stops[0] = {1, {{gWood, 50}}};
    r.stops[1] = {2, {{gWood, -50}}};
    const char* why = nullptr;
    CHECK_FALSE(sim::validateRoute(w, sd, 1, r, &why)); // B unbesiedelt
    CHECK(std::string(why) == "dort kein eigenes Kontor");
    sim::World ref = w;
    std::vector<sim::Command> cmds{sim::SetRoute{1, r}};
    sim::step(w, sd, cmds);
    sim::step(ref, sd, sim::kNoCommands);
    CHECK_FALSE(w.ships[0].route.active);
    CHECK(sim::worldHash(w) == sim::worldHash(ref)); // ignoriert, Welt unveraendert
    REQUIRE(sim::placeStartKontor(w, bdefs, kKontor, kPier, 2, kP1));
    CHECK(sim::validateRoute(w, sd, 1, r, &why));
    sim::TradeRoute bad = r;
    bad.stops[1].island = 1;
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    CHECK(std::string(why) == "beide Stops auf derselben Insel");
    bad = r; bad.stops[0].goods = {{-1, 10}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    bad = r; bad.stops[0].goods = {{gWood, 0}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    bad = r; bad.stops[0].goods = {{gWood, 500}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    bad = r; bad.stops[0].goods = {{gWood, 10}, {gWood, 20}};
    CHECK_FALSE(sim::validateRoute(w, sd, 1, bad, &why));
    CHECK_FALSE(sim::validateRoute(w, sd, 9, r, &why));
    CHECK_FALSE(sim::validateRoute(w, sd, 0, r, &why));
}

TEST_CASE("route: kein weg -> retry, laeuft weiter, sobald der kanal frei ist") {
    RouteWorld rw;
    sim::World& w = rw.w;
    // Kanal zwischen den Inseln komplett sperren (Landstreifen ueber die ganze Hoehe)
    landBlock(w, {19, 0, 2, 20}, 1);
    std::vector<sim::Command> cmds{sim::SetRoute{1, rw.route()}};
    sim::step(w, rw.sd, cmds);
    run(w, rw.sd, sim::kRouteDwellTicks + 1);
    CHECK(w.ships[0].state == sim::ShipState::Docked); // kein Weg: bleibt liegen
    CHECK(w.ships[0].noPath);
    CHECK(w.ships[0].route.active);
    CHECK(w.ships[0].route.timer == sim::kRouteRetryTicks);
    run(w, rw.sd, sim::kRouteRetryTicks);
    CHECK(w.ships[0].route.timer == 0);
    // Kanal oeffnen
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 19; x < 21; ++x) { w.at(x, y).terrain = sim::Terrain::Water; w.at(x, y).island = 0; }
    run(w, rw.sd, 2);
    CHECK(w.ships[0].state == sim::ShipState::Moving);
    REQUIRE(rw.runUntilDocked(2) >= 0);
    sim::step(w, rw.sd, sim::kNoCommands);
    CHECK(w.islands[1].city(1).stock[gWood] == 50);
}


// ---------------------------------------------------------------------------
// M10: Ambiente. Die Soundscape ist SDL-frei und wird hier headless geprueft —
// sie liest die Welt nur, deshalb darf kein Test den worldHash veraendern.
// ---------------------------------------------------------------------------
namespace {

// Blick auf die ganze Karte, Hoerer in der Mitte. zoom hoch genug fuer Gebaeude-Layer.
// Vorgabe-Zoom 2.0: dort ist der Zoom-Pegel des Ambientes voll (audio.json zoomVolume.maxZoom),
// die Tests unten pruefen also die Layer-Auswahl ohne Zoom-Daempfung im Weg.
audio::ListenerView viewAll(const sim::World& w, f32 zoom = 2.f) {
    audio::ListenerView v;
    v.tiles = {0, 0, w.size.x, w.size.y};
    v.center = {static_cast<f32>(w.size.x) * 0.5f, static_cast<f32>(w.size.y) * 0.5f};
    v.zoom = zoom;
    v.halfWidthIso = 40.f;
    return v;
}

// Blick auf ein Kachelfenster um (cx, cy).
audio::ListenerView viewAt(i32 cx, i32 cy, i32 half, f32 zoom = 2.f) {
    audio::ListenerView v;
    v.tiles = {cx - half, cy - half, half * 2 + 1, half * 2 + 1};
    v.center = {static_cast<f32>(cx) + 0.5f, static_cast<f32>(cy) + 0.5f};
    v.zoom = zoom;
    v.halfWidthIso = static_cast<f32>(half) * 2.f;
    return v;
}

f32 layerGain(const data::AudioDefs& ad, const audio::Mix& m, const char* id) {
    const int i = ad.layerIndex(id);
    return i < 0 || static_cast<u32>(i) >= m.count ? -1.f : m.gain[static_cast<usize>(i)];
}

// Hoechstpegel, den ein Layer erreichen kann: die Kurve laeuft auf 1, wird aber noch
// mit dem gain-Faktor aus audio.json multipliziert (Wald 0.85, Stadt 0.9 ...).
f32 layerCeiling(const data::AudioDefs& ad, const char* id) {
    const int i = ad.layerIndex(id);
    return i < 0 ? -1.f : ad.layers[static_cast<usize>(i)].gain;
}

// Layer steht am Anschlag?
bool atCeiling(const data::AudioDefs& ad, const audio::Mix& m, const char* id) {
    return layerGain(ad, m, id) >= layerCeiling(ad, id) - 0.001f;
}

} // namespace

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
    REQUIRE(wc.buildings.size() == 1);
    CHECK(static_cast<int>(wc.buildings[0]) == defs.buildingIndex("woodcutter"));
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

TEST_CASE("audio: zoom-pegel folgt der kamerahoehe") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::ZoomVolume& zv = defs.audio().zoomVolume;

    // Vorgabe aus audio.json: 20 % bei Zoom 0.5, linear voll ab 2.0
    CHECK(zv.minVolume == doctest::Approx(0.2f));
    CHECK(zv.curve.min == doctest::Approx(0.5f));
    CHECK(zv.curve.max == doctest::Approx(2.0f));

    // Die acht echten Zoomstufen (gfx::kZoomScales)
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
    for (int i = 0; i < gfx::kZoomLevels; ++i) {
        const f32 v = zv.eval(gfx::kZoomScales[i]);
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
    for (int i = 0; i < gfx::kZoomLevels; ++i) {
        audio::Mix m;
        audio::evaluate(w, defs.buildingDefs(), ad, viewAt(20, 20, 12, gfx::kZoomScales[i]), m);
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

// ---------------------------------------------------------------------------------------------------
// M12: Spieler-/Besitzmodell und u32-Handles
// ---------------------------------------------------------------------------------------------------

namespace {
// Zwei Parteien auf *einer* Insel (Grundsatz 4 gilt seit M12 je (Insel, Spieler)). Kontor-Radius auf 3
// gestutzt, damit sich zwei Baugebiete auf der kleinen Testkarte gezielt beruehren.
std::vector<sim::BuildingDef> makeSmallRadiusDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    d[kKontor].radius = 3;
    return d;
}
} // namespace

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

// ---------------------------------------------------------------------------------------------------
// M13: Snapshot-Layer
// ---------------------------------------------------------------------------------------------------

namespace {
// Zwei Parteien auf *einer* Insel, jede mit Kontor und einem bewohnten Haus. Beide Kontore liegen in der
// linken Haelfte (= Insel 1) von makeFlatWorld. Gesetzt wird direkt, ohne canPlace — die Baugebiete
// ueberlappen bei radius 12 absichtlich, geprueft wird hier die Trennung der *Kennzahlen*.
sim::World makeTwoPartyIsland(sim::BuildingDefs defs, const sim::PopulationDef& pop) {
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    for (u8 p = 1; p <= 2; ++p) {
        const i32 x = p == 1 ? 1 : 12;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {x, 1}, 1, p) != 0);
        const sim::BuildingHandle house = sim::placeBuilding(w, defs, kHouse, {x, 5}, 1, p);
        REQUIRE(house != 0);
        w.buildings[house].residents = 8;
        w.buildings[house].inStock[0] = 4;
        w.city(1, p).stock[gFood] = 100;
    }
    return w;
}
} // namespace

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
    w.city(1, kP1).stock[gFood] = 100;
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

// ---------------------------------------------------------------------------------------------------
// M14: Gegner-KI
// ---------------------------------------------------------------------------------------------------

namespace {
// Kleine KI-Def auf den Test-Defs: Holzfaeller, Fischer, Haeuser. Bewusst knappe Grenzen, damit die
// Arbeitsgrenzen sichtbar werden.
sim::AiDef makeTestAi() {
    sim::AiDef a;
    for (sim::AiEconomyDef& e : a.economy) { // M20: alle drei Stufen gleich, das Profil spielt in diesen Tests keine Rolle
        e.thinkTicks = 10;
        e.maxPlaceTries = 400;
        e.maxCommands = 8;
        e.reserveMoney = 0;
        e.failsBeforeGiveUp = 3;
        // Fenster = Baugebiet der eigenen Hubs (Devlog 033); makeSmallRadiusDefs stutzt den Kontorradius auf 3.
    }
    a.rules = {{kWoodcutter, 1, 0, 2}, {kFisher, 1, 0, 2}, {kHouse, 1, 1, 6}};
    return a;
}

// Test-Defs mit echten Baukosten — sonst waere payCost ein No-Op und "die KI zahlt selbst" nicht pruefbar.
std::vector<sim::BuildingDef> makeAiDefs() {
    std::vector<sim::BuildingDef> d = makeSmallRadiusDefs();
    d[kHouse].cost.money = 30;      d[kHouse].cost.materials = {{gWood, 4}};
    d[kWoodcutter].cost.money = 20; d[kWoodcutter].cost.materials = {{gWood, 2}};
    d[kFisher].cost.money = 25;     d[kFisher].cost.materials = {{gWood, 3}};
    d[kRoad].cost.money = 5;
    return d;
}

// Eine Insel, zwei Parteien: Mensch (Partei 1) mit Kontor, KI (Partei 2) mit Kontor am anderen Ende.
// Die Kontor-Radien der Test-Defs sind gestutzt, damit sich die Baugebiete nicht ueberlappen.
sim::World makeAiWorld(sim::BuildingDefs defs, const sim::PopulationDef& pop) {
    sim::World w = makeFlatWorld(60, 20);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(2).money = pop.startMoney;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {22, 14}, 1, 2) != 0);
    w.city(1, 1).stock[gWood] = 200;
    w.city(1, 2).stock[gWood] = 200;
    return w;
}
} // namespace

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
        w.buildings[house].inStock[0] = 1000;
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
    const i32 startWood = 100; // Startpaket je Partei (population.json)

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
// M15 — Sim-Thread
//
// Die Zusage ist: der Thread aendert nichts. Bewiesen wird sie nach dem Muster aus THREADING.md §9 —
// gleicher Lauf mehrfach, mit und ohne Thread, mit kuenstlichem Jitter, **und** mit einem Gegentest,
// der zeigt, dass die Tests einen Unterschied ueberhaupt bemerken wuerden.
//
// Alle Faelle steuern den Takt von Hand (`timeScale 0` + `runTicks`): keine Zusicherung haengt an einer
// Wanduhr, sonst waeren die Tests genau das, was R5 der Sim verbietet.
// ===================================================================================================
namespace {

struct RunnerRun {
    u64 hash = 0;
    u64 tick = 0;
};

// Ein Lauf ueber den Runner: Welt neu, Demo-Szenario, `ticks` Ticks. `cmdTick` >= 0 schiebt eine
// Command-Liste genau vor dem angegebenen Tick ein.
RunnerRun runViaRunner(const data::Defs& defs, const sim::Scenario& sc, bool threaded, u32 jitter, u64 ticks,
                       i64 cmdTick = -1, std::span<const sim::Command> cmds = sim::kNoCommands,
                       bool syncAi = false) {
    SimRunner r;
    r.init(&defs, 1, true, threaded, syncAi);
    r.setTimeScale(0.f); // die eigene Uhr steht still: nur runTicks bewegt die Sim, also exakt `ticks` Ticks
    r.setJitter(jitter);
    r.start();
    r.requestReset();
    r.requestScenario(sc, true, true);
    if (cmdTick >= 0 && static_cast<u64>(cmdTick) < ticks) {
        r.runTicks(static_cast<u64>(cmdTick));
        r.post(cmds);
        r.runTicks(ticks - static_cast<u64>(cmdTick));
    } else {
        r.runTicks(ticks);
    }
    r.waitIdle();
    RunnerRun out;
    {
        const SnapshotLease l = r.acquire();
        REQUIRE(l.valid());
        out.hash = sim::worldHash(l->world);
        out.tick = l->world.tick;
    }
    r.stop();
    return out;
}

} // namespace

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

    const RunnerRun early = runViaRunner(defs, sc, true, 0, kTicks, 300, cmds);
    const RunnerRun late = runViaRunner(defs, sc, true, 0, kTicks, 301, cmds);
    CHECK(early.tick == late.tick);
    // Ohne diesen Fall beweist der Test darueber nichts: er zeigt nur, dass die Zuordnung
    // Command -> Tick ueberhaupt sichtbar ist. Waere sie es nicht, koennte ein Thread sie unbemerkt
    // verschieben, ohne dass ein Hash-Vergleich anschlaegt.
    CHECK(early.hash != late.hash);
    // Und beide sind fuer sich reproduzierbar, auch unter Jitter.
    CHECK(runViaRunner(defs, sc, true, 200, kTicks, 300, cmds).hash == early.hash);
}

TEST_CASE("m15: der host tickt wie die alte hand-gefuehrte schleife (zeitleiste sim-seitig)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    constexpr u64 kTicks = 900;

    // Vor M15 rief Game::tick timelineCommands selbst und haengte die Commands an die Liste. Genau das
    // wird hier von Hand nachgebaut — kommt derselbe Hash heraus, war der Umzug in den SimHost
    // verhaltensgleich, und `anno --demo --skip N` bleibt bitgleich zu `sim_headless`.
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
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_m15.sav";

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

// ===================================================================================================
// M16 — KI-Threads mit Slots und Barriere
//
// Die KI plant seit M16 auf **eigenen Threads**, auf dem Snapshot des Vorticks — also auf genau der
// Welt, die `aiThink` am Tickanfang laese. Gleiche Eingabe, gleicher Anwendungspunkt, nur ein anderer
// Rechenzeitpunkt. Deshalb ist die Abnahme **Bitgleichheit** gegen den einthreadigen Pfad, und der
// Gegentest zeigt, dass eine verdrehte Slot-Reihenfolge sehr wohl auffiele.
// ===================================================================================================
namespace {

// Flache Welt mit `n` KI-Parteien (Slots 2..n+1) plus dem Menschen. Die Kontore stehen weit genug
// auseinander, dass sich die Baugebiete nicht ueberlappen (Test-Defs haben gestutzte Radien).
sim::World makeMultiAiWorld(sim::BuildingDefs defs, const sim::PopulationDef& pop, int n) {
    sim::World w = makeFlatWorld(24 * (n + 1), 20);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    w.city(1, 1).stock[gWood] = 200;
    for (int i = 0; i < n; ++i) {
        const u8 p = static_cast<u8>(2 + i);
        w.player(p).kind = sim::PlayerKind::Ai;
        w.player(p).money = pop.startMoney;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {22 + 24 * i, 14}, 1, p) != 0);
        w.city(1, p).stock[gWood] = 200;
        // Die Parteien gegeneinander versetzen, damit nicht alle im selben Tick denken — sonst waere
        // die Barriere nie mit mehr als einem Slot besetzt.
        w.aiState(p).nextThink = static_cast<u64>(i % 3);
    }
    return w;
}
} // namespace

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
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_m16.sav";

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

// ---------------------------------------------------------------------------------------------------------------
// M18: Grosse Karte — 18.1 Messbarkeit (Referenz-Hashes, Sim-Zaehler, Szenario-Fenster, --map / --map-size)
// ---------------------------------------------------------------------------------------------------------------

namespace {
const std::string kIslands512 = std::string(ANNO_SOURCE_DIR) + "/assets/defs/islands_512.json";
const std::string kDemo512 = std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo_512.json";

std::string hex16(u64 h) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

// Derselbe Aufbau wie sim_headless (src/tools/sim_headless.cpp): Karte, Startkontor Partei 1, Gegner aus ai.json,
// Startschiff, Szenario-Siedlung im ersten Tick, Zeitleiste im Tick. `midTick` liefert zusaetzlich den Hash bei
// einem Zwischentick (0 = keiner) — so deckt ein Lauf `--minutes 15` und `--minutes 30` zugleich ab.
struct HeadlessRun {
    u64 hashMid = 0, hashEnd = 0;
    u64 firstCitizenTick = 0;
    sim::World world;
};
HeadlessRun playHeadless(const data::Defs& defs, const sim::MapGenConfig& mapgen, const std::string& scenarioFile, bool ai,
                         u64 ticks, u64 midTick) {
    HeadlessRun r;
    sim::World& w = r.world;
    const sim::SimDefs sd = ai ? defs.simDefs() : defs.simDefsNoAi();
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::generateWorld(w, mapgen);
    sim::initEconomy(w, defs.population());
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, ai, mapgen), kontor, pier) >= 0); // M20: eine Startsequenz fuer alle; M21: inkl. Doerfer der Karte
    REQUIRE(!w.ships.empty());
    REQUIRE(w.ships[0].owner == 1); // Schiff 1 ist immer das des Menschen (setupMatch), die KI-Schiffe folgen
    const u16 ship = 1;
    (void)bd;
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(scenarioFile, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);
    for (u64 t = 0; t < ticks; ++t) {
        if (t) cmds.clear();
        sim::timelineCommands(w, sd, sc, w.tick, ship, cmds);
        sim::step(w, sd, cmds);
        if (!r.firstCitizenTick)
            for (usize i = 1; i < w.buildings.size(); ++i)
                if (w.buildings[i].alive && w.buildings[i].tier >= 2 && w.buildings[i].residents > 0) { r.firstCitizenTick = w.tick; break; }
        if (w.tick == midTick) r.hashMid = sim::worldHash(w);
    }
    r.hashEnd = sim::worldHash(w);
    return r;
}
} // namespace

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
    CHECK(hex16(ai.hashMid) == "88a0da3e33ea6b87"); // anno --demo --skip 9000 == sim_headless --minutes 15 (KI-Markthaeuser aus Logistikgruenden + 2 Markthaus-Karren, Devlog 044: e687813120e35127; Warenverteilung, Devlog 043: 9c9e40eada07ed22; Nahrung/Bedarf nach Anno 1602, Devlog 042: 2bb7d3587191a7cc; KI-Felder, Devlog 041; Puffer-Deckel, Devlog 040: c727504e883af865; KI-Anschluss/Bruecken, Devlog 039: 358835ef457d4f3c; KI-Produktionsketten, Devlog 037: d82f95beabe8bfb6; KI-Markthaeuser: 6c120d1977f7ba8f; Arbeitsradius: 25c0d277dc175a44; KI-Bautakt: ad9589c38247ee11; Fluesse+Bruecken: 04064303312fd940; M21: b78bf50b72a28f2b, Rodung: bf14b2d2dfaded3c, M20: b0c665dfc0682000)
    CHECK(hex16(ai.hashEnd) == "f8302b6a78946b38"); // sim_headless --minutes 30 (Markthaeuser/Logistik, Devlog 044: b9a54ad89716d61d; Warenverteilung, Devlog 043: ba250e292b67e995; Nahrung/Bedarf nach Anno 1602, Devlog 042: ace191ebcb6b1efd; KI-Felder, Devlog 041; Puffer-Deckel, Devlog 040: 393f62b2ef1ae9f2; KI-Anschluss/Bruecken, Devlog 039: 0b15989fcec9f0df; KI-Produktionsketten, Devlog 037: d46d4363444f21c5; KI-Markthaeuser: f53c7f5f2484c130; Arbeitsradius: 8c9e4b56a5662e4f; KI-Bautakt: 7c959a3dfb186abc; Fluesse+Bruecken: a842243a1ecb0c9a; M21: 666513704a7ecbb1, ohne Doerfer f751f902c8d74420; Rodung: 7c568185111f2488)
    CHECK(ai.firstCitizenTick == 5751); // Fluesse: 5751 (M21: 5731 — das Dorf auf Suedgold verschiebt den Kolonie-Kontorplatz, vorher 5723)              // Kennzahl neben dem Hash: sagt bei einem Bruch, *was* sich bewegt hat
    const HeadlessRun noAi = playHeadless(defs, defs.mapgen(), kDemoScenario, false, 30 * sim::kTicksPerMinute, 0);
    CHECK(hex16(noAi.hashEnd) == "df1e7446f9c4e8a0"); // sim_headless --minutes 30 --no-ai (zweiter Markthaus-Karren, Devlog 044: 751da207cb6df018; Warenverteilung, Devlog 043: 3c75568bcac2419a; Nahrung/Bedarf nach Anno 1602, Devlog 042: ffc1147572d42e9c; Puffer-Deckel, Devlog 040 — erster --no-ai-Bruch seit dem Logistik-Rueckfall: 5323d1e69719bc58; Devlog 033 — erster --no-ai-Bruch seit den Fluessen: 7c36550235d6c541; M21 mit Dorf a1bc926d145a534d; ohne Dorf df61b5a669cce057; M20 bis Rodung: f33badd33561cf69)
    CHECK(noAi.firstCitizenTick == 5753);            // Fluesse: 5753 (M21: 5723) — 2 Ticks nach dem KI-Lauf (bis M20 lag --no-ai 2 Ticks dahinter) — Platzwahl, kein Fehler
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
    sim::Scenario demo;
    REQUIRE(defs.loadScenario(kDemoScenario, demo));
    CHECK(demo.window.x == -10);
    CHECK(demo.window.y == -8);
    CHECK(demo.window.w == 21);
    CHECK(demo.window.h == 19);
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
    sim::Scenario explicitDefault = demo;
    explicitDefault.window = {-10, -8, 21, 19};
    CHECK(sim::buildSettlement(w, defs.buildingDefs(), explicitDefault).size() == full.size());
    sim::Scenario tiny = demo;
    tiny.window = {-2, -2, 5, 5};
    const std::vector<sim::Command> few = sim::buildSettlement(w, defs.buildingDefs(), tiny);
    CHECK(few.size() < full.size());
    CHECK(big.timeline.size() == demo.timeline.size()); // dieselbe Zeitleiste, nur gestreckt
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
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), kDemo512, true, 15 * sim::kTicksPerMinute, 0);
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
    CHECK(hubsIsland1 == 1);
    CHECK(buildingsIsland2 > 20); // Kontor, Anleger, 3 Betriebe, 24 Felder
    CHECK(r.firstCitizenTick > 0);
    CHECK(r.firstCitizenTick <= 15 * sim::kTicksPerMinute);
    CHECK(w.ships[0].route.active);
    INFO("512er-Demo: erster Buerger bei Tick ", r.firstCitizenTick, ", ", sec, " s");
    CHECK(sec < 20.0 * kTimeBudgetScale);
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
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), kDemoScenario, false, 600, 0); // bebaute Welt: Kontor, Strassen, Felder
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
    CHECK(field == 23); // 12 Getreidefelder + 11 Weiden (Devlog 029: der Fluss durch das Demo-Fenster nimmt eine Weide; vorher 24)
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

// --- 18.3 consumerMemo (sim/logistics.cpp) ---------------------------------------------------------------------------

namespace {
// Welt A: Farm {6,1} und Muehle {9,1} an einer Strasse — der Verarbeiter ist erreichbar, der Kontor holt **nicht**.
// Welt B: dieselbe Reihenfolge (=> derselbe Farm-Handle 2), aber keine Muehle und Strasse nur bis x 7 — der Kontor holt.
sim::World memoWorldA(sim::BuildingDefs defs) {
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    REQUIRE(place1(w, defs, kFarm, {6, 1}, 1) == 2);
    placeFields(w, defs, {6, 1});
    place1(w, defs, kMill, {9, 1}, 1);
    for (i32 x = 4; x <= 10; ++x) placeRoad(w, defs, {x, 3});
    return w;
}
sim::World memoWorldB(sim::BuildingDefs defs) {
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    REQUIRE(place1(w, defs, kFarm, {6, 1}, 1) == 2);
    placeFields(w, defs, {6, 1});
    for (i32 x = 4; x <= 7; ++x) placeRoad(w, defs, {x, 3});
    return w;
}
} // namespace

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

// --- 18.4 Spatial Index (production.h: Hub-Listen + Gitter) ------------------------------------------------------------

namespace {
// Orakel: die linearen Vollscans von vor M18.4, unveraendert aus logistics.cpp kopiert (erster Extremwert bei
// aufsteigenden Handles gewinnt). Weichen Gitter und Hub-Liste davon ab, ist die Ersparnis erkauft.
bool oracleHasReachableConsumer(const sim::World& w, sim::BuildingDefs defs, sim::ProduceScratch& s, const sim::Building& b,
                                const sim::BuildingDef& d) {
    const i32 good = d.production.outputGood;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& p = w.buildings[i];
        if (!p.alive || p.island != b.island || p.owner != b.owner || p.def >= defs.size() || &p == &b) continue;
        const sim::BuildingDef& pd = defs[p.def];
        if (!pd.production.processor() || pd.carts <= 0) continue;
        bool wants = false;
        for (const sim::GoodAmount& in : pd.production.inputs) wants = wants || in.first == good;
        if (!wants) continue;
        if (sim::footprintDistance(p.origin, pd.footprint, b.origin, d.footprint) > pd.fetchRadius) continue;
        if (!sim::hasRoadAccess(w, s.roads.reach, p.island, p.owner, p.origin, pd.footprint)) continue;
        if (sim::roadPath(w, defs, p.origin, pd.footprint, b.origin, d.footprint, b.island, b.owner, s.roads, s.tmpPath)) return true;
    }
    return false;
}
sim::BuildingHandle oraclePickProducer(const sim::World& w, sim::BuildingDefs defs, sim::ProduceScratch& s, const sim::Building& home,
                                       const sim::BuildingDef& hd, i32 radius, i32 wantGood, bool forHub) {
    sim::BuildingHandle best = 0;
    i32 bestAvail = 0;
    const sim::IslandCity& city = w.city(home.island, home.owner);
    const i32 cap = s.cap(home.island, home.owner);
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.island != home.island || b.owner != home.owner || b.def >= defs.size() || &b == &home) continue;
        const sim::BuildingDef& d = defs[b.def];
        if (!d.production.active()) continue;
        if (wantGood >= 0 && d.production.outputGood != wantGood) continue;
        const i32 av = b.outStock - b.outReserved;
        if (av <= 0) continue;
        if (forHub && city.stock[static_cast<usize>(d.production.outputGood)] >= cap) continue;
        if (sim::footprintDistance(home.origin, hd.footprint, b.origin, d.footprint) > radius) continue;
        if (!sim::hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, d.footprint)) continue;
        if (forHub && b.outStock < d.buffer && oracleHasReachableConsumer(w, defs, s, b, d)) continue;
        if (av > bestAvail) {
            bestAvail = av;
            best = static_cast<sim::BuildingHandle>(i);
        }
    }
    return best;
}
sim::BuildingHandle oraclePickHub(const sim::World& w, sim::BuildingDefs defs, const sim::ProduceScratch& s, const sim::Building& home,
                                  const sim::BuildingDef& hd) {
    sim::BuildingHandle best = 0;
    i32 bestDist = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& h = w.buildings[i];
        if (!h.alive || h.island != home.island || h.owner != home.owner || h.def >= defs.size() || !defs[h.def].hub) continue;
        if (i >= s.roads.hubActive.size() || !s.roads.hubActive[i]) continue;
        const i32 dist = sim::footprintDistance(home.origin, hd.footprint, h.origin, defs[h.def].footprint);
        if (dist > defs[h.def].radius) continue;
        if (best == 0 || dist < bestDist) {
            best = static_cast<sim::BuildingHandle>(i);
            bestDist = dist;
        }
    }
    return best;
}

// Zufallswelt fuer den Index: 96x64 Gras (Insel 1 links, 2 rechts), je Insel ein Kontor mit Strassenachse, Markthaeuser
// an der Achse (aktiv) und abseits (inaktiv), ~N Betriebe (2x2) und Felder verstreut, ein Teil davon Partei 2.
sim::World indexWorld(sim::BuildingDefs defs, Rng& rng, int wanted) {
    sim::World w = makeFlatWorld(96, 64);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 2}, 1, 1));
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {50, 2}, 2, 1));
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {2, 40}, 1, 2)); // Partei 2 auf Insel 1
    for (i32 x = 2; x < 46; ++x) placeRoad(w, defs, {x, 5});
    for (i32 x = 50; x < 94; ++x) placeRoad(w, defs, {x, 5});
    for (i32 y = 6; y < 60; y += 9) placeRoad(w, defs, {20, y});
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {30, 6}, 1, 1));  // an der Achse: aktiv
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {70, 6}, 2, 1));
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {40, 30}, 1, 1)); // ohne Strasse: inaktiv
    REQUIRE(sim::placeBuilding(w, defs, kMarkthaus, {6, 44}, 1, 2));  // Partei 2, ohne Strasse zum eigenen Kontor? (Kontor 2/40 grenzt nicht an)
    const u16 kinds[] = {kFarm, kWoodcutter, kMill, kBakery, kDistillery, kTobaccoFarm, kSugarFarm, kField, kHouse};
    int placed = 0;
    for (int tries = 0; tries < wanted * 40 && placed < wanted; ++tries) {
        const u16 def = kinds[static_cast<usize>(rng.range(0, 9))];
        const IVec2 fp = defs[def].footprint;
        const IVec2 o{rng.range(0, 96 - fp.x), rng.range(0, 64 - fp.y)};
        bool free = true;
        for (i32 dy = 0; dy < fp.y && free; ++dy)
            for (i32 dx = 0; dx < fp.x && free; ++dx)
                if (w.buildingAt(o.x + dx, o.y + dy)) free = false;
        if (!free) continue;
        const u8 island = w.at(o.x, o.y).island;
        const u8 owner = static_cast<u8>(rng.range(0, 5) == 0 ? 2 : 1);
        if (!sim::placeBuilding(w, defs, def, o, island, owner)) continue;
        ++placed;
    }
    REQUIRE(placed == wanted);
    return w;
}
} // namespace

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
    CHECK(defs.nav().maxNodes == 120000);
    CHECK(defs.nav().waterSearchRadius == 48);
    sim::resetSimStats();
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), kDemoScenario, true, 30 * sim::kTicksPerMinute, 0);
    CHECK(hex16(r.hashEnd) == "f8302b6a78946b38"); // Markthaeuser/Logistik (Devlog 044); Warenverteilung (Devlog 043): b9a54ad89716d61d; Nahrung/Bedarf nach Anno 1602 (Devlog 042): ba250e292b67e995; KI-Felder (Devlog 041): ace191ebcb6b1efd; Puffer-Deckel (Devlog 040): 393f62b2ef1ae9f2; KI-Anschluss/Bruecken (Devlog 039): 0b15989fcec9f0df; KI-Produktionsketten (Devlog 037): d46d4363444f21c5; KI-Markthaeuser: f53c7f5f2484c130; Arbeitsradius: 8c9e4b56a5662e4f; KI-Bautakt: 7c959a3dfb186abc; Fluesse+Bruecken: a842243a1ecb0c9a; M21: 666513704a7ecbb1; ohne Doerfer f751f902c8d74420; Rodung: 7c568185111f2488, M19: 1d31b5dadfe6c00f, M14: 36801cf12a4f7d9b
    CHECK(sim::simStats().navSearches > 0);
    CHECK(sim::simStats().navMaxNodes < static_cast<u64>(defs.nav().maxNodes) / 10); // 1 506 gemessen
}

// --- 18.8 Save v6: Migrationsnaht, Kartenname, Kartenwahl ----------------------------------------------------------

namespace {
const std::string kV5Fixture = std::string(ANNO_SOURCE_DIR) + "/tests/fixtures/v5_demo.sav";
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
    // Bereich: 4 und 10 werden abgelehnt
    nlohmann::json v4 = doc, v8 = doc;
    v4["version"] = 4;
    v8["version"] = 10; // seit M21 ist 9 die aktuelle Version
    CHECK(data::worldFromJson(v4, saveDefs, untouched, meta) == data::LoadError::Version);
    CHECK(data::worldFromJson(v8, saveDefs, untouched, meta) == data::LoadError::Version);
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
    CHECK(hex16(sim::worldHash(w)) == "b622504fd2fe4abf"); // M19: 64f3b5ae8e27c0c2; M20: 119263820b6f1f7a; M21 (trade/wait im Hash): 5bc7256dd0112d58 ; Devlog 044: zweiter Markthaus-Karren beim Laden ergaenzt
    // und er laeuft weiter wie ein frischer Stand
    const sim::SimDefs sd = defs.simDefs();
    for (int t = 0; t < 100; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.tick == 1900);

    // Erneut speichern schreibt die aktuelle Version mit dem uebernommenen Namen "unbekannt" — nichts wird geraten
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_m18_resave.sav";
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
    CHECK(defs.mapgen().name == "Kleine See");
    data::Defs::MapInfo info;
    REQUIRE(data::Defs::peekMap(kIslands512, info));
    CHECK(info.name == "Neuland");
    CHECK(info.size == IVec2{512, 512});
    CHECK(info.islands == 6);
    REQUIRE(data::Defs::peekMap(kDefsDir + "/islands.json", info));
    CHECK(info.name == "Kleine See");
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
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_m18_glued.sav";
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

TEST_CASE("m19: tile bleibt 8 byte, roadOwner liegt im padding; hash-pass sieht nur roadOwner") {
    static_assert(sizeof(sim::Tile) == 8);
    static_assert(offsetof(sim::Tile, roadOwner) == 2);
    static_assert(offsetof(sim::Tile, building) == 4);

    sim::World w = makeFlatWorld(8, 8);
    const u64 h0 = sim::worldHash(w);
    const u64 t0 = sim::terrainHash(w);
    // Das Reservebyte ist weder gehasht noch gespeichert — ein Gegentest, dass der Pass wirklich nur roadOwner liest
    w.at(3, 3).reserved0 = 7;
    CHECK(sim::worldHash(w) == h0);
    w.at(3, 3).reserved0 = 0;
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
    const std::string kV6Fixture = std::string(ANNO_SOURCE_DIR) + "/tests/fixtures/v6_demo.sav";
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
    CHECK(hex16(sim::worldHash(w)) == "b622504fd2fe4abf"); // M19: 64f3b5ae8e27c0c2; M20: 119263820b6f1f7a; M21 (trade/wait im Hash): 5bc7256dd0112d58 ; Devlog 044: zweiter Markthaus-Karren beim Laden ergaenzt

    // Laeuft weiter und speichert als aktuelle Version rund
    const sim::SimDefs sd = defs.simDefs();
    for (int t = 0; t < 100; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.tick == 1900);
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_m19_resave.sav";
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

// --- M23.2: Rasterizer-Thread (gfx/raster_worker.*) — SDL-frei, mit einem Fake-Rasterizer ---------------------------
namespace {
// Deterministische Bitmap aus (Datei, Scale): Breite = Dateinamenlaenge, Hoehe = round(scale*4), Pixel aus einem Hash
// der Position. Protokolliert die Reihenfolge der Aufrufe (fuer "dringend vor Hintergrund").
struct FakeRasterizer final : gfx::ISvgRasterizer {
    std::vector<std::string>* order = nullptr;
    std::mutex mx;
    std::chrono::microseconds delay{0};
    bool rasterize(const std::string& file, f32 scale, gfx::Bitmap& out) override {
        if (file == "kaputt") return false;
        if (delay.count() > 0) std::this_thread::sleep_for(delay);
        {
            std::lock_guard<std::mutex> lk(mx);
            if (order) order->push_back(file);
        }
        out.width = static_cast<u32>(file.size());
        out.height = static_cast<u32>(std::lround(scale * 4.f));
        out.pixels.resize(static_cast<usize>(out.width) * out.height * 4);
        for (usize i = 0; i < out.pixels.size(); ++i) out.pixels[i] = static_cast<u8>((i * 31u + file.size() * 7u) & 0xFF);
        return true;
    }
};

// Fabrik fuer den Pool: jeder Thread bekommt seine eigene Instanz, alle protokollieren aber in dasselbe
// `order` (FakeRasterizer sperrt das selbst) — sonst saehe man mit N Threads nur einen Bruchteil.
std::function<std::unique_ptr<gfx::ISvgRasterizer>()> makeFake(std::vector<std::string>* order,
                                                              std::chrono::microseconds delay = {}) {
    return [order, delay] {
        auto f = std::make_unique<FakeRasterizer>();
        f->order = order;
        f->delay = delay;
        return std::unique_ptr<gfx::ISvgRasterizer>(std::move(f));
    };
}

gfx::RasterJob job(u16 id, u32 key, const char* file, bool urgent = false, std::string cache = {}) {
    return gfx::RasterJob{id, key, static_cast<f32>(key) / 256.f, file, std::move(cache), urgent};
}
} // namespace

// --- M23.1: Tiefensortierung des SpriteBatch (gfx/sprite_sort.h, Devlog 049) ---------------------------------------

TEST_CASE("m23: depthKey ist ordnungstreu ueber alle tiefenbaender") {
    // Die echten Tiefen des Spiels, vom Wasser bis zum HUD-Tooltip — plus die Raender des Zahlenraums.
    constexpr f32 kHud = 2e6f; // ui::kHudDepth (hud.h nicht einziehen: die Zahl ist die Vereinbarung)
    std::vector<f32> depths = {gfx::kWaterDepth, gfx::kGroundDepth, gfx::kFoamDepth, gfx::kRoadDepth,
                               gfx::overlayDepth({5, 5}), gfx::tileDepth({5, 5}), gfx::footprintStripDepth({5, 5}, {2, 2}, 0),
                               gfx::footprintStripDepth({5, 5}, {2, 2}, 1), gfx::overlayAnchorDepth({5, 5}, {2, 2}),
                               gfx::entityDepth({5.5f, 5.5f}), gfx::entityDepth({5.9f, 5.1f}), gfx::entityDepth({5.9f, 5.1f}) + 0.001f,
                               gfx::kGhostDepth - 2.f, gfx::kGhostDepth - 1.f, gfx::kGhostDepth, 1e6f,
                               -1.f, -0.f, 0.f, 1.f, 3.4e38f, -3.4e38f, 0.25f, -0.25f};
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
            else if (r == 1) d = gfx::entityDepth({static_cast<f32>(rng.next() % 160), static_cast<f32>(rng.next() % 160) + 0.37f});
            else d = (rng.next() % 2) ? gfx::kGroundDepth : gfx::kWaterDepth;                 // Bodenbaender: Massen-Gleichstand
            in.push_back({gfx::depthKey(d), i});
        }
        run(in);
    }
    // Alle gleich: Identitaet
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 1000; ++i) in.push_back({gfx::depthKey(gfx::kGroundDepth), i}); run(in); }
    // Nur ein Byte variiert: drei der vier Passes werden uebersprungen, das Ergebnis muss trotzdem stimmen
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 3000; ++i) in.push_back({0xAABBCC00u | (rng.next() & 0xFFu), i}); run(in); }
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 3000; ++i) in.push_back({0x00CC00AAu | ((rng.next() & 0xFFu) << 16), i}); run(in); }
    // Voll zufaellige Schluessel, alle vier Passes aktiv
    { std::vector<gfx::SortItem> in; for (u32 i = 0; i < 20000; ++i) in.push_back({rng.next(), i}); run(in); }
}

TEST_CASE("m23: raster-worker — inline-modus liefert das ergebnis sofort, bitmap ist bestimmt") {
    gfx::RasterWorker w;
    w.init(makeFake(nullptr), /*threads*/ 0);
    CHECK_FALSE(w.threaded());
    w.submit(job(3, 256, "haus"));
    std::vector<gfx::RasterResult> out;
    w.drain(out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].id == 3);
    CHECK(out[0].key == 256);
    CHECK(out[0].ok);
    CHECK_FALSE(out[0].fromCache);
    CHECK(out[0].bmp.width == 4);
    CHECK(out[0].bmp.height == 4);
    CHECK(out[0].bmp.pixels.size() == 64);
    const gfx::RasterWorker::Stats st = w.stats();
    CHECK(st.done == 1);
    CHECK_FALSE(st.threaded);
    // ein zweites drain liefert nichts Neues
    w.drain(out);
    CHECK(out.size() == 1);
}

TEST_CASE("m23: raster-worker — jede threadzahl liefert jeden job genau einmal und bitgleich zum inline-lauf") {
    // Der A/B-Test gegen den Inline-Pfad, ueber die Poolgroesse parametrisiert (THREADING.md R10: "mit
    // variierender Threadzahl"). Er war schon vor dem Pool reihenfolgefrei gebaut — er sortiert nach id —
    // und traegt deshalb unveraendert: mit N Threads aendert sich die Ankunftsreihenfolge, nicht die Menge.
    const char* files[] = {"a", "bb", "ccc", "dddd", "eeeee", "ffffff", "ggggggg"};
    std::vector<gfx::RasterResult> inlineOut, threadOut;
    {
        gfx::RasterWorker w;
        w.init(makeFake(nullptr), 0);
        for (u16 i = 0; i < 7; ++i) w.submit(job(i, 128u + 64u * i, files[i]));
        w.drain(inlineOut);
    }
    for (const int threads : {1, 2, 4, 7}) {
        for (int rep = 0; rep < 3; ++rep) { // mehrfach: ein Race kann zweimal gleich ausgehen (THREADING.md §9)
            CAPTURE(threads);
            CAPTURE(rep);
            gfx::RasterWorker w;
            w.init(makeFake(nullptr), threads);
            w.start();
            CHECK(w.threaded());
            CHECK(w.stats().threads == static_cast<u32>(threads));
            for (u16 i = 0; i < 7; ++i) w.submit(job(i, 128u + 64u * i, files[i]));
            w.waitIdle();
            threadOut.clear();
            w.drain(threadOut);
            REQUIRE(threadOut.size() == inlineOut.size());
            std::sort(threadOut.begin(), threadOut.end(), [](const gfx::RasterResult& x, const gfx::RasterResult& y) { return x.id < y.id; });
            for (usize i = 0; i < inlineOut.size(); ++i) {
                CHECK(threadOut[i].id == inlineOut[i].id);
                CHECK(threadOut[i].key == inlineOut[i].key);
                CHECK(threadOut[i].ok);
                CHECK(threadOut[i].bmp.width == inlineOut[i].bmp.width);
                CHECK(threadOut[i].bmp.height == inlineOut[i].bmp.height);
                CHECK(threadOut[i].bmp.pixels == inlineOut[i].bmp.pixels);
            }
            // Entnahme-Nummern sind eindeutig und luecklos — genau ein Konsument je Job, keiner doppelt.
            std::vector<u32> seqs;
            for (const gfx::RasterResult& r : threadOut) seqs.push_back(r.seq);
            std::sort(seqs.begin(), seqs.end());
            for (u32 i = 0; i < seqs.size(); ++i) CHECK(seqs[i] == i);
            const gfx::RasterWorker::Stats st = w.stats();
            CHECK(st.done == 7);
            CHECK(st.queuedUrgent == 0);
            CHECK(st.queuedBackground == 0);
            w.stop();
            CHECK_FALSE(w.threaded());
        }
    }
}

TEST_CASE("m23: raster-worker — dringende jobs laufen vor dem hintergrund, hintergrund bleibt fifo") {
    // Geprueft wird die *Entnahme*, nicht die Fertigstellung: mit mehreren Threads ist die Reihenfolge, in
    // der Jobs fertig werden, ein Rennen — die Reihenfolge, in der sie aus den Queues gezogen werden, ist
    // dagegen eine Zusage. RasterResult::seq haelt sie fest (vergeben unter dem Mutex in next()).
    for (const int threads : {1, 4}) {
        CAPTURE(threads);
        gfx::RasterWorker w;
        w.init(makeFake(nullptr), threads);
        // Vor start() einreihen: so steht die Warteschlange komplett, bevor der erste Job gezogen wird.
        for (u16 i = 0; i < 5; ++i) w.submit(job(i, 256, ("hg" + std::to_string(i)).c_str(), false));
        w.submit(job(10, 256, "dringend0", true));
        w.submit(job(11, 256, "dringend1", true));
        const gfx::RasterWorker::Stats before = w.stats();
        CHECK(before.queuedBackground == 5);
        CHECK(before.queuedUrgent == 2);
        w.start();
        w.waitIdle();
        std::vector<gfx::RasterResult> out;
        w.drain(out);
        REQUIRE(out.size() == 7);
        std::sort(out.begin(), out.end(), [](const gfx::RasterResult& x, const gfx::RasterResult& y) { return x.seq < y.seq; });
        // Beide dringenden Jobs zuerst, in Einreihungsreihenfolge
        CHECK(out[0].id == 10);
        CHECK(out[1].id == 11);
        // danach der Hintergrund, FIFO
        for (u16 i = 0; i < 5; ++i) CHECK(out[static_cast<usize>(2 + i)].id == i);
        w.stop();
    }
}

TEST_CASE("m23: raster-worker — disk-cache: zweiter lauf liest die bitmap statt zu rastern") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(ANNO_SOURCE_DIR) / "build" / "test_m23_cache";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const std::string cache = (dir / "sprite.bin").string();

    std::vector<std::string> order;
    gfx::RasterResult first, second;
    {
        gfx::RasterWorker w;
        w.init(makeFake(&order), 0);
        w.submit(job(1, 320, "muehle", true, cache));
        std::vector<gfx::RasterResult> out;
        w.drain(out);
        REQUIRE(out.size() == 1);
        first = std::move(out[0]);
    }
    CHECK(first.ok);
    CHECK_FALSE(first.fromCache);
    CHECK(fs::exists(cache));
    {
        gfx::RasterWorker w;
        w.init(makeFake(&order), 2);
        w.start();
        w.submit(job(1, 320, "muehle", true, cache));
        w.waitIdle();
        std::vector<gfx::RasterResult> out;
        w.drain(out);
        REQUIRE(out.size() == 1);
        second = std::move(out[0]);
    }
    CHECK(second.ok);
    CHECK(second.fromCache);
    CHECK(order.size() == 1); // nur der erste Lauf hat gerastert
    CHECK(second.bmp.width == first.bmp.width);
    CHECK(second.bmp.height == first.bmp.height);
    CHECK(second.bmp.pixels == first.bmp.pixels);
    // Direktzugriff auf den Cache: kaputte Datei wird abgelehnt
    {
        std::ofstream f(cache, std::ios::binary | std::ios::trunc);
        f << "kein header";
    }
    gfx::Bitmap bmp;
    CHECK_FALSE(gfx::loadCachedBitmap(cache, bmp));
    fs::remove_all(dir, ec);
}

TEST_CASE("m23: raster-worker — fehlschlag kommt als ergebnis zurueck, stop mit offenen jobs haengt nicht") {
    gfx::RasterWorker w;
    // jeder Job dauert spuerbar, damit stop() wirklich mitten in der Warteschlange zuschlaegt
    w.init(makeFake(nullptr, std::chrono::microseconds(2000)), 4);
    w.start();
    w.submit(job(0, 256, "kaputt", true));
    w.waitIdle();
    std::vector<gfx::RasterResult> out;
    w.drain(out);
    REQUIRE(out.size() == 1);
    CHECK_FALSE(out[0].ok);
    CHECK(out[0].id == 0);
    // 200 Jobs einreihen und sofort stoppen: stop() wartet nur den laufenden Job ab und verwirft den Rest
    for (u16 i = 0; i < 200; ++i) w.submit(job(i, 256, "x", false));
    const auto t0 = std::chrono::steady_clock::now();
    w.stop();
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();
    CHECK(sec < 0.2); // 200 x 2 ms waeren 0,4 s — es darf nicht die ganze Warteschlange abgearbeitet werden
    const gfx::RasterWorker::Stats st = w.stats();
    CHECK(st.queuedBackground == 0);
    CHECK(st.queuedUrgent == 0);
    CHECK(st.done < 200);
}

TEST_CASE("m19: def-validierung — eine strasse mit gebaeude-eigenschaften wird auf die strassen-regel gezwungen") {
    // Kopie der echten Defs, road-Def mit Extras — geladen ueber denselben Pfad wie das Spiel
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(ANNO_SOURCE_DIR) / "build" / "test_m19_defs";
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
    const fs::path dir = fs::path(ANNO_SOURCE_DIR) / "build" / "test_inbuf_defs";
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
    CHECK_FALSE(a.expansion[0].sea);            // ... keine See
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
    REQUIRE(a.rules.size() == 17);
    CHECK(a.rules[0].where == sim::AiRule::Where::Home);       // Kette der Heimat
    CHECK(a.rules[2].belowGood == real.goodIndex("food"));       // weitere Fischer nur bei knapper Nahrung
    CHECK(a.rules[2].belowAmount == 60);
    CHECK(a.rules[5].needsInputOnIsland);                        // Muehle erst mit Getreide vor Ort
    CHECK(a.rules[9].expand);                                    // Markthaus: Erweiterungsregel (Phase 2c), Devlog 033
    CHECK(a.rules[9].minEconomy == 1);                           // ... und zwar fuer jede Stufe, auch die leichte
    CHECK(a.rules[9].where == sim::AiRule::Where::Any);          // Heimat und Kolonie
    CHECK(a.rules[9].atMost == 0);                               // kein Deckel: die Insel begrenzt ueber minGain
    CHECK(a.rules[9].minGain == 40);
    CHECK(a.rules[11].where == sim::AiRule::Where::Colony);      // Tabak nur auf der Kolonie
    CHECK(a.rules[11].def == real.buildingIndex("farm_tobacco"));

    // Kopie mit Stufenbloecken, Presets und Regel-Bedingungen — geladen ueber denselben Pfad wie das Spiel
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(ANNO_SOURCE_DIR) / "build" / "test_m20_defs";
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
    j["build"] = nlohmann::json::array({{{"id", "fisher"}, {"atLeast", 2}, {"belowStock", {{"food", 40}}}},
                                        {{"id", "mill"}, {"atLeast", 1}, {"needsInputOnIsland", true}, {"minEconomy", 2}},
                                        {{"id", "farm_tobacco"}, {"atLeast", 1}, {"where", "colony"}},
                                        {{"id", "house"}, {"atLeast", 1}, {"where", "home"}},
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
    CHECK(b.rules[0].belowGood == defs.goodIndex("food"));
    CHECK(b.rules[0].belowAmount == 40);
    CHECK(b.rules[1].needsInputOnIsland);
    CHECK(b.rules[1].minEconomy == 2);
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
    CHECK(w.city(3, 1).stock[wood] == 100);
    CHECK(w.city(1, 2).stock[wood] == 100);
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
    CHECK(sizeof(sim::Building) == 72); // 68 + builtTick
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
    const std::string kV7Fixture = std::string(ANNO_SOURCE_DIR) + "/tests/fixtures/v7_demo.sav";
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
    CHECK(hex16(sim::worldHash(w)) == "db65fd26553ab7c4"); // M20: eb7b159ee2354d42; M21 (trade/wait im Hash): 650762434a34fe20 ; Devlog 044: zweiter Markthaus-Karren
    const sim::SimDefs sd = defs.simDefs();
    for (int t = 0; t < 100; ++t) sim::step(w, sd, sim::kNoCommands);
    CHECK(w.tick == 1900);
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_m20_resave.sav";
    REQUIRE(data::saveGame(path, w, defs.saveDefs(), meta));
    CHECK(data::saveInfo(path).version == data::kSaveVersion);
    sim::World w2;
    data::SaveMeta m2;
    REQUIRE(data::loadGame(path, defs.saveDefs(), w2, m2) == data::LoadError::None);
    CHECK_FALSE(m2.migrated);
    CHECK(sim::worldHash(w2) == sim::worldHash(w));
    std::remove(path.c_str());
}

// --- 20.3: Verhalten -------------------------------------------------------------------------------------------

namespace {
// KI-Def fuer die Verhaltenstests: alle drei Stufen gleich, Abriss/Ressourcenpruefung schaltbar.
sim::AiDef makeBehaviourAi(bool demolish, bool resourceCheck, u8 spotSamples) {
    sim::AiDef a = makeTestAi();
    for (sim::AiEconomyDef& e : a.economy) {
        e.demolish = demolish;
        e.demolishAfterTicks = 50;
        e.demolishCooldown = 500;
        e.resourceCheck = resourceCheck;
        e.spotSamples = spotSamples;
    }
    return a;
}
} // namespace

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

TEST_CASE("m20: see-automat — die ki gruendet eine kolonie, setzt die route und erreicht buerger (160er-karte, 90 min)") {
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
    const auto tobacco = static_cast<usize>(defs.goodIndex("tobacco")), alcohol = static_cast<usize>(defs.goodIndex("alcohol"));
    u64 colonyTick = 0, routeTick = 0, citizenTick = 0;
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
        if (!citizenTick)
            for (usize i = 1; i < w.buildings.size(); ++i)
                if (w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].tier >= 2 && w.buildings[i].residents > 0) { citizenTick = w.tick; break; }
    }
    // Reihenfolge der Phasen: Idle -> Loading -> Sailing -> Founding -> Unloading -> Colonizing -> Trading
    using P = sim::AiSeaPhase;
    const std::vector<P> expected{P::Idle, P::Loading, P::Sailing, P::Founding, P::Unloading, P::Colonizing, P::Trading};
    CHECK(seen == expected);
    CHECK(colonyTick > 0);
    CHECK(routeTick > colonyTick);
    CHECK(citizenTick > routeTick); // die Abnahme aus PLAN.md M20: eine KI erreicht Buerger und haelt sie ueber See versorgt
    CHECK(w.aiState(2).sea.island == 2); // Suedgold: die einzige Insel mit Tabak/Zucker
    CHECK(w.ships[1].owner == 2);
    CHECK(w.ships[1].route.stops[0].island == 2);
    CHECK(w.ships[1].route.stops[1].island == 3);
    // Nicht der Lagerbestand am Stichtag — der ist gerade dann leer, wenn die Buerger gut versorgt sind und ihn
    // wegkonsumieren (seit dem Lager-Rueckfall aus Devlog 033 laufen die Karren zuverlaessiger). Gefragt ist, ob
    // die Route die Buerger *haelt*: am Ende steht mindestens ein bewohntes Buergerhaus auf der Heimatinsel.
    int citizenHousesEnd = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (b.alive && b.owner == 2 && b.island == 3 && b.tier >= 2 && b.residents > 0) ++citizenHousesEnd;
    }
    CHECK(citizenHousesEnd > 0);
    CHECK(sim::homeIslandOf(w, 2) == 3); // die Kolonie (kleinere ID) ist nicht zur Heimat geworden
    CHECK(sim::simStats().ai[1].seaCommands >= 6);
    // Der Mensch hat sein Kontor B auf derselben Insel gegruendet (Demo-Zeitleiste) — zwei Parteien teilen sich Suedgold
    CHECK(w.city(2, 1).kontor != 0);
    // Kolonie: Tabak-/Zuckerfarm und Brennerei der KI, aber keine Haeuser (where: colony)
    int farms = 0, houses = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.owner != 2 || b.island != 2) continue;
        const std::string& id = defs.buildings()[b.def].id;
        if (id == "farm_tobacco" || id == "farm_sugar" || id == "distillery") ++farms;
        if (id == "house") ++houses;
    }
    CHECK(farms >= 2);
    CHECK(houses == 0);
}

TEST_CASE("m20: see-automat — gesperrte inseln werden nicht angefahren, failed faellt nach dem timeout zurueck, leicht bleibt zu hause") {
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
        for (u64 t = 0; t < 60 * sim::kTicksPerMinute; ++t) sim::step(w, sd, sim::kNoCommands);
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
    // (c) Leichte KI (expansion 1): geht nie zur See
    {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        sim::MatchSetup m = sim::defaultMatch(sd, true);
        m.opponents[0].profile = {1, 1, 1};
        REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
        sim::resetSimStats();
        for (u64 t = 0; t < 60 * sim::kTicksPerMinute; ++t) sim::step(w, sd, sim::kNoCommands);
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
    struct Result { i32 buildings = 0; i32 buildings20 = 0; i32 houses20 = 0; i32 citizenHouses = 0; u64 hash = 0; };
    auto count = [&](const sim::World& w, i32& buildings, i32* houses = nullptr, i32* citizens = nullptr) {
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (!b.alive || b.owner != 2) continue;
            ++buildings;
            if (houses && b.def < sd.buildings.size() && sd.buildings[b.def].residence) ++*houses;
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
            if (w.tick == 20 * sim::kTicksPerMinute) count(w, r.buildings20, &r.houses20);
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
    CHECK(easy.houses20 < normal.houses20);
    CHECK(easy.houses20 < hard.houses20);
    CHECK(easy.citizenHouses == 0);   // ohne See kein Alkohol/Tabak, also keine Buerger
    CHECK(normal.citizenHouses > 0);
    CHECK(hard.citizenHouses > 0);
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
    CHECK(own.find("Gehört") == std::string::npos);
    CHECK(own.find("Rechtsklick: fahren") != std::string::npos);
    // Schiff 2 (KI, schwer): Besitzer mit Voreinstellung, keine Befehle
    const std::string foreign = joined(ui::shipInfoLines(defs, snap, 2));
    CHECK(foreign.find("Gehört Gegner (Partei 2, Schwer)") != std::string::npos);
    CHECK(foreign.find("Fremdes Schiff: keine Befehle") != std::string::npos);
    CHECK(foreign.find("Rechtsklick") == std::string::npos);
    // KI-Kontor: dieselbe Zeile; frei eingestellte Achsen als W/E/K
    const sim::BuildingHandle k2 = w.city(3, 2).kontor;
    REQUIRE(k2 != 0);
    const std::string kontorText = joined(ui::buildingInfoLines(defs, snap, w.buildings[k2], k2));
    CHECK(kontorText.find("Gehört Gegner (Partei 2, Schwer)") != std::string::npos);
    w.aiState(2).profile = {3, 1, 2};
    sim::publish(w, sd, 1, scratch, snap);
    const std::string custom = joined(ui::buildingInfoLines(defs, snap, w.buildings[k2], k2));
    CHECK(custom.find("Gehört Gegner (Partei 2, W3/E1/K2)") != std::string::npos);
    // Aus Sicht der KI (viewPlayer 2) ist ihr Schiff eigen und das des Menschen fremd
    sim::publish(w, sd, 2, scratch, snap);
    CHECK(joined(ui::shipInfoLines(defs, snap, 2)).find("Gehört") == std::string::npos);
    CHECK(joined(ui::shipInfoLines(defs, snap, 1)).find("Gehört Partei 1") != std::string::npos);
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

// ---------------------------------------------------------------------------------------------------------------------
// Rodung (Devlog 027): Wald -> Gras per Command ClearForest im eigenen Baugebiet; Bauen auf Wald rodet den Footprint.
// ---------------------------------------------------------------------------------------------------------------------

namespace {
// Zwei Parteien, zwei Inseln (A: x 0..19, B: x 20..39): Kontor P1 {1,1} deckt A bis x/y 15, Kontor P2 {30,1} deckt B.
sim::World makeRodenWorld(sim::BuildingDefs defs) {
    sim::World w = makeFlatWorld(40, 20);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {30, 1}, 2, 2) != 0);
    return w;
}
} // namespace

TEST_CASE("roden: canClearForest nur auf wald im eigenen baugebiet; command setzt gras, aendert die hashes, holzfaeller verliert wald") {
    const auto defs = makeTestDefs();
    sim::World w = makeRodenWorld(defs);
    w.at(5, 8).terrain = sim::Terrain::Forest;  // eigenes Gebiet (Abstand 5 zum Kontor)
    w.at(18, 8).terrain = sim::Terrain::Forest; // Insel A, aber Abstand 15 > Radius 12: kein Hub
    w.at(32, 8).terrain = sim::Terrain::Forest; // Gebiet von P2
    CHECK(sim::canClearForest(w, defs, {5, 8}, kP1) == sim::PlaceError::None);
    CHECK(sim::canClearForest(w, defs, {5, 9}, kP1) == sim::PlaceError::BadTerrain);      // Gras
    CHECK(sim::canClearForest(w, defs, {18, 8}, kP1) == sim::PlaceError::OutOfReach);
    CHECK(sim::canClearForest(w, defs, {32, 8}, kP1) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canClearForest(w, defs, {32, 8}, 2) == sim::PlaceError::None);
    CHECK(sim::canClearForest(w, defs, {5, 8}, 2) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canClearForest(w, defs, {-1, 0}, kP1) == sim::PlaceError::OutOfBounds);
    CHECK(sim::canClearForest(w, defs, {1, 1}, kP1) == sim::PlaceError::BadTerrain);      // Kontor steht auf Gras
    // Ueberladung mit hubActive (Ghost/KI) liefert dasselbe
    {
        sim::Snapshot snap;
        sim::RoadScratch scratch;
        sim::publish(w, sim::SimDefs{defs, nullptr}, kP1, scratch, snap);
        CHECK(sim::canClearForest(w, defs, {5, 8}, kP1, snap.hubActive) == sim::PlaceError::None);
        CHECK(sim::canClearForest(w, defs, {18, 8}, kP1, snap.hubActive) == sim::PlaceError::OutOfReach);
        CHECK(sim::canClearForest(w, defs, {32, 8}, kP1, snap.hubActive) == sim::PlaceError::ForeignTerritory);
    }
    // Holzfaeller {4,4} (Radius 3) lebt von genau diesem Tile (tiles = 1)
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    run(w, defs, 1);
    CHECK(w.buildings[wc].efficiency == 100);
    CHECK(w.buildings[wc].status == sim::WorkStatus::Working);

    const u64 th = sim::terrainHash(w), wh = sim::worldHash(w);
    const sim::Command cmds[3] = {sim::ClearForest{{5, 8}}, sim::ClearForest{{18, 8}}, sim::ClearForest{{5, 9}}};
    sim::step(w, defs, cmds); // Partei 1
    CHECK(w.at(5, 8).terrain == sim::Terrain::Grass);
    CHECK(w.at(18, 8).terrain == sim::Terrain::Forest); // abgelehnt: kein Hub
    CHECK(w.at(5, 9).terrain == sim::Terrain::Grass);   // war schon Gras, abgelehnt ohne Wirkung
    CHECK(sim::terrainHash(w) != th);
    CHECK(sim::worldHash(w) != wh);
    CHECK(w.buildings[wc].efficiency == 0);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoResource);
    // Fremder Absender: P1 rodet nicht im Gebiet von P2, P2 selbst schon; Rodung kostet nichts
    const i64 m1 = w.player(1).money, m2 = w.player(2).money;
    const sim::PlayerCommand pcs[2] = {sim::PlayerCommand{1, sim::ClearForest{{32, 8}}}, sim::PlayerCommand{2, sim::ClearForest{{5, 8}}}};
    sim::step(w, defs, pcs);
    CHECK(w.at(32, 8).terrain == sim::Terrain::Forest);
    const sim::PlayerCommand own[1] = {sim::PlayerCommand{2, sim::ClearForest{{32, 8}}}};
    sim::step(w, defs, own);
    CHECK(w.at(32, 8).terrain == sim::Terrain::Grass);
    CHECK(w.player(1).money == m1);
    CHECK(w.player(2).money == m2);
    // Gepflanzt werden kann dort wieder — Rodung und Pflanzen sind Umkehrungen
    CHECK(sim::canPlantForest(w, defs, {5, 8}, kP1) == sim::PlaceError::None);
}

TEST_CASE("roden: bauen auf wald — haus, strasse und feld roden ihren footprint; berg und fremder wald bleiben gesperrt") {
    const auto defs = makeTestDefs();
    sim::World w = makeRodenWorld(defs);
    for (i32 y = 6; y <= 7; ++y)
        for (i32 x = 6; x <= 7; ++x) w.at(x, y).terrain = sim::Terrain::Forest; // Haus 2x2
    w.at(10, 6).terrain = sim::Terrain::Forest;     // Strasse
    w.at(12, 6).terrain = sim::Terrain::Mountain;   // Berg
    w.at(33, 6).terrain = sim::Terrain::Forest;     // Gebiet von P2
    CHECK(sim::canPlace(w, defs, kHouse, {6, 6}, kP1) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kRoad, {10, 6}, kP1) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kHouse, {12, 6}, kP1) == sim::PlaceError::BadTerrain);
    CHECK(sim::canPlace(w, defs, kHouse, {33, 6}, kP1) == sim::PlaceError::ForeignTerritory);
    CHECK(sim::canPlace(w, defs, kHouse, {33, 6}, 2) == sim::PlaceError::None);
    CHECK(sim::canPlace(w, defs, kPier, {6, 6}, kP1, true) == sim::PlaceError::BadTerrain); // reine Wasser-Def rodet nicht

    const u64 th = sim::terrainHash(w);
    const sim::Command cmds[2] = {sim::PlaceBuilding{kHouse, {6, 6}}, sim::PlaceBuilding{kRoad, {10, 6}}};
    sim::step(w, defs, cmds);
    REQUIRE(w.buildingAt(6, 6) != nullptr);
    for (i32 y = 6; y <= 7; ++y)
        for (i32 x = 6; x <= 7; ++x) CHECK(w.at(x, y).terrain == sim::Terrain::Grass);
    CHECK(w.at(10, 6).roadOwner == kP1);
    CHECK(w.at(10, 6).terrain == sim::Terrain::Grass);
    CHECK(w.at(12, 6).terrain == sim::Terrain::Mountain);
    CHECK(sim::terrainHash(w) != th);

    // Feld auf Wald im Radius des eigenen Hofs
    const sim::BuildingHandle farm = place1(w, defs, kFarm, {3, 10}, 1); // 3..4 x 10..11, Radius 3
    REQUIRE(farm != 0);
    w.at(6, 12).terrain = sim::Terrain::Forest;
    CHECK(sim::canPlace(w, defs, kField, {6, 12}, kP1) == sim::PlaceError::None);
    const sim::Command field[1] = {sim::PlaceBuilding{kField, {6, 12}}};
    sim::step(w, defs, field);
    REQUIRE(w.buildingAt(6, 12) != nullptr);
    CHECK(w.at(6, 12).terrain == sim::Terrain::Grass);

    // Holzfaeller auf Wald: der Footprint zaehlte nie zur Ressource — Effizienz haengt nur am Wald ringsum
    for (i32 y = 12; y <= 13; ++y)
        for (i32 x = 8; x <= 9; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    w.at(8, 15).terrain = sim::Terrain::Forest; // Abstand 2
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {8, 12}, 1);
    REQUIRE(wc != 0);
    CHECK(w.at(8, 12).terrain == sim::Terrain::Grass);
    CHECK(w.at(9, 13).terrain == sim::Terrain::Grass);
    CHECK(w.buildings[wc].efficiency == 100); // tiles = 1: {8,15}
}

TEST_CASE("roden: gerodetes terrain ueberlebt den save-round-trip (v8, terrain-rle, kein format-bump)") {
    std::vector<sim::BuildingDef> bdefs = makeTestDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World w = makeRodenWorld(bdefs);
    w.at(5, 8).terrain = w.at(6, 8).terrain = sim::Terrain::Forest;
    const sim::Command cmds[1] = {sim::ClearForest{{5, 8}}};
    sim::step(w, bdefs, cmds);
    REQUIRE(w.at(5, 8).terrain == sim::Terrain::Grass);
    REQUIRE(w.at(6, 8).terrain == sim::Terrain::Forest);
    const nlohmann::json doc = data::worldToJson(w, saveDefs, data::SaveMeta{});
    CHECK(doc["version"] == data::kSaveVersion);
    sim::World r;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(doc, saveDefs, r, metaOut) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(w));
    CHECK(sim::terrainHash(r) == sim::terrainHash(w));
    CHECK(r.at(5, 8).terrain == sim::Terrain::Grass);
    CHECK(r.at(6, 8).terrain == sim::Terrain::Forest);
}


TEST_CASE("roden: keepForest — im wald-durchgang nimmt die ki keinen platz, der den wald ihres holzfaellers rodet; ohne keepForest schon") {
    const auto defs = makeAiDefs(); // Kontor-Radius 3: Baugebiet der KI x 19..27, y 11..19
    const auto pop = makeTestPop();
    const IVec2 wcAt{19, 11}; // Holzfaeller der KI, Radius 3 -> Wald x 16..24, y 8..16 ist "sein" Wald
    auto world = [&] {
        sim::World w = makeAiWorld(defs, pop);
        // Die ganze KI-Haelfte der Insel ist Wald: der erste Suchdurchgang (ohne Rodung) scheitert immer
        for (i32 y = 0; y < w.size.y; ++y)
            for (i32 x = 12; x < 30; ++x)
                if (w.at(x, y).building == 0) w.at(x, y).terrain = sim::Terrain::Forest;
        REQUIRE(sim::placeBuilding(w, defs, kWoodcutter, wcAt, 1, 2) == 3);
        w.city(1, 2).stock[gWood] = 2000;
        w.player(2).money = 100000;
        return w;
    };
    auto run = [&](bool keep, int ticks) {
        sim::AiDef a = makeBehaviourAi(false, false, 1);
        for (sim::AiEconomyDef& e : a.economy) {
            e.keepForest = keep;
            // buildRange entfiel mit Devlog 033 — das Fenster ist der Kontorradius (makeSmallRadiusDefs: 3).
        }
        sim::SimDefs sd{defs, &pop};
        sd.ai = &a;
        sim::World w = world();
        sim::resetSimStats();
        for (int t = 0; t < ticks; ++t) sim::step(w, sd, sim::kNoCommands);
        return w;
    };
    auto isNew = [&](const sim::Building& b) { return b.alive && b.owner == 2 && b.def != kKontor && b.origin != wcAt; };
    auto built = [&](const sim::World& w) {
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) n += isNew(w.buildings[i]);
        return n;
    };
    auto inside = [&](const sim::World& w) { // neue Gebaeude, deren Footprint in den Radius des Holzfaellers ragt
        int n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (isNew(b) && sim::footprintDistance(b.origin, defs[b.def].footprint, wcAt, {2, 2}) <= 3) ++n;
        }
        return n;
    };
    {
        const sim::World w = run(true, 1500);
        CHECK(sim::simStats().ai[1].forestSpared > 0);
        CHECK(built(w) >= 1);      // gebaut wird trotzdem — ausserhalb des Holzfaeller-Radius
        CHECK(inside(w) == 0);
        CHECK(w.buildings[3].efficiency == 100); // sein Wald steht noch (Strassen roden hoechstens einzelne Tiles)
        CHECK(sim::worldHash(run(true, 1500)) == sim::worldHash(w)); // deterministisch
    }
    {
        const sim::World w = run(false, 1500);
        CHECK(sim::simStats().ai[1].forestSpared == 0);
        CHECK(built(w) >= 1);
        CHECK(inside(w) >= 1); // die leichte KI rodet sich den eigenen Wald zu
    }
}

TEST_CASE("roden: ai.json — keepForest je stufe (leicht rodet alles, normal und schwer schonen)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::AiDef& a = defs.ai();
    CHECK_FALSE(a.economy[0].keepForest);
    CHECK(a.economy[1].keepForest);
    CHECK(a.economy[2].keepForest);
    // buildRange ist mit Devlog 033 entfallen: die Baugebietsgroesse haengt an der Insel, nicht an der Stufe.
    // Was von der Bremse aus Devlog 027 bleibt, ist keepForest — leicht rodet, normal und schwer schonen.
}

TEST_CASE("roden: findBuildSpot meidet wald, solange es gras gibt — erst ohne, dann mit rodung; findRoadRoute ebenso") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 20);
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1) != 0); // Radius 12
    // Fenster x 5..14, y 5..14: links Wald (x 5..9), rechts Gras (x 10..14)
    for (i32 y = 5; y < 15; ++y)
        for (i32 x = 5; x < 10; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    sim::LayoutScratch ls;
    std::vector<IVec2> roads;
    IVec2 origin{};
    const IRect win{5, 5, 10, 10};
    // Start im Wald (Offset 0 = {5,5}): der erste Durchgang ueberspringt den Wald und landet im Gras
    REQUIRE(sim::findBuildSpot(w, defs, kHouse, 1, kP1, win, 0, 0, false, static_cast<u16>(kRoad), ls, origin, roads));
    CHECK(origin.x >= 10);
    // Ganz Wald im Fenster: zweiter Durchgang nimmt Wald
    for (i32 y = 5; y < 15; ++y)
        for (i32 x = 10; x < 15; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::findBuildSpot(w, defs, kHouse, 1, kP1, win, 0, 0, false, static_cast<u16>(kRoad), ls, origin, roads));
    CHECK(origin == IVec2{5, 5});
    CHECK(w.at(5, 5).terrain == sim::Terrain::Forest); // die Suche selbst rodet nichts
    // Strassenweg: Gebaeude {12,5} (2x2), Ziel = Kontor; Gras-Korridor y = 4 oberhalb des Waldes -> der Weg nimmt ihn
    REQUIRE(sim::findRoadRoute(w, defs, static_cast<u16>(kRoad), {12, 5}, {2, 2}, 1, kP1, ls, roads));
    for (const IVec2 t : roads) CHECK(w.at(t.x, t.y).terrain != sim::Terrain::Forest);
    // Ohne Korridor (Wald bis zum Kontor) fuehrt der Weg durch den Wald
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 4; x < 20; ++x) if (w.at(x, y).building == 0) w.at(x, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::findRoadRoute(w, defs, static_cast<u16>(kRoad), {12, 5}, {2, 2}, 1, kP1, ls, roads));
    int forest = 0;
    for (const IVec2 t : roads) forest += w.at(t.x, t.y).terrain == sim::Terrain::Forest;
    CHECK(forest >= 1);
}

TEST_CASE("roden: textmodell — clearLine sagt moeglich/fehler, placeLine nennt die gerodeten wald-tiles") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, true), kontor, pier) == 1);
    const sim::Building& k = w.buildings[w.city(1, 1).kontor];
    // Ein Wald-Tile im eigenen Baugebiet (Kontor-Radius 12) und eines ausserhalb jedes Baugebiets
    IVec2 mine{-1, -1}, away{-1, -1}; // "far" ist ein Windows-Makro
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const sim::Tile& t = w.at(x, y);
            if (t.terrain != sim::Terrain::Forest || t.island != 1) continue;
            const i32 d = sim::footprintDistance({x, y}, {1, 1}, k.origin, {3, 3});
            if (mine.x < 0 && d <= 10 && w.at(x + 1, y).terrain == sim::Terrain::Forest && w.at(x, y + 1).terrain == sim::Terrain::Forest && w.at(x + 1, y + 1).terrain == sim::Terrain::Forest) mine = {x, y};
            if (away.x < 0 && d > 14) away = {x, y};
        }
    REQUIRE(mine.x >= 0);
    REQUIRE(away.x >= 0);
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, 1, scratch, snap);
    CHECK(ui::clearLine(defs, snap, mine, 1).text == "Roden: möglich");
    CHECK(ui::clearLine(defs, snap, mine, 1).tone == ui::Tone::Ok);
    CHECK(ui::clearLine(defs, snap, away, 1).text == std::string("Roden: ") + sim::placeErrorName(sim::PlaceError::OutOfReach));
    CHECK(ui::clearLine(defs, snap, k.origin, 1).text == std::string("Roden: ") + sim::placeErrorName(sim::PlaceError::BadTerrain));
    CHECK(ui::clearLine(defs, snap, {-1, 0}, 1).tone == ui::Tone::Dim);
    // Haus (2x2) ganz auf Wald: Bauplatz frei, rodet 4 Tiles
    const u16 house = static_cast<u16>(defs.buildingIndex("house"));
    const std::string place = ui::placeLine(defs, snap, house, mine, 1).text;
    CHECK(place.find("Bauplatz frei") != std::string::npos);
    CHECK(place.find("rodet 4 Wald-Tiles") != std::string::npos);
}

// ---------------------------------------------------------------------------------------------------------------------
// M21 — Handel & Preise: Eingeborenendoerfer, Karrenhandel, Routen mit N Stops, kleine Werft.
// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("m21: defs — preise, dorf-profile als gebaeude-defs hinten, werft mit schiffstyp, schiffskosten") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.trade().price[static_cast<usize>(defs.goodIndex("tobacco"))] == 35);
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
    const sim::BuildingDef::Village::Good* tob = vd.village.find(defs.goodIndex("tobacco"), true);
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

namespace {
// Drei besiedelbare Inseln fuer Routen mit drei Stops (A x 2..12, B x 24..34, C x 46..56).
sim::World makeThreeIslands() {
    sim::World w = makeFlatWorld(60, 20, sim::Terrain::Water);
    landBlock(w, {2, 6, 11, 9}, 1);
    landBlock(w, {24, 6, 11, 9}, 2);
    sim::Island c;
    c.id = 3;
    c.name = "C";
    c.bbox = {46, 6, 11, 9};
    w.islands.push_back(c);
    landBlock(w, {46, 6, 11, 9}, 3);
    return w;
}
} // namespace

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
    CHECK(std::string(why) == "2 bis 8 Stops");
    r.stops.assign(9, sim::RouteStop{1, {}, -1, 0});
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "2 bis 8 Stops");
    r = rw.route();
    r.stops.push_back(sim::RouteStop{1, {{gWood, 10}}, -1, 0}); // [1, 2, 1]: letzter und erster Stop gleich
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "zwei aufeinanderfolgende Stops auf derselben Insel");
    r = rw.route();
    r.stops[1].waitGood = gTobacco;
    r.stops[1].waitAmount = 0;
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "Wartemenge ungueltig");
    r.stops[1].waitAmount = 999;
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    r.stops[1].waitAmount = 20;
    CHECK(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    r.stops[1].waitGood = 99;
    CHECK_FALSE(sim::validateRoute(rw.w, rw.sd, 1, r, &why));
    CHECK(std::string(why) == "unbekannte Warte-Ware");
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
    CHECK(doc["version"] == 9);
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
    const std::string kV8Fixture = std::string(ANNO_SOURCE_DIR) + "/tests/fixtures/v8_demo.sav";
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
    CHECK(hex16(sim::worldHash(w)) == "034ebae1bca52d95"); // M21 (trade/wait im Hash) ; Devlog 044: zweiter Markthaus-Karren: ed5a79ae74411384
    // Devlog 044: markthaus.carts ging 1 -> 2. Karren entstehen nur beim Bauen, ein laufender Spielstand
    // behielte seine alte Zahl also fuer immer — der Abgleich beim Laden gibt bestehenden Hubs den zweiten.
    auto cartsOfDef = [&](const sim::World& world, const char* id) {
        const sim::BuildingDefs bd = defs.buildingDefs();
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
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_m21_resave.sav";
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

namespace {
// Test-Dorf (M21): 3x3, Hub mit Radius 3, vier Arme der Laenge 4; verkauft Tabak (Limit 30), kauft Holz (Limit 20).
constexpr u16 kVillageDef = 16;
std::vector<sim::BuildingDef> makeTradeDefs(i32 sellCycle = 0, i32 buyCycle = 0) {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    sim::BuildingDef v;
    v.id = "village";
    v.name = "Dorf";
    v.footprint = {3, 3};
    v.terrainMask = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    v.hub = true;
    v.radius = 3;
    v.indestructible = true;
    v.buildable = false;
    v.storage = 30;
    v.village.active = true;
    v.village.roads = 4;
    v.village.goods.push_back({gTobacco, 30, sellCycle, true});
    v.village.goods.push_back({gWood, 20, buyCycle, false});
    v.carts = 1;
    v.cartSpeed = d[0].cartSpeed;
    v.cartCapacity = d[0].cartCapacity;
    v.retryTicks = d[0].retryTicks;
    d.push_back(v);
    REQUIRE(d.size() == kVillageDef + 1);
    return d;
}
sim::TradeDef makeTestTrade() {
    sim::TradeDef t;
    t.price[gTobacco] = 10;
    t.price[gWood] = 4;
    t.sellPercent = 50;
    return t;
}
// Insel 1 (x 0..19): Dorf in der Mitte (Arme N/O/S/W je 4), Kontor P1 oben links, Strasse vom Kontor bis vor den Westarm.
struct TradeWorld {
    std::vector<sim::BuildingDef> defs;
    sim::TradeDef trade = makeTestTrade();
    sim::SimDefs sd;
    sim::World w = makeFlatWorld(40, 20);
    u8 natives = 0;
    sim::BuildingHandle village = 0, kontor = 0;
    explicit TradeWorld(bool link = true, i32 sellCycle = 0, i32 buyCycle = 0) : defs(makeTradeDefs(sellCycle, buyCycle)), sd{defs, nullptr, {}, nullptr, nullptr, &trade} {
        w.player(1).kind = sim::PlayerKind::Human;
        w.player(1).money = 1000;
        natives = sim::setupVillage(w, sd, 1, kVillageDef);
        REQUIRE(natives == sim::kMaxPlayers);
        village = sim::villageOf(w, defs, 1);
        REQUIRE(village != 0);
        kontor = sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1);
        REQUIRE(kontor != 0);
        // Kontor-Strasse: (4,2) neben dem Kontor, dann suedlich bis (4, mid.y) — grenzt an das Ende des Westarms
        const IVec2 o = w.buildings[village].origin;
        const i32 midY = o.y + 1;
        for (i32 y = 2; y <= midY; ++y) REQUIRE(sim::placeRoad(w, {4, y}, kP1));
        if (!link) sim::removeRoad(w, {4, midY}); // Luecke: kein Anschluss
    }
    void run(int ticks) { for (int t = 0; t < ticks; ++t) sim::step(w, sd, sim::kNoCommands); }
    void cmd(const sim::Command& c) { const sim::Command cs[1] = {c}; sim::step(w, sd, cs); }
    const sim::IslandCity& mine() const { return w.city(1, 1); }
    const sim::IslandCity& shop() const { return w.city(1, natives); }
};
} // namespace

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
    CHECK(w.city(2, natives).stock[defs.goodIndex("tobacco")] == 60);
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

namespace {
// Test-Werft (M21): 2x2 an der Kueste, baut aus 4 Holz + 2 Stoff in 100 Ticks einen Schoner.
constexpr u16 kYardDef = 16;
std::vector<sim::BuildingDef> makeYardDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    sim::BuildingDef y;
    y.id = "shipyard";
    y.name = "Werft";
    y.footprint = {2, 2};
    y.terrainMask = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    y.coast = true;
    y.production.inputs = {{gWood, 4}, {gCloth, 2}};
    y.production.ship = 0;
    y.production.cycleTicks = 100;
    y.inputBuffer = 4;
    y.carts = 1;
    y.cartSpeed = d[0].cartSpeed;
    y.cartCapacity = d[0].cartCapacity;
    y.retryTicks = d[0].retryTicks;
    y.fetchRadius = d[0].fetchRadius;
    d.push_back(y);
    REQUIRE(d.size() == kYardDef + 1);
    return d;
}
} // namespace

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

namespace {
// Dorf-Def fuer den KI-Test: verkauft Stoff (den die Getreideinsel nicht herstellen kann), kauft Holz.
std::vector<sim::BuildingDef> makeAiTradeDefs() {
    std::vector<sim::BuildingDef> d = makeAiDefs(); // Kontor-Radius 3, echte Baukosten
    d[kKontor].radius = 8;
    sim::BuildingDef v;
    v.id = "village";
    v.name = "Dorf";
    v.footprint = {3, 3};
    v.terrainMask = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    v.hub = true;
    v.radius = 2;
    v.indestructible = true;
    v.buildable = false;
    v.storage = 40;
    v.village.active = true;
    v.village.roads = 3;
    v.village.goods.push_back({gCloth, 40, 0, true});
    v.village.goods.push_back({gWood, 20, 0, false});
    v.carts = 1;
    v.cartSpeed = d[0].cartSpeed;
    v.cartCapacity = d[0].cartCapacity;
    v.retryTicks = d[0].retryTicks;
    d.push_back(v);
    return d;
}
} // namespace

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
    CHECK(v.find("Küstendorf") != std::string::npos);
    CHECK(v.find("Eingeborenendorf") != std::string::npos);
    CHECK(v.find("Gehört Eingeborenen") != std::string::npos);
    CHECK(v.find("Tabak  35 Gold · Vorrat 60/60") != std::string::npos);
    CHECK(v.find("Werkzeug  20 Gold · Platz 40/40") != std::string::npos); // 40 * 50 %
    CHECK(v.find("Keine Straße zur Dorfstraße") != std::string::npos);      // Kontor da, Strasse nicht
    CHECK(v.find("Bauradius") == std::string::npos);                         // kein Hub-Text fuer Doerfer
    w.city(2, 1).trade[static_cast<usize>(defs.goodIndex("tobacco"))] = 30;
    sim::publish(w, sd, 1, scratch, snap);
    v = joined(ui::buildingInfoLines(defs, snap, w.buildings[vh], vh));
    CHECK(v.find("Auftrag: kaufe Tabak bis Lager 30") != std::string::npos);
    // Aus Sicht einer Partei ohne Kontor auf der Insel
    sim::publish(w, sd, 2, scratch, snap);
    CHECK(joined(ui::buildingInfoLines(defs, snap, w.buildings[vh], vh)).find("Kein eigenes Kontor") != std::string::npos);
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
    CHECK(yt.find("Baut: Schoner aus") != std::string::npos);
    CHECK(yt.find("Aufträge: 2") != std::string::npos);
    CHECK(yt.find("200 Gold je Auftrag") != std::string::npos);
    CHECK(yt.find("Puffer:") == std::string::npos);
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
    CHECK(st.find("Route: Suedgold → Nordland → Ostwacht · nächster Stop Nordland") != std::string::npos);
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

// ---------------------------------------------------------------------------------------------------------------------
// Fluesse & Bruecken (Devlog 029)
// ---------------------------------------------------------------------------------------------------------------------

namespace {
// 4-verbundene Komponenten der River-Tiles einer Insel (Zeilenordnung, deterministisch)
std::vector<std::vector<IVec2>> riverComponents(const sim::World& w, u8 island) {
    std::vector<std::vector<IVec2>> comps;
    std::vector<u8> seen(w.tiles.size(), 0);
    const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const usize i = static_cast<usize>(y) * w.size.x + x;
            if (seen[i] || w.at(x, y).terrain != sim::Terrain::River || w.at(x, y).island != island) continue;
            std::vector<IVec2> comp, stack{IVec2{x, y}};
            seen[i] = 1;
            while (!stack.empty()) {
                const IVec2 p = stack.back();
                stack.pop_back();
                comp.push_back(p);
                for (const IVec2 d : n4) {
                    const IVec2 q = p + d;
                    if (!w.inBounds(q.x, q.y)) continue;
                    const usize j = static_cast<usize>(q.y) * w.size.x + q.x;
                    if (seen[j] || w.at(q.x, q.y).terrain != sim::Terrain::River || w.at(q.x, q.y).island != island) continue;
                    seen[j] = 1;
                    stack.push_back(q);
                }
            }
            comps.push_back(std::move(comp));
        }
    return comps;
}

// Hat ein Tile der Komponente einen 4-Nachbarn, dessen Terrain `pred` erfuellt?
template <class F>
bool riverTouches(const sim::World& w, const std::vector<IVec2>& comp, F pred) {
    const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const IVec2 p : comp)
        for (const IVec2 d : n4) {
            const IVec2 q = p + d;
            if (w.inBounds(q.x, q.y) && pred(w.at(q.x, q.y).terrain)) return true;
        }
    return false;
}

u32 countTerrain(const sim::World& w, sim::Terrain t) {
    u32 n = 0;
    for (const sim::Tile& tile : w.tiles) n += tile.terrain == t;
    return n;
}
} // namespace

TEST_CASE("fluss: mapgen — quelle am berg, 4-verbunden, muendung im meer, insel-id, ufer-regel, unterlauf breiter, deterministisch") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::MapGenConfig& cfg = defs.mapgen();
    REQUIRE(cfg.islands.size() == 3);
    CHECK(cfg.twoRiversRadius == 25.f);
    CHECK(cfg.islands[0].rivers == 2); // Nordland, Radius 27 >= 25
    CHECK(cfg.islands[1].rivers == 1); // Suedgold 21
    CHECK(cfg.islands[2].rivers == 1); // Ostwacht 20
    sim::World w;
    sim::generateWorld(w, cfg);
    u32 riverTiles = 0;
    for (usize i = 0; i < cfg.islands.size(); ++i) {
        const u8 id = static_cast<u8>(i + 1);
        const auto comps = riverComponents(w, id);
        INFO("Insel " << cfg.islands[i].name);
        CHECK(comps.size() >= 1);
        CHECK(comps.size() <= static_cast<usize>(cfg.islands[i].rivers)); // Zufluesse duerfen verschmelzen
        bool wide = false;
        for (const auto& c : comps) {
            CHECK(riverTouches(w, c, [](sim::Terrain t) { return t == sim::Terrain::Mountain; })); // Quelle
            CHECK(riverTouches(w, c, [](sim::Terrain t) { return sim::isWater(t); }));            // Muendung
            CHECK(c.size() >= 6);
            for (const IVec2 p : c) {
                CHECK(w.at(p.x, p.y).island == id);
                CHECK(sim::hasBank(w, p, id)); // Breite <= 2: jedes Fluss-Tile ist brueckbar
                int rn = 0;
                for (const IVec2 d : {IVec2{1, 0}, IVec2{-1, 0}, IVec2{0, 1}, IVec2{0, -1}})
                    rn += w.inBounds(p.x + d.x, p.y + d.y) && w.at(p.x + d.x, p.y + d.y).terrain == sim::Terrain::River;
                wide |= rn >= 3; // zwei Tiles breit: Vorgaenger, Nachfolger, Seite
            }
            riverTiles += static_cast<u32>(c.size());
        }
        CHECK(wide);
    }
    CHECK(riverTiles > 30);
    // Deterministisch
    sim::World w2;
    sim::generateWorld(w2, cfg);
    CHECK(sim::terrainHash(w) == sim::terrainHash(w2));
    // Kontrollkarte: ohne Fluesse ist die Karte die von M21 (terrainHash vor Devlog 029)
    sim::MapGenConfig dry = cfg;
    for (sim::IslandGenDef& isl : dry.islands) isl.rivers = 0;
    sim::World w0;
    sim::generateWorld(w0, dry);
    CHECK(countTerrain(w0, sim::Terrain::River) == 0);
    CHECK(hex16(sim::terrainHash(w0)) == "8e32aa899116d68e");
    CHECK(sim::terrainHash(w0) != sim::terrainHash(w));
    data::Defs d2;
    REQUIRE(d2.load(kDefsDir));
    d2.disableRivers();
    for (const sim::IslandGenDef& isl : d2.mapgen().islands) CHECK(isl.rivers == 0);
    // Gegentest: ein Fluss weniger auf Nordland -> weniger Fluss-Tiles, anderer Hash
    sim::MapGenConfig one = cfg;
    one.islands[0].rivers = 1;
    sim::World w1;
    sim::generateWorld(w1, one);
    CHECK(countTerrain(w1, sim::Terrain::River) < riverTiles);
    CHECK(riverComponents(w1, 1).size() == 1);
    CHECK(sim::terrainHash(w1) != sim::terrainHash(w));
}

TEST_CASE("fluss: mapgen — insel ohne berg bekommt an der quelle ein kleines massiv") {
    sim::MapGenConfig cfg;
    cfg.seed = 7;
    cfg.size = {96, 96};
    cfg.mountainThreshold = 2.f; // nie Berg
    sim::IslandGenDef isl;
    isl.name = "Flach";
    isl.center = {0.5f, 0.5f};
    isl.radius = 24.f;
    isl.rivers = 1;
    cfg.islands.push_back(isl);
    sim::World w;
    sim::generateWorld(w, cfg);
    const u32 mountains = countTerrain(w, sim::Terrain::Mountain);
    CHECK(mountains >= 1);
    CHECK(mountains <= 9);
    const auto comps = riverComponents(w, 1);
    REQUIRE(comps.size() == 1);
    CHECK(riverTouches(w, comps[0], [](sim::Terrain t) { return t == sim::Terrain::Mountain; }));
    CHECK(riverTouches(w, comps[0], [](sim::Terrain t) { return sim::isWater(t); }));
    // Ohne Fluss kein Berg — das Massiv gehoert zum Fluss
    cfg.islands[0].rivers = 0;
    sim::World w0;
    sim::generateWorld(w0, cfg);
    CHECK(countTerrain(w0, sim::Terrain::Mountain) == 0);
    CHECK(countTerrain(w0, sim::Terrain::River) == 0);
    // Struct-Default: handgebaute Configs bleiben flusslos
    CHECK(sim::IslandGenDef{}.rivers == 0);
}

TEST_CASE("fluss: schiffe koennen den fluss nicht befahren — isNavigable, findWaterPath, nearestWater") {
    sim::World w = makeFlatWorld(40, 20, sim::Terrain::Water);
    landBlock(w, {10, 4, 20, 12}, 1);
    for (i32 y = 4; y < 16; ++y) w.at(20, y).terrain = sim::Terrain::River; // Fluss quer durch die Insel, muendet oben und unten
    CHECK(sim::isLand(sim::Terrain::River));
    CHECK(!sim::isWater(sim::Terrain::River));
    CHECK(sim::isRiver(sim::Terrain::River));
    CHECK(!sim::isNavigable(w, 20, 8));
    CHECK(sim::isNavigable(w, 20, 2));
    sim::NavScratch ns;
    std::vector<IVec2> out;
    // Vom Fluss aus gibt es keinen Seeweg (Start kein Wasser); zum Fluss hin faehrt das Schiff das naechste Meer-Tile an
    CHECK(!sim::findWaterPath(w, kTestNav, {20, 8}, {2, 2}, ns, out));
    REQUIRE(sim::findWaterPath(w, kTestNav, {2, 2}, {20, 8}, ns, out));
    REQUIRE(!out.empty());
    for (const IVec2 p : out) CHECK(sim::isWater(w.at(p.x, p.y).terrain));
    const IVec2 nw = sim::nearestWater(w, {20, 9}, 10);
    REQUIRE(nw.x >= 0);
    CHECK(sim::isWater(w.at(nw.x, nw.y).terrain));
    // Ufer-Regel: bis zwei Tiles vom Ufer entfernt brueckbar (Breite <= 3); ein 5 Tiles breiter Streifen hat in der Mitte keins
    CHECK(sim::hasBank(w, {20, 8}, 1));
    for (i32 y = 4; y < 16; ++y)
        for (i32 x = 21; x <= 24; ++x) w.at(x, y).terrain = sim::Terrain::River;
    CHECK(sim::hasBank(w, {20, 8}, 1));
    CHECK(sim::hasBank(w, {21, 8}, 1));
    CHECK(!sim::hasBank(w, {22, 8}, 1));
    CHECK(sim::hasBank(w, {23, 8}, 1));
    CHECK(sim::hasBank(w, {24, 8}, 1));
    CHECK(!sim::hasBank(w, {20, 8}, 2)); // fremde Insel zaehlt nicht
}

namespace {
// Test-Defs mit Bruecke an der Strasse (Devlog 029): 40 Gold + 4 Holz je Fluss-Tile, Strasse sonst 5 Gold.
std::vector<sim::BuildingDef> makeBridgeDefs(std::vector<sim::BuildingDef> d) {
    d[kRoad].cost.money = 5;
    d[kRoad].bridge = true;
    d[kRoad].bridgeCost.money = 40;
    d[kRoad].bridgeCost.materials = {{gWood, 4}};
    d[kRoad].terrainMask |= sim::terrainBit(sim::Terrain::River);
    return d;
}

// Fluss als Spaltenband x0..x1 ueber y0..y1 (Insel-ID bleibt)
void riverColumn(sim::World& w, i32 x0, i32 x1, i32 y0, i32 y1) {
    for (i32 y = y0; y <= y1; ++y)
        for (i32 x = x0; x <= x1; ++x) w.at(x, y).terrain = sim::Terrain::River;
}
} // namespace

TEST_CASE("fluss: bruecke — strasse auf fluss kostet bridgeCost, ufer-regel, sonst nichts baubar, abriss laesst den fluss stehen") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    w.player(1).money = 1000;
    w.player(2).kind = sim::PlayerKind::Human;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0); // Footprint x 1..3, y 1..3, Radius 12
    w.city(1, 1).stock[gWood] = 50;
    riverColumn(w, 8, 9, 0, 11); // zwei Tiles breit, quer durch Insel 1
    CHECK(sim::hasBank(w, {8, 2}, 1));
    CHECK(sim::hasBank(w, {9, 2}, 1));
    // Kosten: costAt waehlt nach Terrain
    CHECK(sim::costAt(w, defs[kRoad], {7, 2}).money == 5);
    CHECK(sim::costAt(w, defs[kRoad], {8, 2}).money == 40);
    CHECK(sim::costAt(w, defs[kRoad], {-1, -1}).money == 5);
    CHECK(sim::costAt(w, defs[kHouse], {8, 2}).money == defs[kHouse].cost.money); // kein bridge -> immer cost
    // Strasse auf Gras 5 Gold, auf Fluss 40 Gold + 4 Holz
    CHECK(canPlace1(w, defs, kRoad, {7, 2}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kRoad, {8, 2}) == sim::PlaceError::None);
    const sim::Command cmds[3] = {sim::PlaceBuilding{kRoad, {7, 2}}, sim::PlaceBuilding{kRoad, {8, 2}}, sim::PlaceBuilding{kRoad, {9, 2}}};
    sim::step(w, sd, cmds);
    CHECK(sim::roadOwnerAt(w, 7, 2) == kP1);
    CHECK(sim::roadOwnerAt(w, 8, 2) == kP1);
    CHECK(sim::roadOwnerAt(w, 9, 2) == kP1);
    CHECK(w.player(1).money == 1000 - 5 - 40 - 40);
    CHECK(w.city(1, 1).stock[gWood] == 50 - 8);
    CHECK(sim::isBridgeAt(w, 8, 2));
    CHECK(!sim::isBridgeAt(w, 7, 2));
    CHECK(!sim::isBridgeAt(w, 8, 3));
    CHECK(w.at(8, 2).terrain == sim::Terrain::River); // Terrain bleibt — die Bruecke ist nur das Strassen-Byte
    // Ohne Holz keine Bruecke, Strasse auf Gras weiter moeglich
    w.city(1, 1).stock[gWood] = 3;
    CHECK(canPlace1(w, defs, kRoad, {8, 3}) == sim::PlaceError::NoMaterials);
    CHECK(canPlace1(w, defs, kRoad, {7, 3}) == sim::PlaceError::None);
    w.city(1, 1).stock[gWood] = 50;
    // Nichts anderes steht auf dem Fluss: Haus, Feld, Wald pflanzen, Roden
    CHECK(canPlace1(w, defs, kHouse, {8, 4}) == sim::PlaceError::BadTerrain);
    CHECK(canPlace1(w, defs, kHouse, {7, 4}) == sim::PlaceError::BadTerrain); // Footprint 7..8 reicht auf den Fluss
    CHECK(canPlace1(w, defs, kField, {8, 4}) != sim::PlaceError::None);
    CHECK(sim::canPlantForest(w, defs, {8, 4}, kP1) != sim::PlaceError::None);
    CHECK(sim::canClearForest(w, defs, {8, 4}, kP1) != sim::PlaceError::None);
    // Reach laeuft ueber die Bruecke
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    for (i32 x = 4; x <= 6; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1));
    REQUIRE(sim::placeRoad(w, {10, 2}, kP1));
    sim::roadReach(w, defs, rs);
    CHECK(rs.reach[static_cast<usize>(2) * 40 + 10] == 1);
    // Fremder Abriss der Bruecke: NotOwner; eigener: Byte weg, Fluss bleibt, Netz dahinter faellt ab
    const sim::Command foreign[1] = {sim::Demolish{{8, 2}}};
    sim::step(w, sd, foreign, 2);
    CHECK(sim::isBridgeAt(w, 8, 2));
    const sim::Command own[1] = {sim::Demolish{{8, 2}}};
    sim::step(w, sd, own, kP1);
    CHECK(!sim::isBridgeAt(w, 8, 2));
    CHECK(sim::roadOwnerAt(w, 8, 2) == 0);
    CHECK(w.at(8, 2).terrain == sim::Terrain::River);
    sim::roadReach(w, defs, rs);
    CHECK(rs.reach[static_cast<usize>(2) * 40 + 10] == 0);
    CHECK(rs.reach[static_cast<usize>(2) * 40 + 7] == 1);
    // Ufer-Regel: fuenf Tiles breit -> die Mitte hat kein Ufer, ohne bridge-Def bleibt der Fluss BadTerrain
    riverColumn(w, 10, 12, 0, 11);
    CHECK(canPlace1(w, defs, kRoad, {10, 5}) == sim::PlaceError::NoBank);
    CHECK(canPlace1(w, defs, kRoad, {9, 5}) == sim::PlaceError::None);
    CHECK(std::string(sim::placeErrorName(sim::PlaceError::NoBank)) == "Brücke braucht ein Ufer");
    const auto plain = makeTestDefs();
    CHECK(canPlace1(w, plain, kRoad, {9, 5}) == sim::PlaceError::BadTerrain);
    // Strassen-Ghost-Kosten fuer den Menschen: hasMaterials mit Ursprung
    CHECK(sim::hasMaterials(w, defs[kRoad], 1, kP1, {8, 5}));
    w.city(1, 1).stock[gWood] = 0;
    CHECK(!sim::hasMaterials(w, defs[kRoad], 1, kP1, {8, 5}));
    CHECK(sim::hasMaterials(w, defs[kRoad], 1, kP1, {7, 5}));
    CHECK(sim::hasMaterials(w, defs[kRoad], 1, kP1));
}

TEST_CASE("fluss: karren fahren ueber die bruecke — ohne bruecke kein weg, status NoRoad") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    const auto pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    riverColumn(w, 8, 9, 0, 11);
    for (i32 x = 12; x <= 14; ++x) for (i32 y = 4; y <= 6; ++y) w.at(x, y).terrain = sim::Terrain::Forest;
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {12, 1}, 1); // Footprint 12..13, 1..2
    REQUIRE(wc != 0);
    for (i32 x = 4; x <= 11; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1)); // 8 und 9 sind Bruecken
    CHECK(sim::isBridgeAt(w, 8, 2));
    CHECK(sim::isBridgeAt(w, 9, 2));
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    std::vector<IVec2> path;
    REQUIRE(sim::roadPath(w, defs, {1, 1}, {3, 3}, {12, 1}, {2, 2}, 1, kP1, rs, path));
    CHECK(std::find(path.begin(), path.end(), IVec2{8, 2}) != path.end());
    CHECK(std::find(path.begin(), path.end(), IVec2{9, 2}) != path.end());
    run(w, sd, 130);
    CHECK(w.buildings[wc].status != sim::WorkStatus::NoRoad);
    CHECK(w.city(1, 1).stock[gWood] + w.buildings[wc].outStock > 0);
    // Bruecke weg: Holzfaeller haengt am Fluss fest
    REQUIRE(sim::removeRoad(w, {9, 2}));
    run(w, sd, 30);
    CHECK(w.buildings[wc].status == sim::WorkStatus::NoRoad);
    sim::roadReach(w, defs, rs);
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, kP1, {12, 1}, {2, 2}));
}

TEST_CASE("fluss: wegsuche — umweg statt bruecke, bruecke nur wenn es ohne keinen weg gibt, dann minimal") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    w.city(1, 1).stock[gWood] = 100;
    riverColumn(w, 8, 8, 0, 8); // y 9..11 bleibt Land: Umweg unten herum
    sim::LayoutScratch ls;
    std::vector<IVec2> route;
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    CHECK(ls.hitRiver); // der Fluss stand im Weg ...
    for (const IVec2 t : route) CHECK(w.at(t.x, t.y).terrain != sim::Terrain::River); // ... aber die Strasse macht den Umweg
    CHECK(route.size() > 12);
    // Fluss ueber die ganze Insel: jetzt fuehrt kein Weg vorbei -> genau eine Bruecke
    riverColumn(w, 8, 8, 9, 11);
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    int bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 1);
    CHECK(route.size() <= 9);
    // Zwei Tiles breit -> zwei Brueckentiles, nicht mehr
    riverColumn(w, 9, 9, 0, 11);
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2);
    // Ohne Bruecken-Def bleibt der Fluss unpassierbar
    const auto plain = makeTestDefs();
    CHECK_FALSE(sim::findRoadRoute(w, plain, kRoad, {12, 2}, {2, 2}, 1, kP1, ls, route));
    // findBuildSpot: Fenster jenseits des Flusses, mit Strasse -> Route mit Bruecke
    IVec2 origin{};
    REQUIRE(sim::findBuildSpot(w, defs, kHouse, 1, kP1, {11, 0, 6, 12}, 0, 0, true, kRoad, ls, origin, route));
    CHECK(origin.x >= 11);
    bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2);
    CHECK_FALSE(sim::findBuildSpot(w, plain, kHouse, 1, kP1, {11, 0, 6, 12}, 0, 0, true, kRoad, ls, origin, route));
}

TEST_CASE("fluss: die ki baut die bruecke — kontor am einen ufer, bauland nur am anderen; sie zahlt bridgeCost") {
    auto defs = makeBridgeDefs(makeAiDefs());
    defs[kKontor].radius = 12; // makeSmallRadiusDefs stutzt auf 3 — hier muss das Bauland jenseits des Flusses im Radius liegen
    const auto pop = makeTestPop();
    const sim::AiDef aiDef = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;
    // Insel 1 (x < 30): westlich x < 10 Gras mit Wald, x 10..11 Fluss, oestlich Berg — bis auf das KI-Kontor (14..16, 14..16)
    // und den Korridor (12,15), (13,15) zum Fluss. Bauen kann die KI nur jenseits der Bruecke.
    sim::World w = makeFlatWorld(60, 20);
    sim::initEconomy(w, pop);
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(2).money = 1000;
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 12; x < 30; ++x) w.at(x, y).terrain = sim::Terrain::Mountain;
    for (i32 y = 14; y <= 16; ++y)
        for (i32 x = 14; x <= 16; ++x) w.at(x, y).terrain = sim::Terrain::Grass;
    w.at(12, 15).terrain = w.at(13, 15).terrain = sim::Terrain::Grass;
    riverColumn(w, 10, 11, 0, 19);
    for (i32 y = 10; y <= 19; ++y) w.at(3, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {14, 14}, 1, 2) != 0);
    w.city(1, 2).stock[gWood] = 200;
    const i64 money0 = w.player(2).money;
    for (int i = 0; i < 600; ++i) sim::step(w, sd, sim::kNoCommands);
    CHECK(sim::isBridgeAt(w, 10, 15));
    CHECK(sim::isBridgeAt(w, 11, 15));
    CHECK(sim::roadOwnerAt(w, 10, 15) == 2);
    int built = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.owner != 2 || b.def == kKontor) continue;
        ++built;
        CHECK(b.origin.x < 10); // alles Bauland liegt jenseits des Flusses
    }
    CHECK(built >= 1);
    CHECK(w.player(2).money <= money0 - 2 * 40); // zwei Brueckentiles bezahlt
    // Deterministisch: derselbe Lauf noch einmal
    sim::World v = makeFlatWorld(60, 20);
    sim::initEconomy(v, pop);
    v.player(1).kind = sim::PlayerKind::Human;
    v.player(2).kind = sim::PlayerKind::Ai;
    v.player(2).money = 1000;
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 12; x < 30; ++x) v.at(x, y).terrain = sim::Terrain::Mountain;
    for (i32 y = 14; y <= 16; ++y)
        for (i32 x = 14; x <= 16; ++x) v.at(x, y).terrain = sim::Terrain::Grass;
    v.at(12, 15).terrain = v.at(13, 15).terrain = sim::Terrain::Grass;
    riverColumn(v, 10, 11, 0, 19);
    for (i32 y = 10; y <= 19; ++y) v.at(3, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::placeBuilding(v, defs, kKontor, {14, 14}, 1, 2) != 0);
    v.city(1, 2).stock[gWood] = 200;
    for (int i = 0; i < 600; ++i) sim::step(v, sd, sim::kNoCommands);
    CHECK(sim::worldHash(v) == sim::worldHash(w));
}

// Abgehaengte Strassen (rene22, Insel 5): die Wegsuche zielt auf **Anschluss**, nicht auf irgendein eigenes
// Strassen-Byte. Vorher meldete findRoadRoute fuer ein Gebaeude, das an seinem eigenen toten Stummel klebt,
// einen leeren Weg — die KI baute nichts, das Gebaeude blieb fuer immer NoRoad und die Bruecke entstand nie.
TEST_CASE("fluss: eine abgehaengte strasse ist kein anschluss — die wegsuche zielt aufs erreichbare netz") {
    const auto defs = makeBridgeDefs(makeTestDefs());
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    w.city(1, 1).stock[gWood] = 100;
    riverColumn(w, 8, 9, 0, 11);                                    // zwei Tiles breit, ueber die ganze Insel
    for (i32 x = 4; x <= 7; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1)); // Netz am Kontor
    REQUIRE(sim::placeRoad(w, {13, 2}, kP1));                       // Stummel jenseits des Flusses: eigen, aber abgehaengt
    REQUIRE(place1(w, defs, kWoodcutter, {14, 1}, 1) != 0);         // klebt am Stummel

    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(sim::isRoadOfAt(w, 13, 2, kP1));                                    // die Strasse ist da ...
    CHECK_FALSE(sim::isConnectedRoadAt(w, rs.reach, 1, kP1, {13, 2}));        // ... aber nicht am Kontor
    CHECK(sim::isConnectedRoadAt(w, rs.reach, 1, kP1, {7, 2}));
    CHECK_FALSE(sim::hasRoadAccess(w, rs.reach, 1, kP1, {14, 1}, {2, 2}));

    sim::LayoutScratch ls;
    std::vector<IVec2> route;
    REQUIRE(sim::findRoadRoute(w, defs, kRoad, {14, 1}, {2, 2}, 1, kP1, ls, route));
    CHECK_FALSE(route.empty()); // der tote Stummel ist kein Ziel — sonst waere hier nichts zu tun
    int bridges = 0;
    for (const IVec2 t : route) bridges += w.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2); // der einzige Weg ans Netz fuehrt ueber den Fluss

    // Dasselbe fuer Hubs: ein Markthaus ohne Strasse zum Kontor ist selbst nicht angeschlossen und taugt
    // deshalb auch nicht als Anschlusspunkt.
    sim::World v = w;
    REQUIRE(place1(v, defs, kMarkthaus, {11, 6}, 1) != 0);
    sim::roadReach(v, defs, rs);
    CHECK(rs.hubActive[static_cast<usize>(v.at(11, 6).building)] == 0);
    REQUIRE(sim::findRoadRoute(v, defs, kRoad, {14, 6}, {2, 2}, 1, kP1, ls, route));
    CHECK_FALSE(route.empty());
    bridges = 0;
    for (const IVec2 t : route) bridges += v.at(t.x, t.y).terrain == sim::Terrain::River;
    CHECK(bridges == 2);
    // Sobald die Bruecke steht, ist der Stummel Netz — und der Holzfaeller braucht keine neue Strasse mehr.
    REQUIRE(sim::placeRoad(w, {8, 2}, kP1));
    REQUIRE(sim::placeRoad(w, {9, 2}, kP1));
    for (i32 x = 10; x <= 12; ++x) REQUIRE(sim::placeRoad(w, {x, 2}, kP1));
    sim::roadReach(w, defs, rs);
    CHECK(sim::isConnectedRoadAt(w, rs.reach, 1, kP1, {13, 2}));
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, kP1, {14, 1}, {2, 2}));
}

namespace {
// Die Lage aus rene22 im Kleinen: KI-Kontor am einen Ufer, ein Betrieb samt abgehaengtem Strassenstummel am
// anderen. Ohne Bruecke bleibt er ohne Anschluss; die Anbindungsphase muss sie bauen.
struct StrandedWorld {
    sim::World w;
    sim::BuildingHandle wc = 0;
};
StrandedWorld makeStrandedWorld(sim::BuildingDefs defs, const sim::PopulationDef& pop, i32 wood) {
    StrandedWorld r;
    r.w = makeFlatWorld(40, 20);
    sim::initEconomy(r.w, pop);
    r.w.player(1).kind = sim::PlayerKind::Human;
    r.w.player(2).kind = sim::PlayerKind::Ai;
    r.w.player(2).money = 1000;
    REQUIRE(sim::placeBuilding(r.w, defs, kKontor, {1, 8}, 1, 2) != 0);
    r.w.city(1, 2).stock[gWood] = wood;
    riverColumn(r.w, 10, 11, 0, 19);
    for (i32 x = 4; x <= 9; ++x) REQUIRE(sim::placeRoad(r.w, {x, 8}, 2));
    REQUIRE(sim::placeRoad(r.w, {13, 8}, 2)); // Stummel, an dem nichts haengt
    r.wc = sim::placeBuilding(r.w, defs, kWoodcutter, {14, 8}, 1, 2);
    REQUIRE(r.wc != 0);
    return r;
}
} // namespace

TEST_CASE("fluss: die ki baut die fehlende bruecke nach — der abgehaengte siedlungsteil kommt zurueck ans netz") {
    auto defs = makeBridgeDefs(makeAiDefs());
    defs[kKontor].radius = 12; // das andere Ufer muss im Bauradius liegen
    const auto pop = makeTestPop();
    sim::AiDef aiDef = makeTestAi();
    aiDef.rules = {}; // kein Wohnungsbau, keine Versorgung — sichtbar bleibt allein Phase 1
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;

    StrandedWorld r = makeStrandedWorld(defs, pop, 200);
    sim::World& w = r.w;
    run(w, sd, 5);
    REQUIRE(w.buildings[r.wc].status == sim::WorkStatus::NoRoad); // Ausgangslage: Stummel ja, Anschluss nein
    const i64 money0 = w.player(2).money;

    run(w, sd, 400);
    CHECK(sim::isBridgeAt(w, 10, 8));
    CHECK(sim::isBridgeAt(w, 11, 8));
    CHECK(sim::roadOwnerAt(w, 10, 8) == 2);
    CHECK(w.buildings[r.wc].status != sim::WorkStatus::NoRoad);
    sim::RoadScratch rs;
    sim::roadReach(w, defs, rs);
    CHECK(sim::hasRoadAccess(w, rs.reach, 1, 2, {14, 8}, {2, 2}));
    CHECK(w.player(2).money <= money0 - 2 * 40); // zwei Brueckentiles bezahlt
    CHECK(w.city(1, 2).stock[gWood] <= 200 - 2 * 4);
    // Deterministisch: derselbe Lauf noch einmal
    StrandedWorld r2 = makeStrandedWorld(defs, pop, 200);
    run(r2.w, sd, 405);
    CHECK(sim::worldHash(r2.w) == sim::worldHash(w));
}

TEST_CASE("fluss: unbezahlbare bruecke — die ki baut lieber gar nichts als eine strasse, die am ufer endet") {
    auto defs = makeBridgeDefs(makeAiDefs());
    defs[kKontor].radius = 12;
    const auto pop = makeTestPop();
    sim::AiDef aiDef = makeTestAi();
    aiDef.rules = {};
    sim::SimDefs sd{defs, &pop};
    sd.ai = &aiDef;

    // Holz reicht fuer **ein** Brueckentile (4), nicht fuer beide: frueher baute die Anbindungsphase Tile fuer
    // Tile, bis das Material ausging — und liess die Strasse mitten im Fluss enden.
    StrandedWorld r = makeStrandedWorld(defs, pop, 6);
    sim::World& w = r.w;
    run(w, sd, 400);
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 10; x <= 11; ++x) CHECK_FALSE(sim::isBridgeAt(w, x, y));
    CHECK(w.buildings[r.wc].status == sim::WorkStatus::NoRoad);
    CHECK(w.city(1, 2).stock[gWood] == 6); // nichts angefangen, nichts bezahlt

    // Mit genug Holz laeuft dieselbe Runde durch
    w.city(1, 2).stock[gWood] = 20;
    run(w, sd, 200);
    CHECK(sim::isBridgeAt(w, 10, 8));
    CHECK(sim::isBridgeAt(w, 11, 8));
    CHECK(w.buildings[r.wc].status != sim::WorkStatus::NoRoad);
}

TEST_CASE("fluss: textmodell, minimap und save — 'Fluss', 'Brücke möglich', 'Brücke von', River-Klasse, RLE mit river") {
    // Textmodell mit den echten Defs auf einer flachen Welt
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefs();
    const u16 road = static_cast<u16>(defs.buildingIndex("road"));
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor"));
    REQUIRE(bd[road].bridge);
    CHECK(bd[road].bridgeCost.money == 40);
    REQUIRE(bd[road].bridgeCost.materials.size() == 1);
    CHECK(bd[road].bridgeCost.materials[0] == sim::GoodAmount{defs.goodIndex("wood"), 3});
    CHECK((bd[road].terrainMask & sim::terrainBit(sim::Terrain::River)) != 0);
    CHECK((bd[static_cast<usize>(defs.buildingIndex("house"))].terrainMask & sim::terrainBit(sim::Terrain::River)) == 0);
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeBuilding(w, bd, kontor, {1, 1}, 1, kP1) != 0);
    w.city(1, 1).stock[static_cast<usize>(defs.goodIndex("wood"))] = 10;
    riverColumn(w, 8, 9, 0, 11);
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, 1, scratch, snap);
    auto joined = [](const ui::InfoLines& lines) {
        std::string s;
        for (const ui::InfoLine& l : lines) s += l.text + "\n";
        return s;
    };
    CHECK(joined(ui::islandInfoLines(defs, snap, {8, 4}, 1)).find("Tile 8/4: Fluss · Insel 1") != std::string::npos);
    CHECK(ui::placeLine(defs, snap, road, {8, 4}, 1).text == "Brücke möglich · 40 Gold, 3 Holz");
    CHECK(ui::placeLine(defs, snap, road, {7, 4}, 1).text == "Bauplatz frei");
    w.city(1, 1).stock[static_cast<usize>(defs.goodIndex("wood"))] = 0;
    sim::publish(w, sd, 1, scratch, snap);
    CHECK(ui::placeLine(defs, snap, road, {8, 4}, 1).text == "Bauplatz: Material fehlt");
    REQUIRE(sim::placeRoad(w, {8, 4}, kP1));
    REQUIRE(sim::placeRoad(w, {7, 4}, kP1));
    sim::publish(w, sd, 1, scratch, snap);
    CHECK(joined(ui::islandInfoLines(defs, snap, {8, 4}, 1)).find("Brücke von Partei 1") != std::string::npos);
    CHECK(joined(ui::islandInfoLines(defs, snap, {7, 4}, 1)).find("Straße von Partei 1") != std::string::npos);
    // Minimap: eigene Klasse, Farbe, ein Fluss-Tile dominiert den 4x4-Block ohne Gebautes; Bruecke zaehlt als Strasse
    CHECK(ui::minimapTileClass(w, bd, 9, 4) == ui::MinimapClass::River);
    CHECK(ui::minimapTileClass(w, bd, 8, 4) == ui::MinimapClass::Road);
    const ui::MinimapRgb c = ui::minimapColor(ui::MinimapClass::River);
    CHECK((c.r == 70 && c.g == 140 && c.b == 200));
    ui::MinimapImage img;
    ui::minimapClasses(w, bd, 4, img);
    REQUIRE(img.size == IVec2{10, 3});
    CHECK(img.cls[static_cast<usize>(2) * 10 + 2] == ui::MinimapClass::River); // Block x 8..11, y 8..11: 8 Fluss + 8 Gras
    CHECK(img.cls[static_cast<usize>(2) * 10 + 1] == ui::MinimapClass::Grass);
    // Save: Terrain-RLE kennt "river", Bruecke ist ein Strassen-Byte auf dem Fluss — Round-Trip bitgleich
    std::vector<sim::BuildingDef> bdefs = makeBridgeDefs(makeTestDefs());
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const data::SaveDefs saveDefs = makeTestSaveDefs(bdefs, sdefs, nullptr);
    sim::World s = makeFlatWorld(40, 12);
    REQUIRE(sim::placeBuilding(s, bdefs, kKontor, {1, 1}, 1, kP1) != 0);
    riverColumn(s, 8, 9, 0, 11);
    for (i32 x = 4; x <= 10; ++x) REQUIRE(sim::placeRoad(s, {x, 2}, kP1));
    const std::string path = std::string(ANNO_SOURCE_DIR) + "/build/test_fluss.sav";
    REQUIRE(data::saveGame(path, s, saveDefs, data::SaveMeta{}));
    sim::World r;
    data::SaveMeta meta;
    REQUIRE(data::loadGame(path, saveDefs, r, meta) == data::LoadError::None);
    CHECK(sim::worldHash(r) == sim::worldHash(s));
    CHECK(sim::terrainHash(r) == sim::terrainHash(s));
    CHECK(r.at(8, 2).terrain == sim::Terrain::River);
    CHECK(sim::isBridgeAt(r, 8, 2));
    CHECK(sim::isBridgeAt(r, 9, 2));
    CHECK(!sim::isBridgeAt(r, 7, 2));
}

// --- Arbeitsradius unteilbar (Devlog 031) --------------------------------------------------------------------
// Ein Ressourcen-Tile zaehlt nur fuer *einen* Betrieb: fuer den, der zuerst gebaut hat. Es konkurrieren nur
// gleiche Defs, und jeder belegt nur so viele Tiles, wie er fuer 100 % braucht.

TEST_CASE("arbeitsradius: gleiche def teilt nicht — wer zuerst gebaut hat, nimmt das tile") {
    auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest; // im Radius 3 beider Holzfaeller, tiles == 1
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc1 = place1(w, defs, kWoodcutter, {4, 4}, 1);
    const sim::BuildingHandle wc2 = place1(w, defs, kWoodcutter, {6, 4}, 1);
    for (i32 x = 4; x <= 7; ++x) placeRoad(w, defs, {x, 3});
    CHECK(w.buildings[wc1].efficiency == 100);
    CHECK(w.buildings[wc2].efficiency == 0);
    run(w, defs, 120);
    CHECK(w.buildings[wc1].status == sim::WorkStatus::Working);
    CHECK(w.buildings[wc2].status == sim::WorkStatus::NoResource); // der Juengere steht ohne Rohstoff da
    // Gegenprobe: dreht man das Alter, dreht sich das Ergebnis
    w.buildings[wc2].builtTick = 0;
    w.buildings[wc1].builtTick = 5;
    run(w, defs, 1);
    CHECK(w.buildings[wc1].efficiency == 0);
    CHECK(w.buildings[wc2].efficiency == 100);
}

TEST_CASE("arbeitsradius: es wird nur genommen, was fuer 100 % reicht — der ueberschuss bleibt liegen") {
    auto defs = makeTestDefs();
    defs[kWoodcutter].resource.tiles = 2; // 2 Waldtiles = 100 %
    sim::World w = makeFlatWorld(40, 12);
    // Fuenf Waldtiles in der gemeinsamen Zeile y=8: beide Radien decken x 3..8 ab
    for (i32 x = 3; x <= 7; ++x) w.at(x, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle a = place1(w, defs, kWoodcutter, {4, 4}, 1);
    const sim::BuildingHandle b = place1(w, defs, kWoodcutter, {6, 4}, 1);
    // Der Aeltere nimmt genau 2 und laesst 3 liegen — der Juengere findet also noch seine 2.
    CHECK(w.buildings[a].efficiency == 100);
    CHECK(w.buildings[b].efficiency == 100);
    CHECK(sim::claimedResourceTiles(w, defs, a) == 2);
    CHECK(sim::claimedResourceTiles(w, defs, b) == 2);
    // Ein dritter bekommt nur noch das letzte Tile: 1 von 2 = 50 %
    const sim::BuildingHandle c = place1(w, defs, kWoodcutter, {8, 4}, 1);
    CHECK(w.buildings[c].efficiency == 50);
    CHECK(w.buildings[a].efficiency == 100); // und die Aelteren bleiben unberuehrt
    CHECK(w.buildings[b].efficiency == 100);
}

TEST_CASE("arbeitsradius: ein neubau senkt die effizienz eines aelteren nie") {
    auto defs = makeTestDefs();
    defs[kWoodcutter].resource.tiles = 4;
    sim::World w = makeFlatWorld(40, 12);
    for (i32 x = 3; x <= 8; ++x) w.at(x, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle old = place1(w, defs, kWoodcutter, {4, 4}, 1);
    run(w, defs, 5);
    const u8 before = w.buildings[old].efficiency;
    CHECK(before > 0);
    const sim::BuildingHandle fresh = place1(w, defs, kWoodcutter, {6, 4}, 1); // spaeterer builtTick
    run(w, defs, 1);
    CHECK(w.buildings[old].efficiency == before); // die Strafe trifft den Neubau, nicht den Bestand
    CHECK(w.buildings[fresh].efficiency < before);
    // Faellt der Aeltere, ruecken seine Tiles im naechsten Tick an den Juengeren
    sim::demolish(w, defs, old);
    run(w, defs, 1);
    CHECK(w.buildings[fresh].efficiency == before);
}

TEST_CASE("arbeitsradius: kein mindestabstand — bauen bleibt erlaubt, nur die effizienz sinkt") {
    auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    place1(w, defs, kWoodcutter, {4, 4}, 1);
    // Direkt daneben, mitten im fremden Arbeitsradius: die Bauregel sagt trotzdem ja (Anforderung 3)
    CHECK(canPlace1(w, defs, kWoodcutter, {6, 4}) == sim::PlaceError::None);
    // ... und die Vorschau sagt ehrlich, dass es nichts bringt
    CHECK(sim::resourceEfficiency(w, defs, kWoodcutter, {6, 4}, kP1) == 0);
}

TEST_CASE("arbeitsradius: hoefe teilen ihre felder, aeltester zuerst") {
    auto defs = makeTestDefs();
    defs[kFarm].resource.tiles = 2;
    sim::World w = makeFlatWorld(40, 16);
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle f1 = place1(w, defs, kFarm, {6, 6}, 1);
    const sim::BuildingHandle f2 = place1(w, defs, kFarm, {9, 6}, 1);
    // Drei Felder in der Ueberlappung (Radius 3 um beide Hoefe)
    for (i32 x = 8; x <= 10; ++x) place1(w, defs, kField, {x, 9}, 1);
    run(w, defs, 1);
    CHECK(w.buildings[f1].efficiency == 100); // nimmt 2 von 3
    CHECK(w.buildings[f2].efficiency == 50);  // bekommt das letzte
    // Ein Feld in der Ueberlappung bleibt setzbar — die Regel verbietet nichts
    CHECK(canPlace1(w, defs, kField, {8, 8}) == sim::PlaceError::None);
}

TEST_CASE("arbeitsradius: fremde partei konkurriert um wald und wasser, aber nie um felder") {
    auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    // Zwei Parteien, beide mit Kontor auf derselben Insel (Territorium hier nicht das Thema)
    w.player(1).kind = sim::PlayerKind::Human;
    w.player(2).kind = sim::PlayerKind::Human;
    sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 1);
    const sim::BuildingHandle mine = sim::placeBuilding(w, defs, kWoodcutter, {4, 4}, 1, 1);
    const sim::BuildingHandle theirs = sim::placeBuilding(w, defs, kWoodcutter, {6, 4}, 1, 2);
    CHECK(w.buildings[mine].efficiency == 100);
    CHECK(w.buildings[theirs].efficiency == 0); // Wald gehoert niemandem: wer zuerst da war, gewinnt
}

TEST_CASE("arbeitsradius: vorschau und gesetzter betrieb sagen dasselbe") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const sim::BuildingDefs bd = defs.buildingDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, false), kontor, pier) == 0); // Startkontore, keine KI
    sim::Scenario sc;
    REQUIRE(defs.loadScenario(kDemoScenario, sc));
    std::vector<sim::Command> cmds = sim::buildSettlement(w, bd, sc);
    sim::step(w, sd, cmds);
    for (u64 t = 0; t < 600; ++t) sim::step(w, sd, sim::kNoCommands);
    int checked = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].resource.active()) continue;
        // Was das Panel zeigt, muss zu dem passen, was der Tick-Durchgang geschrieben hat
        CHECK(b.efficiency == sim::resourceEfficiencyOf(w, bd, static_cast<sim::BuildingHandle>(i)));
        ++checked;
    }
    CHECK(checked >= 5);
}

// ---------------------------------------------------------------------------------------------------
// Zwischenschritt KI-Markthaeuser (Devlog 033): hubGain, Suchfenster je Hub, Erweiterungsphase,
// Lager-Rueckfall der Verarbeiter
// ---------------------------------------------------------------------------------------------------

namespace {
// KI-Def fuer die Erweiterungstests: eine einzige Regel, und die erweitert. Kein Wohnungsbau, keine
// Versorgung — so bleibt sichtbar, was allein Phase 2c tut.
sim::AiDef makeExpandAi(i32 minGain, i32 perHouses = 0, i32 atLeast = 1, i32 minRelief = 0, i32 reliefWeight = 0) {
    sim::AiDef a;
    for (sim::AiEconomyDef& e : a.economy) {
        e.thinkTicks = 10;
        e.maxPlaceTries = 4000;
        e.maxCommands = 40;
        e.reserveMoney = 0;
        e.spotSamples = 1;
    }
    sim::AiRule r;
    r.def = kMarkthaus;
    r.atLeast = atLeast;
    r.perHouses = perHouses;
    r.expand = true;
    r.minGain = minGain;
    r.minRelief = minRelief;
    r.reliefWeight = reliefWeight;
    a.rules = {r};
    return a;
}
} // namespace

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

// --- Produktionsketten (Devlog 037): Kettengebaeude nah beieinander, Stufe = Qualitaet ---------------------------

namespace {
// KI-Def fuer die Kettentests: eine einzige Regel (der Verarbeiter), alle drei Stufen gleich, Kettenradien schaltbar.
sim::AiDef makeChainAi(std::vector<i32> radii, u8 spotSamples = 2, u16 def = kMill, i32 atLeast = 1) {
    sim::AiDef a = makeBehaviourAi(false, false, spotSamples);
    for (sim::AiEconomyDef& e : a.economy) e.chainRadii = radii;
    sim::AiRule r;
    r.def = def;
    r.atLeast = atLeast;
    r.atMost = atLeast;
    r.needsInputOnIsland = true;
    a.rules = {r};
    return a;
}

// Erstes lebendes Gebaeude der Def von Partei 2, das nicht an `except` steht; nullptr wenn keins.
const sim::Building* ownBuilding(const sim::World& w, u16 def, IVec2 except = {-1, -1}) {
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (b.alive && b.owner == 2 && b.def == def && b.origin != except) return &b;
    }
    return nullptr;
}
} // namespace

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

TEST_CASE("kette: abnahme — die schwere ki stellt ihre verarbeiter dichter an die produzenten als die leichte (160er-karte, 30 min)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = static_cast<u16>(defs.buildingIndex("kontor")), pier = static_cast<u16>(defs.buildingIndex("pier"));
    struct Chains { int processors = 0, direct = 0; i64 distSum = 0; };
    // Je Verarbeiter der KI auf der Heimatinsel: Abstand zum naechsten eigenen Produzenten seines Inputs, und ob der
    // Karren ihn direkt erreicht (fetchRadius + Strassenweg) — dieselbe Frage wie `sim_headless` unter "Ketten:".
    auto measure = [&](sim::AiProfile p) {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        sim::MatchSetup m = sim::defaultMatch(sd, true);
        m.opponents[0].profile = p;
        REQUIRE(sim::setupMatch(w, sd, m, kontor, pier) == 1);
        for (u64 t = 0; t < 30 * sim::kTicksPerMinute; ++t) sim::step(w, sd, sim::kNoCommands);
        const sim::BuildingDefs bd = sd.buildings;
        const u8 home = sim::homeIslandOf(w, 2);
        sim::RoadScratch rs;
        sim::roadReach(w, bd, rs);
        std::vector<IVec2> path;
        Chains c;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (!b.alive || b.owner != 2 || b.island != home || !bd[b.def].production.processor()) continue;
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
        return c;
    };
    const Chains easy = measure({1, 1, 1}), hard = measure({3, 3, 3});
    REQUIRE(easy.processors >= 4);
    REQUIRE(hard.processors >= 4);
    // Gemessen (2026-09-05, ohne Demo-Siedlung): leicht 5 von 7 direkt, schwer 6 von 9 — die leichte KI baut kompakt und
    // ohne See, ihre Quote ist Glueck der kleinen Siedlung. Was die Stufe verspricht, ist der **Abstand**: schwer steht
    // dichter (3,3 gegen 5,1 Tiles in der Demo-Partie), und mindestens zwei Drittel ihrer Verarbeiter holen direkt.
    CHECK(hard.direct * 3 >= hard.processors * 2);
    CHECK(hard.distSum * easy.processors < easy.distSum * hard.processors);
    MESSAGE("kette: leicht " << easy.direct << "/" << easy.processors << " direkt, Abstand " << easy.distSum << "/" << easy.processors
                             << "; schwer " << hard.direct << "/" << hard.processors << " direkt, Abstand " << hard.distSum << "/" << hard.processors);
}


// --- Devlog 041: Ressourcenfelder der KI ------------------------------------------------------------------------
namespace {
// Test-Defs mit einem echten Hof: resource.tiles 12 wie in buildings.json (die Basis-Test-Defs haben 2, damit
// sieht man den Unterschied zwischen "ein Feld je Runde" und "der ganze Kranz" nicht).
std::vector<sim::BuildingDef> makeFieldDefs() {
    std::vector<sim::BuildingDef> d = makeAiDefs();
    d[kKontor].radius = 10;       // Baugebiet gross genug fuer Hof samt Kranz
    d[kFarm].resource.tiles = 12; // Ring 1 um einen 2x2-Hof sind genau zwoelf Tiles
    d[kFarm].cost.money = 80;
    d[kFarm].cost.materials = {{gWood, 4}};
    d[kField].cost.money = 5;
    return d;
}

// KI, die **nur** Hoefe baut: so gehoert jedes Feld im Ergebnis eindeutig zu dieser einen Regel.
sim::AiDef makeFieldAi(u8 fieldsPerRound, u8 fieldTarget, bool fieldRoom = false) {
    sim::AiDef a = makeTestAi();
    a.rules = {{kFarm, 1, 0, 1}};
    for (sim::AiEconomyDef& e : a.economy) {
        e.fieldsPerRound = fieldsPerRound;
        e.fieldTarget = fieldTarget;
        e.fieldRoom = fieldRoom;
    }
    return a;
}

// Eine Denkrunde der KI (Partei 2), die Commands roh zurueck.
std::vector<sim::Command> aiRound(const sim::World& w, const sim::SimDefs& sd, sim::AiState& st) {
    std::vector<sim::Command> out;
    st = sim::aiCommands(w, sd, 2, st, out);
    return out;
}

int countDef(const std::vector<sim::Command>& cmds, u16 def) {
    int n = 0;
    for (const sim::Command& c : cmds)
        if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && p->def == def) ++n;
    return n;
}
} // namespace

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
// --- M23.5: Gebaeude-Drehung ------------------------------------------------------------------------------------

namespace {
// makeTestDefs kennt nur quadratische Footprints — die Transposition zeigt sich erst an einem nicht-quadratischen.
// kHouse wird hier zur "Werft": 3x2, damit rot 1/3 wirklich ein anderes Rechteck belegen.
std::vector<sim::BuildingDef> makeRotDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    d[kHouse].residence = false; // sonst zieht die Bevoelkerung ein und der Test misst Nebensachen
    d[kHouse].footprint = {3, 2};
    return d;
}
// Tiles, die `h` belegt — direkt aus World::tiles gelesen, nicht aus der Def gerechnet.
std::vector<IVec2> occupiedTiles(const sim::World& w, sim::BuildingHandle h) {
    std::vector<IVec2> out;
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x)
            if (w.at(x, y).building == h) out.push_back({x, y});
    return out;
}
} // namespace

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
