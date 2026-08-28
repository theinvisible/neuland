#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "data/defs.h"
#include "gfx/iso.h"
#include "sim/mapgen.h"
#include "sim/world.h"

#include <cmath>

using namespace anno;

namespace {
const std::string kDefsDir = std::string(ANNO_SOURCE_DIR) + "/assets/defs";
}

TEST_CASE("world step increments tick") {
    sim::World w;
    CHECK(w.tick == 0);
    for (int i = 0; i < 10; ++i) sim::step(w);
    CHECK(w.tick == 10);
}

TEST_CASE("defs: goods und inseln laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.goods().size() >= 8);
    CHECK(defs.goodIndex("wood") >= 0);
    CHECK(defs.goodIndex("gibtsnicht") == -1);
    REQUIRE(defs.mapgen().islands.size() == 2);
    // Insel A: Getreide+Wolle, Insel B: Tabak+Zuckerrohr — Masken disjunkt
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

    REQUIRE(w1.islands.size() == 2);
    CHECK(w1.islands[0].landTiles > 200);
    CHECK(w1.islands[1].landTiles > 200);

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
