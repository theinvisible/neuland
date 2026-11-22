#pragma once
#include "core/types.h"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Ein Netz aus einer glTF-Binaerdatei (.glb), so wie Blender sie exportiert (Devlog 060). Reine Daten, kein SDL,
// kein gfx: gelesen und geprueft wird headless, data/model_defs.h macht daraus die Teile eines Modells.
//
// Gelesen wird die Teilmenge, die ein starr animiertes Low-Poly-Modell braucht:
//   - die Knoten der Szene mit ihrer Hierarchie und Lage (translation/rotation/scale oder matrix),
//   - je Knoten die Dreiecke seines Netzes, je Material ein Stueck, mit Name und Grundfarbe des Materials,
//   - die Animationen als Kurven auf Lage, Drehung und Groesse der Knoten (LINEAR und STEP; CUBICSPLINE wird durch
//     seine Stuetzwerte linear angenaehert — Blender tastet beim Export ohnehin je Bild ab).
// Nicht gelesen: Normalen und UVs (die Szene schattiert facettiert und legt Texturen ohne UV), Bilder, Skins,
// Morph-Targets, Kameras, Lichter. Eine Datei, die mehr enthaelt, laedt trotzdem; der Rest wird uebergangen.
//
// Koordinaten: glTF ist rechtshaendig mit y oben — genau wie die Szene (gfx/math3d.h). Blender dreht beim Export
// von z-oben dorthin; +x in Blender bleibt +x, also die Fahrtrichtung einer Einheit.
namespace neuland::data {

// Affine Abbildung als 3x4-Matrix, zeilenweise — dasselbe Layout wie gfx::Affine.
using Affine12 = std::array<f32, 12>;
inline constexpr Affine12 kIdentity12 = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
Affine12 mul(const Affine12& a, const Affine12& b); // a * b: erst b, dann a

struct MeshSurface {
    std::string material;                  // Name des glTF-Materials ("" = keins)
    u32 rgba = 0xFFFFFFFFu;                // seine Grundfarbe als sRGB-Bytes, R | G<<8 | B<<16 | A<<24
    std::vector<f32> pos;                  // x, y, z je Ecke, in Knotenkoordinaten
    std::vector<u32> idx;                  // Dreiecke
};

struct MeshNode {
    std::string name;
    i32 parent = -1;                       // Index in MeshAsset::nodes, immer kleiner als der eigene; -1 = Wurzel
    f32 t[3] = {0, 0, 0};
    f32 r[4] = {0, 0, 0, 1};               // Quaternion x, y, z, w
    f32 s[3] = {1, 1, 1};
    bool fixed = false;                    // die Datei nennt eine `matrix`: sie steht in `local`, Kurven wirken nicht
    Affine12 local = kIdentity12;
    std::vector<MeshSurface> surfaces;
};

enum class MeshPath : u8 { Translation, Rotation, Scale };

struct MeshChannel {
    u32 node = 0;
    MeshPath path = MeshPath::Translation;
    bool step = false;                     // STEP: der Wert springt, statt zu gleiten
    std::vector<f32> times;                // aufsteigend, Sekunden
    std::vector<f32> values;               // 3 (Lage, Groesse) bzw. 4 (Drehung) Zahlen je Zeitpunkt
};

struct MeshClip {
    std::string name;
    f32 start = 0.f, end = 0.f;            // frueheste und spaeteste Stuetzstelle aller Kurven
    std::vector<MeshChannel> channels;
};

struct MeshAsset {
    std::vector<MeshNode> nodes;           // Eltern stehen vor ihren Kindern
    std::vector<MeshClip> clips;
    const MeshClip* clip(std::string_view name) const; // "" = der erste; nullptr, wenn es keinen (solchen) gibt
};

// Liest eine .glb. false + `error`, wenn die Datei nicht zu gebrauchen ist; `out` ist dann leer. Jede Angabe in der
// Datei wird gegen ihre Puffergrenzen geprueft — eine kaputte Datei kostet das Modell, nicht den Prozess.
bool parseGlb(std::span<const u8> bytes, MeshAsset& out, std::string& error);

// Lage aller Knoten im Modell (Knoten -> Modell) zur Zeit `time` des Clips; `clip` == nullptr: die Ruhelage aus
// der Datei. `out` bekommt je Knoten eine Matrix.
void nodeTransforms(const MeshAsset& a, const MeshClip* clip, f32 time, std::vector<Affine12>& out);

} // namespace neuland::data
