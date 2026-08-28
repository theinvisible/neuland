#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/world.h"

#include <span>
#include <string>
#include <utility>
#include <vector>

// Gebaeude-Regeln der Sim. Plain-Data wie IslandGenDef: data/Defs befuellt BuildingDef aus
// assets/defs/buildings.json, die Sim bekommt die Liste explizit als Span (World bleibt reiner Zustand).
namespace anno::sim {

// GoodAmount = std::pair<i32, i32> (Good-Index, Menge) liegt in world.h (auch von TradeRoute genutzt).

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
    bool pier = false;          // Anleger: Schiffe docken im Chebyshev-Abstand <= 1 an (sim/ship.h)
    bool hub = false;           // Kontor/Markthaus: bindet Gebaeude in `radius` an, `storage` = Lagerkapazitaet
    bool indestructible = false;
    bool buildable = true;      // im Baumenue / per Command setzbar
    i32 fertilityGood = -1;     // Index in goods, -1 = keine Fruchtbarkeit noetig
    i32 radius = 0;             // Hub: Reichweite der Anbindung (Chebyshev, Footprint zu Footprint)
    struct Resource {
        u32 terrainMask = 0;            // Terrain-Bits, die im Radius gezaehlt werden (Holzfaeller: Wald, Fischer: Wasser)
        std::vector<u16> buildingDefs;  // Def-Indizes, deren lebende Gebaeude im Radius zaehlen (Farm: Felder/Weiden)
        i32 radius = 0;
        i32 tiles = 1;                  // ab so vielen Tiles 100 % Effizienz; 0 Tiles = NoResource
        bool active() const { return (terrainMask != 0 || !buildingDefs.empty()) && radius > 0; }
    } resource;
    bool field = false;   // flaches 1x1-Nutztile (Feld/Weide): zaehlt fuer resource.buildingDefs eines Hofs, Szenario ohne Abstand/Strasse
    i32 fieldFor = -1;    // Def-Index des Hofs, in dessen resource.radius das Feld liegen muss (-1 = keine Bindung)
    bool residence = false; // Wohnhaus: Stufen/Beduerfnisse aus population.json (sim/population.h), Einwohner = Karren
    i32 upkeepH = 0;        // Unterhalt in Hundertstel Gold pro Minute (sim/economy.h)
    i32 storage = 0;            // Hub: Lagerkapazitaet pro Ware, die dieses Gebaeude der Insel gibt
    struct Cost {
        i32 money = 0;
        std::vector<GoodAmount> materials; // z.B. {wood, 3}
    } cost;                     // ab M5 aktiv
    struct Production {
        std::vector<GoodAmount> inputs; // pro Zyklus aus dem eigenen Eingangspuffer (max kMaxInputs Eintraege)
        i32 outputGood = -1;            // -1 = keine Produktion
        i32 outputAmount = 0;
        i32 cycleTicks = 0;             // Ticks pro Zyklus (0,1 s je Tick)
        bool active() const { return outputGood >= 0 && cycleTicks > 0 && outputAmount > 0; }
        bool processor() const { return active() && !inputs.empty(); }
    } production;
    // Pull-Logistik (sim/logistics.h). Defaults aus dem "logistics"-Block in buildings.json, per Def ueberschreibbar.
    i32 carts = 0;        // Karren dieses Gebaeudes (Hub: holt bei Betrieben im `radius`; Verarbeiter: holt Inputs)
    i32 buffer = 4;       // Ausgangspuffer (Einheiten); voll => StorageFull
    i32 inputBuffer = 4;  // Eingangspuffer je Input (Verarbeiter holt nach, solange darunter)
    i32 fetchRadius = 10; // Verarbeiter: Chebyshev-Radius, in dem er bei Produzenten abholt
    i32 cartSpeed = 20;   // Hundertstel-Tiles pro Tick (2 Tiles/s)
    i32 cartCapacity = 2; // Einheiten pro Fahrt
    i32 retryTicks = 10;  // Idle-Karren suchen alle N Ticks ein Ziel (gestaffelt nach Karren-Index)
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
    OutOfReach,   // kein Hub (Kontor/Markthaus) der Insel, in dessen Bauradius der Footprint liegt
    NoResourceOwner, // Feld/Weide ausserhalb des Radius eines passenden Hofs; Wald pflanzen ausserhalb eines Holzfaeller-Radius
    NoMaterials,     // Baumaterial (cost.materials) fehlt im Insel-Lager (Kontor gruenden: im Laderaum)
    IslandSettled,   // Kontor gruenden: Insel hat schon ein Kontor
    ShipTooFar,      // Kontor gruenden: Schiff nicht in NavDef::foundRadius (oder unterwegs)
};
const char* placeErrorName(PlaceError e);

// Prueft, ob Def `def` mit Ursprung `origin` (oben-links des Footprints) gesetzt werden kann.
// `islandOut` erhaelt die ermittelte Insel (bei Wasser-Gebaeuden die des angrenzenden Landes).
// Bauradius: jede *baubare* Def (auch Strasse und Markthaus) muss im `radius` eines lebenden Hubs derselben
// Insel liegen (footprintDistance) — der Bauradius waechst also nur ueber weitere Markthaeuser. Kontor und
// Anleger (buildable=false, Startkontor / M7 FoundKontor) sind davon ausgenommen. Wird als letzte Regel
// geprueft, damit spezifischere Fehler (Terrain, belegt, Fruchtbarkeit, Kueste) Vorrang haben.
PlaceError canPlace(const World& w, BuildingDefs defs, u16 def, IVec2 origin, bool allowUnbuildable = false,
                    u8* islandOut = nullptr);

// Chebyshev-Abstand zweier Footprint-Rechtecke (0 = beruehren/ueberlappen).
i32 footprintDistance(IVec2 aOrigin, IVec2 aSize, IVec2 bOrigin, IVec2 bSize);

// Rechteck aller Tiles im Chebyshev-Radius `radius` um den Footprint (inkl. Footprint, ungeclippt).
constexpr IRect reachRect(IVec2 origin, IVec2 fp, i32 radius) {
    return {origin.x - radius, origin.y - radius, fp.x + 2 * radius, fp.y + 2 * radius};
}

// Liegt der Footprint im Radius eines *aktiven* Hubs der Insel? (Bauradius = Anbindungsradius, BuildingDef::radius.)
// Aktiv = Kontor, oder Markthaus mit Strassenverbindung zum Kontor (sim/roads.h: roadReach -> hubActive).
// Die Variante ohne `hubActive` berechnet die Strassen-Erreichbarkeit selbst (Ghost, canPlace, Tests);
// produce()/Game reichen ihr pro Tick/Frame berechnetes `hubActive` durch.
bool inHubReach(const World& w, BuildingDefs defs, u8 island, IVec2 origin, IVec2 fp);
bool inHubReach(const World& w, BuildingDefs defs, u8 island, IVec2 origin, IVec2 fp, std::span<const u8> hubActive);

// Setzt ohne weitere Pruefung (vorher canPlace!). Berechnet resourceOk. Gibt Handle zurueck, 0 bei vollem Handle-Raum.
u16 placeBuilding(World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island);

// Entfernt ein Gebaeude (samt seiner Karren), gibt Footprint-Tiles frei, Slot wandert in die Free-List. false bei indestructible.
bool demolish(World& w, BuildingDefs defs, u16 handle);

// Gibt die Reservierung eines Karrens an seiner Quelle frei (wenn er auf dem Hinweg zu einem Produzenten ist).
void releaseCartReservation(World& w, const Cart& c);

// Startzustand: Kontor an der Kueste der Insel (Beach-Tile mit Wasser-Nachbar, moeglichst nah an der
// BBox-Mitte), Anleger auf einem angrenzenden Wasser-Tile. Deterministisch. false, wenn kein Platz.
bool placeStartKontor(World& w, BuildingDefs defs, u16 kontorDef, u16 pierDef, u8 island);

// Def-Index des (ersten) Kontors bzw. Anlegers in den Defs, -1 wenn keiner.
i32 kontorDefIndex(BuildingDefs defs);
i32 pierDefIndex(BuildingDefs defs);

// Bester Kontor-Platz einer Insel (Kuestenpflicht wie die Def, Fallback ohne; naechst zur BBox-Mitte) und das
// Wasser-Tile des Anlegers daneben (pier = (-1,-1), wenn keiner passt). Ohne die Welt zu aendern — fuer
// placeStartKontor und die Szenario-Zeitleiste (sail/found auf eine unbesiedelte Insel). false, wenn kein Platz.
bool kontorSpot(const World& w, BuildingDefs defs, u8 island, IVec2& origin, IVec2& pier);

// Anleger auf ein Wasser-Tile 4-adjazent zum Footprint setzen (erstes passendes). Handle, 0 wenn kein Platz.
u16 placePierNextTo(World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u16 pierDef);

// Ist auf (x, y) eine Strasse? (fuer Auto-Varianten beim Rendern)
bool isRoad(const World& w, BuildingDefs defs, i32 x, i32 y);

// Anzahl Tiles im Chebyshev-Radius um den Footprint (Footprint selbst ausgenommen), die fuer `res` zaehlen:
// Terrain in terrainMask oder ein lebendes Gebaeude, dessen Def in buildingDefs steht (Felder/Weiden).
i32 countResourceTiles(const World& w, BuildingDefs defs, IVec2 origin, IVec2 footprint, const BuildingDef::Resource& res);

// Effizienz in % fuer Def `d` an `origin`: 100 ohne resource, sonst clamp(count*100/tiles, 1, 100), 0 bei keinem Tile.
// Wird pro Tick neu berechnet (produce), weil Felder gebaut/abgerissen und Wald gepflanzt werden kann.
u8 resourceEfficiency(const World& w, BuildingDefs defs, const BuildingDef& d, IVec2 origin);

// Liegt `tile` im resource-Radius eines lebenden Gebaeudes der Insel, das als "Besitzer" passt: Def == ownerDef
// (Felder: der Hof) oder resource.terrainMask & ownerTerrain != 0 (Wald pflanzen: jeder Holzfaeller)?
bool coveredByResourceOwner(const World& w, BuildingDefs defs, IVec2 tile, u8 island, i32 ownerDef, u32 ownerTerrain);

// Wald pflanzen (Command PlantForest): freies Gras-Tile im resource-Radius eines Betriebs, der Wald zaehlt.
PlaceError canPlantForest(const World& w, BuildingDefs defs, IVec2 tile);

// Baukosten: Material (cost.materials) muss im Insel-Lager liegen, Geld (cost.money) darf ins Minus gehen.
// canPlace prueft hasMaterials fuer baubare Defs; bezahlt wird nur ueber den PlaceBuilding-Command (commands.cpp)
// und im Szenario auf der Scratch-Welt — direktes placeBuilding (Tests, Startkontor) ist kostenlos.
bool hasMaterials(const World& w, const BuildingDef& d, u8 island);
void payCost(World& w, const BuildingDef& d, u8 island);

} // namespace anno::sim
