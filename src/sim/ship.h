#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/pathfind.h"
#include "sim/world.h"

#include <span>
#include <string>
#include <vector>

// Schiffe (M6): Festkomma-Position (World::Ship::pos in 1/kPosScale Tile), fahren den 8-Richtungs-Wegpunktpfad aus
// sim/pathfind.h ab, Heading dreht schrittweise (turnTicks je 45 Grad). Kein Float in der Sim; das Rendering
// (game/ships.*) interpoliert zwischen zwei Ticks. Laderaum (holdSlots/slotCapacity) wird geladen, genutzt ab M7.
namespace anno::sim {

struct ShipDef {
    std::string id, name;
    std::string sprite;   // Praefix, Sprites <sprite>_0 .. _7 (Index = Ship::heading)
    i32 speedQ = 300;     // 1/kPosScale Tile pro Tick (3 Tiles/s)
    i32 turnTicks = 2;    // Ticks je 45-Grad-Schritt des Headings
    i32 holdSlots = 4;    // M7
    i32 slotCapacity = 50;
};
using ShipDefs = std::span<const ShipDef>;

constexpr IVec2 tileCenterQ(IVec2 t) { return {t.x * kPosScale + kPosScale / 2, t.y * kPosScale + kPosScale / 2}; }
constexpr IVec2 posTile(IVec2 posQ) { return {posQ.x / kPosScale, posQ.y / kPosScale}; } // Positionen sind nie negativ

// Integer-Wurzel (abgerundet), plattformunabhaengig.
i64 isqrt(i64 n);

// Schiff auf ein Wasser-Tile setzen (Idle, Heading `heading`). Rueckgabe: Schiffs-Nr. + 1, 0 bei Fehler (kein Wasser, Def ungueltig).
u16 spawnShip(World& w, ShipDefs defs, u16 def, IVec2 tile, u8 heading = 0);

// Startschiff der Insel: auf dem Anleger (BuildingDef::pier) neben dem Kontor, Zustand Docked, Heading vom Land weg.
// Ohne Anleger: erstes Wasser-Tile neben dem Kontor (Idle). 0, wenn die Insel keinen Kontor hat.
u16 placeStartShip(World& w, BuildingDefs bdefs, ShipDefs sdefs, u16 def, u8 island);

// Fahrbefehl (Command MoveShip): Pfad ab dem Tile unter dem Schiff; Ziel auf Land -> naechstes Wasser. Ziel = eigenes
// Tile -> sofort anhalten (Docked, wenn ein Anleger nebenan liegt). Ohne Weg bleibt das Schiff stehen, Ship::noPath = true.
void orderMove(World& w, BuildingDefs bdefs, ShipDefs sdefs, const NavDef& nav, u16 ship, IVec2 target, NavScratch& s);

// Bewegungsschritt fuer alle Schiffe (nach updateEconomy). Ankunft exakt auf der Wegpunkt-Mitte; am Ziel Idle, oder
// Docked, wenn ein Anleger (BuildingDef::pier) im Chebyshev-Abstand <= 1 liegt (Ship::dockedAt).
void updateShips(World& w, BuildingDefs bdefs, ShipDefs sdefs);

// Anleger-Handle im Chebyshev-Abstand <= 1 um `tile`, 0 wenn keiner.
u16 pierNear(const World& w, BuildingDefs bdefs, IVec2 tile);

const char* shipStateName(ShipState s);

} // namespace anno::sim
