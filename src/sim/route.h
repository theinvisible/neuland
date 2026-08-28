#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/pathfind.h"
#include "sim/population.h"
#include "sim/ship.h"
#include "sim/world.h"

// Handelsroute (M9): ein Schiff pendelt zwischen zwei Kontor-Anlegern und schlaegt an jedem Stop die konfigurierten
// Waren um (Ship::route, Command SetRoute/ClearRoute). Laeuft pro Tick nach updateShips; nutzt fuer den Umschlag
// dieselbe Klammer wie der manuelle Transfer (transferAtDock).
namespace anno::sim {

// Erster lebender Anleger (BuildingDef::pier) einer Insel, 0 wenn keiner.
u16 islandPier(const World& w, BuildingDefs bdefs, u8 island);

// Umschlag eines gedockten Schiffs mit dem Insel-Lager: amount > 0 laedt (Bestand, Laderaum-Platz), amount < 0 entlaedt
// (an Bord, freie Kapazitaet). Rueckgabe: tatsaechlich bewegte Menge (>= 0). Prueft nicht, ob das Schiff dort liegt.
i32 transferAtDock(World& w, BuildingDefs bdefs, const ShipDef& d, Ship& s, u8 island, i32 good, i32 amount);

// Route gegen die Welt pruefen: Schiff gueltig, zwei verschiedene besiedelte Inseln mit Anleger, Waren gueltig, Menge != 0
// und <= Laderaum, je Ware ein Eintrag pro Stop. `why` (ASCII) fuer Log/HUD.
bool validateRoute(const World& w, const SimDefs& d, u16 ship, const TradeRoute& r, const char** why = nullptr);

// Ein Routen-Schritt fuer alle Schiffe: am Zielstop umschlagen (erst entladen, dann auffuellen), dann zum anderen Stop
// fahren; kein Weg -> Retry nach kRouteRetryTicks; Insel ohne Anleger -> Route deaktivieren.
void updateRoutes(World& w, const SimDefs& d, NavScratch& nav);

} // namespace anno::sim
