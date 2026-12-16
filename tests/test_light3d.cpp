// Licht, Schatten und Texturen der 3D-Szene (Devlog 056). Alles hier ist SDL-frei: das Datenformat (materials,
// light, tex in models.json), der Texturgenerator, der Ausschnitt der Schattenkarte und die Materialangaben in den
// Netzen. Geprueft wird, was der Shader voraussetzt — nahtlose, im Mittel neutrale Kacheln; eine Schattenkarte, in
// der alles Sichtbare samt seinen Schattenwerfern liegt und die beim Schieben der Kamera nicht flimmert.
#include "test_common.h"

#include "data/model_defs.h"
#include "game/terrain3d.h"
#include "gfx/model_mesh.h"
#include "gfx/shadow_fit.h"
#include "gfx/texture_gen.h"

#include <cmath>
#include <fstream>
#include <iterator>

using namespace neuland;

namespace {

data::ModelDefs parse(const char* text, std::vector<std::string>* warningsOut = nullptr) {
    data::ModelDefs out;
    std::vector<std::string> warnings;
    CHECK(data::parseModels(text, out, warnings));
    if (warningsOut) *warningsOut = warnings;
    return out;
}

data::MaterialDef material(data::MaterialPattern pattern, i32 cu, i32 cv, f32 su = 1.f, f32 sv = 1.f) {
    data::MaterialDef m;
    m.id = "t";
    m.pattern = pattern;
    m.count[0] = cu;
    m.count[1] = cv;
    m.size[0] = su;
    m.size[1] = sv;
    m.strength = 0.3f;
    m.seed = 5;
    return m;
}

constexpr u32 kindOf(u32 mat) { return mat >> 24; }
constexpr u32 layerOf(u32 mat) { return mat & 0xFFu; }

} // namespace

TEST_CASE("materials: Parser — Muster, Groessen, feste Gelaende-Schichten, kaputte Eintraege") {
    std::vector<std::string> warn;
    const data::ModelDefs d = parse(R"({
        "materials": {
            "_": "Kommentar",
            "brick": { "pattern": "bricks", "size": [0.8, 0.4], "count": [5, 12], "gap": 0.2, "strength": 0.3, "seed": 7 },
            "terrain:rock": { "pattern": "noise", "size": 3, "count": 6, "octaves": 9, "strength": 2.0 },
            "kaputt": { "pattern": "karo" },
            "zu_klein": { "size": 0 },
            "falsch": { "count": "viele" }
        },
        "models": {} })", &warn);
    // Die vier Gelaende-Schichten stehen immer vorn, in fester Reihenfolge — auch die, die die Datei nicht nennt.
    REQUIRE(d.materials.size() == 5);
    for (usize i = 0; i < std::size(data::kTerrainMaterials); ++i) CHECK(d.materials[i].id == data::kTerrainMaterials[i]);
    CHECK(d.layerOf("terrain:grass") == 1);
    CHECK(d.layerOf("terrain:rock") == 3);
    CHECK(d.layerOf("brick") == 5);
    CHECK(d.layerOf("gibtsnicht") == 0);
    CHECK(d.materials[0].strength == 0.f); // nicht genannt: bleibt neutral
    const data::MaterialDef& rock = d.materials[2];
    CHECK(rock.size[0] == 3.f);
    CHECK(rock.size[1] == 3.f); // eine Zahl gilt fuer beide Richtungen
    CHECK(rock.count[0] == 6);
    CHECK(rock.octaves == 6);     // auf den gueltigen Bereich begrenzt
    CHECK(rock.strength == 1.f);
    const data::MaterialDef& brick = d.materials[4];
    CHECK(brick.pattern == data::MaterialPattern::Bricks);
    CHECK(brick.size[1] == doctest::Approx(0.4f));
    CHECK(brick.count[1] == 12);
    CHECK(brick.seed == 7);
    CHECK(warn.size() == 3); // karo, size 0, count "viele" — jedes kostet nur sich selbst
}

TEST_CASE("materials: tex am Teil, aus der Palette und fuer die Zweitfarbe") {
    std::vector<std::string> warn;
    const data::ModelDefs d = parse(R"({
        "materials": { "wall": { "strength": 0.2 }, "roof": { "pattern": "shingles", "strength": 0.3 }, "wood": { "pattern": "planks", "strength": 0.3 } },
        "palette": { "timber": { "color": "#604020", "tex": "wood" }, "plain": "#808080", "schief": { "color": "#101010", "tex": "nix" } },
        "models": { "m": { "parts": [
            { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#d0c0a0", "tex": "wall" },
            { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#d0c0a0", "top": "plain", "tex": "wall" },
            { "gable": [0, 0, 1, 1], "y": [1, 2], "color": "#a04030", "end": "#d0c0a0", "tex": ["roof", "wall"] },
            { "box": [0, 0, 1, 1], "y": [0, 1], "color": "timber" },
            { "box": [0, 0, 1, 1], "y": [0, 1], "color": "timber", "tex": "none" },
            { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff", "tex": "gibtsnicht" }
        ] } } })", &warn);
    const u8 wall = d.layerOf("wall"), roof = d.layerOf("roof"), wood = d.layerOf("wood");
    REQUIRE(wall != 0);
    REQUIRE(roof != 0);
    REQUIRE(wood != 0);
    REQUIRE(d.models.size() == 1);
    const std::vector<data::ModelPart>& p = d.models[0].parts;
    REQUIRE(p.size() == 5); // das Teil mit dem unbekannten Material faellt weg — ein Tippfehler soll auffallen
    CHECK(p[0].color.tex == wall);
    CHECK(p[0].color2.tex == wall); // keine eigene Zweitfarbe: der Deckel traegt dasselbe
    CHECK(p[1].color.tex == wall);
    CHECK(p[1].color2.tex == 0); // eigene Zweitfarbe ohne Material
    CHECK(p[2].color.tex == roof);
    CHECK(p[2].color2.tex == wall); // Giebeldreieck: das Material der Wand
    CHECK(p[3].color.tex == wood);  // die Palettenfarbe bringt es mit
    CHECK(p[4].color.tex == 0);     // "none" nimmt es wieder weg
    CHECK(warn.size() == 2);        // Palette "schief", Teil "gibtsnicht"

    // Im Netz: Waende und Deckel eines Quaders tragen je ihr Material, die Art ist "in der Flaeche" (kMatAuto).
    gfx::MeshBuilder mb;
    gfx::buildParts(std::span<const data::ModelPart>(p).subspan(1, 1), nullptr, mb);
    REQUIRE(mb.verts.size() == 20); // vier Waende, ein Deckel
    for (usize i = 0; i < 16; ++i) CHECK(mb.verts[i].mat == gfx::matLayer(wall));
    for (usize i = 16; i < 20; ++i) CHECK(mb.verts[i].mat == 0u);
    gfx::MeshBuilder roofMesh;
    gfx::buildParts(std::span<const data::ModelPart>(p).subspan(2, 1), nullptr, roofMesh);
    REQUIRE(roofMesh.verts.size() == 14); // zwei Dachflaechen, zwei Giebeldreiecke
    for (usize i = 0; i < 8; ++i) CHECK(roofMesh.verts[i].mat == gfx::matLayer(roof));
    for (usize i = 8; i < 14; ++i) CHECK(roofMesh.verts[i].mat == gfx::matLayer(wall));
    CHECK(roofMesh.mat == 0u); // der Builder ist danach wieder neutral
}

TEST_CASE("materials: light — Sonne, Streulicht, Schattenstaerke; Unsinn laesst die Vorgabe stehen") {
    std::vector<std::string> warn;
    const data::ModelDefs d = parse(R"({ "light": { "sun_dir": [-1, 2, 0.5], "sun": [0.9, 0.8, 0.7], "sky": [0.4, 0.5, 0.6], "shadow": 0.5 }, "models": {} })", &warn);
    CHECK(warn.empty());
    CHECK(d.light.sunDir[0] == -1.f);
    CHECK(d.light.sunDir[1] == 2.f);
    CHECK(d.light.sun[1] == doctest::Approx(0.8f));
    CHECK(d.light.sky[2] == doctest::Approx(0.6f));
    CHECK(d.light.shadow == 0.5f);
    const data::LightDef def;
    CHECK(d.light.ground[0] == def.ground[0]); // nicht genannt: Vorgabe

    // Eine Sonne unter dem Horizont gibt weder Licht noch eine Schattenkarte.
    const data::ModelDefs bad = parse(R"({ "light": { "sun_dir": [1, -1, 0], "sun": [1, 2], "shadow": "viel" }, "models": {} })", &warn);
    CHECK(warn.size() == 3);
    CHECK(bad.light.sunDir[1] == def.sunDir[1]);
    CHECK(bad.light.sun[0] == def.sun[0]);
    CHECK(bad.light.shadow == def.shadow);
}

TEST_CASE("texture_gen: jede Kachel ist nahtlos, im Mittel neutral, nicht flach und deterministisch") {
    using data::MaterialPattern;
    constexpr u32 kSize = 64;
    const data::MaterialDef defs[] = {
        material(MaterialPattern::Noise, 6, 6),     material(MaterialPattern::Noise, 20, 3), material(MaterialPattern::Bricks, 4, 8),
        material(MaterialPattern::Bricks, 3, 5),    material(MaterialPattern::Shingles, 5, 6), material(MaterialPattern::Planks, 2, 5, 1.2f, 0.8f),
        material(MaterialPattern::Cobble, 6, 6),    material(MaterialPattern::Rows, 4, 6),       material(MaterialPattern::Gravel, 11, 11),  material(MaterialPattern::Meadow, 17, 17),
        material(MaterialPattern::Sand, 3, 14),     material(MaterialPattern::Rock, 5, 5),
    };
    for (const data::MaterialDef& m : defs) {
        CAPTURE(static_cast<int>(m.pattern));
        CAPTURE(m.count[0]);
        std::vector<u8> a(kSize * kSize), b(kSize * kSize);
        gfx::generateMaterial(m, kSize, a);
        gfx::generateMaterial(m, kSize, b);
        CHECK(a == b);
        u64 sum = 0;
        int lo = 255, hi = 0;
        for (const u8 v : a) {
            sum += v;
            lo = std::min<int>(lo, v);
            hi = std::max<int>(hi, v);
        }
        const f64 mean = static_cast<f64>(sum) / static_cast<f64>(a.size());
        CHECK(mean == doctest::Approx(127.5).epsilon(0.03)); // die Textur aendert die Struktur, nicht die Helligkeit
        CHECK(hi - lo > 120);                                // der Bereich ist ausgenutzt: `strength` traegt allein die Staerke
        CHECK((lo == 0 || hi == 255));
        // Nahtlos: der Sprung ueber den Rand ist nicht groesser als die groessten Spruenge im Inneren. Bei Mustern aus
        // Zellen ist der Rand selbst eine Fuge wie jede andere und darf zufaellig die kraeftigste sein — daher der
        // kleine Zuschlag; ein Muster, das nicht aufgeht, laege bei Rauschen um ein Vielfaches darueber.
        auto at = [&](u32 x, u32 y) { return static_cast<int>(a[(y % kSize) * kSize + (x % kSize)]); };
        int inner = 0, seam = 0;
        for (u32 y = 0; y < kSize; ++y)
            for (u32 x = 0; x + 1 < kSize; ++x) {
                inner = std::max(inner, std::abs(at(x, y) - at(x + 1, y)));
                inner = std::max(inner, std::abs(at(y, x) - at(y, x + 1)));
            }
        for (u32 k = 0; k < kSize; ++k) {
            seam = std::max(seam, std::abs(at(kSize - 1, k) - at(0, k)));
            seam = std::max(seam, std::abs(at(k, kSize - 1) - at(k, 0)));
        }
        CHECK(seam <= inner + inner / 8 + 4);
    }
    // Ein anderer Seed gibt ein anderes Bild.
    data::MaterialDef m = material(MaterialPattern::Cobble, 6, 6);
    std::vector<u8> a(kSize * kSize), b(kSize * kSize);
    gfx::generateMaterial(m, kSize, a);
    m.seed = 6;
    gfx::generateMaterial(m, kSize, b);
    CHECK(a != b);
}

TEST_CASE("texture_gen: Atlas — Schicht 0 neutral, Stufen bis 1x1, je Schicht Wiederholung und Staerke") {
    std::vector<data::MaterialDef> defs(5);
    for (usize i = 0; i < 4; ++i) defs[i].id = std::string(data::kTerrainMaterials[i]); // nie genannt: Staerke 0
    defs[4] = material(data::MaterialPattern::Bricks, 4, 8, 0.5f, 2.f);
    const gfx::MaterialAtlas a = gfx::buildMaterialAtlas(defs, 32);
    CHECK(a.size == 32);
    REQUIRE(a.layers == 6);
    REQUIRE(a.mips.size() == 6); // 32, 16, 8, 4, 2, 1
    for (usize l = 0; l < a.mips.size(); ++l) CHECK(a.mips[l].size() == static_cast<usize>(32 >> l) * (32 >> l) * 6);
    for (usize i = 0; i < 5u * 32u * 32u; ++i) REQUIRE(a.mips[0][i] == 128); // Schicht 0 und die vier ungenannten
    CHECK(a.mips.back()[0] == 128);
    CHECK(std::abs(static_cast<int>(a.mips.back()[5]) - 128) <= 6); // ganz verkleinert bleibt der Mittelwert
    REQUIRE(a.info.size() == 6);
    CHECK(a.info[0].strength == 0.f);
    CHECK(a.info[1].strength == 0.f);
    CHECK(a.info[5].scaleU == doctest::Approx(2.f));
    CHECK(a.info[5].scaleV == doctest::Approx(0.5f));
    CHECK(a.info[5].strength == doctest::Approx(0.3f));
    // Ohne ein einziges Material sind trotzdem die fuenf Schichten da, die der Shader erwartet.
    CHECK(gfx::buildMaterialAtlas({}, 4).layers == 5);
}

TEST_CASE("shadow: die Karte enthaelt alles Sichtbare und was darueber Schatten wirft") {
    const gfx::Vec3 sun{-0.62f, 0.72f, 0.30f};
    constexpr f32 kW = 1600.f, kH = 900.f, kFloor = terrain3d::kSeaFloorY, kTop = terrain3d::kMaxY;
    for (const f32 yaw : {0.f, 70.f, 200.f})
        for (const f32 pitch : {22.f, 38.f, 85.f})
            for (const f32 dist : {6.f, 42.f, 300.f}) {
                CAPTURE(yaw);
                CAPTURE(pitch);
                CAPTURE(dist);
                gfx::Camera3D cam;
                cam.target = {120.f, 80.f};
                cam.yaw = gfx::radians(yaw);
                cam.pitch = gfx::radians(pitch);
                cam.dist = dist;
                const f32 range = dist * 3.2f;
                std::vector<gfx::Vec3> pts;
                gfx::shadowReceivers(cam, kW, kH, range, kFloor, kTop, pts);
                REQUIRE(pts.size() >= 4);
                const gfx::ShadowFit fit = gfx::fitShadow(sun, pts, kTop - kFloor, 2048);
                REQUIRE(fit.valid);
                CHECK(fit.texelWorld > 0.f);
                auto inside = [&](gfx::Vec3 p) {
                    const gfx::Vec4 c = gfx::transform(fit.viewProj, p);
                    return c.w == doctest::Approx(1.f) && std::abs(c.x) <= 1.f && std::abs(c.y) <= 1.f && c.z >= 0.f && c.z <= 1.f;
                };
                // Jeder Bildpunkt, auf jeder Hoehe der Schicht, soweit er innerhalb der Reichweite liegt ...
                const gfx::Vec3 toSun = gfx::normalize(sun);
                for (const f32 py : {0.f, 0.33f, 0.71f, 1.f})
                    for (const f32 px : {0.f, 0.4f, 1.f})
                        for (const f32 y : {kFloor, 0.f, 1.5f, kTop}) {
                            const gfx::Ray3 r = cam.ray({px * kW, py * kH}, kW, kH);
                            const f32 t = (y - r.origin.y) / r.dir.y;
                            if (t <= 0.f || t > range) continue; // hinter dem Auge bzw. jenseits der Schattenkarte
                            const gfx::Vec3 p = r.origin + r.dir * t;
                            CHECK(inside(p));
                            // ... und alles, was von dort Richtung Sonne noch in der Schicht steht.
                            CHECK(inside(p + toSun * ((kTop - p.y) / toSun.y)));
                        }
            }
    // Ohne Empfaenger oder mit einer Sonne am Horizont gibt es keine Karte.
    CHECK_FALSE(gfx::fitShadow(sun, {}, 4.f, 2048).valid);
    const gfx::Vec3 one[1] = {{1.f, 0.f, 1.f}};
    CHECK_FALSE(gfx::fitShadow({1.f, 0.f, 0.f}, one, 4.f, 2048).valid);
}

TEST_CASE("shadow: beim Schieben der Kamera bleibt das Texelraster an der Welt haften") {
    const gfx::Vec3 sun{-0.62f, 0.72f, 0.30f};
    constexpr u32 kMap = 2048;
    gfx::Camera3D cam;
    cam.target = {60.f, 40.f};
    std::vector<gfx::Vec3> pts;
    gfx::shadowReceivers(cam, 1600.f, 900.f, cam.dist * 3.2f, terrain3d::kSeaFloorY, terrain3d::kMaxY, pts);
    const gfx::ShadowFit a = gfx::fitShadow(sun, pts, 4.f, kMap);
    REQUIRE(a.valid);
    const gfx::Vec3 probe{58.3f, 0.4f, 37.9f};
    auto texel = [&](const gfx::ShadowFit& f) {
        const gfx::Vec4 c = gfx::transform(f.viewProj, probe);
        return Vec2{(c.x * 0.5f + 0.5f) * kMap, (0.5f - c.y * 0.5f) * kMap};
    };
    const Vec2 ta = texel(a);
    for (const Vec2 step : {Vec2{0.37f, 0.f}, Vec2{-1.913f, 2.441f}, Vec2{5.5f, -3.21f}}) {
        cam.target = Vec2{60.f, 40.f} + step;
        gfx::shadowReceivers(cam, 1600.f, 900.f, cam.dist * 3.2f, terrain3d::kSeaFloorY, terrain3d::kMaxY, pts);
        const gfx::ShadowFit b = gfx::fitShadow(sun, pts, 4.f, kMap);
        REQUIRE(b.valid);
        CHECK(b.texelWorld == doctest::Approx(a.texelWorld)); // derselbe Ausschnitt, nur verschoben
        // Derselbe Weltpunkt landet um eine ganze Zahl Texel versetzt: seine Schattenkante sieht gleich aus.
        const Vec2 tb = texel(b);
        const f32 dx = tb.x - ta.x, dy = tb.y - ta.y;
        CHECK(std::abs(dx - std::round(dx)) < 0.02f);
        CHECK(std::abs(dy - std::round(dy)) < 0.02f);
    }
}

TEST_CASE("terrain3d: der Boden traegt die Gewichte seiner Schichten, Strassen und Baeume ihr Material") {
    sim::World w;
    w.size = {6, 3};
    w.tiles.assign(18, {});
    // Zeile 0..2: Gras | Gras | Strand | Strand | Berg | Wald
    constexpr sim::Terrain kCols[6] = {sim::Terrain::Grass, sim::Terrain::Grass, sim::Terrain::Beach, sim::Terrain::Beach, sim::Terrain::Mountain, sim::Terrain::Forest};
    for (i32 y = 0; y < 3; ++y)
        for (i32 x = 0; x < 6; ++x) w.at(x, y).terrain = kCols[x];
    w.at(0, 1).roadOwner = 1;
    gfx::MeshBuilder tree;
    tree.setMaterial(gfx::matLayer(9));
    tree.cone({0, 0, 0}, 0.2f, 0.f, 0.8f, 6, gfx::rgb3(40, 100, 50));
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb, std::span<const gfx::MeshBuilder>(&tree, 1), {7, 8});

    // Die Mitte jeder Kachel gehoert ganz ihrer Schicht; an der Kante zwischen Gras und Strand steht die Mischung.
    auto centerMat = [&](i32 tx) {
        for (const gfx::MeshVertex& v : mb.verts)
            if (kindOf(v.mat) == gfx::kMatSplat && std::abs(v.x - (static_cast<f32>(tx) + 0.5f)) < 1e-4f && std::abs(v.z - 1.5f) < 1e-4f) return v.mat;
        return ~0u;
    };
    CHECK(centerMat(0) == gfx::matSplat(0, 0, 0));   // Gras: der Rest zu 255
    CHECK(centerMat(2) == gfx::matSplat(255, 0, 0)); // Sand
    CHECK(centerMat(4) == gfx::matSplat(0, 255, 0)); // Fels
    CHECK(centerMat(5) == gfx::matSplat(0, 0, 255)); // Waldboden
    bool mixed = false, pureGrassCorner = false;
    for (const gfx::MeshVertex& v : mb.verts) {
        if (kindOf(v.mat) != gfx::kMatSplat || std::abs(v.z - 1.f) > 1e-4f) continue;
        if (std::abs(v.x - 2.f) < 1e-4f) { // Ecke zwischen zwei Gras- und zwei Strandkacheln
            CHECK(v.mat == gfx::matSplat(128, 0, 0));
            mixed = true;
        }
        if (std::abs(v.x - 1.f) < 1e-4f) { // Ecke mitten im Gras
            CHECK(v.mat == gfx::matSplat(0, 0, 0));
            pureGrassCorner = true;
        }
    }
    CHECK(mixed);
    CHECK(pureGrassCorner);

    // Strasse: Pflaster in der Bodenebene. Baeume: ihr Material, aber entlang der Achsen (Weltkoordinaten).
    usize road = 0, trees = 0;
    for (const gfx::MeshVertex& v : mb.verts) {
        if (kindOf(v.mat) == gfx::kMatPlanar) {
            CHECK(layerOf(v.mat) == 7);
            ++road;
        } else if (kindOf(v.mat) == gfx::kMatBox) {
            CHECK(layerOf(v.mat) == 9);
            ++trees;
        } else {
            CHECK(kindOf(v.mat) == gfx::kMatSplat);
        }
    }
    CHECK(road > 12);   // one piece of road without neighbours: a round patch (Devlog 071)
    CHECK(trees >= 14); // mindestens zwei Baeume auf der einen Waldspalte

    // Bruecke: Bohlen quer zur Fahrtrichtung (u und v getauscht, wenn die Strasse entlang x laeuft).
    for (i32 x = 0; x < 6; ++x) w.at(x, 2).terrain = x == 1 ? sim::Terrain::River : sim::Terrain::Grass;
    w.at(0, 2).roadOwner = w.at(1, 2).roadOwner = w.at(2, 2).roadOwner = 1;
    gfx::MeshBuilder br;
    terrain3d::buildChunk(w, 0, 0, br, {}, {{7, 6}, 8});
    bool bridge = false;
    for (const gfx::MeshVertex& v : br.verts)
        if (kindOf(v.mat) == gfx::kMatPlanar && layerOf(v.mat) == 8) {
            CHECK(v.mat == gfx::matLayer(8, gfx::kMatPlanar, true));
            bridge = true;
        }
    CHECK(bridge);
}

TEST_CASE("materials: assets/defs/models.json — Gelaende, Strasse und Bruecke haben eine Textur, das Licht steht") {
    std::ifstream f(kDefsDir + "/models.json", std::ios::binary);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(text, md, warn, data::meshLoaderFromDir(kDefsDir + "/../models")));
    CHECK(warn.empty());
    for (const char* id : {"terrain:grass", "terrain:sand", "terrain:rock", "terrain:forest", "terrain:road", "terrain:bridge"}) {
        CAPTURE(id);
        const u8 layer = md.layerOf(id);
        REQUIRE(layer != 0);
        CHECK(md.materials[layer - 1u].strength > 0.f);
    }
    CHECK(md.materials.size() <= data::kMaxMaterials);
    CHECK(md.light.sunDir[1] > 0.3f); // hoch genug: bei einer flachen Sonne reichen die Schatten ueber die halbe Insel
    CHECK(md.light.shadow > 0.f);
    // Jedes Gebaeude zeigt irgendwo eine Textur — ein neues Modell ohne ein einziges "tex" faellt hier auf.
    usize textured = 0, buildings = 0;
    for (const data::ModelDef& m : md.models) {
        if (m.id.rfind("unit:", 0) == 0) continue; // Laeufer und Karren sind zu klein dafuer
        ++buildings;
        bool any = false;
        for (const data::ModelPart& p : m.parts) any = any || p.color.tex != 0 || p.color2.tex != 0;
        for (const data::ModelMeshPart& p : m.mesh) // Netze aus Blender (Devlog 060): Material ueber "colors"
            for (const data::ModelMeshSurface& sf : p.surfaces) any = any || sf.color.tex != 0;
        CHECK_MESSAGE(any, "Modell '" << m.id << "' traegt kein Material");
        textured += any;
    }
    CHECK(textured == buildings);
    // Der Atlas daraus: jede genannte Schicht ist erzeugt (nicht mehr das neutrale Grau).
    const gfx::MaterialAtlas atlas = gfx::buildMaterialAtlas(md.materials, 32);
    REQUIRE(atlas.layers == md.materials.size() + 1);
    for (u32 l = 1; l < atlas.layers; ++l) {
        bool flat = true;
        for (usize i = 0; i < 32u * 32u; ++i) flat = flat && atlas.mips[0][l * 32u * 32u + i] == 128;
        CHECK_FALSE(flat);
    }
}
