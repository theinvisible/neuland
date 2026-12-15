// Netze aus Blender (Devlog 060): der glTF-Leser (data/mesh_asset.h), der Weg von "mesh" in models.json zu den
// Teilen eines Modells, das Mischen der Stuetzstellen im Renderer — und die beiden echten Dateien, Karren und
// Einwohner. Alles SDL-frei.
#include "test_common.h"

#include "data/mesh_asset.h"
#include "data/model_defs.h"
#include "gfx/model_mesh.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

using namespace neuland;
using gfx::Vec3;

namespace {

void put32(std::vector<u8>& out, u32 v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<u8>(v >> (8 * i)));
}
void putF(std::vector<u8>& out, f32 v) {
    u32 bits;
    std::memcpy(&bits, &v, 4);
    put32(out, bits);
}

std::vector<u8> glb(std::string json, std::vector<u8> bin) {
    while (json.size() % 4) json.push_back(' ');
    while (bin.size() % 4) bin.push_back(0);
    std::vector<u8> out;
    put32(out, 0x46546C67u);
    put32(out, 2);
    put32(out, static_cast<u32>(12 + 8 + json.size() + 8 + bin.size()));
    put32(out, static_cast<u32>(json.size()));
    put32(out, 0x4E4F534Au);
    for (const char ch : json) out.push_back(static_cast<u8>(ch));
    put32(out, static_cast<u32>(bin.size()));
    put32(out, 0x004E4942u);
    out.insert(out.end(), bin.begin(), bin.end());
    return out;
}

// Ein Dreieck (0,0,0)-(1,0,0)-(0,1,0), zweimal benutzt: am Knoten "arm" (Kind von "root", dreht sich im Clip um z
// von 0 auf 90 Grad, waehrend "root" um 2 nach oben wandert) und am stillen Knoten "still" bei z = 3.
std::vector<u8> testBin() {
    std::vector<u8> b;
    for (const f32 v : {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f}) putF(b, v); // 0: Ecken
    for (const u8 v : {u8{0}, u8{0}, u8{1}, u8{0}, u8{2}, u8{0}, u8{0}, u8{0}}) b.push_back(v); // 36: Indizes (u16) + Fuellung
    for (const f32 v : {0.f, 1.f}) putF(b, v);                                  // 44: Zeiten
    for (const f32 v : {0.f, 0.f, 0.f, 0.f, 2.f, 0.f}) putF(b, v);              // 52: Lage von root
    for (const f32 v : {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.70710678f, 0.70710678f}) putF(b, v); // 76: Drehung von arm
    return b;
}
const char* kTestJson = R"({
  "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [2, 1]}],
  "nodes": [{"name": "arm", "mesh": 0, "translation": [1, 0, 0]},
            {"name": "still", "mesh": 1, "translation": [0, 0, 3]},
            {"name": "root", "children": [0]}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1, "material": 0}]},
             {"primitives": [{"attributes": {"POSITION": 0}, "indices": 1, "material": 1}]}],
  "materials": [{"name": "rot", "pbrMetallicRoughness": {"baseColorFactor": [1, 0, 0, 1]}},
                {"name": "party", "pbrMetallicRoughness": {"baseColorFactor": [0.2158605, 0.2158605, 0.2158605, 1]}}],
  "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
                {"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"},
                {"bufferView": 2, "componentType": 5126, "count": 2, "type": "SCALAR"},
                {"bufferView": 3, "componentType": 5126, "count": 2, "type": "VEC3"},
                {"bufferView": 4, "componentType": 5126, "count": 2, "type": "VEC4"}],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}, {"buffer": 0, "byteOffset": 36, "byteLength": 6},
                  {"buffer": 0, "byteOffset": 44, "byteLength": 8}, {"buffer": 0, "byteOffset": 52, "byteLength": 24},
                  {"buffer": 0, "byteOffset": 76, "byteLength": 32}],
  "buffers": [{"byteLength": 108}],
  "animations": [{"name": "lauf",
                  "channels": [{"sampler": 0, "target": {"node": 2, "path": "translation"}},
                               {"sampler": 1, "target": {"node": 0, "path": "rotation"}}],
                  "samplers": [{"input": 2, "output": 3, "interpolation": "LINEAR"}, {"input": 2, "output": 4}]}]
})";

std::vector<u8> testGlb() { return glb(kTestJson, testBin()); }

std::string replaced(std::string s, const std::string& from, const std::string& to) {
    const usize at = s.find(from);
    REQUIRE(at != std::string::npos);
    return s.replace(at, from.size(), to);
}

Vec3 at(const data::Affine12& a, Vec3 p) {
    return {a[0] * p.x + a[1] * p.y + a[2] * p.z + a[3], a[4] * p.x + a[5] * p.y + a[6] * p.z + a[7], a[8] * p.x + a[9] * p.y + a[10] * p.z + a[11]};
}

data::MeshLoader loaderFor(std::vector<u8> bytes, int* calls = nullptr) {
    return [bytes = std::move(bytes), calls](const std::string& file, std::vector<u8>& out) {
        if (calls) ++*calls;
        if (file != "test.glb") return false;
        out = bytes;
        return true;
    };
}

const std::string kModelsDir = kDefsDir + "/../models";

data::ModelDefs loadRealModels(std::vector<std::string>& warn) {
    std::ifstream f(kDefsDir + "/models.json", std::ios::binary);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    data::ModelDefs md;
    REQUIRE(data::parseModels(text, md, warn, data::meshLoaderFromDir(kModelsDir)));
    return md;
}

} // namespace

TEST_CASE("glb: Knoten, Flaechen, Material und Clip einer kleinen Datei") {
    data::MeshAsset a;
    std::string err;
    REQUIRE_MESSAGE(data::parseGlb(testGlb(), a, err), err);
    REQUIRE(a.nodes.size() == 3);
    // Eltern stehen vor ihren Kindern, in der Reihenfolge der Szene.
    CHECK(a.nodes[0].name == "root");
    CHECK(a.nodes[1].name == "arm");
    CHECK(a.nodes[1].parent == 0);
    CHECK(a.nodes[2].name == "still");
    CHECK(a.nodes[2].parent == -1);
    REQUIRE(a.nodes[1].surfaces.size() == 1);
    const data::MeshSurface& s = a.nodes[1].surfaces[0];
    CHECK(s.material == "rot");
    CHECK(s.rgba == 0xFF0000FFu); // lineares Rot -> sRGB-Bytes
    CHECK(s.pos.size() == 9);
    CHECK(s.idx == std::vector<u32>{0, 1, 2});
    CHECK(((a.nodes[2].surfaces[0].rgba >> 8) & 0xFF) == 128); // 0.216 linear ist mittleres Grau (128) in sRGB

    REQUIRE(a.clips.size() == 1);
    CHECK(a.clip("") == &a.clips[0]);
    CHECK(a.clip("lauf") == &a.clips[0]);
    CHECK(a.clip("gibtsnicht") == nullptr);
    CHECK(a.clips[0].start == doctest::Approx(0.f));
    CHECK(a.clips[0].end == doctest::Approx(1.f));
    CHECK(a.clips[0].channels.size() == 2);
}

TEST_CASE("glb: Lage der Knoten in Ruhe und mitten im Clip") {
    data::MeshAsset a;
    std::string err;
    REQUIRE(data::parseGlb(testGlb(), a, err));
    std::vector<data::Affine12> w;
    data::nodeTransforms(a, nullptr, 0.f, w);
    REQUIRE(w.size() == 3);
    Vec3 p = at(w[1], {1, 0, 0}); // arm ruht bei x = 1
    CHECK(p.x == doctest::Approx(2.f));
    CHECK(p.y == doctest::Approx(0.f));
    p = at(w[2], {0, 0, 0});
    CHECK(p.z == doctest::Approx(3.f));

    // Halbzeit: root ist um 1 gestiegen, arm um 45 Grad um z gedreht (auf dem Bogen, nicht auf der Sehne).
    data::nodeTransforms(a, a.clip("lauf"), 0.5f, w);
    p = at(w[1], {1, 0, 0});
    CHECK(p.x == doctest::Approx(1.f + std::sqrt(0.5f)));
    CHECK(p.y == doctest::Approx(1.f + std::sqrt(0.5f)));
    CHECK(p.z == doctest::Approx(0.f));
    // Vor dem ersten und nach dem letzten Zeitpunkt bleibt der Randwert stehen.
    data::nodeTransforms(a, a.clip("lauf"), 7.f, w);
    p = at(w[1], {1, 0, 0});
    CHECK(p.x == doctest::Approx(1.f).epsilon(1e-4));
    CHECK(p.y == doctest::Approx(3.f).epsilon(1e-4));
    // Der stille Knoten ruehrt sich nie.
    CHECK(at(w[2], {0, 0, 0}).z == doctest::Approx(3.f));
}

TEST_CASE("glb: kaputte Dateien kosten das Modell, nicht den Prozess") {
    data::MeshAsset a;
    std::string err;
    const std::vector<u8> good = testGlb();
    // Jede abgeschnittene Fassung: entweder abgelehnt oder gelesen, nie ein Zugriff hinter das Ende (ASan prueft mit).
    for (usize n = 0; n < good.size(); ++n) {
        const bool ok = data::parseGlb(std::span<const u8>(good.data(), n), a, err);
        if (!ok) {
            CHECK(a.nodes.empty());
            CHECK_FALSE(err.empty());
        }
    }
    std::vector<u8> bad = good;
    bad[0] = 'x';
    CHECK_FALSE(data::parseGlb(bad, a, err));
    CHECK(err.find("glTF") != std::string::npos);

    auto rejects = [&](const std::string& from, const std::string& to) {
        CAPTURE(to);
        CHECK_FALSE(data::parseGlb(glb(replaced(kTestJson, from, to), testBin()), a, err));
        CHECK(a.nodes.empty());
        return err;
    };
    rejects(R"("byteLength": 36)", R"("byteLength": 9000)");                              // bufferView ragt ueber den Block
    rejects(R"("componentType": 5126, "count": 3, "type": "VEC3")", R"("componentType": 5126, "count": 4, "type": "VEC3")"); // Accessor ragt ueber den View
    rejects(R"("componentType": 5126, "count": 3, "type": "VEC3")", R"("componentType": 5126, "count": 2, "type": "VEC3")"); // Index 2 bei zwei Ecken
    rejects(R"("POSITION": 0)", R"("POSITION": 99)");
    rejects(R"("mesh": 0)", R"("mesh": 7)");
    rejects(R"("translation": [1, 0, 0])", R"("translation": [1, 0])");
    rejects(R"("node": 2, "path": "translation")", R"("node": 77, "path": "translation")");
    rejects(R"("interpolation": "LINEAR")", R"("interpolation": "WILD")");
    rejects(R"("input": 2, "output": 3)", R"("input": 2, "output": 4)"); // Lage braucht VEC3
    // Eine Datei ganz ohne Dreieck ist kein Modell.
    CHECK_FALSE(data::parseGlb(glb(R"({"asset": {"version": "2.0"}, "nodes": [{"name": "leer"}]})", {}), a, err));
    // Ein Knoten, der sein eigenes Kind ist, haengt den Leser nicht auf.
    CHECK(data::parseGlb(glb(replaced(kTestJson, R"("children": [0])", R"("children": [0, 2])"), testBin()), a, err));
    CHECK(a.nodes.size() == 3);
}

TEST_CASE("models: mesh macht aus den Knoten einer glb stille und bewegte Teile") {
    const char* text = R"({
      "palette": {"blau": "#0000ff"},
      "models": {
        "a": {"mesh": "test.glb", "scale": 0.5, "clip": {"name": "lauf", "drive": "distance", "period": 0.25},
              "colors": {"rot": "blau"}},
        "b": {"mesh": "test.glb"}
      }
    })";
    data::ModelDefs md;
    std::vector<std::string> warn;
    int calls = 0;
    REQUIRE(data::parseModels(text, md, warn, loaderFor(testGlb(), &calls)));
    for (const std::string& w : warn) MESSAGE(w);
    CHECK(warn.empty());
    CHECK(calls == 1); // beide Modelle teilen sich die Datei
    const data::ModelDef* a = md.find("a");
    REQUIRE(a != nullptr);
    CHECK(a->parts.empty());
    CHECK(a->clips.at(0).drive == data::AnimDriveDef::Distance);
    CHECK(a->clips.at(0).period == doctest::Approx(0.25f));
    REQUIRE(a->mesh.size() == 2);

    // Der stille Knoten: schon in Modellkoordinaten, in Tiles. Sein Material heisst "party".
    const data::ModelMeshPart& still = a->mesh[0];
    CHECK(still.frames.empty());
    REQUIRE(still.surfaces.size() == 1);
    CHECK(still.surfaces[0].color.party);
    CHECK(still.surfaces[0].pos[2] == doctest::Approx(1.5f)); // z = 3 * 0.5
    CHECK(still.surfaces[0].pos[3] == doctest::Approx(0.5f)); // zweite Ecke: x = 1 * 0.5

    // Der bewegte Knoten: Ecken in Knotenkoordinaten, dazu seine Lage an jeder Stuetzstelle.
    const data::ModelMeshPart& arm = a->mesh[1];
    CHECK(arm.node == "arm");
    REQUIRE(arm.frames.size() == data::kClipSamples + 1);
    REQUIRE(arm.surfaces.size() == 1);
    CHECK(arm.surfaces[0].color.rgba == 0xFFFF0000u); // "rot" -> Palette "blau"
    CHECK_FALSE(arm.surfaces[0].color.party);
    CHECK(arm.surfaces[0].pos[3] == doctest::Approx(0.5f)); // auch bewegte Ecken liegen in Tiles (Texturen)
    Vec3 p = at(arm.frames.front(), {0.5f, 0, 0});
    CHECK(p.x == doctest::Approx(1.f)); // (1 + 1) * 0.5
    CHECK(p.y == doctest::Approx(0.f));
    p = at(arm.frames.back(), {0.5f, 0, 0});
    CHECK(p.x == doctest::Approx(0.5f).epsilon(1e-4)); // um 90 Grad gedreht, root um 2 gestiegen
    CHECK(p.y == doctest::Approx(1.5f).epsilon(1e-4));

    // Ohne "clip" steht alles in der Ruhelage: ein einziger stiller Teil, Farben aus Blender.
    const data::ModelDef* b = md.find("b");
    REQUIRE(b != nullptr);
    REQUIRE(b->mesh.size() == 1);
    CHECK(b->mesh[0].frames.empty());
    REQUIRE(b->mesh[0].surfaces.size() == 2);
    CHECK(b->mesh[0].surfaces[0].color.rgba == 0xFF0000FFu);
    CHECK(b->mesh[0].surfaces[0].pos[3] == doctest::Approx(2.f)); // arm, zweite Ecke, scale 1
}

TEST_CASE("models: Fehler in einem mesh-Eintrag werden benannt") {
    auto warnOf = [](const char* model, bool expectModel) {
        const std::string text = std::string(R"({"models": {"m": )") + model + "}}";
        data::ModelDefs md;
        std::vector<std::string> warn;
        CHECK(data::parseModels(text, md, warn, loaderFor(testGlb())));
        CAPTURE(model);
        CHECK((md.find("m") != nullptr) == expectModel);
        REQUIRE(!warn.empty());
        return warn[0];
    };
    CHECK(warnOf(R"({"mesh": "fehlt.glb"})", false).find("nicht gefunden") != std::string::npos);
    CHECK(warnOf(R"({"mesh": "../test.glb"})", false).find("nur ein Dateiname") != std::string::npos);
    CHECK(warnOf(R"({"mesh": "sub/test.glb"})", false).find("nur ein Dateiname") != std::string::npos);
    CHECK(warnOf(R"({"mesh": 7})", false).find("Dateinamen") != std::string::npos);
    CHECK(warnOf(R"({"mesh": "test.glb", "scale": 0})", false).find("scale") != std::string::npos);
    // Diese kosten nicht das Modell: es steht still bzw. behaelt seine Farbe.
    CHECK(warnOf(R"({"mesh": "test.glb", "clip": {"name": "huepfen"}})", true).find("huepfen") != std::string::npos);
    CHECK(warnOf(R"({"mesh": "test.glb", "colors": {"gruen": "#00ff00"}})", true).find("gruen") != std::string::npos);
    CHECK(warnOf(R"({"mesh": "test.glb", "colors": {"rot": "keinefarbe"}})", true).find("keine Farbe") != std::string::npos);
    // Ein Netz-Modell darf daneben gewoehnliche Teile haben; faellt das Netz aus, bleiben sie.
    CHECK(warnOf(R"({"mesh": "fehlt.glb", "parts": [{"box": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff"}]})", true).find("nicht gefunden") != std::string::npos);

    // Ohne Lader gibt es keine Netze.
    data::ModelDefs md;
    std::vector<std::string> warn;
    CHECK(data::parseModels(R"({"models": {"m": {"mesh": "test.glb"}}})", md, warn));
    CHECK(md.find("m") == nullptr);
    CHECK(!warn.empty());
    // Eine kaputte Datei: die Meldung des Lesers kommt durch.
    warn.clear();
    CHECK(data::parseModels(R"({"models": {"m": {"mesh": "test.glb"}}})", md, warn, loaderFor({1, 2, 3})));
    REQUIRE(!warn.empty());
    CHECK(warn[0].find("glTF") != std::string::npos);
}

TEST_CASE("models: clip darf eine Liste sein; ein fehlender Clip entfaellt, die anderen bleiben (Devlog 066)") {
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(R"({"models": {"a": {"mesh": "test.glb", "clip": [{"drive": "time", "period": 2}, {"name": "huepfen", "drive": "work"}]}}})", md, warn,
                              loaderFor(testGlb())));
    REQUIRE(md.models.size() == 1);
    REQUIRE(md.models[0].clips.size() == 1);
    CHECK(md.models[0].clips[0].drive == data::AnimDriveDef::Time);
    REQUIRE(warn.size() == 1);
    CHECK(warn[0].find("huepfen") != std::string::npos);
    usize moving = 0;
    for (const data::ModelMeshPart& p : md.models[0].mesh)
        if (!p.frames.empty()) {
            ++moving;
            CHECK(p.clip == 0);
        }
    CHECK(moving == 1);
}

TEST_CASE("models: ModelSet legt bewegte Netz-Teile als eigene Bereiche an und mischt ihre Stuetzstellen") {
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(R"({"models": {"a": {"mesh": "test.glb", "clip": {"drive": "time", "period": 2}}}})", md, warn, loaderFor(testGlb())));
    REQUIRE(md.models.size() == 1);
    gfx::ModelSet set;
    const u32 idx = set.add(md.models[0]);
    const gfx::CompiledModel& cm = set.models[idx];
    REQUIRE(cm.body != gfx::kNoPart); // der stille Knoten
    REQUIRE(cm.clipParts.size() == 1);
    CHECK(cm.clips.at(0).drive == data::AnimDriveDef::Time);
    CHECK(cm.clips.at(0).period == doctest::Approx(2.f));
    CHECK(set.parts[cm.body].indexCount == 3);
    const gfx::CompiledClipPart& cp = cm.clipParts[0];
    CHECK(set.parts[cp.part].indexCount == 3);
    CHECK(cp.frameCount == data::kClipSamples + 1);
    CHECK(set.frames.size() == cp.frameCount);
    for (const u32 i : set.mesh.indices) REQUIRE(i < set.mesh.verts.size());
    // Parteifarbe = Alpha 0 am Vertex (model.vert), alles andere Alpha 255.
    CHECK((set.mesh.verts[set.mesh.indices[set.parts[cm.body].firstIndex]].color >> 24) == 0);
    CHECK((set.mesh.verts[set.mesh.indices[set.parts[cp.part].firstIndex]].color >> 24) == 255);

    // Phase 0 und 1 sind die Raender, dazwischen liegt die Lage stetig.
    Vec3 p = set.pose(cp, 0.f).apply({1, 0, 0});
    CHECK(p.x == doctest::Approx(2.f));
    CHECK(p.y == doctest::Approx(0.f));
    p = set.pose(cp, 1.f).apply({1, 0, 0});
    CHECK(p.x == doctest::Approx(1.f).epsilon(1e-4));
    CHECK(p.y == doctest::Approx(3.f).epsilon(1e-4));
    p = set.pose(cp, 0.5f).apply({1, 0, 0});
    CHECK(p.x == doctest::Approx(1.f + std::sqrt(0.5f)).epsilon(1e-3));
    CHECK(p.y == doctest::Approx(1.f + std::sqrt(0.5f)).epsilon(1e-3));
    // Zwischen zwei Stuetzstellen: nahe am echten Bogen (der Arm ist 1 lang; die Sehne verkuerzt ihn kaum).
    const f32 between = (10.f + 0.5f) / static_cast<f32>(data::kClipSamples);
    const Vec3 tip = set.pose(cp, between).apply({1, 0, 0}), base = set.pose(cp, between).apply({0, 0, 0});
    CHECK(length(tip - base) == doctest::Approx(1.f).epsilon(2e-3));
    // Die Huellbox deckt den ganzen Umlauf: der Arm schwenkt bis y = 3 hinauf, der stille Teil liegt bei z = 3.
    CHECK(cm.hi.y == doctest::Approx(3.f).epsilon(1e-3));
    CHECK(cm.hi.z == doctest::Approx(3.f));
    CHECK(cm.lo.x < 0.01f);
}

// Die eingecheckten Dateien aus Blender: was hier bricht, saehe man im Spiel als lila Quader oder als Figur, die
// durch den Boden laeuft.
TEST_CASE("models: Karren und Einwohner aus Blender — Groesse, Bodenkontakt, geschlossener Umlauf") {
    std::vector<std::string> warn;
    const data::ModelDefs md = loadRealModels(warn);
    for (const std::string& w : warn) MESSAGE(w);
    CHECK(warn.empty());

    auto box = [](const data::ModelDef& def, Vec3& lo, Vec3& hi) {
        gfx::ModelSet set;
        const gfx::CompiledModel& cm = set.models[set.add(def)];
        lo = cm.lo;
        hi = cm.hi;
    };
    // Tiefster Punkt eines Teils an einer Stuetzstelle.
    auto lowest = [](const data::ModelMeshPart& part, usize frame) {
        f32 y = 1e9f;
        for (const data::ModelMeshSurface& s : part.surfaces)
            for (usize v = 0; v + 2 < s.pos.size(); v += 3) y = std::min(y, at(part.frames[frame], {s.pos[v], s.pos[v + 1], s.pos[v + 2]}).y);
        return y;
    };
    auto closes = [](const data::ModelMeshPart& part) {
        f32 d = 0.f;
        for (usize i = 0; i < 12; ++i) d = std::max(d, std::abs(part.frames.front()[i] - part.frames.back()[i]));
        return d;
    };

    for (const char* id : {"unit:walker", "unit:walker#2", "unit:walker#3", "unit:walker#4"}) {
        CAPTURE(id);
        const data::ModelDef* w = md.find(id);
        REQUIRE(w != nullptr);
        CHECK(w->clips.at(0).drive == data::AnimDriveDef::Distance);
        REQUIRE(w->mesh.size() == 5); // Rumpf, zwei Arme, zwei Beine — alle bewegt (der ganze Koerper wippt)
        Vec3 lo, hi;
        box(*w, lo, hi);
        CHECK(hi.y > 0.30f); // rund 1,8 m bei 5 m je Tile
        CHECK(hi.y < 0.42f);
        CHECK(hi.x - lo.x < 0.3f);
        for (const data::ModelMeshPart& part : w->mesh) {
            CAPTURE(part.node);
            REQUIRE(part.frames.size() == data::kClipSamples + 1);
            CHECK(closes(part) < 1e-4f); // Bild 24 wiederholt Bild 0
            if (part.node.rfind("bein", 0) != 0) continue;
            // Die Sohle bleibt am Boden: nie mehr als 3 cm darunter, nie mehr als 6 cm darueber (0,2 Tiles je Meter).
            for (usize k = 0; k < part.frames.size(); ++k) {
                const f32 y = lowest(part, k);
                CHECK(y > -0.03f * 0.2f);
                CHECK(y < 0.06f * 0.2f);
            }
        }
    }
    // Die Varianten unterscheiden sich in der Farbe des Kittels, nicht in der Form.
    auto kittel = [&](const char* id) {
        for (const data::ModelMeshPart& part : md.find(id)->mesh)
            if (part.node == "rumpf") return part.surfaces[0].color.rgba;
        return 0u;
    };
    CHECK(kittel("unit:walker") != kittel("unit:walker#2"));
    CHECK(kittel("unit:walker#2") != kittel("unit:walker#3"));

    const data::ModelDef* cart = md.find("unit:cart");
    REQUIRE(cart != nullptr);
    CHECK(cart->clips.at(0).drive == data::AnimDriveDef::Distance);
    Vec3 lo, hi;
    box(*cart, lo, hi);
    CHECK(hi.x - lo.x > 0.6f);
    CHECK(hi.x - lo.x < 0.95f); // passt der Laenge nach in ein Tile
    CHECK(hi.z - lo.z < 0.4f);  // und zweimal nebeneinander auf eine Strasse
    CHECK(lo.y > -0.01f);
    bool wheels = false, party = false;
    for (const data::ModelMeshPart& part : cart->mesh) {
        CAPTURE(part.node);
        REQUIRE(part.frames.size() == data::kClipSamples + 1);
        for (const data::ModelMeshSurface& s : part.surfaces) party = party || s.color.party;
        if (part.node != "raeder") {
            CHECK(closes(part) < 1e-4f);
            continue;
        }
        wheels = true;
        // Die Raeder drehen im Umlauf um ein Viertel (sie sind vierzaehlig symmetrisch) — und zwar vorwaerts: ein
        // Punkt oben auf dem Rad wandert in Fahrtrichtung (+x). period = Viertel des Umfangs.
        const Vec3 c0 = at(part.frames.front(), {0, 0, 0}), c1 = at(part.frames.back(), {0, 0, 0});
        CHECK(length(c1 - c0) < 1e-4f); // die Achse bleibt, wo sie ist
        const Vec3 top0 = at(part.frames.front(), {0, 0.1f, 0}), top1 = at(part.frames.back(), {0, 0.1f, 0}); // 0,5 m in Tiles
        const f32 r = top0.y - c0.y;
        CHECK(r == doctest::Approx(0.1f).epsilon(0.01)); // 0,5 m
        CHECK(top1.x - c0.x == doctest::Approx(r).epsilon(0.01));
        CHECK(top1.y - c0.y == doctest::Approx(0.f).epsilon(0.01));
        CHECK(cart->clips.at(0).period == doctest::Approx(2.f * 3.14159265f * r / 4.f).epsilon(0.01));
    }
    CHECK(wheels);
    CHECK(party); // die Decke des Ochsen traegt die Parteifarbe
}

TEST_CASE("models: der Schoner aus Blender — Wasserlinie, Laenge, Parteifarbe, Texturen in Tiles") {
    std::vector<std::string> warn;
    const data::ModelDefs md = loadRealModels(warn);
    CHECK(warn.empty());
    const data::ModelDef* ship = md.find("ship:schooner");
    REQUIRE(ship != nullptr);
    CHECK(ship->clips.at(0).drive == data::AnimDriveDef::Time); // schaukelt auch, wenn es am Anleger liegt
    gfx::ModelSet set;
    const gfx::CompiledModel& cm = set.models[set.add(*ship)];
    CHECK(cm.lo.y < -0.08f);                 // Kiel unter der Wasserlinie
    CHECK(cm.hi.y < 2.f);
    CHECK(cm.hi.x - cm.lo.x > 1.3f);         // laenger als der alte Schoner aus Quadern ...
    CHECK(cm.hi.x - cm.lo.x < 1.8f);         // ... aber noch innerhalb des Auswahlrings (Radius 0,85)
    CHECK(cm.hi.z - cm.lo.z < 1.1f);
    bool party = false, sails = false;
    f32 hullLen = 0.f; // laengste texturierte Flaeche des Rumpfs (die Bordwand; Kajuete und Deck sind kuerzer)
    for (const data::ModelMeshPart& part : ship->mesh) {
        CAPTURE(part.node);
        REQUIRE(part.frames.size() == data::kClipSamples + 1);
        f32 d = 0.f;
        for (usize i = 0; i < 12; ++i) d = std::max(d, std::abs(part.frames.front()[i] - part.frames.back()[i]));
        CHECK(d < 1e-4f); // der Umlauf schliesst sich
        for (const data::ModelMeshSurface& s : part.surfaces) {
            party = party || s.color.party;
            if (part.node.rfind("segel", 0) == 0) sails = sails || s.color.tex != 0;
            if (part.node == "rumpf" && s.color.tex != 0) {
                f32 lo = 1e9f, hi = -1e9f;
                for (usize v = 0; v + 2 < s.pos.size(); v += 3) {
                    lo = std::min(lo, s.pos[v]);
                    hi = std::max(hi, s.pos[v]);
                }
                hullLen = std::max(hullLen, hi - lo);
            }
        }
    }
    CHECK(party);
    CHECK(sails);
    // Die Ecken eines bewegten Teils liegen in Tiles, nicht in Metern: sonst waeren die Planken fuenfmal zu fein.
    // Die Bordwand ist rund 7 m = 1,4 Tiles lang.
    CHECK(hullLen > 1.f);
    CHECK(hullLen < 1.6f);
}
