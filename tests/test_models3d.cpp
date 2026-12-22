// Modelle des 3D-Renderpfads (Devlog 053): Parser fuer assets/defs/models.json und der Netzbau daraus. Beides ist
// SDL-frei. Geprueft wird, was der Renderer voraussetzt — gueltige Netze, stimmende Huellboxen — und was die
// Datei verspricht: jedes Gebaeude, jede Wohnstufe und jedes Schiff hat ein Modell, das in seinen Footprint passt.
#include "test_common.h"

#include "data/model_defs.h"
#include "game/terrain3d.h"
#include "gfx/model_mesh.h"
#include "ui/minimap_image.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

using namespace neuland;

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
TEST_CASE("models: assets/defs/models.json deckt alle Gebaeude, Ausbaustufen, Wohnstufen, Schiffe und Einheiten") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    std::ifstream f(kDefsDir + "/models.json", std::ios::binary);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(text, md, warn, data::meshLoaderFromDir(kDefsDir + "/../models"))); // Karren und Einwohner sind Netze (Devlog 060)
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
        // Ausbaustufen (Devlog 065): jede Stufe hat ein eigenes Modell "<id>@<stufe>" (Stufe 2 = erster Ausbau)
        for (usize k = 0; k < d.upgrades.size(); ++k) inside(d.id + "@" + std::to_string(k + 2), d.footprint);
    }
    IVec2 houseFp{2, 2};
    for (const sim::BuildingDef& d : defs.buildings())
        if (d.residence) houseFp = d.footprint;
    for (const sim::PopulationDef::Tier& t : defs.population().tiers) inside("tier:" + t.id, houseFp);
    // Devlog 066: jedes Gebaeude hat etwas Verspieltes, das nach der Uhr laeuft — auch wenn der Betrieb steht.
    auto playful = [&](const std::string& id) {
        const data::ModelDef* def = md.find(id);
        REQUIRE_MESSAGE(def != nullptr, "kein Modell fuer '" << id << "'");
        CAPTURE(id);
        CHECK(std::any_of(def->clips.begin(), def->clips.end(), [](const data::ModelClip& c) { return c.drive == data::AnimDriveDef::Time; }));
    };
    for (const sim::BuildingDef& d : defs.buildings()) {
        if (d.road || d.residence) continue;
        playful(md.find(d.id) || !d.village.active ? d.id : std::string("village"));
        for (usize k = 0; k < d.upgrades.size(); ++k) playful(d.id + "@" + std::to_string(k + 2));
    }
    for (const sim::PopulationDef::Tier& t : defs.population().tiers) playful("tier:" + t.id);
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
        CHECK(cm.lo.y >= -0.011f); // the foot of a tree reaches 5 cm into the ground
    }
    // Trees (Devlog 075): ten kinds, baked into the terrain by the ten thousand. They must stand on their own foot and leave room
    // for their neighbours (two or three per tile).
    for (const char* key : {"tree", "tree#2", "tree#3", "tree#4", "tree:leaf", "tree:leaf#2", "tree:leaf#3", "tree:leaf#4", "tree:rare", "tree:rare#2",
                            "tree:palm", "tree:palm#2", "tree:palm#3", "tree:beachpalm", "tree:dry", "tree:dry#2", "tree:dry#3", "tree:dryrare"}) { // warm islands (Devlog 104)
        CAPTURE(key);
        const data::ModelDef* def = md.find(key);
        REQUIRE(def != nullptr);
        gfx::MeshBuilder mb;
        gfx::buildStatic(*def, mb);
        CHECK(mb.indices.size() / 3 >= 40);
        CHECK(mb.indices.size() / 3 <= 160);
        f32 top = 0.f, bottom = 1.f, reach = 0.f;
        for (const gfx::MeshVertex& v : mb.verts) {
            top = std::max(top, v.y);
            bottom = std::min(bottom, v.y);
            reach = std::max(reach, std::hypot(v.x, v.z));
        }
        CHECK(top > 0.4f);
        CHECK(top < 1.4f);
        CHECK(bottom < 0.f);
        CHECK(bottom > -0.03f);
        CHECK(reach < (std::string(key) == "tree:beachpalm" ? 0.60f : 0.45f)); // that one leans out over the beach, where nothing stands beside it
    }
    // Along the roads (Devlog 072): baked into the terrain by the thousand, so every triangle counts. They stand around the origin.
    for (const char* id : {"roadside:tuft", "roadside:stone", "roadside:kerb"})
        for (const char* variant : {"", "#2", "#3"}) {
            const std::string key = std::string(id) + variant;
            CAPTURE(key);
            const data::ModelDef* def = md.find(key);
            REQUIRE(def != nullptr);
            gfx::MeshBuilder mb;
            gfx::buildStatic(*def, mb);
            CHECK(mb.indices.size() / 3 >= 4);
            CHECK(mb.indices.size() / 3 <= 16);
            f32 top = 0.f, reach = 0.f;
            for (const gfx::MeshVertex& v : mb.verts) {
                top = std::max(top, v.y);
                reach = std::max(reach, std::max(std::abs(v.x), std::abs(v.z)));
            }
            CHECK(top > 0.01f);
            CHECK(top < 0.12f);
            CHECK(reach < 0.10f);
        }
    // On meadows, beaches and mountains and in the forest (Devlog 073, 074), baked in the same way; there are fewer of them, so they may cost a little more.
    for (const char* key : {"meadow:flower", "meadow:flower#2", "meadow:flower#3", "meadow:bush", "meadow:bush#2", "meadow:mushroom", "meadow:mushroom#2",
                            "forest:fern", "forest:fern#2", "forest:log", "forest:log#2", "forest:log#3", "beach:shell", "beach:shell#2", "beach:shell#3",
                            "beach:drift", "beach:drift#2", "beach:grass", "beach:grass#2", "beach:grass#3", "mountain:crag", "mountain:crag#2", "mountain:crag#3",
                            "dry:tuft", "dry:tuft#2", "dry:tuft#3", "dry:bush", "dry:bush#2", "dry:bush#3", "dry:bush#4", "dry:crag", "dry:crag#2", "dry:crag#3"}) {
        CAPTURE(key);
        const data::ModelDef* def = md.find(key);
        REQUIRE(def != nullptr);
        gfx::MeshBuilder mb;
        gfx::buildStatic(*def, mb);
        CHECK(mb.indices.size() / 3 <= 44);
        for (const gfx::MeshVertex& v : mb.verts) CHECK(std::max(std::abs(v.x), std::abs(v.z)) < 0.20f);
    }
    for (const char* key : {"mountain:iron", "mountain:iron#2", "mountain:iron#3"}) { // a few at each deposit (Devlog 080)
        CAPTURE(key);
        const data::ModelDef* def = md.find(key);
        REQUIRE(def != nullptr);
        gfx::MeshBuilder mb;
        gfx::buildStatic(*def, mb);
        CHECK(mb.indices.size() / 3 <= 60);
        for (const gfx::MeshVertex& v : mb.verts) CHECK(std::max(std::abs(v.x), std::abs(v.z)) < 0.24f);
    }
    // Under water (Devlog 077): corals may cost more, they stand only in reefs. At its smallest size in the game everything has to
    // fit between the ground of the shallows and the surface.
    const std::pair<const char*, int> reef[] = {{"reef:coral", 9}, {"reef:weed", 3}, {"reef:seagrass", 2}, {"reef:clam", 2}, {"reef:urchin", 1}, {"reef:rock", 2}};
    for (const auto& [id, count] : reef)
        for (int k = 1; k <= count; ++k) {
            const std::string key = k == 1 ? std::string(id) : std::string(id) + "#" + std::to_string(k);
            CAPTURE(key);
            const data::ModelDef* def = md.find(key);
            REQUIRE(def != nullptr);
            gfx::MeshBuilder mb;
            gfx::buildStatic(*def, mb);
            CHECK(mb.indices.size() / 3 >= 10);
            CHECK(mb.indices.size() / 3 <= 62);
            for (const gfx::MeshVertex& v : mb.verts) {
                CHECK(std::max(std::abs(v.x), std::abs(v.z)) < 0.20f);
                CHECK(v.y < 0.30f);
            }
        }
    // Die Muehle dreht mit der Arbeit, der Karren rollt mit der Strecke
    const data::ModelDef* mill = md.find("mill");
    REQUIRE(mill != nullptr);
    // Seit Devlog 066 ist auch die Muehle ein Netz aus Blender: das Fluegelkreuz dreht als Clip statt als Rotor.
    CHECK(mill->rotors.empty());
    REQUIRE(!mill->mesh.empty());
    CHECK(mill->clips.at(0).drive == data::AnimDriveDef::Work);
    CHECK(mill->clips.at(0).cycles == doctest::Approx(5.f));
    REQUIRE(mill->clips.size() == 2); // dazu das Huhn nach der Uhr: zwei Clips, getrennte Teile
    CHECK(mill->clips[1].drive == data::AnimDriveDef::Time);
    bool work = false, time = false;
    for (const data::ModelMeshPart& p : mill->mesh) {
        if (p.frames.empty()) continue;
        work |= p.clip == 0;
        time |= p.clip == 1;
    }
    CHECK(work);
    CHECK(time);
    // (Karren und Einwohner seit Devlog 060 ebenso — Einzelheiten in test_mesh_asset.cpp)
    // Arbeiter (Devlog 067): Holzfaeller und Fischer gehen hin und zurueck — der work-Clip laeuft genau einmal je
    // Produktionszyklus (sonst stuende er bei Phase 1 nicht am Haus), dazu ein distance-Clip fuer die Schritte/Ruder.
    for (const char* id : {"worker:woodcutter", "worker:fisher"}) {
        const data::ModelDef* wd = md.find(id);
        REQUIRE_MESSAGE(wd != nullptr, "kein Modell fuer '" << id << "'");
        CAPTURE(id);
        CHECK(wd->tripOut > 0.f);
        CHECK(wd->tripOut < wd->tripBack);
        CHECK(wd->tripBack < 1.f);
        bool oncePerCycle = false, walk = false;
        for (const data::ModelClip& c : wd->clips) {
            if (c.drive == data::AnimDriveDef::Work) oncePerCycle = c.cycles == doctest::Approx(1.f);
            if (c.drive == data::AnimDriveDef::Distance) walk = c.period > 0.f;
        }
        CHECK(oncePerCycle);
        CHECK(walk);
    }
    CHECK(md.find("workspot:woodcutter") != nullptr);
    CHECK(md.find("worker:woodcutter")->tripReach > 0.f); // er steht vor dem Baum, nicht darin
    const data::ModelDef* cart = md.find("unit:cart");
    CHECK(cart->rotors.empty());
    REQUIRE(!cart->mesh.empty());
    CHECK(cart->clips.at(0).drive == data::AnimDriveDef::Distance);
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

TEST_CASE("terrain3d: kinds of trees stand in groups and not inside each other (devlog 075)") {
    sim::World w;
    w.size = {32, 32};
    w.tiles.assign(32 * 32, {});
    for (sim::Tile& t : w.tiles) t.terrain = sim::Terrain::Forest;
    const auto tree = [](u32 layer) { // a thin cone shows where the tree stands, its texture layer what it is
        gfx::MeshBuilder m;
        m.setMaterial(gfx::matLayer(layer));
        m.cone({0, 0, 0}, 0.01f, 0.f, 0.5f, 4, gfx::rgb3(40, 100, 50));
        return std::vector<gfx::MeshBuilder>{m};
    };
    const auto conifer = tree(11), leaf = tree(12), rare = tree(13);
    terrain3d::ChunkLook look;
    look.leafTrees = leaf;
    look.rareTrees = rare;
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb, conifer, look);
    struct Stand {
        f32 x, z;
        u32 kind;
    };
    std::vector<Stand> trees; // one entry per tree: the mean of its vertices
    const usize per = conifer[0].verts.size();
    for (usize i = 0; i < mb.verts.size();) {
        if ((mb.verts[i].mat >> 24) != gfx::kMatBox) {
            ++i;
            continue;
        }
        Stand s{0.f, 0.f, mb.verts[i].mat & 0xFFu};
        for (usize k = 0; k < per; ++k) s.x += mb.verts[i + k].x / static_cast<f32>(per), s.z += mb.verts[i + k].z / static_cast<f32>(per);
        trees.push_back(s);
        i += per;
    }
    REQUIRE(trees.size() > 2000);
    usize n[3] = {}, same = 0;
    for (usize i = 0; i < trees.size(); ++i) {
        ++n[trees[i].kind - 11];
        f32 nearest = 10.f;
        for (usize j = 0; j < trees.size(); ++j) {
            if (i == j) continue;
            const f32 d = std::hypot(trees[i].x - trees[j].x, trees[i].z - trees[j].z);
            nearest = std::min(nearest, d);
            // Two trees of one tile keep their distance
            if (std::floor(trees[i].x) == std::floor(trees[j].x) && std::floor(trees[i].z) == std::floor(trees[j].z)) CHECK(d > 0.2f);
        }
        for (usize j = 0; j < trees.size(); ++j)
            if (i != j && std::hypot(trees[i].x - trees[j].x, trees[i].z - trees[j].z) == nearest) {
                same += trees[i].kind == trees[j].kind;
                break;
            }
    }
    CHECK(n[0] * 5 > trees.size()); // both kinds have their share of the forest
    CHECK(n[1] * 5 > trees.size());
    CHECK(n[2] > 0);
    CHECK(n[2] * 30 < trees.size());
    CHECK(same * 10 > trees.size() * 6); // mixed at random about half of all neighbours would be alike
}

TEST_CASE("models: lawns are recognised by their texture, layer 1, and nothing else wears it (Devlog 104)") {
    // model.vert.hlsl recolours this layer on warm islands
    std::ifstream f(kDefsDir + "/models.json", std::ios::binary);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(text, md, warn, data::meshLoaderFromDir(kDefsDir + "/../models")));
    CHECK(md.layerOf("terrain:grass") == 1);
    for (const char* id : {"tier:pioneer", "tier:settler", "tier:citizen", "woodcutter", "mill", "weaver"}) {
        CAPTURE(id);
        const data::ModelDef* def = md.find(id);
        REQUIRE(def != nullptr);
        gfx::MeshBuilder mb;
        gfx::buildStatic(*def, mb);
        usize lawn = 0;
        for (const gfx::MeshVertex& v : mb.verts) {
            if ((v.mat & 0xFFu) != 1 || (v.mat >> 24) != gfx::kMatAuto) continue;
            ++lawn;
            CHECK(((v.color >> 8) & 0xFF) > (v.color & 0xFF)); // green
        }
        CHECK(lawn > 0);
    }
}

TEST_CASE("models: the palm a woodcutter fells moves in time with the fir (Devlog 104)") {
    std::ifstream f(kDefsDir + "/models.json", std::ios::binary);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(text, md, warn, data::meshLoaderFromDir(kDefsDir + "/../models")));
    const data::ModelDef *fir = md.find("workspot:woodcutter"), *palm = md.find("workspot:woodcutter:warm");
    REQUIRE(fir != nullptr);
    REQUIRE(palm != nullptr);
    REQUIRE(palm->clips.size() == fir->clips.size());
    REQUIRE(palm->clips.size() == 1);
    CHECK(palm->clips[0].drive == fir->clips[0].drive);
    CHECK(palm->clips[0].cycles == fir->clips[0].cycles);
}

namespace {

// An island 32x32 big with sea around it: beach along the shore, then grass on the left and forest on the right half.
sim::World makeSouthernWorld() {
    sim::World w;
    w.size = {64, 64};
    w.tiles.assign(64 * 64, {});
    for (i32 y = 16; y < 48; ++y)
        for (i32 x = 16; x < 48; ++x) {
            sim::Tile& t = w.at(x, y);
            t.island = 1;
            const i32 shore = std::min({x - 16, y - 16, 47 - x, 47 - y});
            t.terrain = shore < 2 ? sim::Terrain::Beach : x < 28 ? sim::Terrain::Grass : sim::Terrain::Forest;
        }
    sim::Island isl;
    isl.id = 1;
    isl.name = "South";
    isl.bbox = {16, 16, 32, 32};
    isl.fertilityMask = 1u << 8;
    w.islands.push_back(isl);
    return w;
}

// Plants of one kind each: a thin cone that shows where it stands, its texture layer what it is.
struct ClimatePlants {
    static std::vector<gfx::MeshBuilder> plant(u32 layer) {
        gfx::MeshBuilder m;
        m.setMaterial(gfx::matLayer(layer));
        m.cone({0, 0, 0}, 0.01f, 0.f, 0.5f, 4, gfx::rgb3(40, 100, 50));
        return {m};
    }
    enum : u32 { Conifer = 11, Leaf, Palm, BeachPalm, Dry, Shrub, Bush };
    std::vector<gfx::MeshBuilder> conifer = plant(Conifer), leaf = plant(Leaf), palm = plant(Palm), beachPalm = plant(BeachPalm), dry = plant(Dry), shrub = plant(Shrub), bush = plant(Bush);
    terrain3d::ChunkLook warm, look;
    ClimatePlants() {
        look.leafTrees = leaf;
        look.bushes = bush;
        warm.leafTrees = dry;
        warm.palms = palm;
        warm.beachPalms = beachPalm;
        warm.bushes = shrub;
        look.warm = &warm;
        look.warmGoods = 1u << 8;
    }
    ClimatePlants(const ClimatePlants&) = delete;
    // All four chunks of the world above
    gfx::MeshBuilder build(const sim::World& w, const terrain3d::ChunkLook& with) const {
        gfx::MeshBuilder mb;
        for (i32 cy = 0; cy < 2; ++cy)
            for (i32 cx = 0; cx < 2; ++cx) terrain3d::buildChunk(w, cx, cy, mb, conifer, with);
        return mb;
    }
    std::vector<Vec2> where(const gfx::MeshBuilder& mb, u32 kind) const { // one entry per plant: the mean of its vertices
        const usize per = palm[0].verts.size();
        std::vector<Vec2> out;
        for (usize i = 0; i < mb.verts.size();) {
            if ((mb.verts[i].mat >> 24) != gfx::kMatBox || (mb.verts[i].mat & 0xFFu) < Conifer) {
                ++i;
                continue;
            }
            Vec2 at{0.f, 0.f};
            for (usize k = 0; k < per; ++k) at.x += mb.verts[i + k].x / static_cast<f32>(per), at.y += mb.verts[i + k].z / static_cast<f32>(per);
            if ((mb.verts[i].mat & 0xFFu) == kind) out.push_back(at);
            i += per;
        }
        return out;
    }
};

bool sameMesh(const gfx::MeshBuilder& a, const gfx::MeshBuilder& b) {
    return a.indices == b.indices && std::equal(a.verts.begin(), a.verts.end(), b.verts.begin(), b.verts.end(), [](const gfx::MeshVertex& p, const gfx::MeshVertex& q) {
               return p.x == q.x && p.y == q.y && p.z == q.z && p.color == q.color && p.mat == q.mat;
           });
}

} // namespace

TEST_CASE("terrain3d: a warm island has palms by the sea and dry trees inland, a temperate one stays as it was (Devlog 104)") {
    sim::World w = makeSouthernWorld();
    const ClimatePlants p;
    using P = ClimatePlants;
    const gfx::MeshBuilder warm = p.build(w, p.look);
    CHECK(p.where(warm, P::Conifer).empty());
    CHECK(p.where(warm, P::Leaf).empty());
    CHECK(p.where(warm, P::Bush).empty());
    CHECK(p.where(warm, P::Shrub).size() > 5);
    CHECK(sameMesh(warm, p.build(w, p.look))); // the same place looks the same after every rebuild

    // Share of palms in the forest near the sea and in the middle of the island
    usize palms[2] = {}, all[2] = {};
    for (const u32 kind : {P::Palm, P::Dry})
        for (const Vec2 at : p.where(warm, kind)) {
            const f32 shore = std::min({at.x - 16.f, at.y - 16.f, 48.f - at.x, 48.f - at.y});
            if (shore > 5.f && shore < 9.f) continue;
            const usize inland = shore >= 9.f ? 1 : 0;
            ++all[inland];
            palms[inland] += kind == P::Palm;
        }
    REQUIRE(all[0] > 100);
    REQUIRE(all[1] > 100);
    CHECK(palms[0] * 10 > all[0] * 7);
    CHECK(palms[1] * 10 < all[1] * 5);
    CHECK(palms[1] > 0); // a few everywhere

    // A temperate island is the same mesh whether there is a southern set or not
    w.islands[0].fertilityMask = 1u << 4;
    terrain3d::ChunkLook without = p.look;
    without.warm = nullptr;
    const gfx::MeshBuilder north = p.build(w, p.look);
    CHECK(sameMesh(north, p.build(w, without)));
    CHECK(p.where(north, P::Palm).empty());
    CHECK(p.where(north, P::BeachPalm).empty());
    CHECK(p.where(north, P::Conifer).size() > 100);
}

TEST_CASE("terrain3d: palms on the beach make room for roads and buildings, and there is no snow in the south (Devlog 104)") {
    sim::World w = makeSouthernWorld();
    const ClimatePlants p;
    using P = ClimatePlants;
    auto beachPalms = [&] { return p.where(p.build(w, p.look), P::BeachPalm); };
    auto tileOf = [](Vec2 at) { return IVec2{static_cast<i32>(std::floor(at.x)), static_cast<i32>(std::floor(at.y))}; };
    auto has = [&](const std::vector<Vec2>& v, IVec2 t) { return std::any_of(v.begin(), v.end(), [&](Vec2 at) { return tileOf(at) == t; }); };
    const std::vector<Vec2> before = beachPalms();
    REQUIRE(before.size() > 5);
    for (const Vec2 at : before) CHECK(w.at(tileOf(at).x, tileOf(at).y).terrain == sim::Terrain::Beach);
    const IVec2 a = tileOf(before.front()), b = tileOf(before.back());
    REQUIRE(a != b);
    w.at(a.x, a.y).roadOwner = 1;
    w.buildings.assign(2, sim::Building{});
    w.at(b.x, b.y).building = 1;
    const std::vector<Vec2> after = beachPalms();
    CHECK(!has(after, a));
    CHECK(!has(after, b));

    // A mountain high enough for snow: white in the north, bare sandstone in the south
    w = makeSouthernWorld();
    for (i32 y = 21; y < 43; ++y)
        for (i32 x = 21; x < 43; ++x) w.at(x, y).terrain = sim::Terrain::Mountain;
    auto snow = [&] {
        const gfx::MeshBuilder mb = p.build(w, p.look);
        return std::count_if(mb.verts.begin(), mb.verts.end(), [](const gfx::MeshVertex& v) { return v.color == gfx::rgb3(220, 225, 234); });
    };
    CHECK(snow() == 0);
    w.islands[0].fertilityMask = 0;
    CHECK(snow() > 0);
}

TEST_CASE("defs: the southern islands of all maps are the warm ones, and the minimap shows them so (Devlog 104)") {
    for (const char* map : kMapFiles) {
        CAPTURE(map);
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        REQUIRE(defs.loadIslands(kDefsDir + "/" + map));
        usize warm = 0;
        for (const sim::IslandGenDef& i : defs.mapgen().islands) {
            CAPTURE(i.name);
            CHECK(((i.fertilityMask & defs.warmGoods()) != 0) == (i.center.y > 0.6f));
            warm += (i.fertilityMask & defs.warmGoods()) != 0;
        }
        const usize islands = defs.mapgen().islands.size();
        CHECK(warm == (islands == 3 ? 1u : islands == 6 ? 3u : 4u));
    }
    const sim::World w = makeSouthernWorld();
    for (const i32 block : {1, 4}) {
        CAPTURE(block);
        ui::MinimapImage plain, warm;
        ui::minimapClasses(w, {}, block, plain);
        ui::minimapClasses(w, {}, block, warm, 1u << 8);
        CHECK(plain.warm.empty());
        CHECK(plain.cls == warm.cls); // the climate only colours
        std::vector<u8> a, b;
        ui::minimapPaint(plain, a);
        ui::minimapPaint(warm, b);
        REQUIRE(a.size() == b.size());
        for (usize i = 0; i < plain.cls.size(); ++i) {
            const bool land = plain.cls[i] >= ui::MinimapClass::Beach;
            CHECK((std::equal(a.begin() + static_cast<i64>(i * 4), a.begin() + static_cast<i64>(i * 4 + 4), b.begin() + static_cast<i64>(i * 4))) == !land);
        }
    }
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

// --- Devlog 055: Treffertest gegen die Form, Bodentreffer gegen das Gelaende ---------------------------------

TEST_CASE("pick: Strahl/Dreieck trifft von beiden Seiten und nur innerhalb") {
    const gfx::Vec3 a{0, 0, 0}, b{2, 0, 0}, c{0, 0, 2};
    f32 t = 0.f;
    REQUIRE(gfx::rayTriangle({0.5f, 3.f, 0.5f}, {0, -1, 0}, a, b, c, t));
    CHECK(t == doctest::Approx(3.f));
    REQUIRE(gfx::rayTriangle({0.5f, -2.f, 0.5f}, {0, 1, 0}, a, b, c, t)); // von unten: die Umlaufrichtung ist egal
    CHECK(t == doctest::Approx(2.f));
    CHECK_FALSE(gfx::rayTriangle({1.5f, 3.f, 1.5f}, {0, -1, 0}, a, b, c, t)); // jenseits der Schraegen
    CHECK_FALSE(gfx::rayTriangle({0.5f, 3.f, 0.5f}, {0, 1, 0}, a, b, c, t));  // zeigt weg
    CHECK_FALSE(gfx::rayTriangle({0.5f, 3.f, 0.5f}, {1, 0, 0}, a, b, c, t));  // parallel
    // Der Parameter zaehlt in Einheiten der (nicht normierten) Richtung
    REQUIRE(gfx::rayTriangle({0.5f, 3.f, 0.5f}, {0, -6, 0}, a, b, c, t));
    CHECK(t == doctest::Approx(0.5f));
}

TEST_CASE("pick: Affine-Umkehrung macht die Abbildung rueckgaengig") {
    for (int rot = 0; rot < 4; ++rot) {
        const gfx::Affine a = gfx::mul(gfx::Affine::from(gfx::Xform::footprint({10.f, 0.5f, 20.f}, 3.f, 2.f, rot), 1.3f),
                                       gfx::rotateAbout({1.f, 0.4f, 0.7f}, data::ModelAxis::X, 0.9f));
        gfx::Affine inv;
        REQUIRE(gfx::inverse(a, inv));
        for (const gfx::Vec3 p : {gfx::Vec3{0, 0, 0}, gfx::Vec3{3, 1, 2}, gfx::Vec3{-1.5f, 0.3f, 4.2f}}) {
            const gfx::Vec3 q = inv.apply(a.apply(p));
            CHECK(q.x == doctest::Approx(p.x).epsilon(0.0001));
            CHECK(q.y == doctest::Approx(p.y).epsilon(0.0001));
            CHECK(q.z == doctest::Approx(p.z).epsilon(0.0001));
        }
        // Richtungen: nur der lineare Teil, die Verschiebung faellt heraus
        const gfx::Vec3 d = inv.applyDir(a.applyDir({0.2f, -1.f, 0.4f}));
        CHECK(d.x == doctest::Approx(0.2f).epsilon(0.0001));
        CHECK(d.y == doctest::Approx(-1.f).epsilon(0.0001));
    }
    gfx::Affine flat; // alles auf eine Ebene gedrueckt: nicht umkehrbar
    flat.m[5] = 0.f;
    gfx::Affine out;
    CHECK_FALSE(gfx::inverse(flat, out));
}

// Zwei Tuerme mit einer Luecke: der Quader um beide wird getroffen, die Form nicht. Genau dieser Unterschied ist der
// Grund fuer den Treffertest gegen die Dreiecke — ein Klick durch die Luecke soll das Gebaeude dahinter erreichen.
TEST_CASE("pick: der Strahl trifft die Form, nicht die Huellbox") {
    const data::ModelDefs d = parse(R"({ "models": { "m": { "parts": [
        { "box": [0.0, 0.0, 0.4, 2.0], "y": [0, 1], "color": "#808080" },
        { "box": [1.6, 0.0, 2.0, 2.0], "y": [0, 1], "color": "#808080" } ] } } })");
    gfx::ModelSet set;
    set.add(d.models[0]);
    const gfx::CompiledModel& cm = set.models[0];
    const gfx::ModelRange body = set.parts[cm.body];
    CHECK(cm.hi.x == doctest::Approx(2.f)); // die Huellbox ueberspannt die Luecke

    f32 t = 0.f;
    // Von oben in die Luecke: nichts. Von oben auf einen Turm: Deckel bei y = 1.
    CHECK_FALSE(gfx::rayRange(set.mesh, body, {1.f, 5.f, 1.f}, {0, -1, 0}, t));
    REQUIRE(gfx::rayRange(set.mesh, body, {0.2f, 5.f, 1.f}, {0, -1, 0}, t));
    CHECK(t == doctest::Approx(4.f));
    // Waagerecht durch beide Tuerme: der naechste Treffer zaehlt (die Aussenwand des ersten bei x = 0)
    REQUIRE(gfx::rayRange(set.mesh, body, {-3.f, 0.5f, 1.f}, {1, 0, 0}, t));
    CHECK(t == doctest::Approx(3.f));

    // Dasselbe ueber eine Instanz: Gebaeude um eine Vierteldrehung gedreht an (10, 0, 20). Der Welt-Strahl wird mit
    // der Umkehrung der Instanzmatrix ins Modell geschickt; t bleibt der Abstand in der Welt.
    const gfx::Affine m = gfx::Affine::from(gfx::Xform::footprint({10.f, 0.f, 20.f}, 2.f, 2.f, 1));
    gfx::Affine inv;
    REQUIRE(gfx::inverse(m, inv));
    const gfx::Vec3 top = m.apply({0.2f, 1.f, 1.f}); // ein Punkt auf dem Deckel des ersten Turms, in der Welt
    const gfx::Vec3 o{top.x, 6.f, top.z}, dir{0, -1, 0};
    REQUIRE(gfx::rayRange(set.mesh, body, inv.apply(o), inv.applyDir(dir), t));
    CHECK(t == doctest::Approx(5.f));
    const gfx::Vec3 gap = m.apply({1.f, 1.f, 1.f});
    CHECK_FALSE(gfx::rayRange(set.mesh, body, inv.apply({gap.x, 6.f, gap.z}), inv.applyDir(dir), t));
}

TEST_CASE("terrain3d: der Mausstrahl trifft Land, Wasserflaeche und Berge dort, wo man sie sieht") {
    sim::World w;
    w.size = {12, 6};
    w.tiles.assign(72, {});
    auto set = [&](i32 x, i32 y, sim::Terrain t) { w.at(x, y).terrain = t; };
    for (i32 y = 0; y < 6; ++y)
        for (i32 x = 0; x < 12; ++x) set(x, y, x < 4 ? sim::Terrain::Water : sim::Terrain::Grass); // links Wasser, rechts Land
    for (i32 y = 1; y < 5; ++y)
        for (i32 x = 7; x < 10; ++x) set(x, y, sim::Terrain::Mountain);

    Vec2 hit;
    // Senkrecht von oben: die Kachel darunter, egal was sie ist
    REQUIRE(terrain3d::rayHit(w, {5.5f, 20.f, 2.5f}, {0, -1, 0}, hit));
    CHECK(hit.x == doctest::Approx(5.5f));
    CHECK(hit.y == doctest::Approx(2.5f));
    // Nach oben oder waagerecht: kein Treffer
    CHECK_FALSE(terrain3d::rayHit(w, {5.5f, 20.f, 2.5f}, {0, 1, 0}, hit));
    CHECK_FALSE(terrain3d::rayHit(w, {5.5f, 20.f, 2.5f}, {1, 0, 0}, hit));

    // Schraeg auf flaches Land: wie die Ebene y = 0
    const gfx::Vec3 o{5.5f, 10.f, 13.f}, d{0.f, -1.f, -1.f}; // 45 Grad, trifft y = 0 bei z = 3
    REQUIRE(terrain3d::rayHit(w, o, d, hit));
    CHECK(hit.x == doctest::Approx(5.5f));
    CHECK(hit.y == doctest::Approx(3.f).epsilon(0.001));

    // Schraeg aufs Wasser: die Wasserflaeche liegt unter Null — der Strahl fliegt weiter als bis zur Ebene y = 0
    REQUIRE(terrain3d::rayHit(w, {1.5f, 10.f, 13.f}, d, hit));
    CHECK(hit.x == doctest::Approx(1.5f));
    CHECK(hit.y == doctest::Approx(3.f + terrain3d::kWaterY).epsilon(0.001)); // z = 13 - (10 - kWaterY)
    CHECK(hit.y < 3.f);

    // Schraeg auf den Berg: er steht im Weg. Die Ebene y = 0 laege hinter ihm (z = 3), getroffen wird davor.
    REQUIRE(terrain3d::rayHit(w, {8.5f, 10.f, 13.f}, d, hit));
    CHECK(hit.x == doctest::Approx(8.5f));
    CHECK(hit.y > 3.2f);
    CHECK(hit.y < 5.f); // auf der Bergflanke, nicht davor im Gras
    CHECK(terrain3d::groundHeight(w, hit) > 0.2f);
    // Der Treffer liegt auf dem Strahl *und* auf dem Gelaende
    const f32 tHit = 13.f - hit.y; // d = (0, -1, -1): z faellt wie y
    CHECK(10.f - tHit == doctest::Approx(terrain3d::groundHeight(w, hit)).epsilon(0.02));

    // Ausserhalb der Karte: offenes Meer, der Punkt auf der Wasserflaeche
    REQUIRE(terrain3d::rayHit(w, {-20.f, 5.f, 2.5f}, {0, -1, 0}, hit));
    CHECK(hit.x == doctest::Approx(-20.f));
}
