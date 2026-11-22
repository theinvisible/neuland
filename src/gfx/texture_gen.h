#pragma once
#include "core/types.h"
#include "data/model_defs.h"

#include <span>
#include <vector>

// Texturen der 3D-Szene (Devlog 056): aus den Zahlen eines data::MaterialDef entsteht eine quadratische
// Graustufen-Kachel. Keine Bilddateien, kein Zufall ausser dem `seed` des Materials — dieselbe models.json gibt auf
// jedem Rechner dieselben Bytes. SDL-frei und in sim_tests geprueft; gfx::MeshRenderer laedt das Ergebnis nur hoch.
//
// Jede Kachel ist nahtlos wiederholbar und hat den Mittelwert 0.5: der Shader multipliziert die Farbe der Flaeche
// mit 1 + (t - 0.5) * 2 * strength, die Textur aendert also die Struktur, nicht die Helligkeit im Ganzen. Die
// Abweichungen sind auf den vollen Bereich gestreckt, `strength` ist damit ueber alle Muster vergleichbar.
//
// Lage der Achsen: u laeuft waagerecht ueber die Flaeche, v die Wand bzw. das Dach hinauf (auf ebenem Boden: u = x,
// v = z). Mauerwerk, Bretter und Furchen liegen entlang u, Schindeln haengen mit der Schattenkante nach unten.
namespace neuland::gfx {

constexpr u32 kMaterialTexSize = 256; // Kantenlaenge einer Schicht (Zweierpotenz)

// Fuellt `out` (size * size Bytes, zeilenweise, Zeile 0 = v 0) mit der Kachel des Materials.
void generateMaterial(const data::MaterialDef& def, u32 size, std::span<u8> out);

// Alle Schichten samt Verkleinerungsstufen, so wie sie auf die GPU gehen. Schicht 0 ist neutral (keine Textur),
// Schicht i + 1 gehoert zu defs[i]; es sind immer mindestens die fuenf Schichten da, die das Gelaende erwartet.
struct MaterialAtlas {
    struct Layer {
        f32 scaleU = 1.f, scaleV = 1.f; // Wiederholungen je Tile (1 / MaterialDef::size)
        f32 strength = 0.f;
    };
    u32 size = 0;
    u32 layers = 0;
    std::vector<std::vector<u8>> mips; // je Stufe (0 = volle Groesse) alle Schichten hintereinander
    std::vector<Layer> info;           // je Schicht
};
MaterialAtlas buildMaterialAtlas(std::span<const data::MaterialDef> defs, u32 size = kMaterialTexSize);

} // namespace neuland::gfx
