#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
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

using Command = std::variant<PlaceBuilding, Demolish, PlantForest>;

// Wendet alle Commands in Reihenfolge an; ungueltige werden ignoriert (Debug-Log).
void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds);

// Ein Simulationsschritt: Commands -> (ab M4: Produktion ...) -> tick++.
void step(World& w, BuildingDefs defs, std::span<const Command> cmds);

} // namespace anno::sim
