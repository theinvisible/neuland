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
// Der Absender steht seit M12 nicht in den Alternativen, sondern in der Huelle PlayerCommand — Mensch, KI
// und (spaeter) Netzwerkspieler nutzen denselben Weg und dieselben Pruefungen (THREADING.md).
namespace anno::sim {

struct PlaceBuilding {
    u16 def = 0; // Index in den BuildingDefs (KEIN Handle)
    IVec2 origin{};
};

struct Demolish {
    IVec2 tile{};
};

// Wald pflanzen: Gras -> Wald auf einem freien Tile im Radius eines eigenen Holzfaellers (buildings.h: canPlantForest).
struct PlantForest {
    IVec2 tile{};
};

// Steuersatz einer Bevoelkerungsstufe in Prozent (0..200) fuer die eigene Stadt auf einer Insel,
// IslandCity::taxRate[tier].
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

// Umladen am Anleger einer eigenen Insel-Niederlassung: amount > 0 = Lager -> Laderaum, < 0 = Laderaum -> Lager.
// Teilmengen werden ausgefuehrt (Bestand, Laderaum-Platz, Lagerkapazitaet), der Rest verfaellt (sim/ship.h).
struct Transfer {
    u16 ship = 0;
    i32 good = -1;
    i32 amount = 0;
};

// Kontor auf einer Insel gruenden, auf der die Partei noch keins hat: Schiff im NavDef::foundRadius,
// Kontor-cost.materials an Bord (sim/ship.h canFoundKontor). Setzt Kontor + Anleger; die Partei bekommt
// dort ein eigenes Lager (IslandCity). Fremdes Baugebiet blockiert (ForeignTerritory).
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

// Leere Command-Liste. `{}` waere zwischen den Span-Ueberladungen von step() mehrdeutig.
inline constexpr std::span<const Command> kNoCommands{};

// Command mit Absender. Eine Huelle statt eines `player`-Feldes in jeder Alternative: sie traegt in M16
// zusaetzlich Slot und Sequenz der Lockstep-Ordnung (tick, slot, seq), ohne die Alternativen anzufassen.
struct PlayerCommand {
    u8 player = 1; // 1-basiert, wie Building::owner
    Command cmd;
};

// Wendet alle Commands in Reihenfolge an; ungueltige werden ignoriert (Debug-Log). PlaceBuilding bezahlt (payCost).
// Jeder Handler prueft das Eigentum des Absenders — es gibt keinen zweiten Schreibpfad.
void applyCommands(World& w, const SimDefs& defs, std::span<const PlayerCommand> cmds);
void applyCommands(World& w, BuildingDefs defs, std::span<const PlayerCommand> cmds);

// Ein Simulationsschritt: Commands -> Produktion -> Karren -> Bevoelkerung -> Wirtschaft -> Schiffe -> Routen -> tick++.
void step(World& w, const SimDefs& defs, std::span<const PlayerCommand> cmds);
// Ohne Bevoelkerungs-Defs (Haeuser inert, kein Geldfluss ausser Baukosten) — fuer Tests der Produktion/Logistik.
void step(World& w, BuildingDefs defs, std::span<const PlayerCommand> cmds);

// Bequemlichkeit fuer Einspieler-Aufrufer (Tests, Szenario, sim_headless): taggt alle Commands mit `player`.
void applyCommands(World& w, const SimDefs& defs, std::span<const Command> cmds, u8 player);
void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds, u8 player);
void step(World& w, const SimDefs& defs, std::span<const Command> cmds, u8 player = 1);
void step(World& w, BuildingDefs defs, std::span<const Command> cmds, u8 player = 1);

} // namespace anno::sim
