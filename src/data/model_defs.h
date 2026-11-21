#pragma once
#include "core/types.h"
#include "data/anim_defs.h"

#include <string>
#include <string_view>
#include <vector>

// Reine Daten aus assets/defs/models.json (Devlog 053) — die Koerper, aus denen der 3D-Renderpfad Gebaeude,
// Einheiten und Baeume baut. Kein SDL, kein gfx: Parser und Structs liegen in anno_core, damit die Datei headless
// in sim_tests pruefbar ist. Gebaut wird daraus in gfx/model_mesh.h.
//
// Wie animations.json sind das Ansichtsdaten: die Sim liest sie nie, Aenderungen beruehren weder worldHash noch
// Spielstand.
//
// Koordinaten: 1 Einheit = 1 Tile, y nach oben. Gebaeude stehen im ungedrehten Footprint (x in [0, w], z in [0, h]),
// Einheiten und Baeume um den Ursprung, bei Einheiten zeigt +x in Fahrtrichtung.
namespace anno::data {

// Farbe eines Teils. `party`: statt der eigenen Farbe die Parteifarbe der Instanz, `rgba` ist dann nur noch ein
// Helligkeitsfaktor je Kanal (weiss = die reine Parteifarbe). Byte-Layout R | G<<8 | B<<16 | A<<24 wie gfx::rgb3.
struct ModelColor {
    u32 rgba = 0xFFFFFFFFu;
    bool party = false;
    bool operator==(const ModelColor&) const = default;
};

enum class ModelPartKind : u8 {
    Box,   // Quader ueber einem Rechteck, optional nach oben verjuengt
    Gable, // Satteldach
    Hip,   // Zeltdach
    Cone,  // Kegel, Kegelstumpf oder Prisma um eine senkrechte Achse
    Quad,  // freies Viereck
    Decal, // Tuer/Fenster: Rechteck knapp vor einer Wand eines frueheren Quaders
    Blade, // Fluegelkreuz um eine Achse
    Disc,  // flache Scheibe (Rad) um eine Achse
};

enum class ModelAxis : u8 { X, Y, Z };
enum class ModelWall : u8 { PosX, NegX, PosZ, NegZ };

// Ein Teil. Welche Felder gelten, bestimmt `kind`; der Parser fuellt nur die passenden.
struct ModelPart {
    ModelPartKind kind = ModelPartKind::Box;
    ModelColor color;
    ModelColor color2;       // Box: Deckel · Gable: Giebeldreiecke · Cone: Deckel des Stumpfs (jeweils Vorgabe = color)
    f32 rect[4] = {0, 0, 1, 1}; // Box/Gable/Hip: x0, z0, x1, z1
    f32 y0 = 0.f, y1 = 1.f;     // alle ausser Quad/Blade/Disc: Unter- und Oberkante (Gable: Traufe, First)
    f32 taper = 0.f;            // Box: so weit zieht sich die Oberkante je Seite nach innen
    bool alongX = true;         // Gable: First entlang x (sonst z)
    f32 at[3] = {0, 0, 0};      // Cone: (x, -, z) der Achse · Blade/Disc: Mittelpunkt
    f32 r0 = 0.5f, r1 = 0.f;    // Cone: Radius unten/oben · Blade: innen/aussen · Disc: r0
    f32 width = 0.1f;           // Blade: Breite eines Fluegels · Disc: Dicke
    i32 sides = 8;              // Cone/Disc: Seitenzahl · Blade: Zahl der Fluegel
    ModelAxis axis = ModelAxis::X; // Blade/Disc: Drehachse
    bool axisGiven = false;        // false: im Rotor gilt dessen Achse
    bool atGiven = false;          // false: im Rotor gilt dessen pivot
    f32 pts[4][3] = {};         // Quad
    ModelWall wall = ModelWall::PosZ; // Decal
    i32 of = -1;                // Decal: Index des Quaders in `parts`, -1 = der letzte Quader davor
    f32 u0 = 0.f, u1 = 1.f;     // Decal: Ausdehnung entlang der Wand (x bei +-z-Waenden, z bei +-x-Waenden)
};

// Teilnetz, das sich um `axis` durch `pivot` dreht. Antrieb wie in animations.json: eine Umdrehung je Umlauf.
struct ModelRotor {
    f32 pivot[3] = {0, 0, 0};
    ModelAxis axis = ModelAxis::X;
    bool reverse = false; // "-x" / "-y" / "-z": dreht andersherum (ein Rad, das vorwaerts rollt)
    AnimDriveDef drive = AnimDriveDef::Work;
    f32 cycles = 1.f; // Work: Umdrehungen je Produktionszyklus
    f32 period = 1.f; // Distance: Tiles je Umdrehung · Time: Sekunden je Umdrehung
    std::vector<ModelPart> parts;
};

struct ModelDef {
    std::string id;
    std::vector<ModelPart> parts;
    std::vector<ModelRotor> rotors;
};

struct ModelDefs {
    std::vector<ModelDef> models;
    const ModelDef* find(std::string_view id) const;
};

// Liest den Text von models.json. Einzelne kaputte Teile oder Modelle werden uebersprungen und in `warnings`
// benannt; false nur, wenn der Text kein JSON-Objekt ist. `out` wird in jedem Fall neu gefuellt.
bool parseModels(std::string_view jsonText, ModelDefs& out, std::vector<std::string>& warnings);

// Ersatz fuer ein fehlendes Modell: ein grauer Quader ueber dem Footprint — sichtbar falsch, aber spielbar.
ModelDef fallbackModel(std::string id, f32 w, f32 h);

} // namespace anno::data
