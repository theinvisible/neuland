// 3D-Renderpfad (--render3d, Devlog 052): Kamera-Mathe und Gelaendenetz. Beides ist SDL-frei und haengt nur an
// der Welt — geprueft wird, was der Renderer voraussetzt: dass Bildschirm und Boden zueinander passen, dass die
// 3D-Ansicht die Karte so herum zeigt wie die 2D-Ansicht, und dass das Netz lueckenlos und deterministisch ist.
#include "test_common.h"

#include "game/terrain3d.h"
#include "gfx/camera3d.h"
#include "gfx/iso.h"
#include "gfx/mesh_builder.h"

#include <cmath>

using namespace anno;

namespace {

constexpr f32 kW = 1600.f, kH = 900.f;

gfx::Camera3D makeCam(f32 yawDeg = 0.f, f32 pitchDeg = 38.f, f32 dist = 42.f) {
    gfx::Camera3D c;
    c.target = {40.f, 30.f};
    c.yaw = gfx::radians(yawDeg);
    c.pitch = gfx::radians(pitchDeg);
    c.dist = dist;
    return c;
}

// Kleine Welt aus einem Zeichenraster: '~' Tiefsee, '-' flaches Wasser, 's' Strand, 'g' Gras, 'f' Wald, 'm' Berg, 'r' Fluss.
sim::World makeWorld(std::initializer_list<const char*> rows) {
    sim::World w;
    w.size = {static_cast<i32>(std::char_traits<char>::length(*rows.begin())), static_cast<i32>(rows.size())};
    w.tiles.resize(static_cast<usize>(w.size.x) * static_cast<usize>(w.size.y));
    i32 y = 0;
    for (const char* row : rows) {
        for (i32 x = 0; x < w.size.x; ++x) {
            sim::Terrain t = sim::Terrain::DeepWater;
            switch (row[x]) {
            case '-': t = sim::Terrain::Water; break;
            case 's': t = sim::Terrain::Beach; break;
            case 'g': t = sim::Terrain::Grass; break;
            case 'f': t = sim::Terrain::Forest; break;
            case 'm': t = sim::Terrain::Mountain; break;
            case 'r': t = sim::Terrain::River; break;
            default: break;
            }
            w.at(x, y).terrain = t;
        }
        ++y;
    }
    return w;
}

} // namespace

TEST_CASE("render3d: Pixel -> Boden -> Pixel ist die Identitaet") {
    for (const f32 yaw : {0.f, 37.f, 90.f, 200.f, -110.f})
        for (const f32 pitch : {22.f, 38.f, 60.f, 85.f})
            for (const f32 dist : {6.f, 42.f, 300.f}) {
                const gfx::Camera3D cam = makeCam(yaw, pitch, dist);
                for (const Vec2 px : {Vec2{0, 0}, Vec2{kW, 0}, Vec2{kW * 0.5f, kH * 0.5f}, Vec2{123.f, 777.f}, Vec2{kW, kH}}) {
                    Vec2 tile, back;
                    REQUIRE(cam.groundHit(px, kW, kH, tile)); // bei den Neigungsgrenzen trifft jeder Bildschirmstrahl den Boden
                    REQUIRE(cam.project({tile.x, 0.f, tile.y}, kW, kH, back));
                    CHECK(back.x == doctest::Approx(px.x).epsilon(0.001).scale(kW));
                    CHECK(back.y == doctest::Approx(px.y).epsilon(0.001).scale(kH));
                }
            }
}

TEST_CASE("render3d: die Bildmitte zeigt auf das Ziel") {
    const gfx::Camera3D cam = makeCam(123.f, 50.f, 80.f);
    Vec2 tile;
    REQUIRE(cam.groundHit({kW * 0.5f, kH * 0.5f}, kW, kH, tile));
    CHECK(tile.x == doctest::Approx(cam.target.x).epsilon(0.0001));
    CHECK(tile.y == doctest::Approx(cam.target.y).epsilon(0.0001));
}

// Die 3D-Ansicht bei yaw = r * 90 Grad zeigt die Karte so herum wie die 2D-Ansicht bei Kartendrehung r: die
// Bildschirmrichtung jeder Tile-Achse hat dieselben Vorzeichen. Daran haengen Kompass, Ton-Panorama und der
// Spielstand (Game::syncCam2dFrom3d / syncCam3dFrom2d).
TEST_CASE("render3d: yaw in Vierteln entspricht der Kartendrehung") {
    for (int r = 0; r < 4; ++r) {
        const gfx::Camera3D cam = makeCam(90.f * static_cast<f32>(r));
        CHECK(cam.quarter() == r);
        const gfx::ViewRot vr{r, {64, 64}};
        Vec2 o;
        REQUIRE(cam.project({cam.target.x, 0.f, cam.target.y}, kW, kH, o));
        for (const IVec2 axis : {IVec2{1, 0}, IVec2{0, 1}}) {
            Vec2 p;
            REQUIRE(cam.project({cam.target.x + static_cast<f32>(axis.x), 0.f, cam.target.y + static_cast<f32>(axis.y)}, kW, kH, p));
            const IVec2 v = vr.rotDir(axis); // Richtung in View-Tiles
            const Vec2 iso = gfx::tileToWorld(static_cast<f32>(v.x), static_cast<f32>(v.y));
            CAPTURE(r);
            CAPTURE(axis.x);
            CHECK((p.x - o.x > 0) == (iso.x > 0));
            CHECK((p.y - o.y > 0) == (iso.y > 0));
        }
    }
}

TEST_CASE("render3d: Zoomen und Drehen halten den Bodenpunkt unter dem Pixel fest") {
    gfx::Camera3D cam = makeCam(20.f, 40.f, 50.f);
    const Vec2 px{300.f, 650.f};
    Vec2 before, after;
    REQUIRE(cam.groundHit(px, kW, kH, before));
    cam.zoomAt(0.5f, px, kW, kH);
    CHECK(cam.dist == doctest::Approx(25.f));
    REQUIRE(cam.groundHit(px, kW, kH, after));
    CHECK(after.x == doctest::Approx(before.x).epsilon(0.001));
    CHECK(after.y == doctest::Approx(before.y).epsilon(0.001));
    cam.orbit(gfx::radians(77.f), gfx::radians(-10.f), px, kW, kH);
    REQUIRE(cam.groundHit(px, kW, kH, after));
    CHECK(after.x == doctest::Approx(before.x).epsilon(0.001));
    CHECK(after.y == doctest::Approx(before.y).epsilon(0.001));
    // Grenzen: weder durch den Boden noch ueber den Horizont, Abstand bleibt im Bereich
    cam.orbit(0.f, gfx::radians(-200.f), px, kW, kH);
    CHECK(cam.pitch == doctest::Approx(gfx::Camera3D::kPitchMin));
    cam.zoomAt(1e6f, px, kW, kH);
    CHECK(cam.dist == doctest::Approx(gfx::Camera3D::kDistMax));
}

TEST_CASE("render3d: der Sichtkoerper enthaelt, was auf dem Schirm liegt, und sonst nichts") {
    const gfx::Camera3D cam = makeCam(33.f, 35.f, 60.f);
    const gfx::Frustum fr = gfx::Frustum::from(cam.viewProj(kW / kH));
    auto box = [](Vec2 t) { return std::pair{gfx::Vec3{t.x - 0.1f, -0.1f, t.y - 0.1f}, gfx::Vec3{t.x + 0.1f, 0.1f, t.y + 0.1f}}; };
    for (const Vec2 px : {Vec2{kW * 0.5f, kH * 0.5f}, Vec2{40.f, 40.f}, Vec2{kW - 40.f, kH - 40.f}}) {
        Vec2 t;
        REQUIRE(cam.groundHit(px, kW, kH, t));
        const auto [lo, hi] = box(t);
        CHECK(fr.intersectsBox(lo, hi));
    }
    for (const Vec2 px : {Vec2{-400.f, kH * 0.5f}, Vec2{kW + 400.f, kH * 0.5f}, Vec2{kW * 0.5f, kH + 400.f}}) {
        Vec2 t;
        REQUIRE(cam.groundHit(px, kW, kH, t));
        const auto [lo, hi] = box(t);
        CHECK_FALSE(fr.intersectsBox(lo, hi));
    }
    const gfx::Vec3 behind = cam.eye() - cam.forward() * 10.f; // hinter der Kamera
    CHECK_FALSE(fr.intersectsBox(behind - gfx::Vec3{0.1f, 0.1f, 0.1f}, behind + gfx::Vec3{0.1f, 0.1f, 0.1f}));
}

TEST_CASE("render3d: Footprint-Drehung bildet auf den gedrehten Footprint ab") {
    // 3x2 bei rot 1 und 3 belegt 2x3 Tiles ab demselben Ursprung — wie sim::rotFootprint.
    for (int r = 0; r < 4; ++r) {
        const gfx::Xform xf = gfx::Xform::footprint({10.f, 0.f, 20.f}, 3.f, 2.f, r);
        const f32 w = (r & 1) ? 2.f : 3.f, h = (r & 1) ? 3.f : 2.f;
        for (const Vec2 l : {Vec2{0, 0}, Vec2{3, 0}, Vec2{3, 2}, Vec2{0, 2}, Vec2{1.5f, 1.f}}) {
            const gfx::Vec3 p = xf.apply({l.x, 0.f, l.y});
            CAPTURE(r);
            CHECK(p.x >= 10.f - 1e-4f);
            CHECK(p.x <= 10.f + w + 1e-4f);
            CHECK(p.z >= 20.f - 1e-4f);
            CHECK(p.z <= 20.f + h + 1e-4f);
        }
        const gfx::Vec3 mid = xf.apply({1.5f, 0.f, 1.f}); // die Mitte bleibt die Mitte
        CHECK(mid.x == doctest::Approx(10.f + w * 0.5f));
        CHECK(mid.z == doctest::Approx(20.f + h * 0.5f));
    }
}

TEST_CASE("terrain3d: Land liegt auf Null, Wasser darunter, Ufer knapp unter der Wasserlinie") {
    const sim::World w = makeWorld({
        "~~~~~~~~",
        "~------~",
        "~-sggs-~",
        "~-gggg-~",
        "~-gggg-~",
        "~-sggs-~",
        "~------~",
        "~~~~~~~~",
    });
    using namespace terrain3d;
    CHECK(groundHeight(w, {3.5f, 3.5f}) == doctest::Approx(0.f)); // Gras, Kachelmitte
    CHECK(groundHeight(w, {4.0f, 4.0f}) == doctest::Approx(0.f)); // Ecke zwischen vier Landkacheln
    CHECK(groundHeight(w, {2.5f, 2.5f}) > kWaterY);               // Strand an der Inselecke: die Mitte bleibt trocken
    CHECK(groundHeight(w, {2.0f, 2.0f}) == doctest::Approx(kShoreY)); // seine Aussenecke taucht ein
    CHECK(kShoreY < kWaterY);
    CHECK(kDryY > kWaterY);
    // Kachel an gerader Kueste: eben, von 0 an der Landseite bis kShoreY an der Wasserkante — die Uferlinie laeuft gerade
    CHECK(groundHeight(w, {5.0f, 3.5f}) == doctest::Approx(0.f));
    CHECK(groundHeight(w, {5.5f, 3.5f}) == doctest::Approx(kShoreY * 0.5f));
    CHECK(groundHeight(w, {5.5f, 3.2f}) == doctest::Approx(kShoreY * 0.5f));
    CHECK(groundHeight(w, {6.0f, 3.5f}) == doctest::Approx(kShoreY));
    // flaches Wasser: faellt vom Ufer zur Tiefsee hin ab
    CHECK(groundHeight(w, {1.5f, 3.5f}) < kShoreY);
    CHECK(groundHeight(w, {1.5f, 3.5f}) > kDeepY);
    CHECK(groundHeight(w, {0.5f, 0.5f}) == doctest::Approx(kDeepY));
    CHECK(groundHeight(w, {-5.f, 3.f}) == doctest::Approx(kDeepY)); // ausserhalb der Karte
}

TEST_CASE("terrain3d: Nachbarkacheln schliessen an gemeinsamen Kanten lueckenlos an") {
    const sim::World w = makeWorld({
        "~~~~~~~~~",
        "~-sgfmm-~",
        "~-grfmm-~",
        "~-srggs-~",
        "~-------~",
    });
    // Entlang jeder inneren Kante muss die Hoehe von beiden Seiten gleich sein — sonst klaffen Loecher im Netz.
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x + 1 < w.size.x; ++x)
            for (const f32 t : {0.f, 0.25f, 0.5f, 0.9f, 1.f}) {
                const f32 a = terrain3d::heightAt(terrain3d::tileShape(w, x, y), 1.f, t);
                const f32 b = terrain3d::heightAt(terrain3d::tileShape(w, x + 1, y), 0.f, t);
                CAPTURE(x);
                CAPTURE(y);
                CHECK(a == doctest::Approx(b));
            }
    for (i32 y = 0; y + 1 < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x)
            for (const f32 t : {0.f, 0.3f, 0.5f, 1.f}) {
                const f32 a = terrain3d::heightAt(terrain3d::tileShape(w, x, y), t, 1.f);
                const f32 b = terrain3d::heightAt(terrain3d::tileShape(w, x, y + 1), t, 0.f);
                CHECK(a == doctest::Approx(b));
            }
    // Berge ragen auf, der Fluss ist eine Rinne unter der Wasserlinie
    CHECK(terrain3d::groundHeight(w, {5.5f, 1.5f}) > 0.4f);
    CHECK(terrain3d::groundHeight(w, {3.5f, 2.5f}) < terrain3d::kWaterY);
}

TEST_CASE("terrain3d: Chunk-Netz ist deterministisch, gueltig und folgt der Pruefsumme") {
    sim::World w = makeWorld({
        "~~~~~~~~",
        "~-sggf-~",
        "~-gggf-~",
        "~-gggg-~",
        "~------~",
        "~~~~~~~~",
    });
    gfx::MeshBuilder a, b;
    terrain3d::buildChunk(w, 0, 0, a);
    terrain3d::buildChunk(w, 0, 0, b);
    REQUIRE_FALSE(a.empty());
    REQUIRE(a.verts.size() == b.verts.size());
    REQUIRE(a.indices == b.indices);
    CHECK(a.indices.size() % 3 == 0);
    for (const u32 i : a.indices) REQUIRE(i < a.verts.size());
    for (usize i = 0; i < a.verts.size(); ++i) {
        const gfx::MeshVertex& v = a.verts[i];
        REQUIRE(std::isfinite(v.x + v.y + v.z));
        CHECK(v.y >= terrain3d::kDeepY - 1e-4f);
        CHECK(v.y <= terrain3d::kMaxY); // die Culling-Box des Chunks haelt
        CHECK(v.color == b.verts[i].color);
    }

    // Eine Strasse und ein gerodeter Wald aendern Pruefsumme und Netz; ein Chunk ausserhalb der Karte ist leer.
    const u64 h0 = terrain3d::chunkHash(w, 0, 0);
    w.at(3, 3).roadOwner = 1;
    const u64 h1 = terrain3d::chunkHash(w, 0, 0);
    CHECK(h1 != h0);
    gfx::MeshBuilder road;
    terrain3d::buildChunk(w, 0, 0, road);
    CHECK(road.indices.size() > a.indices.size());
    w.at(5, 1).terrain = sim::Terrain::Grass;
    CHECK(terrain3d::chunkHash(w, 0, 0) != h1);
    gfx::MeshBuilder cleared;
    terrain3d::buildChunk(w, 0, 0, cleared);
    CHECK(cleared.indices.size() < road.indices.size()); // die Baeume sind weg
    gfx::MeshBuilder outside;
    terrain3d::buildChunk(w, 3, 3, outside);
    CHECK(outside.empty());
}

TEST_CASE("terrain3d: reine Tiefsee baut kein Netz") {
    const sim::World w = makeWorld({"~~~~", "~~~~", "~~~~"});
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb);
    CHECK(mb.empty()); // die Bodenebene des Renderers deckt sie
}
