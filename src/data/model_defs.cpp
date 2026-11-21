#include "data/model_defs.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>

namespace anno::data {

namespace {

using json = nlohmann::json;

constexpr u32 pack(u32 r, u32 g, u32 b) { return r | (g << 8) | (b << 16) | 0xFF000000u; }

struct Ctx {
    std::map<std::string, ModelColor, std::less<>> palette;
    std::vector<std::string>* warnings;
    std::string where; // "kontor", "mill/rotor 0" — Vorspann jeder Warnung
    void warn(const std::string& what) const { warnings->push_back("models: " + where + ": " + what); }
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
    return true;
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

} // namespace

const ModelDef* ModelDefs::find(std::string_view id) const {
    for (const ModelDef& m : models)
        if (m.id == id) return &m;
    return nullptr;
}

bool parseModels(std::string_view jsonText, ModelDefs& out, std::vector<std::string>& warnings) {
    out = {};
    const json j = json::parse(jsonText, nullptr, false, true); // keine Ausnahmen, Kommentare erlaubt
    if (!j.is_object()) {
        warnings.push_back("models: kein gueltiges JSON-Objekt");
        return false;
    }
    Ctx c;
    c.warnings = &warnings;
    c.where = "palette";
    if (j.contains("palette") && j["palette"].is_object())
        for (const auto& [name, v] : j["palette"].items()) {
            if (name.empty() || name[0] == '_') continue; // "_": Kommentar
            ModelColor col;
            if (parseColor(v, c, col)) c.palette[name] = col; // darf auf fruehere Eintraege und "party" verweisen
            else c.warn("'" + name + "' ist keine Farbe (#rrggbb)");
        }
    if (!j.contains("models") || !j["models"].is_object()) return true; // leere Datei: alles faellt auf den Ersatzquader
    for (const auto& [id, m] : j["models"].items()) {
        if (id.empty() || id[0] == '_') continue;
        c.where = id;
        // Ein falscher Typ in einem optionalen Feld (value<T>) wirft — das kostet dann dieses eine Modell, nicht die Datei.
        try {
            if (!m.is_object() || !m.contains("parts")) {
                c.warn("Modell ohne parts — uebersprungen");
                continue;
            }
            ModelDef def;
            def.id = id;
            parseParts(m["parts"], c, false, def.parts);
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
            if (def.parts.empty() && def.rotors.empty()) {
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

} // namespace anno::data
