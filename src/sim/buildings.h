#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/world.h"

#include <span>
#include <string>
#include <vector>

// Gebaeude-Regeln der Sim. Plain-Data wie IslandGenDef: data/Defs befuellt BuildingDef aus
// assets/defs/buildings.json, die Sim bekommt die Liste explizit als Span (World bleibt reiner Zustand).
namespace anno::sim {

struct BuildingDef {
    std::string id;     // stabiler Bezeichner, z.B. "fisher"
    std::string name;   // Anzeigename (ASCII, ImGui-Default-Font)
    std::string sprite; // Sprite-Name relativ zu assets/svg, z.B. "buildings/fisher"
    u8 category = 0;    // Index in Defs::categories()
    IVec2 footprint{1, 1};
    u32 terrainMask = 0;        // Bit = static_cast<u32>(Terrain); darauf darf gebaut werden
    bool coast = false;         // mind. ein Footprint-Tile braucht einen Wasser-4-Nachbarn
    bool road = false;          // Strasse: 1x1, Auto-Varianten-Sprite
    bool kontor = false;        // setzt Island::kontor
    bool indestructible = false;
    bool buildable = true;      // im Baumenue / per Command setzbar
    i32 fertilityGood = -1;     // Index in goods, -1 = keine Fruchtbarkeit noetig
    i32 radius = 0;             // Einzugsbereich (ab M4)
    struct Cost {
        i32 money = 0, wood = 0, tools = 0, bricks = 0;
    } cost;                     // ab M5 aktiv
    struct Production {
        std::vector<i32> inputs; // Good-Indizes
        i32 output = -1;
        i32 rate = 0;
    } production;               // ab M4 aktiv
};

using BuildingDefs = std::span<const BuildingDef>;

constexpr u32 terrainBit(Terrain t) { return 1u << static_cast<u32>(t); }

enum class PlaceError : u8 {
    None,
    BadDef,       // Def-Index ausserhalb der Liste
    NotBuildable, // Def ist nicht vom Spieler setzbar (Kontor, Anleger)
    OutOfBounds,
    BadTerrain,   // Terrain nicht in terrainMask (Wasser, Wald, Berg ...)
    Occupied,
    MixedIsland,  // Footprint liegt auf mehreren Inseln
    NoIsland,     // Wasser-Gebaeude ohne angrenzendes Land
    NoFertility,
    NoCoast,
};
const char* placeErrorName(PlaceError e);

// Prueft, ob Def `def` mit Ursprung `origin` (oben-links des Footprints) gesetzt werden kann.
// `islandOut` erhaelt die ermittelte Insel (bei Wasser-Gebaeuden die des angrenzenden Landes).
PlaceError canPlace(const World& w, BuildingDefs defs, u16 def, IVec2 origin, bool allowUnbuildable = false,
                    u8* islandOut = nullptr);

// Setzt ohne weitere Pruefung (vorher canPlace!). Gibt Handle zurueck, 0 bei vollem Handle-Raum.
u16 placeBuilding(World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island);

// Entfernt ein Gebaeude, gibt Footprint-Tiles frei, Slot wandert in die Free-List. false bei indestructible.
bool demolish(World& w, BuildingDefs defs, u16 handle);

// Startzustand: Kontor an der Kueste der Insel (Beach-Tile mit Wasser-Nachbar, moeglichst nah an der
// BBox-Mitte), Anleger auf einem angrenzenden Wasser-Tile. Deterministisch. false, wenn kein Platz.
bool placeStartKontor(World& w, BuildingDefs defs, u16 kontorDef, u16 pierDef, u8 island);

// Ist auf (x, y) eine Strasse? (fuer Auto-Varianten beim Rendern)
bool isRoad(const World& w, BuildingDefs defs, i32 x, i32 y);

} // namespace anno::sim
