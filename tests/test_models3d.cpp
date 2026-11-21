// Modelle des 3D-Renderpfads (Devlog 053): Parser fuer assets/defs/models.json und der Netzbau daraus. Beides ist
// SDL-frei. Geprueft wird, was der Renderer voraussetzt — gueltige Netze, stimmende Huellboxen — und was die
// Datei verspricht: jedes Gebaeude, jede Wohnstufe und jedes Schiff hat ein Modell, das in seinen Footprint passt.
#include "test_common.h"

#include "data/model_defs.h"
#include "game/terrain3d.h"
#include "gfx/model_mesh.h"

#include <cmath>
#include <fstream>
#include <iterator>

using namespace anno;

namespace {

data::ModelDefs parse(const char* text, std::vector<std::string>* warningsOut = nullptr, bool expectOk = true) {
    data::ModelDefs out;
    std::vector<std::string> warnings;
    CHECK(data::parseModels(text, out, warnings) == expectOk);
    if (warningsOut) *warningsOut = warnings;
    return out;
}

constexpr u32 rgbOf(u32 r, u32 g, u32 b) { return r | (g << 8) | (b << 16) | 0xFF000000u; }

void checkMesh(const gfx::MeshBuilder& mb) {
    CHECK(mb.indices.size() % 3 == 0);
    for (const u32 i : mb.indices) REQUIRE(i < mb.verts.size());
    for (const gfx::MeshVertex& v : mb.verts) REQUIRE(std::isfinite(v.x + v.y + v.z));
}

} // namespace

TEST_CASE("models: Farben — Hex, Palette, Parteifarbe") {
    std::vector<std::string> warn;
    const data::ModelDefs d = parse(R"({
        "palette": { "stone": "#d8c7a6", "banner": "party", "_": "Kommentar", "kaputt": "gruen" },
        "models": { "m": { "parts": [
            { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#102030", "top": "stone" },
            { "hip": [0, 0, 1, 1], "y": [1, 2], "color": "banner" },
            { "hip": [0, 0, 1, 1], "y": [1, 2], "color": "party_dark" },
            { "hip": [0, 0, 1, 1], "y": [1, 2], "color": "gibtsnicht" }
        ] } } })", &warn);
    REQUIRE(d.models.size() == 1);
    const data::ModelDef& m = d.models[0];
    REQUIRE(m.parts.size() == 3); // das Teil mit der unbekannten Farbe fehlt
    CHECK(m.parts[0].color == data::ModelColor{rgbOf(0x10, 0x20, 0x30), false});
    CHECK(m.parts[0].color2 == data::ModelColor{rgbOf(0xd8, 0xc7, 0xa6), false});
    CHECK(m.parts[1].color.party);
    CHECK(m.parts[1].color.rgba == rgbOf(255, 255, 255));
    CHECK(m.parts[2].color.party);
    CHECK(m.parts[2].color.rgba != rgbOf(255, 255, 255)); // abgedunkelt
    CHECK(warn.size() == 2);                              // Paletteneintrag "kaputt" + das Teil
}

TEST_CASE("models: kaputte Teile kosten nur sich selbst") {
    std::vector<std::string> warn;
    const data::ModelDefs d = parse(R"({ "models": {
        "gut":   { "parts": [ { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff" } ] },
        "typ":   { "parts": [ { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff", "taper": "viel" } ] },
        "form":  { "parts": [ { "kugel": 1, "color": "#ffffff" }, { "box": [0, 0, 1], "y": [0, 1], "color": "#ffffff" },
                              { "box": [1, 0, 0, 1], "y": [0, 1], "color": "#ffffff" }, { "box": [0, 0, 1, 1], "y": [1, 0], "color": "#ffffff" },
                              { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff", "taper": 0.6 },
                              { "box": [0, 0, 1, 1], "hip": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff" },
                              { "cone": [0.5, 0.5], "r": 0.2, "y": [0, 1], "sides": 2, "color": "#ffffff" },
                              { "blade": 4, "r": [0, 1], "color": "#ffffff" },
                              { "decal": "+z", "u": [0, 1], "y": [0, 1], "color": "#ffffff" } ] },
        "leer":  { "parts": [] },
        "nix":   7,
        "danach": { "parts": [ { "hip": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff" } ] }
    } })", &warn);
    // "typ" (falscher Typ), "form" (kein gueltiges Teil), "leer", "nix" fallen weg — die Modelle davor und danach bleiben.
    REQUIRE(d.models.size() == 2);
    CHECK(d.find("gut") != nullptr);
    CHECK(d.find("danach") != nullptr);
    CHECK(d.find("form") == nullptr);
    CHECK(warn.size() >= 12);
    for (const std::string& w : warn) CHECK(w.rfind("models: ", 0) == 0); // jede Zeile nennt Datei und Modell

    data::ModelDefs out;
    std::vector<std::string> w2;
    CHECK_FALSE(data::parseModels("das ist kein json", out, w2));
    CHECK(out.models.empty());
    CHECK(data::parseModels("{}", out, w2)); // leer ist gueltig: alles faellt auf den Ersatzquader
}

TEST_CASE("models: Decal haengt an einem frueheren Quader, Rotor erbt Achse und Drehpunkt") {
    const data::ModelDefs d = parse(R"({ "models": { "m": {
        "parts": [
            { "box": [0, 0, 2, 1], "y": [0, 1], "color": "#808080" },
            { "hip": [0, 0, 2, 1], "y": [1, 1.5], "color": "#808080" },
            { "decal": "+x", "u": [0.2, 0.6], "y": [0.1, 0.5], "color": "#000000" },
            { "decal": "-z", "of": 0, "u": [0.5, 1.5], "y": [0.1, 0.5], "color": "#000000" }
        ],
        "rotors": [ { "pivot": [1, 2, 0.5], "axis": "-z", "drive": "work", "cycles": 5,
                      "parts": [ { "blade": 4, "r": [0.1, 0.5], "width": 0.1, "color": "#ffffff" }, { "disc": null, "r": 0.1, "color": "#000000" } ] },
                    { "pivot": [0, 0, 0], "axis": "q", "parts": [ { "blade": 2, "r": [0, 1], "color": "#ffffff" } ] } ]
    } } })");
    REQUIRE(d.models.size() == 1);
    const data::ModelDef& m = d.models[0];
    REQUIRE(m.parts.size() == 4);
    CHECK(m.parts[2].of == 0); // ohne "of": der letzte Quader davor
    CHECK(m.parts[3].of == 0);
    REQUIRE(m.rotors.size() == 1); // der zweite hat keine gueltige Achse
    CHECK(m.rotors[0].axis == data::ModelAxis::Z);
    CHECK(m.rotors[0].reverse);
    CHECK(m.rotors[0].drive == data::AnimDriveDef::Work);
    CHECK(m.rotors[0].cycles == doctest::Approx(5.f));

    gfx::ModelSet set;
    const u32 idx = set.add(m);
    REQUIRE(idx == 0);
    checkMesh(set.mesh);
    const gfx::CompiledModel& cm = set.models[0];
    REQUIRE(cm.body != gfx::kNoPart);
    REQUIRE(cm.rotors.size() == 1);
    CHECK(cm.rotors[0].dir == doctest::Approx(-1.f));
    // Rumpf und Rotor sind getrennte, lueckenlos aneinanderliegende Indexbereiche
    const gfx::ModelRange body = set.parts[cm.body], rotor = set.parts[cm.rotors[0].part];
    CHECK(body.firstIndex == 0);
    CHECK(rotor.firstIndex == body.indexCount);
    CHECK(rotor.firstIndex + rotor.indexCount == set.mesh.indices.size());
    // Huellbox: der Rumpf reicht bis y = 1.5; der Rotor dreht um (1, 2, 0.5) mit Radius ~0.5 und zaehlt ganz mit
    // Huellbox: der Rumpf steht auf dem Boden und reicht bis y = 1.5; der Rotor dreht um die z-Achse durch (1, 2, 0.5)
    // mit Radius ~0.5 — er zaehlt quer zur Achse ganz mit, laengs der Achse nur mit seiner Dicke.
    CHECK(cm.lo.x == doctest::Approx(0.f));
    CHECK(cm.lo.y == doctest::Approx(0.f));
    CHECK(cm.hi.y > 2.45f);
    CHECK(cm.hi.y < 2.6f);
    CHECK(cm.hi.x == doctest::Approx(2.f).epsilon(0.02)); // 1 + 0.5 bleibt unter der Rumpfkante bei 2
    CHECK(cm.hi.z <= 1.01f);                               // die Scheibe ist 0.05 dick, nicht 0.5
    // Das Decal an der +x-Wand steht knapp vor ihr (x leicht > 2) und nicht in ihr
    bool found = false;
    for (const gfx::MeshVertex& v : set.mesh.verts)
        if (v.x > 2.001f && v.x < 2.05f && v.y < 0.6f) found = true;
    CHECK(found);
}

TEST_CASE("models: Parteifarbe steht als Alpha 0 im Vertex, alles andere als 255") {
    const data::ModelDefs d = parse(R"({ "models": { "m": { "parts": [
        { "box": [0, 0, 1, 1], "y": [0, 1], "color": "#804020", "top": "party" } ] } } })");
    gfx::MeshBuilder mb;
    gfx::buildParts(d.models[0].parts, nullptr, mb);
    usize party = 0, own = 0;
    for (const gfx::MeshVertex& v : mb.verts) {
        if ((v.color >> 24) == 0) ++party;
        else if ((v.color >> 24) == 255) ++own;
    }
    CHECK(party == 4);  // der Deckel
    CHECK(own == 16);   // vier Waende
}

TEST_CASE("models: Affine — Drehung um einen Punkt laesst ihn liegen, Footprint-Matrix folgt Xform") {
    const gfx::Vec3 pivot{1.f, 2.f, 3.f};
    for (const data::ModelAxis ax : {data::ModelAxis::X, data::ModelAxis::Y, data::ModelAxis::Z}) {
        const gfx::Affine r = gfx::rotateAbout(pivot, ax, 1.234f);
        const gfx::Vec3 p = r.apply(pivot);
        CHECK(p.x == doctest::Approx(pivot.x));
        CHECK(p.y == doctest::Approx(pivot.y));
        CHECK(p.z == doctest::Approx(pivot.z));
        const gfx::Vec3 q = r.apply({2.f, 2.f, 3.f}); // Abstand zum Drehpunkt bleibt
        CHECK(gfx::length(q - pivot) == doctest::Approx(1.f));
    }
    // Eine volle Umdrehung ist die Identitaet (Rotor-Phase 0 und 1 fallen zusammen)
    const gfx::Vec3 full = gfx::rotateAbout(pivot, data::ModelAxis::Z, 2.f * gfx::kPi).apply({5.f, 6.f, 7.f});
    CHECK(full.x == doctest::Approx(5.f).epsilon(0.0001));
    CHECK(full.y == doctest::Approx(6.f).epsilon(0.0001));
    for (int rot = 0; rot < 4; ++rot) {
        const gfx::Xform xf = gfx::Xform::footprint({10.f, 0.5f, 20.f}, 3.f, 2.f, rot);
        const gfx::Affine a = gfx::Affine::from(xf);
        for (const gfx::Vec3 l : {gfx::Vec3{0, 0, 0}, gfx::Vec3{3, 1, 2}, gfx::Vec3{1.5f, 0.3f, 0.2f}}) {
            const gfx::Vec3 want = xf.apply(l), got = a.apply(l);
            CHECK(got.x == doctest::Approx(want.x));
            CHECK(got.y == doctest::Approx(want.y));
            CHECK(got.z == doctest::Approx(want.z));
        }
        // mul(a, b): erst b, dann a
        const gfx::Affine r = gfx::rotateAbout({1.f, 0.f, 1.f}, data::ModelAxis::Y, 0.7f);
        const gfx::Vec3 l{0.4f, 0.2f, 1.1f};
        const gfx::Vec3 chained = gfx::mul(a, r).apply(l), stepwise = a.apply(r.apply(l));
        CHECK(chained.x == doctest::Approx(stepwise.x));
        CHECK(chained.z == doctest::Approx(stepwise.z));
    }
}

// Die echte Datei gegen die echten Defs: was hier fehlt, erschiene im Spiel als lila Ersatzquader.
TEST_CASE("models: assets/defs/models.json deckt alle Gebaeude, Wohnstufen, Schiffe und Einheiten") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    std::ifstream f(kDefsDir + "/models.json", std::ios::binary);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(text, md, warn));
    for (const std::string& w : warn) MESSAGE(w);
    CHECK(warn.empty()); // die eingecheckte Datei laedt ohne eine einzige Warnung
    CHECK(defs.models().models.size() == md.models.size()); // data::Defs::load hat dieselbe Datei gelesen

    gfx::ModelSet set;
    for (const data::ModelDef& m : md.models) set.add(m);
    checkMesh(set.mesh);
    REQUIRE(set.models.size() == md.models.size());

    constexpr f32 kOver = 0.02f; // so weit darf ein Teil ueber den Footprint ragen (Rundung), mehr nicht
    auto inside = [&](const std::string& id, IVec2 fp) {
        const data::ModelDef* def = md.find(id);
        REQUIRE_MESSAGE(def != nullptr, "kein Modell fuer '" << id << "'");
        const gfx::CompiledModel& cm = set.models[static_cast<usize>(def - md.models.data())];
        CAPTURE(id);
        CHECK(cm.lo.x >= -kOver);
        CHECK(cm.lo.z >= -kOver);
        CHECK(cm.hi.x <= static_cast<f32>(fp.x) + kOver);
        CHECK(cm.hi.z <= static_cast<f32>(fp.y) + kOver);
        CHECK(cm.hi.y > 0.05f);
        CHECK(cm.hi.y < 3.0f); // terrain3d::kMaxY: darueber schneidet das Chunk-Culling
    };
    for (const sim::BuildingDef& d : defs.buildings()) {
        if (d.road || d.residence) continue; // Strasse ist Gelaende, Wohnhaeuser nehmen das Modell ihrer Stufe
        inside(md.find(d.id) || !d.village.active ? d.id : std::string("village"), d.footprint);
    }
    IVec2 houseFp{2, 2};
    for (const sim::BuildingDef& d : defs.buildings())
        if (d.residence) houseFp = d.footprint;
    for (const sim::PopulationDef::Tier& t : defs.population().tiers) inside("tier:" + t.id, houseFp);
    for (const sim::ShipDef& d : defs.ships()) {
        const data::ModelDef* def = md.find("ship:" + d.id);
        REQUIRE_MESSAGE(def != nullptr, "kein Modell fuer Schiff '" << d.id << "'");
        const gfx::CompiledModel& cm = set.models[static_cast<usize>(def - md.models.data())];
        CHECK(cm.lo.y < 0.f); // der Kiel liegt unter der Wasserlinie
        CHECK(cm.hi.x - cm.lo.x < 2.f);
    }
    for (const char* id : {"unit:cart", "unit:walker", "tree"}) {
        const data::ModelDef* def = md.find(id);
        REQUIRE_MESSAGE(def != nullptr, "kein Modell fuer '" << id << "'");
        const gfx::CompiledModel& cm = set.models[static_cast<usize>(def - md.models.data())];
        CAPTURE(id);
        CHECK(std::abs((cm.lo.x + cm.hi.x) * 0.5f) < 0.2f); // steht um den Ursprung
        CHECK(std::abs((cm.lo.z + cm.hi.z) * 0.5f) < 0.2f);
        CHECK(cm.lo.y >= -0.01f);
    }
    // Die Muehle dreht mit der Arbeit, der Karren rollt mit der Strecke
    const data::ModelDef* mill = md.find("mill");
    REQUIRE(mill != nullptr);
    REQUIRE(mill->rotors.size() == 1);
    CHECK(mill->rotors[0].drive == data::AnimDriveDef::Work);
    const data::ModelDef* cart = md.find("unit:cart");
    REQUIRE(cart->rotors.size() == 1);
    CHECK(cart->rotors[0].drive == data::AnimDriveDef::Distance);
}

TEST_CASE("models: Ersatzmodell ist ein gueltiger Quader im Footprint") {
    gfx::ModelSet set;
    set.add(data::fallbackModel("?", 3.f, 2.f));
    checkMesh(set.mesh);
    const gfx::CompiledModel& cm = set.models[0];
    CHECK(cm.lo.x >= 0.f);
    CHECK(cm.hi.x <= 3.f);
    CHECK(cm.hi.z <= 2.f);
    CHECK(cm.hi.y > 0.3f);
}

TEST_CASE("terrain3d: Baumvarianten werden in den Chunk gebacken, deterministisch und im Rahmen") {
    sim::World w;
    w.size = {4, 4};
    w.tiles.assign(16, {});
    for (sim::Tile& t : w.tiles) t.terrain = sim::Terrain::Forest;
    gfx::MeshBuilder cone, a, b;
    terrain3d::buildChunk(w, 0, 0, cone); // ohne Varianten: der schlichte Kegel
    std::vector<gfx::MeshBuilder> trees(2);
    trees[0].cone({0, 0, 0}, 0.2f, 0.f, 0.8f, 6, gfx::rgb3(40, 100, 50));
    trees[1].box(gfx::Xform{}, -0.1f, -0.1f, 0.1f, 0.1f, 0.f, 1.f, gfx::rgb3(60, 120, 60));
    terrain3d::buildChunk(w, 0, 0, a, trees);
    terrain3d::buildChunk(w, 0, 0, b, trees);
    checkMesh(a);
    REQUIRE(a.verts.size() == b.verts.size());
    CHECK(a.indices == b.indices);
    CHECK(a.verts.size() != cone.verts.size()); // andere Baeume, anderes Netz
    for (const gfx::MeshVertex& v : a.verts) {
        CHECK(v.y <= terrain3d::kMaxY);
        CHECK((v.color >> 24) == 255); // im Gelaendenetz ist Alpha Deckkraft, nie die Parteifarben-Marke
        CHECK(v.x > -0.5f);
        CHECK(v.x < 4.5f); // ein Baum steht in seiner Kachel, auch gedreht und skaliert
    }
}
