#include "data/model_defs.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <memory>
#include <set>

namespace neuland::data {

namespace {

using json = nlohmann::json;

constexpr u32 pack(u32 r, u32 g, u32 b) { return r | (g << 8) | (b << 16) | 0xFF000000u; }

struct Ctx {
    std::map<std::string, ModelColor, std::less<>> palette;
    const ModelDefs* defs = nullptr; // die schon gelesenen Materialien
    std::vector<std::string>* warnings;
    std::string where; // "kontor", "mill/rotor 0" — Vorspann jeder Warnung
    void warn(const std::string& what) const { warnings->push_back("models: " + where + ": " + what); }

    // Netz-Dateien: jede wird je Lauf nur einmal gelesen (die Varianten eines Laeufers teilen sich eine).
    const MeshLoader* loadMesh = nullptr;
    std::map<std::string, std::unique_ptr<MeshAsset>, std::less<>> meshes; // nullptr = schon versucht, unbrauchbar
    const MeshAsset* mesh(const std::string& file) {
        if (const auto it = meshes.find(file); it != meshes.end()) {
            if (!it->second) warn("mesh '" + file + "' ist unbrauchbar (siehe oben)");
            return it->second.get();
        }
        std::unique_ptr<MeshAsset>& slot = meshes[file];
        std::vector<u8> bytes;
        if (!loadMesh || !*loadMesh || !(*loadMesh)(file, bytes)) {
            warn("mesh '" + file + "' nicht gefunden");
            return nullptr;
        }
        auto asset = std::make_unique<MeshAsset>();
        std::string error;
        if (!parseGlb(bytes, *asset, error)) {
            warn("mesh '" + file + "': " + error);
            return nullptr;
        }
        slot = std::move(asset);
        return slot.get();
    }
};

bool parseHex(std::string_view s, u32& out) {
    if (s.size() != 7 || s[0] != '#') return false;
    u32 v = 0;
    for (usize i = 1; i < 7; ++i) {
        const char c = s[i];
        const u32 d = c >= '0' && c <= '9' ? static_cast<u32>(c - '0')
                      : c >= 'a' && c <= 'f' ? static_cast<u32>(c - 'a' + 10)
                      : c >= 'A' && c <= 'F' ? static_cast<u32>(c - 'A' + 10) : 16u;
        if (d > 15) return false;
        v = v * 16 + d;
    }
    out = pack((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    return true;
}

// "#rrggbb", ein Palettenname, "party" (Parteifarbe) oder "party_dark" (dieselbe, abgedunkelt).
bool parseColor(const json& j, const Ctx& c, ModelColor& out) {
    if (!j.is_string()) return false;
    const std::string s = j.get<std::string>();
    if (s == "party") {
        out = {pack(255, 255, 255), true};
        return true;
    }
    if (s == "party_dark") {
        out = {pack(175, 175, 175), true};
        return true;
    }
    if (u32 rgba = 0; parseHex(s, rgba)) {
        out = {rgba, false};
        return true;
    }
    if (const auto it = c.palette.find(s); it != c.palette.end()) {
        out = it->second;
        return true;
    }
    return false;
}

// Name eines Materials -> Texturschicht. "none" (oder "") = ausdruecklich keine.
bool parseTex(const json& j, const Ctx& c, u8& out) {
    if (!j.is_string()) return false;
    const std::string s = j.get<std::string>();
    if (s.empty() || s == "none") {
        out = 0;
        return true;
    }
    out = c.defs ? c.defs->layerOf(s) : u8{0};
    return out != 0;
}

// Liest ein Array aus genau `n` Zahlen.
bool numbers(const json& j, f32* out, usize n) {
    if (!j.is_array() || j.size() != n) return false;
    for (usize i = 0; i < n; ++i) {
        if (!j[i].is_number()) return false;
        out[i] = j[i].get<f32>();
    }
    return true;
}

bool parseAxis(const json& j, ModelAxis& out) {
    if (!j.is_string()) return false;
    const std::string s = j.get<std::string>();
    if (s == "x") out = ModelAxis::X;
    else if (s == "y") out = ModelAxis::Y;
    else if (s == "z") out = ModelAxis::Z;
    else return false;
    return true;
}

// Ein Teil. false = uebersprungen (die Warnung steht dann schon in c.warnings).
bool parsePart(const json& j, const Ctx& c, bool inRotor, ModelPart& p) {
    if (!j.is_object()) {
        c.warn("Teil ist kein Objekt");
        return false;
    }
    static constexpr struct {
        const char* key;
        ModelPartKind kind;
    } kKinds[] = {{"box", ModelPartKind::Box},   {"gable", ModelPartKind::Gable}, {"hip", ModelPartKind::Hip},     {"cone", ModelPartKind::Cone},
                  {"quad", ModelPartKind::Quad}, {"decal", ModelPartKind::Decal}, {"blade", ModelPartKind::Blade}, {"disc", ModelPartKind::Disc}};
    const char* key = nullptr;
    for (const auto& k : kKinds)
        if (j.contains(k.key)) {
            if (key) {
                c.warn(std::string("Teil nennt zwei Formen (") + key + ", " + k.key + ")");
                return false;
            }
            key = k.key;
            p.kind = k.kind;
        }
    if (!key) {
        c.warn("Teil ohne bekannte Form (box, gable, hip, cone, quad, decal, blade, disc)");
        return false;
    }
    auto fail = [&](const char* what) {
        c.warn(std::string(key) + ": " + what);
        return false;
    };
    if (!j.contains("color") || !parseColor(j["color"], c, p.color)) return fail("color fehlt oder ist unbekannt");
    p.color2 = p.color;
    auto second = [&](const char* name) { // optionale Zweitfarbe; ein Tippfehler darin soll auffallen
        if (!j.contains(name)) return true;
        return parseColor(j[name], c, p.color2);
    };
    // "tex": Material der Flaechen in `color`, als ["a", "b"] auch das der Zweitfarbe (Deckel, Giebel). Ohne "tex"
    // gilt, was die Palettenfarbe mitbringt. Erst nach dem switch auswerten: dort entsteht color2.
    auto textures = [&] {
        if (!j.contains("tex")) return true;
        const json& t = j["tex"];
        if (t.is_array()) return t.size() == 2 && parseTex(t[0], c, p.color.tex) && parseTex(t[1], c, p.color2.tex);
        const bool same = p.color2 == p.color; // Zweitfarbe nicht eigens gesetzt: sie traegt dasselbe Material
        if (!parseTex(t, c, p.color.tex)) return false;
        if (same) p.color2.tex = p.color.tex;
        return true;
    };
    auto yRange = [&] {
        f32 y[2];
        if (!j.contains("y") || !numbers(j["y"], y, 2) || !(y[1] > y[0])) return false;
        p.y0 = y[0];
        p.y1 = y[1];
        return true;
    };
    auto rect = [&] { return numbers(j[key], p.rect, 4) && p.rect[2] > p.rect[0] && p.rect[3] > p.rect[1]; };
    auto axisAndAt = [&](const json& center) { // Blade/Disc: Mittelpunkt und Achse, im Rotor beide optional
        if (!center.is_null()) {
            if (!numbers(center, p.at, 3)) return false;
            p.atGiven = true;
        }
        if (j.contains("axis")) {
            if (!parseAxis(j["axis"], p.axis)) return false;
            p.axisGiven = true;
        }
        return inRotor || (p.atGiven && p.axisGiven);
    };

    switch (p.kind) {
    case ModelPartKind::Box:
        if (!rect()) return fail("erwartet [x0, z0, x1, z1] mit x1 > x0 und z1 > z0");
        if (!yRange()) return fail("y: [unten, oben] fehlt");
        if (!second("top")) return fail("top ist keine bekannte Farbe");
        p.taper = j.value("taper", 0.f);
        if (p.taper < 0.f || p.taper * 2.f >= std::min(p.rect[2] - p.rect[0], p.rect[3] - p.rect[1])) return fail("taper zu gross");
        break;
    case ModelPartKind::Gable: {
        if (!rect()) return fail("erwartet [x0, z0, x1, z1] mit x1 > x0 und z1 > z0");
        if (!yRange()) return fail("y: [Traufe, First] fehlt");
        if (!second("end")) return fail("end ist keine bekannte Farbe");
        p.alongX = (p.rect[2] - p.rect[0]) >= (p.rect[3] - p.rect[1]); // Vorgabe: First entlang der laengeren Seite
        if (j.contains("axis")) {
            ModelAxis a;
            if (!parseAxis(j["axis"], a) || a == ModelAxis::Y) return fail("axis: x oder z");
            p.alongX = a == ModelAxis::X;
        }
        break;
    }
    case ModelPartKind::Hip:
        if (!rect()) return fail("erwartet [x0, z0, x1, z1] mit x1 > x0 und z1 > z0");
        if (!yRange()) return fail("y: [unten, Spitze] fehlt");
        break;
    case ModelPartKind::Cone: {
        f32 c2[2];
        if (!numbers(j[key], c2, 2)) return fail("erwartet [x, z] der Achse");
        p.at[0] = c2[0];
        p.at[2] = c2[1];
        if (!yRange()) return fail("y: [unten, oben] fehlt");
        const json r = j.value("r", json());
        f32 rr[2];
        if (r.is_number()) {
            p.r0 = r.get<f32>();
            p.r1 = 0.f;
        } else if (numbers(r, rr, 2)) {
            p.r0 = rr[0];
            p.r1 = rr[1];
        } else {
            return fail("r: Radius oder [unten, oben] fehlt");
        }
        if (!(p.r0 > 0.f) || p.r1 < 0.f) return fail("r: unten > 0, oben >= 0");
        p.sides = j.value("sides", 8);
        if (p.sides < 3 || p.sides > 32) return fail("sides: 3..32");
        if (!second("top")) return fail("top ist keine bekannte Farbe");
        break;
    }
    case ModelPartKind::Quad: {
        const json& q = j[key];
        if (!q.is_array() || q.size() != 4) return fail("erwartet vier Punkte [x, y, z]");
        for (usize i = 0; i < 4; ++i)
            if (!numbers(q[i], p.pts[i], 3)) return fail("erwartet vier Punkte [x, y, z]");
        break;
    }
    case ModelPartKind::Decal: {
        const std::string w = j[key].is_string() ? j[key].get<std::string>() : std::string();
        if (w == "+x") p.wall = ModelWall::PosX;
        else if (w == "-x") p.wall = ModelWall::NegX;
        else if (w == "+z") p.wall = ModelWall::PosZ;
        else if (w == "-z") p.wall = ModelWall::NegZ;
        else return fail("erwartet die Wand: +x, -x, +z oder -z");
        if (!yRange()) return fail("y: [unten, oben] fehlt");
        f32 u[2];
        if (!j.contains("u") || !numbers(j["u"], u, 2) || !(u[1] > u[0])) return fail("u: [von, bis] entlang der Wand fehlt");
        p.u0 = u[0];
        p.u1 = u[1];
        p.of = j.value("of", -1);
        break;
    }
    case ModelPartKind::Blade: {
        if (!j[key].is_number_integer()) return fail("erwartet die Zahl der Fluegel");
        p.sides = j[key].get<i32>();
        if (p.sides < 1 || p.sides > 16) return fail("1..16 Fluegel");
        if (!axisAndAt(j.value("at", json()))) return fail("at/axis fehlen oder sind falsch (ausserhalb eines Rotors sind beide Pflicht)");
        f32 r[2];
        if (!j.contains("r") || !numbers(j["r"], r, 2) || !(r[1] > r[0]) || r[0] < 0.f) return fail("r: [innen, aussen] fehlt");
        p.r0 = r[0];
        p.r1 = r[1];
        p.width = j.value("width", 0.1f);
        if (!(p.width > 0.f)) return fail("width > 0");
        break;
    }
    case ModelPartKind::Disc:
        if (!axisAndAt(j[key])) return fail("erwartet [x, y, z] und axis (im Rotor: null bzw. weglassen = dessen pivot/axis)");
        if (!j.contains("r") || !j["r"].is_number() || !(j["r"].get<f32>() > 0.f)) return fail("r > 0 fehlt");
        p.r0 = j["r"].get<f32>();
        p.width = j.value("width", 0.05f);
        p.sides = j.value("sides", 8);
        if (!(p.width > 0.f) || p.sides < 3 || p.sides > 32) return fail("width > 0, sides 3..32");
        break;
    }
    if (!textures()) return fail("tex: unbekanntes Material (Name aus materials, \"none\", oder [Flaeche, Zweitfarbe])");
    return true;
}

MaterialPattern patternByName(const std::string& s, bool& ok) {
    static constexpr struct {
        const char* name;
        MaterialPattern pattern;
    } kPatterns[] = {{"noise", MaterialPattern::Noise},   {"bricks", MaterialPattern::Bricks}, {"shingles", MaterialPattern::Shingles},
                     {"planks", MaterialPattern::Planks}, {"cobble", MaterialPattern::Cobble}, {"rows", MaterialPattern::Rows},
                     {"gravel", MaterialPattern::Gravel}, {"meadow", MaterialPattern::Meadow},
                     {"sand", MaterialPattern::Sand}, {"rock", MaterialPattern::Rock}};
    for (const auto& k : kPatterns)
        if (s == k.name) {
            ok = true;
            return k.pattern;
        }
    ok = false;
    return MaterialPattern::Noise;
}

// Eine Zahl oder ein Paar [u, v]. Fehlt der Schluessel, bleibt `out`, wie es ist.
template <class T>
bool pairOf(const json& j, const char* key, T out[2]) {
    if (!j.contains(key)) return true;
    const json& v = j[key];
    if (v.is_number()) {
        out[0] = out[1] = v.get<T>();
        return true;
    }
    if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) return false;
    out[0] = v[0].get<T>();
    out[1] = v[1].get<T>();
    return true;
}

bool parseMaterial(const json& j, const Ctx& c, MaterialDef& m) {
    if (!j.is_object()) {
        c.warn("Material ist kein Objekt");
        return false;
    }
    bool ok = false;
    const std::string pattern = j.value("pattern", std::string("noise"));
    m.pattern = patternByName(pattern, ok);
    if (!ok) {
        c.warn("pattern '" + pattern + "' unbekannt (noise, bricks, shingles, planks, cobble, rows, gravel, meadow, sand, rock)");
        return false;
    }
    if (!pairOf(j, "size", m.size) || !(m.size[0] > 0.01f) || !(m.size[1] > 0.01f)) {
        c.warn("size: Tiles je Wiederholung, eine Zahl oder [u, v], > 0");
        return false;
    }
    if (!pairOf(j, "count", m.count) || m.count[0] < 1 || m.count[1] < 1 || m.count[0] > 128 || m.count[1] > 128) {
        c.warn("count: Zellen je Wiederholung, eine Zahl oder [u, v], 1..128");
        return false;
    }
    m.strength = std::clamp(j.value("strength", 0.25f), 0.f, 1.f);
    m.gap = std::clamp(j.value("gap", m.gap), 0.f, 0.45f);
    m.vary = std::clamp(j.value("vary", m.vary), 0.f, 1.f);
    m.grain = std::clamp(j.value("grain", m.grain), 0.f, 1.f);
    m.relief = std::clamp(j.value("relief", m.relief), 0.f, 1.f);
    m.octaves = std::clamp(j.value("octaves", m.octaves), 1, 6);
    m.seed = j.value("seed", m.seed);
    return true;
}

void parseMaterials(const json& j, Ctx& c, ModelDefs& out) {
    // Die vier Gelaende-Schichten stehen immer vorn (Schicht 1..4), ob die Datei sie nennt oder nicht.
    for (const std::string_view id : kTerrainMaterials) out.materials.emplace_back().id = std::string(id);
    if (!j.contains("materials")) return;
    if (!j["materials"].is_object()) {
        c.warn("materials ist kein Objekt");
        return;
    }
    for (const auto& [id, jm] : j["materials"].items()) {
        if (id.empty() || id[0] == '_') continue;
        c.where = "materials/" + id;
        try {
            MaterialDef m;
            m.id = id;
            if (!parseMaterial(jm, c, m)) continue;
            if (const u8 layer = out.layerOf(id)) { // eine der festen Schichten
                out.materials[layer - 1u] = std::move(m);
            } else if (out.materials.size() >= kMaxMaterials) {
                c.warn("zu viele Materialien (hoechstens " + std::to_string(kMaxMaterials) + ") — uebersprungen");
            } else {
                out.materials.push_back(std::move(m));
            }
        } catch (const json::exception& e) {
            c.warn(std::string("falscher Typ — Material uebersprungen: ") + e.what());
        }
    }
}

void parseLight(const json& j, const Ctx& c, LightDef& out) {
    if (!j.contains("light")) return;
    const json& l = j["light"];
    if (!l.is_object()) {
        c.warn("light ist kein Objekt");
        return;
    }
    auto vec = [&](const char* key, f32 dst[3], f32 lo, f32 hi) {
        if (!l.contains(key)) return;
        f32 v[3];
        if (!numbers(l[key], v, 3) || v[0] < lo || v[1] < lo || v[2] < lo || v[0] > hi || v[1] > hi || v[2] > hi) {
            c.warn(std::string(key) + ": erwartet drei Zahlen im Bereich — Vorgabe bleibt");
            return;
        }
        for (int i = 0; i < 3; ++i) dst[i] = v[i];
    };
    f32 dir[3] = {out.sunDir[0], out.sunDir[1], out.sunDir[2]};
    vec("sun_dir", dir, -1e3f, 1e3f);
    if (dir[1] > 0.05f) { // die Sonne steht ueber dem Horizont, sonst gibt es weder Licht noch eine Schattenkarte
        for (int i = 0; i < 3; ++i) out.sunDir[i] = dir[i];
    } else {
        c.warn("sun_dir: y muss > 0 sein (Richtung zur Sonne) — Vorgabe bleibt");
    }
    vec("sun", out.sun, 0.f, 4.f);
    vec("sky", out.sky, 0.f, 4.f);
    vec("ground", out.ground, 0.f, 4.f);
    if (l.contains("shadow")) {
        if (l["shadow"].is_number()) out.shadow = std::clamp(l["shadow"].get<f32>(), 0.f, 1.f);
        else c.warn("shadow: erwartet eine Zahl 0..1 — Vorgabe bleibt");
    }
}

void parseParts(const json& arr, const Ctx& c, bool inRotor, std::vector<ModelPart>& out) {
    if (!arr.is_array()) {
        c.warn("parts ist kein Array");
        return;
    }
    for (const json& jp : arr) {
        ModelPart p;
        if (!parsePart(jp, c, inRotor, p)) continue;
        if (p.kind == ModelPartKind::Decal) { // die Wand, an der es haengt, muss ein frueherer Quader sein
            i32 of = p.of;
            if (of < 0)
                for (i32 k = static_cast<i32>(out.size()) - 1; k >= 0 && of < 0; --k)
                    if (out[static_cast<usize>(k)].kind == ModelPartKind::Box) of = k;
            if (of < 0 || of >= static_cast<i32>(out.size()) || out[static_cast<usize>(of)].kind != ModelPartKind::Box) {
                c.warn("decal: kein Quader, an dessen Wand es haengen kann (of)");
                continue;
            }
            p.of = of;
        }
        out.push_back(p);
    }
}

// "join:-n+e", "yard:s", "rare:crow": when the node is there (ModelPartUse). false = the prefix is known, but what follows is not.
bool parsePartUse(std::string_view name, ModelMeshPart& part) {
    auto bitOf = [](std::string_view s) -> u8 {
        constexpr std::string_view names[8] = {"n", "e", "s", "w", "ne", "se", "sw", "nw"};
        for (int i = 0; i < 8; ++i)
            if (names[i] == s) return static_cast<u8>(1 << i);
        return 0;
    };
    if (name.starts_with("rare:")) {
        part.use = ModelPartUse::Rare;
    } else if (name.starts_with("yard:")) {
        part.use = ModelPartUse::Yard;
        part.need = bitOf(name.substr(5));
        return part.need != 0 && part.need <= kJoinW;
    } else if (name.starts_with("join:")) {
        part.use = ModelPartUse::Join;
        for (std::string_view rest = name.substr(5); !rest.empty();) {
            if (rest[0] != '+' && rest[0] != '-') return false;
            const usize end = std::min(rest.find_first_of("+-", 1), rest.size());
            const u8 bit = bitOf(rest.substr(1, end - 1));
            if (!bit) return false;
            (rest[0] == '+' ? part.need : part.forbid) |= bit;
            rest.remove_prefix(end);
        }
    }
    return true;
}

// "mesh": ein in Blender gebautes Netz (Devlog 060). Die Knoten der Datei werden zu Teilen des Modells: was sich im
// Clip nicht bewegt, zu einem stillen Sammelteil; jeder bewegte Knoten zu einem eigenen Teil mit seiner Lage an
// kClipSamples + 1 Stuetzstellen. false = das Modell hat kein brauchbares Netz (die Warnung steht dann schon da).
bool parseMeshModel(const json& m, Ctx& c, ModelDef& def) {
    if (!m["mesh"].is_string()) {
        c.warn("mesh: erwartet einen Dateinamen");
        return false;
    }
    const std::string file = m["mesh"].get<std::string>();
    // Ein blosser Dateiname: models.json soll nicht aus dem Modell-Verzeichnis hinauszeigen koennen.
    if (file.empty() || file.front() == '.' || file.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") != std::string::npos) {
        c.warn("mesh '" + file + "': nur ein Dateiname aus assets/models (Buchstaben, Ziffern, _ - .)");
        return false;
    }
    const MeshAsset* asset = c.mesh(file);
    if (!asset) return false;
    const f32 scale = m.value("scale", 1.f);
    if (!(scale > 1e-4f) || scale > 1e4f) {
        c.warn("scale: erwartet eine Zahl > 0 (Tiles je Einheit der Datei)");
        return false;
    }

    // "clip": ein Objekt oder eine Liste davon (Devlog 066) — je Eintrag eine Animation der Datei und ihr Antrieb.
    std::vector<const MeshClip*> clips;
    if (m.contains("clip")) {
        const json& all = m["clip"];
        const json list = all.is_array() ? all : json::array({all});
        for (const json& jc : list) {
            if (!jc.is_object()) {
                c.warn("clip ist kein Objekt — dieser Clip entfaellt");
                continue;
            }
            const std::string name = jc.value("name", std::string());
            const MeshClip* clip = asset->clip(name);
            if (!clip) {
                c.warn("clip '" + name + "' gibt es in '" + file + "' nicht — seine Teile stehen still");
                continue;
            }
            const std::string drive = jc.value("drive", std::string("distance"));
            if (drive != "work" && drive != "distance" && drive != "time") c.warn("clip: drive '" + drive + "' unbekannt (work, distance, time) — nehme time");
            ModelClip mc;
            mc.drive = animDriveByName(drive, AnimDriveDef::Time);
            mc.cycles = jc.value("cycles", 1.f);
            mc.period = jc.value("period", 1.f);
            if (jc.contains("sweep")) {
                const json& sw = jc["sweep"];
                if (sw.is_array() && sw.size() == 2 && sw[0].is_number() && sw[1].is_number()) mc.sweep[0] = sw[0].get<f32>(), mc.sweep[1] = sw[1].get<f32>();
                else c.warn("clip: sweep expects [x, z]");
            }
            def.clips.push_back(mc);
            clips.push_back(clip);
        }
    }

    // Farben: "colors" ordnet einem Materialnamen aus Blender eine Farbe des Spiels zu (#rrggbb, Palette, party —
    // als { color, tex } auch mit Material). Ein Material namens "party"/"party_dark" traegt von sich aus die
    // Parteifarbe; alles andere behaelt die Grundfarbe aus Blender.
    std::map<std::string, ModelColor, std::less<>> colors;
    if (m.contains("colors")) {
        if (!m["colors"].is_object()) {
            c.warn("colors ist kein Objekt");
        } else {
            for (const auto& [name, v] : m["colors"].items()) {
                if (name.empty() || name[0] == '_') continue;
                ModelColor col;
                const bool obj = v.is_object();
                if (!parseColor(obj && v.contains("color") ? v["color"] : v, c, col)) {
                    c.warn("colors: '" + name + "' ist keine Farbe");
                    continue;
                }
                if (obj && v.contains("tex") && !parseTex(v["tex"], c, col.tex)) c.warn("colors: '" + name + "': tex nennt kein bekanntes Material");
                colors[name] = col;
            }
        }
    }
    std::set<std::string, std::less<>> used;
    auto colorOf = [&](const MeshSurface& s) -> ModelColor {
        if (const auto it = colors.find(s.material); it != colors.end()) {
            used.insert(s.material);
            return it->second;
        }
        ModelColor col;
        if (parseColor(json(s.material), Ctx{}, col) && col.party) return col; // ohne Palette: nur "party"/"party_dark" passen
        return {s.rgba | 0xFF000000u, false, 0};
    };

    // Je Clip die Lage aller Knoten an kClipSamples + 1 Stuetzstellen; ohne Clip nur die Ruhelage. Ein Clip setzt
    // nur seine eigenen Kurven — was ein anderer Clip bewegt, steht dabei in der Ruhelage.
    const usize frames = clips.empty() ? 1 : kClipSamples + 1;
    std::vector<std::vector<std::vector<Affine12>>> world(std::max<usize>(clips.size(), 1), std::vector<std::vector<Affine12>>(frames));
    for (usize ci = 0; ci < world.size(); ++ci) {
        const MeshClip* clip = clips.empty() ? nullptr : clips[ci];
        for (usize k = 0; k < frames; ++k) {
            const f32 t = clip ? clip->start + (clip->end - clip->start) * static_cast<f32>(k) / static_cast<f32>(kClipSamples) : 0.f;
            nodeTransforms(*asset, clip, t, world[ci][k]);
        }
    }
    auto movesIn = [&](usize ci, usize n) {
        for (usize k = 1; k < frames; ++k)
            for (usize i = 0; i < 12; ++i)
                if (std::abs(world[ci][k][n][i] - world[ci][0][n][i]) > 1e-5f) return true;
        return false;
    };
    ModelMeshPart still;
    std::vector<ModelMeshPart> moving, pieces; // pieces: still, but not always there (Devlog 105)
    for (usize n = 0; n < asset->nodes.size(); ++n) {
        const MeshNode& node = asset->nodes[n];
        if (node.surfaces.empty()) continue;
        bool moves = false;
        usize owner = 0;
        for (usize ci = 0; ci < clips.size(); ++ci) {
            if (!movesIn(ci, n)) continue;
            if (moves) {
                c.warn("Knoten '" + node.name + "' bewegt sich in mehreren Clips — es gilt der erste");
                break;
            }
            moves = true;
            owner = ci;
        }
        ModelMeshPart part;
        if (!parsePartUse(node.name, part)) {
            c.warn("node '" + node.name + "': expects join:<+|-><n e s w ne se sw nw>..., yard:<n e s w> or rare:<name> — left out");
            continue;
        }
        if (moves && (part.use == ModelPartUse::Join || part.use == ModelPartUse::Yard)) {
            c.warn("node '" + node.name + "': a piece of ground or fence cannot move — left out");
            continue;
        }
        const bool piece = !moves && part.use != ModelPartUse::Always;
        ModelMeshPart& dst = moves || piece ? part : still;
        for (const MeshSurface& s : node.surfaces) {
            ModelMeshSurface out;
            out.color = colorOf(s);
            out.idx = s.idx;
            out.pos = s.pos;
            // Die Ecken liegen immer in Tiles — auch die der bewegten Teile, deren Lage `frames` dann nur noch dreht
            // und verschiebt. Die Texturen rechnen mit diesen Koordinaten (kMatAuto); in Metern waeren sie zu fein.
            if (!moves) { // steht still: gleich in Modellkoordinaten
                const Affine12& a = world[0][0][n];
                for (usize v = 0; v + 2 < out.pos.size(); v += 3) {
                    const f32 x = s.pos[v], y = s.pos[v + 1], z = s.pos[v + 2];
                    out.pos[v] = (a[0] * x + a[1] * y + a[2] * z + a[3]) * scale;
                    out.pos[v + 1] = (a[4] * x + a[5] * y + a[6] * z + a[7]) * scale;
                    out.pos[v + 2] = (a[8] * x + a[9] * y + a[10] * z + a[11]) * scale;
                }
            } else {
                for (f32& x : out.pos) x *= scale;
            }
            dst.surfaces.push_back(std::move(out));
        }
        if (moves) {
            part.node = node.name;
            part.clip = static_cast<u32>(owner);
            part.frames.reserve(frames);
            for (usize k = 0; k < frames; ++k) {
                Affine12 f = world[owner][k][n]; // die Ecken sind schon skaliert: nur die Verschiebung kommt noch in Tiles
                f[3] *= scale;
                f[7] *= scale;
                f[11] *= scale;
                part.frames.push_back(f);
            }
            moving.push_back(std::move(part));
        } else if (piece) {
            part.node = node.name;
            pieces.push_back(std::move(part));
        }
    }
    for (const auto& [name, col] : colors)
        if (!used.contains(name)) c.warn("colors: ein Material '" + name + "' gibt es in '" + file + "' nicht");
    if (!still.surfaces.empty()) def.mesh.push_back(std::move(still));
    for (ModelMeshPart& p : pieces) def.mesh.push_back(std::move(p));
    for (ModelMeshPart& p : moving) def.mesh.push_back(std::move(p));
    return !def.mesh.empty();
}

} // namespace

MeshLoader meshLoaderFromDir(std::string dir) {
    return [dir = std::move(dir)](const std::string& file, std::vector<u8>& bytes) {
        std::ifstream f(dir + "/" + file, std::ios::binary);
        if (!f) return false;
        constexpr std::streamsize kMaxBytes = 32 << 20; // weit ueber jedem Low-Poly-Modell; schuetzt vor einer falschen Datei
        f.seekg(0, std::ios::end);
        const std::streamsize size = f.tellg();
        if (size <= 0 || size > kMaxBytes) return false;
        f.seekg(0);
        bytes.resize(static_cast<usize>(size));
        f.read(reinterpret_cast<char*>(bytes.data()), size);
        return f.gcount() == size;
    };
}

const ModelDef* ModelDefs::find(std::string_view id) const {
    for (const ModelDef& m : models)
        if (m.id == id) return &m;
    return nullptr;
}

u8 ModelDefs::layerOf(std::string_view material) const {
    for (usize i = 0; i < materials.size(); ++i)
        if (materials[i].id == material) return static_cast<u8>(i + 1);
    return 0;
}

bool parseModels(std::string_view jsonText, ModelDefs& out, std::vector<std::string>& warnings, const MeshLoader& loadMesh) {
    out = {};
    const json j = json::parse(jsonText, nullptr, false, true); // keine Ausnahmen, Kommentare erlaubt
    if (!j.is_object()) {
        for (const std::string_view id : kTerrainMaterials) out.materials.emplace_back().id = std::string(id);
        warnings.push_back("models: kein gueltiges JSON-Objekt");
        return false;
    }
    Ctx c;
    c.warnings = &warnings;
    c.defs = &out;
    c.loadMesh = &loadMesh;
    c.where = "materials";
    parseMaterials(j, c, out); // zuerst: Palette und Teile verweisen darauf
    c.where = "light";
    parseLight(j, c, out.light);
    c.where = "palette";
    if (j.contains("palette") && j["palette"].is_object())
        for (const auto& [name, v] : j["palette"].items()) {
            if (name.empty() || name[0] == '_') continue; // "_": Kommentar
            // "#rrggbb" oder { "color": ..., "tex": Material } — die Farbe bringt dann ihr Material mit.
            ModelColor col;
            const bool obj = v.is_object();
            if (!parseColor(obj && v.contains("color") ? v["color"] : v, c, col)) { // darf auf fruehere Eintraege und "party" verweisen
                c.warn("'" + name + "' ist keine Farbe (#rrggbb)");
                continue;
            }
            if (obj && v.contains("tex") && !parseTex(v["tex"], c, col.tex)) c.warn("'" + name + "': tex nennt kein bekanntes Material");
            c.palette[name] = col;
        }
    if (!j.contains("models") || !j["models"].is_object()) return true; // leere Datei: alles faellt auf den Ersatzquader
    for (const auto& [id, m] : j["models"].items()) {
        if (id.empty() || id[0] == '_') continue;
        c.where = id;
        // Ein falscher Typ in einem optionalen Feld (value<T>) wirft — das kostet dann dieses eine Modell, nicht die Datei.
        try {
            if (!m.is_object() || (!m.contains("parts") && !m.contains("mesh"))) {
                c.warn("Modell ohne parts und ohne mesh — uebersprungen");
                continue;
            }
            ModelDef def;
            def.id = id;
            if (m.contains("parts")) parseParts(m["parts"], c, false, def.parts);
            if (m.contains("mesh") && !parseMeshModel(m, c, def)) def.mesh.clear();
            if (m.contains("rotors") && m["rotors"].is_array()) {
                usize n = 0;
                for (const json& jr : m["rotors"]) {
                    c.where = id + "/rotor " + std::to_string(n++);
                    ModelRotor r;
                    // axis darf ein Vorzeichen tragen: "-z" dreht um dieselbe Achse andersherum.
                    json axis = jr.is_object() && jr.contains("axis") ? jr["axis"] : json();
                    if (axis.is_string() && axis.get<std::string>().size() == 2 && axis.get<std::string>()[0] == '-') {
                        r.reverse = true;
                        axis = axis.get<std::string>().substr(1);
                    }
                    if (!jr.is_object() || !jr.contains("pivot") || !numbers(jr["pivot"], r.pivot, 3) || !parseAxis(axis, r.axis) ||
                        !jr.contains("parts")) {
                        c.warn("pivot [x, y, z], axis und parts sind Pflicht — uebersprungen");
                        continue;
                    }
                    const std::string drive = jr.value("drive", std::string("time"));
                    if (drive != "work" && drive != "distance" && drive != "time") c.warn("drive '" + drive + "' unbekannt (work, distance, time) — nehme time");
                    r.drive = animDriveByName(drive, AnimDriveDef::Time);
                    r.cycles = jr.value("cycles", 1.f);
                    r.period = jr.value("period", 1.f);
                    parseParts(jr["parts"], c, true, r.parts);
                    if (!r.parts.empty()) def.rotors.push_back(std::move(r));
                }
                c.where = id;
            }
            if (m.contains("trip")) {
                f32 trip[2] = {0.f, 0.f};
                if (numbers(m["trip"], trip, 2) && trip[0] > 0.f && trip[0] < trip[1] && trip[1] < 1.f) {
                    def.tripOut = trip[0];
                    def.tripBack = trip[1];
                } else {
                    c.warn("trip: erwartet [out, back] mit 0 < out < back < 1 — nehme [0.25, 0.75]");
                }
            }
            if (m.contains("reach")) {
                const f32 reach = m.value("reach", 0.f);
                if (reach >= 0.f && reach <= 2.f) def.tripReach = reach;
                else c.warn("reach: erwartet 0..2 Tiles — nehme 0");
            }
            def.turn = m.value("turn", false);
            if (m.contains("marker")) {
                const f32 marker = m.value("marker", 0.f);
                if (marker > 0.f && marker <= 3.f) def.marker = marker;
                else c.warn("marker: expects 0..3 tiles — using the top of the model");
            }
            if (def.parts.empty() && def.rotors.empty() && def.mesh.empty()) {
                c.warn("kein gueltiges Teil — uebersprungen");
                continue;
            }
            out.models.push_back(std::move(def));
        } catch (const json::exception& e) {
            c.warn(std::string("falscher Typ — Modell uebersprungen: ") + e.what());
        }
    }
    return true;
}

ModelDef fallbackModel(std::string id, f32 w, f32 h) {
    ModelDef def;
    def.id = std::move(id);
    ModelPart p;
    p.kind = ModelPartKind::Box;
    p.color = p.color2 = {pack(190, 60, 190), false}; // auffaellig: ein fehlendes Modell soll man sehen
    p.rect[0] = 0.15f;
    p.rect[1] = 0.15f;
    p.rect[2] = std::max(0.3f, w - 0.15f);
    p.rect[3] = std::max(0.3f, h - 0.15f);
    p.y0 = 0.f;
    p.y1 = 0.6f;
    def.parts.push_back(p);
    return def;
}

} // namespace neuland::data
