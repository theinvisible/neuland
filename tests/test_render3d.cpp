// 3D-Renderpfad (--render3d, Devlog 052): Kamera-Mathe und Gelaendenetz. Beides ist SDL-frei und haengt nur an
// der Welt — geprueft wird, was der Renderer voraussetzt: dass Bildschirm und Boden zueinander passen, dass die
// 3D-Ansicht die Karte so herum zeigt wie die 2D-Ansicht, und dass das Netz lueckenlos und deterministisch ist.
#include "test_common.h"

#include "game/terrain3d.h"
#include "gfx/camera3d.h"
#include "gfx/mesh_builder.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>
#include <vector>

using namespace neuland;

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

// Bei yaw = r * 90 Grad steht die Karte so herum wie im frueheren Sprite-Renderer bei Kartendrehung r: dort lag
// Tile +x bei Drehung 0 nach rechts-unten und +y nach links-unten, jede Vierteldrehung drehte beide Achsen weiter.
// Daran haengen Kompass, Ton-Panorama und das Laden aelterer Spielstaende (gfx::legacyIsoCameraTarget).
TEST_CASE("render3d: yaw in Vierteln entspricht der frueheren Kartendrehung") {
    for (int r = 0; r < 4; ++r) {
        const gfx::Camera3D cam = makeCam(90.f * static_cast<f32>(r));
        CHECK(cam.quarter() == r);
        Vec2 o;
        REQUIRE(cam.project({cam.target.x, 0.f, cam.target.y}, kW, kH, o));
        for (const IVec2 axis : {IVec2{1, 0}, IVec2{0, 1}}) {
            Vec2 p;
            REQUIRE(cam.project({cam.target.x + static_cast<f32>(axis.x), 0.f, cam.target.y + static_cast<f32>(axis.y)}, kW, kH, p));
            const IVec2 v = rotQuarter(axis, r);                                  // Richtung im gedrehten Gitter
            const Vec2 iso{static_cast<f32>(v.x - v.y), static_cast<f32>(v.x + v.y)}; // Iso-Projektion: x = vx - vy, y = vx + vy
            CAPTURE(r);
            CAPTURE(axis.x);
            CHECK((p.x - o.x > 0) == (iso.x > 0));
            CHECK((p.y - o.y > 0) == (iso.y > 0));
        }
    }
}

// Ein Spielstand aus der Zeit des Sprite-Renderers nennt einen Punkt in Iso-Pixeln plus die Kartendrehung. Die
// Umrechnung muss das Tile liefern, auf das die Kamera damals schaute — bei jeder Drehung.
TEST_CASE("render3d: Iso-Kamera aelterer Spielstaende wird zum Ziel-Tile") {
    const IVec2 size{160, 120};
    // Drehung 0: Tile (tx, ty) lag bei x = (tx - ty) * 32, y = (tx + ty) * 16.
    const Vec2 t0 = gfx::legacyIsoCameraTarget((40.f - 30.f) * 32.f, (40.f + 30.f) * 16.f, 0, size);
    CHECK(t0.x == doctest::Approx(40.f));
    CHECK(t0.y == doctest::Approx(30.f));
    // Mit Drehung stand im Stand der Punkt im *gedrehten* Gitter: r = 1 bildete (x, y) auf (y, W - x) ab usw.
    struct Case { int rot; Vec2 view; };
    for (const Case c : {Case{1, {30.f, 160.f - 40.f}}, Case{2, {160.f - 40.f, 120.f - 30.f}}, Case{3, {120.f - 30.f, 40.f}}}) {
        const Vec2 t = gfx::legacyIsoCameraTarget((c.view.x - c.view.y) * 32.f, (c.view.x + c.view.y) * 16.f, c.rot, size);
        CAPTURE(c.rot);
        CHECK(t.x == doctest::Approx(40.f));
        CHECK(t.y == doctest::Approx(30.f));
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

// --- Devlog 058: die Uferlinie ist die 0.5-Linie des Landanteils, nicht die Kachelkante ---------------------------

TEST_CASE("terrain3d: Land liegt auf Null, die Uferlinie auf der Kante einer geraden Kueste, Ecken sind rund") {
    const sim::World w = makeWorld({
        "~~~~~~~~~~",
        "~--------~",
        "~-sggggs-~",
        "~-gggggg-~",
        "~-gggggg-~",
        "~-gggggg-~",
        "~-sggggs-~",
        "~--------~",
        "~~~~~~~~~~",
    });
    using namespace terrain3d;
    CHECK(groundHeight(w, {4.5f, 4.5f}) == 0.f); // Gras, Kachelmitte
    CHECK(groundHeight(w, {4.0f, 4.0f}) == 0.f); // Ecke zwischen vier Landkacheln
    CHECK_FALSE(tileSurface(w, 4, 4).fine);      // mitten im Land: der alte Faecher
    CHECK(tileSurface(w, 7, 4).fine);            // an der Kueste: feines Raster
    // Gerade Kueste (Land x <= 7, Wasser ab x = 8): die Uferlinie liegt genau auf der Kachelkante, die Landkachel
    // ist in ihrer Mitte trocken und eben und faellt erst zum Rand hin als Strand ab.
    CHECK(groundHeight(w, {8.0f, 4.5f}) == doctest::Approx(kWaterY));
    CHECK(groundHeight(w, {8.0f, 4.2f}) == doctest::Approx(kWaterY));
    CHECK(groundHeight(w, {7.5f, 4.5f}) == 0.f);
    CHECK(groundHeight(w, {7.75f, 4.5f}) < 0.f);             // der Strand beginnt in der aeusseren Haelfte der Kachel ...
    CHECK(groundHeight(w, {7.75f, 4.5f}) > kWaterY * 0.25f); // ... und ist oben flach (weicher Uebergang ins ebene Land)
    CHECK(groundHeight(w, {8.25f, 4.5f}) < kWaterY);
    // Aussenecke der Insel: die Spitze der Eckkachel liegt unter Wasser, ihre Mitte bleibt trocken — die Uferlinie
    // schneidet die Ecke rund ab, statt ihr zu folgen.
    CHECK(groundHeight(w, {2.0f, 2.0f}) < kWaterY - 0.05f);
    CHECK(groundHeight(w, {2.25f, 2.25f}) > kWaterY);
    CHECK(groundHeight(w, {2.5f, 2.5f}) == 0.f);
    // Wasser: in der Kachelmitte genau die Tiefe ihrer Art, dazwischen ein Verlauf (flach -> tief ohne Stufe).
    CHECK(groundHeight(w, {1.5f, 4.5f}) == doctest::Approx(kShallowY));
    CHECK(groundHeight(w, {0.5f, 4.5f}) == doctest::Approx(kDeepY));
    CHECK(groundHeight(w, {1.0f, 4.5f}) == doctest::Approx((kShallowY + kDeepY) * 0.5f));
    CHECK(groundHeight(w, {-5.f, 3.f}) == doctest::Approx(kDeepY)); // ausserhalb der Karte

    // Innenecke: eine Bucht in einer Landflaeche. Die Ecke der Wasserkachel wird aufgefuellt (trocken), ihre Mitte bleibt nass.
    const sim::World bay = makeWorld({
        "gggggg",
        "gggggg",
        "gggggg",
        "ggg---",
        "ggg---",
        "ggg---",
    });
    CHECK(groundHeight(bay, {3.0f, 3.0f}) > kWaterY);
    CHECK(groundHeight(bay, {3.5f, 3.5f}) == doctest::Approx(kShallowY));
    CHECK(groundHeight(bay, {3.25f, 3.25f}) < kWaterY);
}

TEST_CASE("terrain3d: Fluss bleibt eine Kachel breit, Strassen und Bruecken liegen ueber dem Wasser") {
    sim::World w = makeWorld({
        "gggggggg",
        "gggggggg",
        "gggrgggg",
        "gggrgggg",
        "gggrgggg",
        "gggggggg",
        "gggggggg",
    });
    using namespace terrain3d;
    // Beide Ufer liegen auf den Kachelkanten x = 3 und x = 4, das Bett in der Mitte.
    CHECK(groundHeight(w, {3.0f, 3.5f}) == doctest::Approx(kWaterY));
    CHECK(groundHeight(w, {4.0f, 3.5f}) == doctest::Approx(kWaterY));
    CHECK(groundHeight(w, {3.5f, 3.5f}) == doctest::Approx(kRiverY));
    CHECK(groundHeight(w, {2.5f, 3.5f}) == 0.f);
    // Eine Strasse quer ueber den Fluss: am Ufer faellt der Boden zur Wasserlinie, die Strasse bleibt oben, und auf
    // der Flusskachel faehrt man auf dem Deck — nicht im Bett darunter.
    for (i32 x = 1; x <= 6; ++x) w.at(x, 3).roadOwner = 1;
    CHECK(walkHeight(w, {2.5f, 3.5f}) == doctest::Approx(kRoadLift));
    CHECK(groundHeight(w, {2.95f, 3.5f}) < -0.05f); // Strand kurz vor dem Ufer
    CHECK(walkHeight(w, {2.95f, 3.5f}) == doctest::Approx(kRoadLift));
    CHECK(walkHeight(w, {3.5f, 3.5f}) == doctest::Approx(kBridgeY + kRoadLift));
    CHECK(walkHeight(w, {2.5f, 1.5f}) == doctest::Approx(kRoadLift)); // ohne Strasse: knapp ueber dem Boden
    gfx::MeshBuilder mb;
    buildChunk(w, 0, 0, mb, {}, {{7, 9}, 8});
    for (const gfx::MeshVertex& v : mb.verts)
        if ((v.mat >> 24) == gfx::kMatPlanar) CHECK(v.y > 0.01f); // no piece of road below zero, not even the bottom of the ruts
}

namespace {

// Eine Welt mit allem, was die Form bestimmt: flaches Wasser ringsum (keine Tiefsee, damit jede Kachel ein Netz
// hat), eine Landflaeche mit Bergen, Wald, einem Fluss und einer Bucht — und in der Mitte Kacheln ohne Kueste in
// der Naehe, die beim einfachen Faecher bleiben.
sim::World mixedWorld() {
    return makeWorld({
        "--------------",
        "-sgggggfmmmm--",
        "-ggggggfmmmm--",
        "-ggrgggfmmmm--",
        "-ggrgggggggs--",
        "-ggrggggggg---",
        "-ggrggggg-----",
        "-sgrggggg--gg-",
        "--------------",
    });
}

} // namespace

TEST_CASE("terrain3d: Nachbarkacheln schliessen an gemeinsamen Kanten lueckenlos an") {
    const sim::World w = mixedWorld();
    int fine = 0, plain = 0;
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) (terrain3d::tileSurface(w, x, y).fine ? fine : plain) += 1;
    REQUIRE(fine > 20);
    REQUIRE(plain > 4); // beide Sorten kommen vor, also auch Kanten zwischen ihnen
    // Entlang jeder inneren Kante muss die Hoehe von beiden Seiten gleich sein — sonst klaffen Loecher im Netz.
    // An den Ecken bitgleich (beide Kacheln fragen denselben Knoten); sind beide fein vernetzt, auch an den
    // Zwischenknoten. Sonst rechnet die einfache Seite die Gerade zwischen ihren Ecken: gleich bis auf Rundung.
    // (Im Netz selbst stehen auch dort die Knoten — das prueft der naechste Fall.)
    auto same = [](const terrain3d::TileSurface& a, f32 ax, f32 az, const terrain3d::TileSurface& b, f32 bx, f32 bz, f32 t) {
        const f32 ha = terrain3d::heightAt(a, ax, az), hb = terrain3d::heightAt(b, bx, bz);
        const bool node = t == 0.f || t == 1.f || (a.fine && b.fine && (t == 0.25f || t == 0.5f || t == 0.75f));
        if (node) CHECK(ha == hb);
        else CHECK(ha == doctest::Approx(hb).epsilon(1e-5));
    };
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x + 1 < w.size.x; ++x) {
            const terrain3d::TileSurface a = terrain3d::tileSurface(w, x, y), b = terrain3d::tileSurface(w, x + 1, y);
            CAPTURE(x);
            CAPTURE(y);
            for (const f32 t : {0.f, 0.1f, 0.25f, 0.4f, 0.5f, 0.75f, 0.9f, 1.f}) same(a, 1.f, t, b, 0.f, t, t);
        }
    for (i32 y = 0; y + 1 < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const terrain3d::TileSurface a = terrain3d::tileSurface(w, x, y), b = terrain3d::tileSurface(w, x, y + 1);
            CAPTURE(x);
            CAPTURE(y);
            for (const f32 t : {0.f, 0.25f, 0.3f, 0.5f, 0.6f, 0.75f, 1.f}) same(a, t, 1.f, b, t, 0.f, t);
        }
    // Berge ragen auf, der Fluss ist eine Rinne unter der Wasserlinie
    CHECK(terrain3d::groundHeight(w, {9.5f, 2.5f}) > 0.4f);
    CHECK(terrain3d::groundHeight(w, {3.5f, 4.5f}) < terrain3d::kWaterY);
}

TEST_CASE("terrain3d: das Netz ist dicht — jede Kante gehoert zu genau zwei Dreiecken, auch zwischen feinen und einfachen Kacheln") {
    const sim::World w = mixedWorld();
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb);
    REQUIRE_FALSE(mb.empty());
    // Kante = ihre beiden Endpunkte, bitgenau. Trifft eine lange Kante auf mehrere kurze (T-Stoss), findet sie
    // keinen Partner und bleibt hier allein uebrig.
    struct P {
        f32 x, y, z;
        bool operator<(const P& o) const { return x != o.x ? x < o.x : (z != o.z ? z < o.z : y < o.y); }
        bool operator==(const P& o) const { return x == o.x && y == o.y && z == o.z; }
    };
    std::vector<std::pair<P, P>> edges;
    for (usize i = 0; i + 2 < mb.indices.size(); i += 3) {
        // Only the ground: the trees on it are open at the bottom. Snow is ground without a texture (Devlog 076).
        const u32 mat = mb.verts[mb.indices[i]].mat;
        if ((mat >> 24) != gfx::kMatSplat && mat != gfx::matLayer(0, gfx::kMatBox)) continue;
        for (int e = 0; e < 3; ++e) {
            const gfx::MeshVertex& a = mb.verts[mb.indices[i + static_cast<usize>(e)]];
            const gfx::MeshVertex& b = mb.verts[mb.indices[i + static_cast<usize>((e + 1) % 3)]];
            P p{a.x, a.y, a.z}, q{b.x, b.y, b.z};
            if (q < p) std::swap(p, q);
            edges.emplace_back(p, q);
        }
    }
    REQUIRE(edges.size() > 1000);
    std::sort(edges.begin(), edges.end());
    const f32 W = static_cast<f32>(w.size.x), H = static_cast<f32>(w.size.y);
    usize lonely = 0, border = 0;
    for (usize i = 0; i < edges.size();) {
        usize n = 1;
        while (i + n < edges.size() && edges[i + n] == edges[i]) ++n;
        const P& p = edges[i].first;
        const P& q = edges[i].second;
        const bool onBorder = (p.x == 0.f && q.x == 0.f) || (p.x == W && q.x == W) || (p.z == 0.f && q.z == 0.f) || (p.z == H && q.z == H);
        if (onBorder) {
            CHECK(n == 1);
            ++border;
        } else if (n != 2) {
            ++lonely;
            MESSAGE("Kante (" << p.x << ", " << p.z << ") - (" << q.x << ", " << q.z << ") kommt " << n << "-mal vor");
        }
        i += n;
    }
    CHECK(lonely == 0);
    CHECK(border > 0);
}

TEST_CASE("terrain3d: Fahrhoehe und Mausstrahl liegen auf den Dreiecken des Netzes") {
    const sim::World w = mixedWorld();
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb);
    // Hoehe des Netzes ueber (x, z): das Dreieck suchen, in dessen Grundriss der Punkt liegt.
    auto meshHeight = [&](f32 x, f32 z, f32& out) {
        for (usize i = 0; i + 2 < mb.indices.size(); i += 3) {
            const gfx::MeshVertex& a = mb.verts[mb.indices[i]];
            const gfx::MeshVertex& b = mb.verts[mb.indices[i + 1]];
            const gfx::MeshVertex& c = mb.verts[mb.indices[i + 2]];
            const f32 det = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
            if (std::abs(det) < 1e-9f) continue;
            const f32 l1 = ((b.z - c.z) * (x - c.x) + (c.x - b.x) * (z - c.z)) / det;
            const f32 l2 = ((c.z - a.z) * (x - c.x) + (a.x - c.x) * (z - c.z)) / det;
            const f32 l3 = 1.f - l1 - l2;
            if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f) continue;
            out = l1 * a.y + l2 * b.y + l3 * c.y;
            return true;
        }
        return false;
    };
    int checked = 0, onLand = 0;
    for (f32 z = 0.13f; z < 9.f; z += 0.37f)
        for (f32 x = 0.11f; x < 14.f; x += 0.41f) {
            f32 h = 0.f;
            REQUIRE(meshHeight(x, z, h));
            CAPTURE(x);
            CAPTURE(z);
            CHECK(terrain3d::groundHeight(w, {x, z}) == doctest::Approx(h).epsilon(1e-4));
            ++checked;
            // Senkrecht von oben: der Strahl trifft dieselbe Stelle; liegt das Netz dort unter Wasser, die Wasserflaeche.
            Vec2 hit;
            REQUIRE(terrain3d::rayHit(w, {x, 20.f, z}, {0, -1, 0}, hit));
            CHECK(hit.x == doctest::Approx(x));
            CHECK(hit.y == doctest::Approx(z));
            onLand += h > terrain3d::kWaterY;
        }
    CHECK(checked > 500);
    CHECK(onLand > 150);
    // Schraeg auf den Strand: der Treffer liegt auf dem Strahl und auf dem Netz. Kachel (1,2) ist Land an gerader
    // Kueste (Wasser ab x < 1); der Strahl kommt von der Landseite und trifft den Strand bei x zwischen 1 und 1.5.
    const gfx::Vec3 o{5.f, 4.f, 2.5f}, d{-1.f, -1.08f, 0.f};
    Vec2 hit;
    REQUIRE(terrain3d::rayHit(w, o, d, hit));
    const f32 t = o.x - hit.x;
    CHECK(hit.x > 1.f);
    CHECK(hit.x < 1.5f);
    CHECK(o.y + d.y * t == doctest::Approx(terrain3d::groundHeight(w, hit)).epsilon(0.01));
}

TEST_CASE("terrain3d: die Pruefsumme eines Chunks reicht zwei Kacheln ueber seinen Rand") {
    sim::World w;
    w.size = {40, 6};
    w.tiles.assign(240, {});
    for (sim::Tile& t : w.tiles) t.terrain = sim::Terrain::Grass;
    const u64 h0 = terrain3d::chunkHash(w, 0, 0); // Chunk 0 deckt x = 0..31
    gfx::MeshBuilder before, after;
    terrain3d::buildChunk(w, 0, 0, before);
    // Wasser zwei Kacheln jenseits der Grenze: Kachel 32 wird dadurch fein vernetzt, und Kachel 31 — im Chunk —
    // bekommt an der gemeinsamen Kante deren Knoten. Das Netz aendert sich, also muss es die Pruefsumme auch.
    w.at(33, 3).terrain = sim::Terrain::Water;
    CHECK(terrain3d::chunkHash(w, 0, 0) != h0);
    terrain3d::buildChunk(w, 0, 0, after);
    CHECK(after.verts.size() > before.verts.size());
    // Drei Kacheln jenseits: ohne Wirkung auf diesen Chunk.
    w.at(33, 3).terrain = sim::Terrain::Grass;
    w.at(34, 3).terrain = sim::Terrain::Water;
    CHECK(terrain3d::chunkHash(w, 0, 0) == h0);
    gfx::MeshBuilder same;
    terrain3d::buildChunk(w, 0, 0, same);
    CHECK(same.verts.size() == before.verts.size());
}

TEST_CASE("terrain3d: Baeume stehen auch auf einer abgerundeten Kuestenkachel im Trockenen") {
    // Eine einzelne Waldkachel im Wasser: die Uferlinie laeuft durch ihre Kantenmitten, nur die Mitte ist Land.
    const sim::World w = makeWorld({
        "-----",
        "-----",
        "--f--",
        "-----",
        "-----",
    });
    gfx::MeshBuilder tree;
    tree.setMaterial(gfx::matLayer(9));
    tree.cone({0, 0, 0}, 0.01f, 0.f, 0.5f, 4, gfx::rgb3(40, 100, 50)); // schlank: der Fuss zeigt, wo der Baum steht
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb, std::span<const gfx::MeshBuilder>(&tree, 1));
    usize treeVerts = 0;
    for (const gfx::MeshVertex& v : mb.verts)
        if ((v.mat >> 24) == gfx::kMatBox) {
            ++treeVerts;
            CHECK(v.y > terrain3d::kWaterY); // auch der Fuss (0.02 unter dem Boden) ist ueber der Wasserlinie
        }
    CHECK(treeVerts >= 10);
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

// Devlog 076: a range is one body that rises towards its middle, and the land in front of it stays level.
TEST_CASE("terrain3d: a mountain range rises towards its ridge, wears rock and snow, and leaves the land at its foot level") {
    sim::World w;
    w.size = {40, 24};
    w.tiles.assign(40 * 24, {});
    for (sim::Tile& t : w.tiles) t.terrain = sim::Terrain::Grass;
    for (i32 y = 6; y < 16; ++y)
        for (i32 x = 4; x < 36; ++x) w.at(x, y).terrain = sim::Terrain::Mountain;
    w.at(20, 20).terrain = sim::Terrain::Mountain; // a single rock
    using namespace terrain3d;
    // Mean height along lines parallel to the rim: higher with every tile
    auto mean = [&](f32 z) {
        f32 sum = 0.f;
        for (i32 k = 0; k < 96; ++k) sum += groundHeight(w, {8.f + 0.25f * static_cast<f32>(k), z});
        return sum / 96.f;
    };
    CHECK(mean(6.5f) > 0.1f);
    CHECK(mean(6.5f) < 0.8f); // gentle at the foot
    CHECK(mean(7.5f) > mean(6.5f) + 0.3f);
    CHECK(mean(8.5f) > mean(7.5f) + 0.3f);
    CHECK(mean(10.5f) > mean(8.5f) + 0.5f);
    f32 top = 0.f;
    for (f32 z = 6.f; z < 16.f; z += 0.25f)
        for (f32 x = 4.f; x < 36.f; x += 0.25f) top = std::max(top, groundHeight(w, {x, z}));
    CHECK(top > 3.f);
    CHECK(top < kMaxY - 0.3f); // room for what stands on it
    // Level right up to the rim: houses and roads stand at the foot without sinking into it
    for (f32 x = 4.f; x < 36.f; x += 0.25f)
        for (const f32 z : {5.f, 5.5f, 6.f, 16.f, 16.5f}) CHECK(groundHeight(w, {x, z}) == 0.f);
    CHECK(groundHeight(w, {20.5f, 20.5f}) > 0.15f);

    gfx::MeshBuilder mb;
    buildChunk(w, 0, 0, mb);
    usize rock = 0, snow = 0, meadow = 0;
    f32 lowestSnow = 100.f, highestMeadow = 0.f;
    for (const gfx::MeshVertex& v : mb.verts) {
        CHECK(v.y <= kMaxY);
        if (v.mat == gfx::matLayer(0, gfx::kMatBox)) ++snow, lowestSnow = std::min(lowestSnow, v.y);
        else if (v.mat == gfx::matSplat(0, 255, 0)) ++rock;
        else if (v.y > 0.f) ++meadow, highestMeadow = std::max(highestMeadow, v.y);
    }
    CHECK(rock > 500);
    CHECK(snow > 100);
    CHECK(meadow > 50);
    CHECK(lowestSnow > 1.5f);
    CHECK(highestMeadow < 0.8f);

    // The height depends on tiles up to kRangeReach beyond the next one: the checksum has to notice them across the border of a chunk.
    const u64 h0 = chunkHash(w, 0, 0);
    w.at(36, 10).terrain = sim::Terrain::Mountain; // five tiles beyond the border at x = 32
    CHECK(chunkHash(w, 0, 0) != h0);
    w.at(36, 10).terrain = sim::Terrain::Grass;
    w.at(37, 10).terrain = sim::Terrain::Mountain;
    CHECK(chunkHash(w, 0, 0) == h0);
}

TEST_CASE("terrain3d: reine Tiefsee baut kein Netz") {
    const sim::World w = makeWorld({"~~~~", "~~~~", "~~~~"});
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb);
    CHECK(mb.empty()); // die Bodenebene des Renderers deckt sie
}
