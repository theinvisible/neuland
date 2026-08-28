#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/population.h"
#include "sim/world.h"

#include <span>
#include <variant>
#include <vector>

// Spieler-Input erreicht die Sim ausschliesslich ueber Commands, angewendet am Tick-Anfang.
// Commands referenzieren Tiles statt Handles, damit Replays trotz Handle-Wiederverwendung stabil sind.
namespace anno::sim {

struct PlaceBuilding {
    u16 def = 0;
    IVec2 origin{};
};

struct Demolish {
    IVec2 tile{};
};

// Wald pflanzen: Gras -> Wald auf einem freien Tile im Radius eines Holzfaellers (buildings.h: canPlantForest).
struct PlantForest {
    IVec2 tile{};
};

// Steuersatz einer Bevoelkerungsstufe in Prozent (0..200), World::taxRate[tier].
struct SetTax {
    u8 tier = 0;
    u8 percent = 100;
};

// Schiff (Nr. + 1, World::ships) zu einem Tile fahren; Land -> naechstes Wasser; eigenes Tile = anhalten (sim/ship.h).
struct MoveShip {
    u16 ship = 0;
    IVec2 target{};
};

using Command = std::variant<PlaceBuilding, Demolish, PlantForest, SetTax, MoveShip>;

// Wendet alle Commands in Reihenfolge an; ungueltige werden ignoriert (Debug-Log). PlaceBuilding bezahlt (payCost).
void applyCommands(World& w, const SimDefs& defs, std::span<const Command> cmds);
void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds);

// Ein Simulationsschritt: Commands -> Produktion -> Karren -> Bevoelkerung -> Wirtschaft -> Schiffe -> tick++.
void step(World& w, const SimDefs& defs, std::span<const Command> cmds);
// Ohne Bevoelkerungs-Defs (Haeuser inert, kein Geldfluss ausser Baukosten) — fuer Tests der Produktion/Logistik.
void step(World& w, BuildingDefs defs, std::span<const Command> cmds);

} // namespace anno::sim
