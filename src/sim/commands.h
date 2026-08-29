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

// Steuersatz einer Bevoelkerungsstufe in Prozent (0..200) fuer eine Insel / Stadt, Island::taxRate[tier].
struct SetTax {
    u8 island = 0; // Island::id, 0 = ungueltig (ignoriert)
    u8 tier = 0;
    u8 percent = 100;
};

// Schiff (Nr. + 1, World::ships) zu einem Tile fahren; Land -> naechstes Wasser; eigenes Tile = anhalten (sim/ship.h).
struct MoveShip {
    u16 ship = 0;
    IVec2 target{};
};

// Umladen am Anleger einer Insel mit Kontor: amount > 0 = Insel-Lager -> Laderaum, < 0 = Laderaum -> Insel-Lager.
// Teilmengen werden ausgefuehrt (Bestand, Laderaum-Platz, Lagerkapazitaet), der Rest verfaellt (sim/ship.h).
struct Transfer {
    u16 ship = 0;
    i32 good = -1;
    i32 amount = 0;
};

// Kontor auf einer unbesiedelten Insel gruenden: Schiff im NavDef::foundRadius, Kontor-cost.materials an Bord
// (sim/ship.h canFoundKontor). Setzt Kontor + Anleger, die Insel gehoert dem Spieler (eigenes Lager).
struct FoundKontor {
    u16 ship = 0;
    IVec2 origin{};
};

// Handelsroute setzen (sim/route.h): route.active startet/stoppt, die Konfiguration bleibt beim Stoppen erhalten.
// Ungueltig (validateRoute) -> ignoriert. Ein manueller MoveShip/FoundKontor deaktiviert die Route.
struct SetRoute {
    u16 ship = 0;
    TradeRoute route;
};
// Route komplett loeschen (TradeRoute{}).
struct ClearRoute {
    u16 ship = 0;
};

using Command = std::variant<PlaceBuilding, Demolish, PlantForest, SetTax, MoveShip, Transfer, FoundKontor, SetRoute, ClearRoute>;

// Wendet alle Commands in Reihenfolge an; ungueltige werden ignoriert (Debug-Log). PlaceBuilding bezahlt (payCost).
void applyCommands(World& w, const SimDefs& defs, std::span<const Command> cmds);
void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds);

// Ein Simulationsschritt: Commands -> Produktion -> Karren -> Bevoelkerung -> Wirtschaft -> Schiffe -> Routen -> tick++.
void step(World& w, const SimDefs& defs, std::span<const Command> cmds);
// Ohne Bevoelkerungs-Defs (Haeuser inert, kein Geldfluss ausser Baukosten) — fuer Tests der Produktion/Logistik.
void step(World& w, BuildingDefs defs, std::span<const Command> cmds);

} // namespace anno::sim
