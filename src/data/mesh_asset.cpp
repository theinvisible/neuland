#include "data/mesh_asset.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace neuland::data {

namespace {

using json = nlohmann::json;

constexpr u32 kMagic = 0x46546C67u;     // "glTF"
constexpr u32 kChunkJson = 0x4E4F534Au; // "JSON"
constexpr u32 kChunkBin = 0x004E4942u;  // "BIN\0"
constexpr usize kMaxElements = 1u << 20; // Ecken, Indizes oder Stuetzstellen je Accessor — weit ueber jedem Modell hier
constexpr usize kMaxNodes = 4096;

constexpr int kFloat = 5126, kUByte = 5121, kUShort = 5123, kUInt = 5125;

u32 readU32(const u8* p) { return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) | (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24); }
f32 readF32(const u8* p) {
    const u32 bits = readU32(p); // glTF ist little-endian, unabhaengig vom Rechner
    f32 v;
    std::memcpy(&v, &bits, sizeof v);
    return v;
}

// Ein Accessor, schon gegen die Grenzen des Binaerblocks geprueft.
struct View {
    const u8* data = nullptr;
    usize stride = 0, count = 0;
    int comps = 0, type = 0;
    const u8* at(usize i) const { return data + i * stride; }
};

struct Reader {
    const json& j;
    std::span<const u8> bin;
    std::string& error;

    bool fail(const std::string& what) {
        if (error.empty()) error = what;
        return false;
    }
    // Ganzzahl >= 0 aus einem Objekt; false, wenn sie fehlt (und `need`) oder kein solcher Wert ist.
    bool index(const json& o, const char* key, usize& out, bool need = true) {
        if (!o.is_object() || !o.contains(key)) return !need;
        const json& v = o[key];
        if (!v.is_number_unsigned()) return false;
        out = v.get<usize>();
        return true;
    }
    bool view(usize accessor, const char* type, int comps, View& out) {
        if (!j.contains("accessors") || !j["accessors"].is_array() || accessor >= j["accessors"].size()) return fail("Accessor fehlt");
        const json& a = j["accessors"][accessor];
        if (!a.is_object() || a.contains("sparse")) return fail("Accessor mit sparse wird nicht gelesen");
        usize bv = 0, off = 0, count = 0, ctype = 0;
        if (!index(a, "bufferView", bv) || !index(a, "count", count) || !index(a, "componentType", ctype) || !index(a, "byteOffset", off, false))
            return fail("Accessor unvollstaendig");
        if (!a.contains("type") || !a["type"].is_string() || a["type"].get<std::string>() != type) return fail(std::string("Accessor ist kein ") + type);
        if (count > kMaxElements) return fail("Accessor zu gross");
        usize csize = 0;
        switch (static_cast<int>(ctype)) {
        case kFloat: case kUInt: csize = 4; break;
        case kUShort: csize = 2; break;
        case kUByte: csize = 1; break;
        default: return fail("Accessor mit unbekanntem componentType");
        }
        if (!j.contains("bufferViews") || !j["bufferViews"].is_array() || bv >= j["bufferViews"].size()) return fail("bufferView fehlt");
        const json& b = j["bufferViews"][bv];
        usize buffer = 0, bvOff = 0, bvLen = 0, stride = 0;
        if (!index(b, "buffer", buffer) || buffer != 0 || !index(b, "byteLength", bvLen) || !index(b, "byteOffset", bvOff, false) ||
            !index(b, "byteStride", stride, false))
            return fail("bufferView unvollstaendig oder nicht im Binaerblock der Datei");
        const usize elem = csize * static_cast<usize>(comps);
        if (stride == 0) stride = elem;
        if (stride < elem || stride > 4096) return fail("bufferView mit unsinnigem byteStride");
        if (bvOff > bin.size() || bvLen > bin.size() - bvOff) return fail("bufferView ragt ueber den Binaerblock");
        if (count > 0 && (off > bvLen || elem > bvLen - off || (count - 1) > (bvLen - off - elem) / stride)) return fail("Accessor ragt ueber seinen bufferView");
        out.data = bin.data() + bvOff + off;
        out.stride = stride;
        out.count = count;
        out.comps = comps;
        out.type = static_cast<int>(ctype);
        return true;
    }
    bool floats(usize accessor, const char* type, int comps, std::vector<f32>& out) {
        View v;
        if (!view(accessor, type, comps, v)) return false;
        if (v.type != kFloat) return fail("erwartet float");
        out.resize(v.count * static_cast<usize>(comps));
        for (usize i = 0; i < v.count; ++i)
            for (int c = 0; c < comps; ++c) {
                const f32 x = readF32(v.at(i) + static_cast<usize>(c) * 4);
                if (!std::isfinite(x)) return fail("Zahl ist nicht endlich");
                out[i * static_cast<usize>(comps) + static_cast<usize>(c)] = x;
            }
        return true;
    }
};

u32 srgbByte(f32 linear) {
    const f32 c = std::clamp(linear, 0.f, 1.f);
    const f32 s = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
    return static_cast<u32>(std::clamp(s, 0.f, 1.f) * 255.f + 0.5f);
}

bool numbers(const json& o, const char* key, f32* out, usize n) {
    if (!o.contains(key)) return true; // fehlt: die Vorgabe bleibt
    const json& a = o[key];
    if (!a.is_array() || a.size() != n) return false;
    for (usize i = 0; i < n; ++i) {
        if (!a[i].is_number()) return false;
        out[i] = a[i].get<f32>();
        if (!std::isfinite(out[i])) return false;
    }
    return true;
}

Affine12 compose(const f32 t[3], const f32 q[4], const f32 s[3]) {
    f32 x = q[0], y = q[1], z = q[2], w = q[3];
    const f32 n = std::sqrt(x * x + y * y + z * z + w * w);
    if (n > 1e-12f) {
        x /= n; y /= n; z /= n; w /= n;
    } else {
        x = y = z = 0.f;
        w = 1.f;
    }
    const f32 xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y, wz = w * z;
    return {(1 - 2 * (yy + zz)) * s[0], (2 * (xy - wz)) * s[1], (2 * (xz + wy)) * s[2], t[0],
            (2 * (xy + wz)) * s[0], (1 - 2 * (xx + zz)) * s[1], (2 * (yz - wx)) * s[2], t[1],
            (2 * (xz - wy)) * s[0], (2 * (yz + wx)) * s[1], (1 - 2 * (xx + yy)) * s[2], t[2]};
}

// Wert einer Kurve zur Zeit t: vor der ersten Stuetzstelle der erste, nach der letzten der letzte Wert.
void sample(const MeshChannel& c, f32 t, f32* out) {
    const usize n = c.path == MeshPath::Rotation ? 4 : 3;
    const usize count = c.times.size();
    usize hi = static_cast<usize>(std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin());
    if (hi == 0 || hi >= count || c.step) {
        const usize k = hi == 0 ? 0 : hi - 1;
        for (usize i = 0; i < n; ++i) out[i] = c.values[k * n + i];
        return;
    }
    const usize lo = hi - 1;
    const f32 span = c.times[hi] - c.times[lo];
    const f32 f = span > 0.f ? (t - c.times[lo]) / span : 0.f;
    const f32* a = &c.values[lo * n];
    const f32* b = &c.values[hi * n];
    if (c.path != MeshPath::Rotation) {
        for (usize i = 0; i < n; ++i) out[i] = a[i] + (b[i] - a[i]) * f;
        return;
    }
    // Drehung: auf dem kuerzeren Bogen zwischen den beiden Quaternionen (slerp; fast gleiche werden gemischt).
    f32 d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const f32 sign = d < 0.f ? -1.f : 1.f;
    d = std::min(1.f, d * sign);
    f32 wa = 1.f - f, wb = f;
    if (d < 0.9995f) {
        const f32 th = std::acos(d), sn = std::sin(th);
        wa = std::sin((1.f - f) * th) / sn;
        wb = std::sin(f * th) / sn;
    }
    for (usize i = 0; i < 4; ++i) out[i] = a[i] * wa + b[i] * wb * sign;
}

bool parseNodes(Reader& r, MeshAsset& out, std::vector<i32>& remap) {
    const json& j = r.j;
    if (!j.contains("nodes") || !j["nodes"].is_array()) return r.fail("keine Knoten");
    const json& nodes = j["nodes"];
    if (nodes.size() > kMaxNodes) return r.fail("zu viele Knoten");
    remap.assign(nodes.size(), -1);

    // Wurzeln: die der Szene; ohne Szene alle Knoten, die niemandes Kind sind.
    std::vector<usize> roots;
    usize scene = 0;
    r.index(j, "scene", scene, false);
    if (j.contains("scenes") && j["scenes"].is_array() && scene < j["scenes"].size() && j["scenes"][scene].is_object() &&
        j["scenes"][scene].contains("nodes") && j["scenes"][scene]["nodes"].is_array()) {
        for (const json& n : j["scenes"][scene]["nodes"])
            if (n.is_number_unsigned() && n.get<usize>() < nodes.size()) roots.push_back(n.get<usize>());
    } else {
        std::vector<bool> child(nodes.size(), false);
        for (const json& n : nodes)
            if (n.is_object() && n.contains("children") && n["children"].is_array())
                for (const json& c : n["children"])
                    if (c.is_number_unsigned() && c.get<usize>() < nodes.size()) child[c.get<usize>()] = true;
        for (usize i = 0; i < nodes.size(); ++i)
            if (!child[i]) roots.push_back(i);
    }

    // Tiefensuche ohne Rekursion: Eltern landen vor ihren Kindern; ein Knoten, der zweimal erreichbar waere
    // (kaputte Datei, Kreis), wird nur beim ersten Mal genommen.
    struct Todo {
        usize node;
        i32 parent;
    };
    std::vector<Todo> stack;
    for (auto it = roots.rbegin(); it != roots.rend(); ++it) stack.push_back({*it, -1});
    while (!stack.empty()) {
        const Todo td = stack.back();
        stack.pop_back();
        if (remap[td.node] >= 0) continue;
        const json& n = nodes[td.node];
        if (!n.is_object()) return r.fail("Knoten ist kein Objekt");
        MeshNode node;
        node.parent = td.parent;
        if (n.contains("name") && n["name"].is_string()) node.name = n["name"].get<std::string>();
        if (n.contains("matrix")) {
            f32 m[16];
            if (!numbers(n, "matrix", m, 16)) return r.fail("Knoten '" + node.name + "': matrix braucht 16 Zahlen");
            node.fixed = true; // glTF schreibt spaltenweise
            node.local = {m[0], m[4], m[8], m[12], m[1], m[5], m[9], m[13], m[2], m[6], m[10], m[14]};
        } else if (!numbers(n, "translation", node.t, 3) || !numbers(n, "rotation", node.r, 4) || !numbers(n, "scale", node.s, 3)) {
            return r.fail("Knoten '" + node.name + "': translation/rotation/scale haben die falsche Form");
        }
        const i32 self = static_cast<i32>(out.nodes.size());
        remap[td.node] = self;

        usize mesh = 0;
        if (n.contains("mesh")) {
            if (!r.index(n, "mesh", mesh) || !j.contains("meshes") || !j["meshes"].is_array() || mesh >= j["meshes"].size())
                return r.fail("Knoten '" + node.name + "': Netz fehlt");
            const json& m = j["meshes"][mesh];
            if (!m.is_object() || !m.contains("primitives") || !m["primitives"].is_array()) return r.fail("Netz ohne primitives");
            for (const json& p : m["primitives"]) {
                usize mode = 4, posAcc = 0, idxAcc = 0, mat = 0;
                if (!p.is_object() || !r.index(p, "mode", mode, false)) return r.fail("primitive hat die falsche Form");
                if (mode != 4) continue; // Linien und Punkte zeichnet die Szene nicht
                if (!p.contains("attributes") || !r.index(p["attributes"], "POSITION", posAcc)) return r.fail("primitive ohne POSITION");
                MeshSurface s;
                if (!r.floats(posAcc, "VEC3", 3, s.pos)) return false;
                const usize vcount = s.pos.size() / 3;
                if (p.contains("indices")) {
                    View v;
                    if (!r.index(p, "indices", idxAcc) || !r.view(idxAcc, "SCALAR", 1, v)) return r.fail("primitive: indices unlesbar");
                    if (v.type == kFloat) return r.fail("primitive: indices sind keine Ganzzahlen");
                    s.idx.resize(v.count);
                    for (usize i = 0; i < v.count; ++i) {
                        const u8* d = v.at(i);
                        s.idx[i] = v.type == kUInt ? readU32(d) : v.type == kUShort ? static_cast<u32>(d[0] | (d[1] << 8)) : d[0];
                    }
                } else {
                    s.idx.resize(vcount);
                    for (usize i = 0; i < vcount; ++i) s.idx[i] = static_cast<u32>(i);
                }
                s.idx.resize(s.idx.size() / 3 * 3);
                for (const u32 i : s.idx)
                    if (i >= vcount) return r.fail("primitive: Index zeigt hinter die letzte Ecke");
                if (p.contains("material")) {
                    if (!r.index(p, "material", mat) || !j.contains("materials") || !j["materials"].is_array() || mat >= j["materials"].size())
                        return r.fail("primitive: Material fehlt");
                    const json& jm = j["materials"][mat];
                    if (jm.is_object()) {
                        if (jm.contains("name") && jm["name"].is_string()) s.material = jm["name"].get<std::string>();
                        f32 base[4] = {1, 1, 1, 1};
                        if (jm.contains("pbrMetallicRoughness") && jm["pbrMetallicRoughness"].is_object() &&
                            !numbers(jm["pbrMetallicRoughness"], "baseColorFactor", base, 4))
                            return r.fail("Material '" + s.material + "': baseColorFactor braucht vier Zahlen");
                        s.rgba = srgbByte(base[0]) | (srgbByte(base[1]) << 8) | (srgbByte(base[2]) << 16) | 0xFF000000u; // die Grundfarbe ist linear
                    }
                }
                if (!s.idx.empty()) node.surfaces.push_back(std::move(s));
            }
        }
        out.nodes.push_back(std::move(node));
        if (n.contains("children") && n["children"].is_array())
            for (auto it = n["children"].rbegin(); it != n["children"].rend(); ++it)
                if (it->is_number_unsigned() && it->get<usize>() < nodes.size()) stack.push_back({it->get<usize>(), self});
    }
    return true;
}

bool parseClips(Reader& r, MeshAsset& out, const std::vector<i32>& remap) {
    const json& j = r.j;
    if (!j.contains("animations")) return true;
    if (!j["animations"].is_array()) return r.fail("animations ist kein Array");
    for (const json& a : j["animations"]) {
        if (!a.is_object() || !a.contains("channels") || !a["channels"].is_array() || !a.contains("samplers") || !a["samplers"].is_array())
            return r.fail("Animation ohne channels/samplers");
        MeshClip clip;
        if (a.contains("name") && a["name"].is_string()) clip.name = a["name"].get<std::string>();
        for (const json& c : a["channels"]) {
            usize sampler = 0, node = 0;
            if (!c.is_object() || !r.index(c, "sampler", sampler) || sampler >= a["samplers"].size() || !c.contains("target") || !c["target"].is_object())
                return r.fail("Animation '" + clip.name + "': Kanal hat die falsche Form");
            const json& target = c["target"];
            if (!target.contains("node")) continue; // gehoert einer Erweiterung
            if (!r.index(target, "node", node) || node >= remap.size()) return r.fail("Animation '" + clip.name + "': Kanal nennt keinen Knoten");
            if (remap[node] < 0) continue; // Knoten ausserhalb der Szene
            const std::string path = target.value("path", std::string());
            MeshChannel ch;
            ch.node = static_cast<u32>(remap[node]);
            if (path == "translation") ch.path = MeshPath::Translation;
            else if (path == "rotation") ch.path = MeshPath::Rotation;
            else if (path == "scale") ch.path = MeshPath::Scale;
            else continue; // weights: Morph-Targets liest das Spiel nicht
            if (out.nodes[ch.node].fixed) continue;
            const json& s = a["samplers"][sampler];
            usize in = 0, outAcc = 0;
            if (!s.is_object() || !r.index(s, "input", in) || !r.index(s, "output", outAcc)) return r.fail("Animation '" + clip.name + "': sampler unvollstaendig");
            const std::string interp = s.value("interpolation", std::string("LINEAR"));
            const bool cubic = interp == "CUBICSPLINE";
            if (!cubic && interp != "LINEAR" && interp != "STEP") return r.fail("Animation '" + clip.name + "': interpolation '" + interp + "' unbekannt");
            ch.step = interp == "STEP";
            const bool rot = ch.path == MeshPath::Rotation;
            const usize n = rot ? 4 : 3;
            std::vector<f32> values;
            if (!r.floats(in, "SCALAR", 1, ch.times) || !r.floats(outAcc, rot ? "VEC4" : "VEC3", static_cast<int>(n), values)) return false;
            const usize per = cubic ? 3 : 1; // CUBICSPLINE: Tangente, Wert, Tangente — hier zaehlt nur der Wert
            if (ch.times.empty() || values.size() != ch.times.size() * n * per) return r.fail("Animation '" + clip.name + "': Zeiten und Werte passen nicht zusammen");
            if (!std::is_sorted(ch.times.begin(), ch.times.end())) return r.fail("Animation '" + clip.name + "': Zeiten sind nicht aufsteigend");
            ch.values.resize(ch.times.size() * n);
            for (usize k = 0; k < ch.times.size(); ++k)
                for (usize i = 0; i < n; ++i) ch.values[k * n + i] = values[(k * per + (cubic ? 1 : 0)) * n + i];
            clip.channels.push_back(std::move(ch));
        }
        if (clip.channels.empty()) continue;
        clip.start = clip.channels[0].times.front();
        clip.end = clip.channels[0].times.back();
        for (const MeshChannel& ch : clip.channels) {
            clip.start = std::min(clip.start, ch.times.front());
            clip.end = std::max(clip.end, ch.times.back());
        }
        out.clips.push_back(std::move(clip));
    }
    return true;
}

} // namespace

Affine12 mul(const Affine12& a, const Affine12& b) {
    Affine12 r;
    for (usize row = 0; row < 3; ++row)
        for (usize col = 0; col < 4; ++col) {
            f32 s = col == 3 ? a[row * 4 + 3] : 0.f;
            for (usize k = 0; k < 3; ++k) s += a[row * 4 + k] * b[k * 4 + col];
            r[row * 4 + col] = s;
        }
    return r;
}

const MeshClip* MeshAsset::clip(std::string_view name) const {
    if (name.empty()) return clips.empty() ? nullptr : &clips.front();
    for (const MeshClip& c : clips)
        if (c.name == name) return &c;
    return nullptr;
}

bool parseGlb(std::span<const u8> bytes, MeshAsset& out, std::string& error) {
    out = {};
    error.clear();
    auto fail = [&](const char* what) {
        out = {};
        if (error.empty()) error = what;
        return false;
    };
    if (bytes.size() < 20 || readU32(bytes.data()) != kMagic) return fail("keine glTF-Binaerdatei (.glb)");
    if (readU32(bytes.data() + 4) != 2) return fail("nur glTF 2.0 wird gelesen");
    const usize total = std::min<usize>(readU32(bytes.data() + 8), bytes.size());
    std::span<const u8> jsonChunk, bin;
    for (usize at = 12; at + 8 <= total;) {
        const usize len = readU32(bytes.data() + at);
        const u32 type = readU32(bytes.data() + at + 4);
        if (len > total - at - 8) return fail("Chunk ragt ueber das Dateiende");
        if (type == kChunkJson && jsonChunk.empty()) jsonChunk = bytes.subspan(at + 8, len);
        else if (type == kChunkBin && bin.empty()) bin = bytes.subspan(at + 8, len);
        at += 8 + ((len + 3) & ~usize{3});
    }
    if (jsonChunk.empty()) return fail("kein JSON-Chunk");
    const json j = json::parse(jsonChunk.begin(), jsonChunk.end(), nullptr, false);
    if (!j.is_object()) return fail("der JSON-Chunk ist kein gueltiges JSON-Objekt");
    Reader r{j, bin, error};
    std::vector<i32> remap;
    try {
        if (!parseNodes(r, out, remap) || !parseClips(r, out, remap)) return fail("unlesbar");
    } catch (const json::exception& e) { // ein Feld vom falschen Typ, das die Pruefungen oben nicht abgefangen haben
        error = std::string("falscher Typ: ") + e.what();
        return fail("unlesbar");
    }
    bool any = false;
    for (const MeshNode& n : out.nodes) any = any || !n.surfaces.empty();
    if (!any) return fail("die Datei enthaelt kein Dreieck");
    return true;
}

void nodeTransforms(const MeshAsset& a, const MeshClip* clip, f32 time, std::vector<Affine12>& out) {
    struct Trs {
        f32 t[3], r[4], s[3];
    };
    std::vector<Trs> local(a.nodes.size());
    for (usize i = 0; i < a.nodes.size(); ++i) {
        const MeshNode& n = a.nodes[i];
        std::copy(n.t, n.t + 3, local[i].t);
        std::copy(n.r, n.r + 4, local[i].r);
        std::copy(n.s, n.s + 3, local[i].s);
    }
    if (clip)
        for (const MeshChannel& c : clip->channels) {
            if (c.node >= local.size() || c.times.empty()) continue;
            Trs& l = local[c.node];
            sample(c, time, c.path == MeshPath::Translation ? l.t : c.path == MeshPath::Rotation ? l.r : l.s);
        }
    out.resize(a.nodes.size());
    for (usize i = 0; i < a.nodes.size(); ++i) {
        const MeshNode& n = a.nodes[i];
        const Affine12 l = n.fixed ? n.local : compose(local[i].t, local[i].r, local[i].s);
        out[i] = n.parent >= 0 && static_cast<usize>(n.parent) < i ? mul(out[static_cast<usize>(n.parent)], l) : l;
    }
}

} // namespace neuland::data
