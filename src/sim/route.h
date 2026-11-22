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
namespace neuland::sim {

// Erster lebender Anleger (BuildingDef::pier) von `player` auf einer Insel, 0 wenn keiner.
BuildingHandle islandPier(const World& w, BuildingDefs bdefs, u8 island, u8 player);

// Umschlag eines gedockten Schiffs mit dem Lager *seiner Partei* auf der Insel: amount > 0 laedt (Bestand, Laderaum-Platz), amount < 0 entlaedt
// (an Bord, freie Kapazitaet). Rueckgabe: tatsaechlich bewegte Menge (>= 0). Prueft nicht, ob das Schiff dort liegt.
i32 transferAtDock(World& w, BuildingDefs bdefs, const ShipDef& d, Ship& s, u8 island, i32 good, i32 amount);
// Dasselbe mit schon berechneter Hub-Reichweite (RoadScratch::hubActive) fuer die Lagerkapazitaet beim Entladen —
// updateRoutes rechnet sie einmal je Tick statt einmal je Umschlag (roadReach laeuft ueber die ganze Karte).
i32 transferAtDock(World& w, BuildingDefs bdefs, const ShipDef& d, Ship& s, u8 island, i32 good, i32 amount,
                   std::span<const u8> hubActive);

// Route gegen die Welt pruefen: Schiff gueltig, zwei verschiedene Inseln mit *eigenem* Kontor und Anleger, Waren gueltig, Menge != 0
// und <= Laderaum, je Ware ein Eintrag pro Stop. `why` (ASCII) fuer Log/HUD.
bool validateRoute(const World& w, const SimDefs& d, u16 ship, const TradeRoute& r, const char** why = nullptr);

// Ein Routen-Schritt fuer alle Schiffe: am Zielstop umschlagen (erst entladen, dann auffuellen), dann zum anderen Stop
// fahren; kein Weg -> Retry nach kRouteRetryTicks; Insel ohne Anleger -> Route deaktivieren.
void updateRoutes(World& w, const SimDefs& d, NavScratch& nav);

} // namespace neuland::sim
