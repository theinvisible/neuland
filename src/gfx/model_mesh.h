#pragma once
#include "data/model_defs.h"
#include "gfx/mesh_builder.h"

#include <span>
#include <vector>

// Vom Modell aus models.json zum Dreiecksnetz (Devlog 053). SDL-frei: gebaut und geprueft wird headless, der
// MeshRenderer laedt das fertige Netz nur hoch und zeichnet es instanziert.
namespace neuland::gfx {

// Affine Abbildung als 3x4-Matrix, zeilenweise: welt = M * (x, y, z, 1). Genau so liest sie model.vert.hlsl.
struct Affine {
    f32 m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    constexpr Vec3 apply(Vec3 p) const {
        return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
    }
    // Nur der lineare Teil: fuer Richtungen (ein Strahl) statt Punkten.
    constexpr Vec3 applyDir(Vec3 d) const {
        return {m[0] * d.x + m[1] * d.y + m[2] * d.z, m[4] * d.x + m[5] * d.y + m[6] * d.z, m[8] * d.x + m[9] * d.y + m[10] * d.z};
    }
    // Aus dem Koordinatensystem auf der Bodenebene (gedrehter Footprint, Fahrtrichtung); `scale` streckt gleichmaessig.
    static constexpr Affine from(const Xform& xf, f32 scale = 1.f) {
        return {{xf.ax.x * scale, 0.f, xf.az.x * scale, xf.o.x, 0.f, scale, 0.f, xf.o.y, xf.ax.y * scale, 0.f, xf.az.y * scale, xf.o.z}};
    }
};
// a * b: erst b, dann a.
constexpr Affine mul(const Affine& a, const Affine& b) {
    Affine r;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 4; ++col) {
            f32 s = col == 3 ? a.m[row * 4 + 3] : 0.f;
            for (int k = 0; k < 3; ++k) s += a.m[row * 4 + k] * b.m[k * 4 + col];
            r.m[row * 4 + col] = s;
        }
    return r;
}
// Umkehrung; false, wenn die Abbildung nicht umkehrbar ist (dann bleibt `out` unberuehrt).
bool inverse(const Affine& a, Affine& out);
// Drehung um `angle` (Bogenmass) um die Koordinatenachse `axis` durch den Punkt `pivot`.
Affine rotateAbout(Vec3 pivot, data::ModelAxis axis, f32 angle);

// Ein zusammenhaengender Indexbereich im gemeinsamen Netz — das, was ein Draw-Call zeichnet.
struct ModelRange {
    u32 firstIndex = 0, indexCount = 0;
};
constexpr u32 kNoPart = ~0u;

// Woher die Phase 0..1 einer Bewegung kommt (game/anim.h rechnet sie aus): fuer Rotoren und fuer den Clip eines
// Netz-Modells dasselbe.
struct AnimSource {
    data::AnimDriveDef drive = data::AnimDriveDef::Time;
    f32 cycles = 1.f, period = 1.f;
    f32 sweep[2] = {0.f, 0.f}; // data::ModelClip::sweep
};

struct CompiledRotor : AnimSource {
    u32 part = kNoPart; // Index in ModelSet::parts
    Vec3 pivot{};
    data::ModelAxis axis = data::ModelAxis::X;
    f32 dir = 1.f; // -1: dreht andersherum (ModelRotor::reverse)
};

// Bewegter Teil eines Netz-Modells (data::ModelMeshPart mit frames): seine Lage im Modell steht als Folge von
// Stuetzstellen in ModelSet::frames.
struct CompiledClipPart {
    u32 part = kNoPart;
    u32 clip = 0; // Index in CompiledModel::clips
    u32 firstFrame = 0, frameCount = 0;
    bool rare = false; // data::ModelPartUse::Rare
};

struct CompiledModel {
    u32 body = kNoPart; // Index in ModelSet::parts; kNoPart, wenn das Modell nur aus bewegten Teilen besteht
    std::vector<CompiledRotor> rotors;
    std::vector<CompiledClipPart> clipParts;
    std::vector<AnimSource> clips; // Antriebe der clipParts (CompiledClipPart::clip)
    Vec3 lo{}, hi{}; // Huellbox in Modellkoordinaten; bewegte Teile zaehlen mit ihrem ganzen Schwenkbereich
    f32 marker = 0.f; // height of the status icon (data::ModelDef::marker), 0 = hi.y
    // A field that grows together with its neighbours (Devlog 105, data::ModelPartUse). `joined` is empty for all other models;
    // else it holds the ground and the fence for every mask of neighbours (data::JoinBit), masks of the same shape share a part.
    std::vector<u32> joined;
    u32 yard[4] = {kNoPart, kNoPart, kNoPart, kNoPart}; // north, east, south, west
    u32 rare = kNoPart;                                 // the still `rare` parts
    bool turn = false;                                  // data::ModelDef::turn
};

// Alle Modelle in einem Netz. Die Indizes sind absolut, die Bereiche in `parts` zeigen hinein.
struct ModelSet {
    MeshBuilder mesh;
    std::vector<ModelRange> parts;
    std::vector<CompiledModel> models;
    std::vector<Affine> frames; // Stuetzstellen aller bewegten Netz-Teile hintereinander

    void clear() {
        mesh.clear();
        parts.clear();
        models.clear();
        frames.clear();
    }
    // Haengt das Modell an und liefert seinen Index in `models`.
    u32 add(const data::ModelDef& def);
    // Lage eines bewegten Teils zur Phase 0..1 seines Clips: zwischen den beiden benachbarten Stuetzstellen
    // gemischt. Die liegen so dicht (data::kClipSamples je Umlauf), dass das Mischen der Matrizen nicht auffaellt.
    Affine pose(const CompiledClipPart& p, f32 phase) const;
};

// Naechster Schnitt eines Strahls mit den Dreiecken eines Bereichs, Strahl in Modellkoordinaten (also schon durch
// die Umkehrung der Instanzmatrix geschickt — der Parameter t bleibt dabei derselbe wie in der Welt). Fuer den
// Treffertest gegen die Form statt gegen die Huellbox (Devlog 055).
bool rayRange(const MeshBuilder& mesh, ModelRange range, Vec3 origin, Vec3 dir, f32& t);

// Baut die Teile in `out` (Modellkoordinaten). `rotor` liefert Achse und Mittelpunkt fuer Blade/Disc, die keine
// eigenen nennen. Vertexfarbe: Alpha 255 = eigene Farbe, Alpha 0 = Parteifarbe der Instanz (model.vert.hlsl).
void buildParts(std::span<const data::ModelPart> parts, const data::ModelRotor* rotor, MeshBuilder& out);
// Die stillen Teile eines Modells — Koerper aus `parts` und Netz-Teile ohne Umlauf — in `out`, ohne Rotoren und
// bewegte Teile, of a field what it shows without neighbours. Fuer Gebackenes ohne eigene Instanz: die Baeume im Gelaende (terrain3d::buildChunk).
void buildStatic(const data::ModelDef& def, MeshBuilder& out);

} // namespace neuland::gfx
