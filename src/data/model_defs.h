#pragma once
#include "core/types.h"
#include "data/anim_defs.h"
#include "data/mesh_asset.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

// Reine Daten aus assets/defs/models.json (Devlog 053) — die Koerper, aus denen der 3D-Renderpfad Gebaeude,
// Einheiten und Baeume baut, seit Devlog 056 dazu die Materialien (Texturen) und das Licht der Szene. Kein SDL, kein gfx: Parser und Structs liegen in neuland_core, damit die Datei headless
// in sim_tests pruefbar ist. Gebaut wird daraus in gfx/model_mesh.h. Seit Devlog 060 darf ein Modell statt aus (oder
// neben) solchen Koerpern aus einem in Blender gebauten Netz bestehen ("mesh": eine .glb aus assets/models).
//
// Reine Ansichtsdaten: die Sim liest sie nie, Aenderungen beruehren weder worldHash noch
// Spielstand.
//
// Koordinaten: 1 Einheit = 1 Tile, y nach oben. Gebaeude stehen im ungedrehten Footprint (x in [0, w], z in [0, h]),
// Einheiten und Baeume um den Ursprung, bei Einheiten zeigt +x in Fahrtrichtung.
namespace neuland::data {

// Farbe eines Teils. `party`: statt der eigenen Farbe die Parteifarbe der Instanz, `rgba` ist dann nur noch ein
// Helligkeitsfaktor je Kanal (weiss = die reine Parteifarbe). Byte-Layout R | G<<8 | B<<16 | A<<24 wie gfx::rgb3.
// `tex`: Texturschicht des Materials, das die Flaeche traegt (0 = keins, sonst Index in ModelDefs::materials + 1).
struct ModelColor {
    u32 rgba = 0xFFFFFFFFu;
    bool party = false;
    u8 tex = 0;
    bool operator==(const ModelColor&) const = default;
};

// Ein Material (Devlog 056): eine nahtlos wiederholbare Graustufen-Textur, die die Farbe der Flaeche moduliert —
// die Farbe selbst bleibt beim Teil bzw. bei der Kachel. Erzeugt wird sie beim Laden aus diesen Zahlen
// (gfx/texture_gen.h), es gibt keine Bilddateien. Welche Felder ein Muster liest, steht dort.
enum class MaterialPattern : u8 {
    Noise,    // Rauschen in mehreren Oktaven; mit ungleichem `count` gerichtet (Stroh, Maserung, Gesteinsschichten)
    Bricks,   // Mauerwerk im Laeuferverband
    Shingles, // Dachschindeln / Ziegelreihen, versetzt, mit Schattenkante
    Planks,   // Bretter entlang u, mit Fugen und Maserung
    Cobble,   // Pflaster: unregelmaessige Steine mit dunklen Fugen
    Rows,     // Ackerfurchen / Pflanzreihen entlang u
    Meadow,   // short grass seen from above: crisp blades in all directions (count = blade grid, gap = width of a blade, vary = light and dark ones)
    Sand,     // wind ripples along u with a sharp crest, over single grains (count = [bends, ripples], gap = share of calm areas, vary = height)
    Rock,     // broken stone: angular faces of different brightness with cracks between them (count = faces, gap = crack, vary = contrast)
    Gravel,   // trodden earth with scattered, sharp-edged pebbles (count = pebble grid, vary = how many there are)
};
struct MaterialDef {
    std::string id;
    MaterialPattern pattern = MaterialPattern::Noise;
    f32 size[2] = {1.f, 1.f}; // Tiles je Wiederholung der Textur (u, v)
    f32 strength = 0.f;       // wie stark die Textur die Farbe moduliert (0 = gar nicht, 1 = von Schwarz bis doppelt hell)
    i32 count[2] = {8, 8};    // Zellen je Wiederholung (Steine, Schindeln, Bretter, Furchen; bei Noise die Grundfrequenz)
    f32 gap = 0.08f;          // Fugenbreite als Anteil der Zelle
    f32 vary = 0.3f;          // Helligkeitsstreuung von Zelle zu Zelle
    f32 grain = 0.2f;         // Anteil feinen Rauschens ueber dem Muster
    f32 relief = 0.f;         // Cobble, Gravel: stones look domed, lit from the side of the sun (for surfaces that lie on the ground)
    i32 octaves = 3;          // Noise: Zahl der Oktaven
    u32 seed = 1;
};
// Die vier Schichten, zwischen denen das Gelaende ueberblendet (game/terrain3d.h). Sie stehen in
// ModelDefs::materials immer vorn, in dieser Reihenfolge — fehlt eine in der Datei, bleibt sie neutral.
inline constexpr std::string_view kTerrainMaterials[4] = {"terrain:grass", "terrain:sand", "terrain:rock", "terrain:forest"};
inline constexpr usize kMaxMaterials = 31; // Texturschichten 1..31; Schicht 0 ist "keine Textur"

// Licht der Szene ("light" in models.json). Farben linear 0..1, schon mit ihrer Staerke multipliziert.
struct LightDef {
    f32 sunDir[3] = {-0.62f, 0.72f, 0.30f}; // zur Sonne, wird normiert; y > 0
    f32 sun[3] = {0.84f, 0.77f, 0.66f};    // direktes Sonnenlicht auf einer ihr zugewandten Flaeche
    f32 sky[3] = {0.43f, 0.48f, 0.58f};    // Streulicht auf Flaechen, die nach oben zeigen
    f32 ground[3] = {0.27f, 0.26f, 0.30f}; // Streulicht auf Flaechen, die nach unten zeigen
    f32 shadow = 1.f;                      // wie viel Sonne ein Schatten wegnimmt (0 = keine Schatten, 1 = alles)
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

// Teilnetz, das sich um `axis` durch `pivot` dreht. Antriebe: data/anim_defs.h; eine Umdrehung je Umlauf.
struct ModelRotor {
    f32 pivot[3] = {0, 0, 0};
    ModelAxis axis = ModelAxis::X;
    bool reverse = false; // "-x" / "-y" / "-z": dreht andersherum (ein Rad, das vorwaerts rollt)
    AnimDriveDef drive = AnimDriveDef::Work;
    f32 cycles = 1.f; // Work: Umdrehungen je Produktionszyklus
    f32 period = 1.f; // Distance: Tiles je Umdrehung · Time: Sekunden je Umdrehung
    std::vector<ModelPart> parts;
};

// Ein Stueck eines importierten Netzes (Devlog 060) in einer Farbe.
struct ModelMeshSurface {
    ModelColor color;
    std::vector<f32> pos; // x, y, z je Ecke
    std::vector<u32> idx; // Dreiecke
};
// When a part of a mesh is there (Devlog 105). Fields and pastures of one kind that lie side by side are drawn as one: the
// neighbours decide which pieces of ground and fence a tile gets. The name of the node in Blender says it:
//   join:<condition>  only where these neighbours are there (+) or not (-), e.g. "join:-n+e"; "join:" = always. These parts never turn.
//   yard:<side>       only where the farm of the field lies on this side (n, e, s, w)
//   rare:<name>       only on some tiles of a larger field (a scarecrow)
// Any other name: always. A model drawn without neighbours is the tile with nothing around it, `rare` parts included.
enum class ModelPartUse : u8 { Always, Join, Yard, Rare };
// Neighbours as bits, clockwise by twos: the four sides (north = towards smaller z), then the diagonals.
enum JoinBit : u8 { kJoinN = 1, kJoinE = 2, kJoinS = 4, kJoinW = 8, kJoinNE = 16, kJoinSE = 32, kJoinSW = 64, kJoinNW = 128 };
// A diagonal neighbour only counts where both sides beside it are joined: 47 different shapes are left of the 256 masks.
constexpr u8 joinShape(u8 mask) {
    auto both = [&](u8 a, u8 b, u8 diagonal) { return (mask & a) && (mask & b) ? static_cast<u8>(mask & diagonal) : u8{0}; };
    return static_cast<u8>((mask & 15) | both(kJoinN, kJoinE, kJoinNE) | both(kJoinS, kJoinE, kJoinSE) | both(kJoinS, kJoinW, kJoinSW) | both(kJoinN, kJoinW, kJoinNW));
}

// Teil eines Modells aus einer .glb (data/mesh_asset.h), schon in Tiles. Ohne `frames` steht er still und liegt in
// Modellkoordinaten — alle stillen Knoten der Datei sind zu einem solchen Teil zusammengelegt. Mit `frames` bewegt
// er sich: die Ecken liegen dann in den (auf Tiles skalierten) Koordinaten seines Knotens, `frames` ist dessen Lage
// im Modell an kClipSamples + 1 Stuetzstellen, gleichmaessig ueber einen Umlauf des Clips (die letzte ist sein Ende).
struct ModelMeshPart {
    std::string node; // Name des Knotens; leer beim stillen Sammelteil
    std::vector<ModelMeshSurface> surfaces;
    std::vector<Affine12> frames;
    u32 clip = 0; // Index in ModelDef::clips: der Clip, der diesen Teil bewegt (Devlog 066)
    ModelPartUse use = ModelPartUse::Always;
    u8 need = 0, forbid = 0; // Join: JoinBits that must be set / must not be set · Yard: need = its side
    bool there(u8 shape) const { return (shape & need) == need && (shape & forbid) == 0; }
};
inline constexpr usize kClipSamples = 48;
// Was den Clip eines Netz-Modells antreibt — dieselben Antriebe wie bei den Rotoren. Ein Umlauf des Clips je
// `period` (distance: Tiles, time: Sekunden) bzw. `cycles` Umlaeufe je Produktionszyklus (work).
struct ModelClip {
    AnimDriveDef drive = AnimDriveDef::Distance;
    f32 cycles = 1.f;
    f32 period = 1.f;
    // Time, "sweep": [x, z]: share of a turn by which the clip is ahead per tile, in place of a random start — so a gust of wind
    // runs on from one field to the next (Devlog 105).
    f32 sweep[2] = {0.f, 0.f};
};

struct ModelDef {
    std::string id;
    std::vector<ModelPart> parts;
    std::vector<ModelRotor> rotors;
    std::vector<ModelMeshPart> mesh; // aus "mesh": Teile einer .glb, zusaetzlich zu `parts`
    // Die Clips der bewegten Teile in `mesh` ("clip": ein Objekt oder eine Liste davon). Jeder bewegte Knoten gehoert
    // dem ersten Clip, der ihn bewegt — so dreht die Muehle mit der Arbeit und der Vogel auf der Haube nach der Uhr.
    std::vector<ModelClip> clips;
    // Arbeiter-Modelle (worker:<def>, Devlog 067): wie ein Arbeitszyklus aufgeteilt ist — bis `tripOut` geht der Arbeiter
    // vom Gebaeude zum Ressourcen-Tile, ab `tripBack` kehrt er zurueck und ist bei Phase 1 wieder da (dann zaehlt der
    // Puffer hoch). Dazwischen arbeitet er am Ziel. "trip": [out, back] mit 0 < out < back < 1. "reach": so viele Tiles
    // vor dem Ziel bleibt er stehen (der Baum aus workspot:<def> steht dann vor ihm).
    f32 tripOut = 0.25f, tripBack = 0.75f, tripReach = 0.f;
    // "marker": height in tiles of the status icon over a building, for models whose top is something that flies high above the
    // roof (the kite of the kite maker, Devlog 094). 0 = the top of the model.
    f32 marker = 0.f;
    bool turn = false; // "turn": fields only: everything but the `join` and `yard` parts is turned by quarters, differently from tile to tile
};

struct ModelDefs {
    std::vector<ModelDef> models;
    std::vector<MaterialDef> materials; // [0..3] = kTerrainMaterials; Texturschicht = Index + 1
    LightDef light;
    const ModelDef* find(std::string_view id) const;
    u8 layerOf(std::string_view material) const; // Texturschicht eines Materials, 0 = unbekannt
};

// Holt die Bytes einer Netz-Datei ("mesh" eines Modells, ein blosser Dateiname). false = gibt es nicht.
using MeshLoader = std::function<bool(const std::string& file, std::vector<u8>& bytes)>;
// Der uebliche Lader: Dateien aus einem Verzeichnis (assets/models).
MeshLoader meshLoaderFromDir(std::string dir);

// Liest den Text von models.json. Einzelne kaputte Teile oder Modelle werden uebersprungen und in `warnings`
// benannt; false nur, wenn der Text kein JSON-Objekt ist. `out` wird in jedem Fall neu gefuellt. Modelle mit
// "mesh" brauchen `loadMesh`; ohne Lader (oder ohne Datei) werden sie uebersprungen wie jedes kaputte Modell.
bool parseModels(std::string_view jsonText, ModelDefs& out, std::vector<std::string>& warnings, const MeshLoader& loadMesh = {});

// Ersatz fuer ein fehlendes Modell: ein grauer Quader ueber dem Footprint — sichtbar falsch, aber spielbar.
ModelDef fallbackModel(std::string id, f32 w, f32 h);

} // namespace neuland::data
