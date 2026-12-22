#include "gfx/model_mesh.h"

#include <algorithm>
#include <cmath>

namespace neuland::gfx {

namespace {

using data::ModelAxis;
using data::ModelPart;
using data::ModelPartKind;
using data::ModelWall;

constexpr f32 kDecalLift = 0.012f; // so weit steht eine Tuer/ein Fenster vor der Wand: genug gegen Flimmern, unsichtbar als Stufe

u32 colorOf(const data::ModelColor& c) { return (c.rgba & 0x00FFFFFFu) | (c.party ? 0u : 0xFF000000u); }

Vec3 unit(ModelAxis a) { return a == ModelAxis::X ? Vec3{1, 0, 0} : a == ModelAxis::Y ? Vec3{0, 1, 0} : Vec3{0, 0, 1}; }
// Zwei Achsen senkrecht zu `a`, zusammen mit ihr rechtshaendig.
void basis(ModelAxis a, Vec3& e1, Vec3& e2) {
    switch (a) {
    case ModelAxis::X: e1 = {0, 1, 0}; e2 = {0, 0, 1}; break;
    case ModelAxis::Y: e1 = {0, 0, 1}; e2 = {1, 0, 0}; break;
    case ModelAxis::Z: e1 = {1, 0, 0}; e2 = {0, 1, 0}; break;
    }
}

} // namespace

Affine rotateAbout(Vec3 pivot, ModelAxis axis, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    Affine r;
    switch (axis) {
    case ModelAxis::X: r = {{1, 0, 0, 0, 0, c, -s, 0, 0, s, c, 0}}; break;
    case ModelAxis::Y: r = {{c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0}}; break;
    case ModelAxis::Z: r = {{c, -s, 0, 0, s, c, 0, 0, 0, 0, 1, 0}}; break;
    }
    const Vec3 moved = r.apply(pivot); // T(p) * R * T(-p): der Drehpunkt bleibt liegen
    r.m[3] = pivot.x - moved.x;
    r.m[7] = pivot.y - moved.y;
    r.m[11] = pivot.z - moved.z;
    return r;
}

bool inverse(const Affine& a, Affine& out) {
    const f32* m = a.m;
    // Kofaktoren des 3x3-Teils
    const f32 c00 = m[5] * m[10] - m[6] * m[9], c01 = m[6] * m[8] - m[4] * m[10], c02 = m[4] * m[9] - m[5] * m[8];
    const f32 det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (std::abs(det) < 1e-12f) return false;
    const f32 id = 1.f / det;
    Affine r;
    r.m[0] = c00 * id;
    r.m[1] = (m[2] * m[9] - m[1] * m[10]) * id;
    r.m[2] = (m[1] * m[6] - m[2] * m[5]) * id;
    r.m[4] = c01 * id;
    r.m[5] = (m[0] * m[10] - m[2] * m[8]) * id;
    r.m[6] = (m[2] * m[4] - m[0] * m[6]) * id;
    r.m[8] = c02 * id;
    r.m[9] = (m[1] * m[8] - m[0] * m[9]) * id;
    r.m[10] = (m[0] * m[5] - m[1] * m[4]) * id;
    const Vec3 t = r.applyDir({m[3], m[7], m[11]}); // x = R^-1 * (y - t)
    r.m[3] = -t.x;
    r.m[7] = -t.y;
    r.m[11] = -t.z;
    out = r;
    return true;
}

bool rayRange(const MeshBuilder& mesh, ModelRange range, Vec3 origin, Vec3 dir, f32& t) {
    bool hit = false;
    f32 best = 0.f;
    const usize end = std::min<usize>(mesh.indices.size(), static_cast<usize>(range.firstIndex) + range.indexCount);
    for (usize i = range.firstIndex; i + 2 < end; i += 3) {
        const MeshVertex& a = mesh.verts[mesh.indices[i]];
        const MeshVertex& b = mesh.verts[mesh.indices[i + 1]];
        const MeshVertex& c = mesh.verts[mesh.indices[i + 2]];
        f32 tt = 0.f;
        if (rayTriangle(origin, dir, {a.x, a.y, a.z}, {b.x, b.y, b.z}, {c.x, c.y, c.z}, tt) && (!hit || tt < best)) {
            best = tt;
            hit = true;
        }
    }
    if (hit) t = best;
    return hit;
}

void buildParts(std::span<const ModelPart> parts, const data::ModelRotor* rotor, MeshBuilder& out) {
    const Xform id{};
    for (const ModelPart& p : parts) {
        const u32 col = colorOf(p.color), col2 = colorOf(p.color2);
        out.setMaterial(matLayer(p.color.tex), matLayer(p.color2.tex));
        switch (p.kind) {
        case ModelPartKind::Box:
            out.taperedBox(id, p.rect[0], p.rect[1], p.rect[2], p.rect[3], p.y0, p.y1, p.taper, col, col2);
            break;
        case ModelPartKind::Gable:
            out.gableRoof(id, p.rect[0], p.rect[1], p.rect[2], p.rect[3], p.y0, p.y1, p.alongX, col, col2);
            break;
        case ModelPartKind::Hip:
            out.pyramid(id, p.rect[0], p.rect[1], p.rect[2], p.rect[3], p.y0, p.y1, col);
            break;
        case ModelPartKind::Cone:
            out.cone({p.at[0], p.y0, p.at[2]}, p.r0, p.r1, p.y1 - p.y0, p.sides, col, col2);
            break;
        case ModelPartKind::Quad:
            out.quad({p.pts[0][0], p.pts[0][1], p.pts[0][2]}, {p.pts[1][0], p.pts[1][1], p.pts[1][2]}, {p.pts[2][0], p.pts[2][1], p.pts[2][2]},
                     {p.pts[3][0], p.pts[3][1], p.pts[3][2]}, col);
            break;
        case ModelPartKind::Decal: {
            if (p.of < 0 || static_cast<usize>(p.of) >= parts.size()) break; // der Parser stellt das sicher
            const ModelPart& b = parts[static_cast<usize>(p.of)];
            // Verjuengte Waende sind geneigt: die Flaeche folgt der Wand, sonst steckte sie oben in der Luft.
            auto inset = [&](f32 y) { return b.taper * std::clamp((y - b.y0) / (b.y1 - b.y0), 0.f, 1.f) - kDecalLift; };
            auto pt = [&](f32 u, f32 y) -> Vec3 {
                switch (p.wall) {
                case ModelWall::PosX: return {b.rect[2] - inset(y), y, u};
                case ModelWall::NegX: return {b.rect[0] + inset(y), y, u};
                case ModelWall::PosZ: return {u, y, b.rect[3] - inset(y)};
                default: return {u, y, b.rect[1] + inset(y)};
                }
            };
            out.quad(pt(p.u0, p.y0), pt(p.u1, p.y0), pt(p.u1, p.y1), pt(p.u0, p.y1), col);
            break;
        }
        case ModelPartKind::Blade:
        case ModelPartKind::Disc: {
            const ModelAxis axis = p.axisGiven || !rotor ? p.axis : rotor->axis;
            const Vec3 c = p.atGiven || !rotor ? Vec3{p.at[0], p.at[1], p.at[2]} : Vec3{rotor->pivot[0], rotor->pivot[1], rotor->pivot[2]};
            Vec3 e1, e2;
            basis(axis, e1, e2);
            if (p.kind == ModelPartKind::Blade) out.blades(c, e1, e2, p.sides, p.r0, p.r1, p.width, col);
            else out.disc(c, unit(axis), e1, e2, p.r0, p.width, p.sides, col);
            break;
        }
        }
    }
    out.setMaterial(0);
}

namespace {
void meshSurfaces(const data::ModelMeshPart& part, MeshBuilder& mesh) {
    for (const data::ModelMeshSurface& s : part.surfaces) {
        const u32 col = colorOf(s.color), base = static_cast<u32>(mesh.verts.size());
        mesh.setMaterial(matLayer(s.color.tex));
        for (usize i = 0; i + 2 < s.pos.size(); i += 3) mesh.v({s.pos[i], s.pos[i + 1], s.pos[i + 2]}, col);
        for (const u32 i : s.idx) mesh.indices.push_back(base + i);
    }
    mesh.setMaterial(0);
}
} // namespace

void buildStatic(const data::ModelDef& def, MeshBuilder& out) {
    buildParts(def.parts, nullptr, out);
    for (const data::ModelMeshPart& part : def.mesh)
        if (part.frames.empty() && part.use != data::ModelPartUse::Yard && part.there(0)) meshSurfaces(part, out);
}

u32 ModelSet::add(const data::ModelDef& def) {
    CompiledModel cm;
    cm.marker = def.marker;
    cm.turn = def.turn;
    bool any = false;
    auto grow = [&](Vec3 lo, Vec3 hi) {
        if (!any) {
            cm.lo = lo;
            cm.hi = hi;
            any = true;
            return;
        }
        cm.lo = {std::min(cm.lo.x, lo.x), std::min(cm.lo.y, lo.y), std::min(cm.lo.z, lo.z)};
        cm.hi = {std::max(cm.hi.x, hi.x), std::max(cm.hi.y, hi.y), std::max(cm.hi.z, hi.z)};
    };
    // Baut einen Bereich und liefert seinen Part-Index (kNoPart, wenn nichts entstand).
    auto range = [&](std::span<const data::ModelPart> ps, const data::ModelRotor* rotor) -> u32 {
        const usize v0 = mesh.verts.size(), i0 = mesh.indices.size();
        buildParts(ps, rotor, mesh);
        if (mesh.indices.size() == i0) return kNoPart;
        if (rotor) {
            // Dreht sich: quer zur Achse der groesste Abstand von ihr (ein Zylinder), laengs die echte Ausdehnung.
            // Eine Kugel um den Drehpunkt waere bequemer, liesse das Fluegelkreuz der Muehle aber aus dem Footprint ragen.
            const Vec3 c{rotor->pivot[0], rotor->pivot[1], rotor->pivot[2]}, n = unit(rotor->axis);
            f32 r = 0.f, a0 = 0.f, a1 = 0.f;
            for (usize i = v0; i < mesh.verts.size(); ++i) {
                const Vec3 d = Vec3{mesh.verts[i].x, mesh.verts[i].y, mesh.verts[i].z} - c;
                const f32 along = dot(d, n);
                r = std::max(r, length(d - n * along));
                a0 = std::min(a0, along);
                a1 = std::max(a1, along);
            }
            const Vec3 q{rotor->axis == ModelAxis::X ? 0.f : r, rotor->axis == ModelAxis::Y ? 0.f : r, rotor->axis == ModelAxis::Z ? 0.f : r};
            grow(c + n * a0 - q, c + n * a1 + q);
        } else {
            for (usize i = v0; i < mesh.verts.size(); ++i) {
                const Vec3 p{mesh.verts[i].x, mesh.verts[i].y, mesh.verts[i].z};
                grow(p, p);
            }
        }
        parts.push_back({static_cast<u32>(i0), static_cast<u32>(mesh.indices.size() - i0)});
        return static_cast<u32>(parts.size() - 1);
    };
    // Netz-Teile (data::ModelMeshPart): die Flaechen eines Teils haengen an `mesh`. Stille Teile wandern in den
    // Rumpf — darum vor dem Abschluss seines Bereichs —, bewegte bekommen je einen eigenen.
    auto surfaces = [&](const data::ModelMeshPart& part) { meshSurfaces(part, mesh); };
    {
        const usize v0 = mesh.verts.size(), i0 = mesh.indices.size();
        buildParts(def.parts, nullptr, mesh);
        for (const data::ModelMeshPart& part : def.mesh)
            if (part.frames.empty() && part.use == data::ModelPartUse::Always) surfaces(part);
        if (mesh.indices.size() != i0) {
            for (usize i = v0; i < mesh.verts.size(); ++i) {
                const Vec3 p{mesh.verts[i].x, mesh.verts[i].y, mesh.verts[i].z};
                grow(p, p);
            }
            parts.push_back({static_cast<u32>(i0), static_cast<u32>(mesh.indices.size() - i0)});
            cm.body = static_cast<u32>(parts.size() - 1);
        }
    }
    // Parts that are not always there (Devlog 105). Ground and fence become one mesh per shape, so that a field stays one instance
    // more instead of nine.
    auto pieces = [&](auto&& wanted, bool inBox) -> u32 {
        const usize v0 = mesh.verts.size(), i0 = mesh.indices.size();
        for (const data::ModelMeshPart& part : def.mesh)
            if (part.frames.empty() && wanted(part)) surfaces(part);
        if (mesh.indices.size() == i0) return kNoPart;
        for (usize i = v0; inBox && i < mesh.verts.size(); ++i) {
            const Vec3 p{mesh.verts[i].x, mesh.verts[i].y, mesh.verts[i].z};
            grow(p, p);
        }
        parts.push_back({static_cast<u32>(i0), static_cast<u32>(mesh.indices.size() - i0)});
        return static_cast<u32>(parts.size() - 1);
    };
    using data::ModelPartUse;
    if (std::any_of(def.mesh.begin(), def.mesh.end(), [](const data::ModelMeshPart& p) { return p.use == ModelPartUse::Join; })) {
        cm.joined.assign(256, kNoPart);
        for (u32 mask = 0; mask < 256; ++mask) { // the shape of a mask is never larger than the mask itself: it is there already
            const u8 shape = data::joinShape(static_cast<u8>(mask));
            cm.joined[mask] = shape == mask ? pieces([&](const data::ModelMeshPart& p) { return p.use == ModelPartUse::Join && p.there(shape); }, true) : cm.joined[shape];
        }
    }
    for (u32 side = 0; side < 4; ++side) // reaches a little into the footprint of the farm: not part of the box
        cm.yard[side] = pieces([&](const data::ModelMeshPart& p) { return p.use == ModelPartUse::Yard && p.need == (1u << side); }, false);
    cm.rare = pieces([](const data::ModelMeshPart& p) { return p.use == ModelPartUse::Rare; }, true);
    for (const data::ModelRotor& r : def.rotors) {
        const u32 part = range(r.parts, &r);
        if (part == kNoPart) continue;
        CompiledRotor cr;
        cr.drive = r.drive;
        cr.cycles = r.cycles;
        cr.period = r.period;
        cr.part = part;
        cr.pivot = {r.pivot[0], r.pivot[1], r.pivot[2]};
        cr.axis = r.axis;
        cr.dir = r.reverse ? -1.f : 1.f;
        cm.rotors.push_back(cr);
    }
    for (const data::ModelClip& c : def.clips) cm.clips.push_back({c.drive, c.cycles, c.period, {c.sweep[0], c.sweep[1]}});
    for (const data::ModelMeshPart& part : def.mesh) {
        if (part.frames.empty()) continue;
        const usize v0 = mesh.verts.size(), i0 = mesh.indices.size();
        surfaces(part);
        if (mesh.indices.size() == i0) continue;
        CompiledClipPart cp;
        cp.part = static_cast<u32>(parts.size());
        cp.clip = std::min<u32>(part.clip, static_cast<u32>(cm.clips.empty() ? 0 : cm.clips.size() - 1));
        cp.rare = part.use == ModelPartUse::Rare;
        cp.firstFrame = static_cast<u32>(frames.size());
        cp.frameCount = static_cast<u32>(part.frames.size());
        parts.push_back({static_cast<u32>(i0), static_cast<u32>(mesh.indices.size() - i0)});
        for (const data::Affine12& f : part.frames) {
            Affine a;
            for (usize i = 0; i < 12; ++i) a.m[i] = f[i];
            frames.push_back(a);
            for (usize i = v0; i < mesh.verts.size(); ++i) { // Huellbox ueber den ganzen Umlauf
                const Vec3 p = a.apply({mesh.verts[i].x, mesh.verts[i].y, mesh.verts[i].z});
                grow(p, p);
            }
        }
        cm.clipParts.push_back(cp);
    }
    models.push_back(std::move(cm));
    return static_cast<u32>(models.size() - 1);
}

Affine ModelSet::pose(const CompiledClipPart& p, f32 phase) const {
    if (p.frameCount == 0 || static_cast<usize>(p.firstFrame) + p.frameCount > frames.size()) return {};
    if (p.frameCount == 1) return frames[p.firstFrame];
    const f32 at = std::clamp(phase, 0.f, 1.f) * static_cast<f32>(p.frameCount - 1);
    const u32 lo = std::min(static_cast<u32>(at), p.frameCount - 2);
    const f32 f = at - static_cast<f32>(lo);
    const Affine& a = frames[p.firstFrame + lo];
    const Affine& b = frames[p.firstFrame + lo + 1];
    Affine r;
    for (int i = 0; i < 12; ++i) r.m[i] = a.m[i] + (b.m[i] - a.m[i]) * f;
    return r;
}

} // namespace neuland::gfx
