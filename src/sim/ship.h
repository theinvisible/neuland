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
    i32 costMoney = 0;    // M21: Geld je Auftrag an der Werft (Material steht in der Werft-Def)
};
using ShipDefs = std::span<const ShipDef>;

constexpr IVec2 tileCenterQ(IVec2 t) { return {t.x * kPosScale + kPosScale / 2, t.y * kPosScale + kPosScale / 2}; }
constexpr IVec2 posTile(IVec2 posQ) { return {posQ.x / kPosScale, posQ.y / kPosScale}; } // Positionen sind nie negativ

// Integer-Wurzel (abgerundet), plattformunabhaengig.
i64 isqrt(i64 n);

// Schiff auf ein Wasser-Tile setzen (Idle, Heading `heading`). Rueckgabe: Schiffs-Nr. + 1, 0 bei Fehler (kein Wasser, Def ungueltig).
u16 spawnShip(World& w, ShipDefs defs, u16 def, IVec2 tile, u8 heading = 0, u8 owner = 1);

// Startschiff einer Partei auf der Insel: auf ihrem Anleger (BuildingDef::pier) neben ihrem Kontor, Zustand Docked, Heading vom Land weg.
// Ohne Anleger: erstes Wasser-Tile neben dem Kontor (Idle). 0, wenn die Partei dort kein Kontor hat.
u16 placeStartShip(World& w, BuildingDefs bdefs, ShipDefs sdefs, u16 def, u8 island, u8 owner = 1);

// Fahrbefehl (Command MoveShip): Pfad ab dem Tile unter dem Schiff; Ziel auf Land -> naechstes Wasser. Ziel = eigenes
// Tile -> sofort anhalten (Docked, wenn ein Anleger nebenan liegt). Ohne Weg bleibt das Schiff stehen, Ship::noPath = true.
void orderMove(World& w, BuildingDefs bdefs, ShipDefs sdefs, const NavDef& nav, u16 ship, IVec2 target, NavScratch& s);

// Bewegungsschritt fuer alle Schiffe (nach updateEconomy). Ankunft exakt auf der Wegpunkt-Mitte; am Ziel Idle, oder
// Docked, wenn ein Anleger (BuildingDef::pier) im Chebyshev-Abstand <= 1 liegt (Ship::dockedAt).
void updateShips(World& w, BuildingDefs bdefs, ShipDefs sdefs);

// Anleger-Handle im Chebyshev-Abstand <= 1 um `tile`, 0 wenn keiner.
BuildingHandle pierNear(const World& w, BuildingDefs bdefs, IVec2 tile);

const char* shipStateName(ShipState s);

// --- Laderaum (M7) -------------------------------------------------------------------------------------------
// Slots: je eine Ware bis slotCapacity; nutzbar sind min(holdSlots, kMaxHoldSlots) Slots.
i32 holdSlotsUsable(const ShipDef& d);
i32 holdTotal(const Ship& s, i32 good);                        // geladene Menge einer Ware
i32 holdFree(const Ship& s, const ShipDef& d, i32 good);       // Platz fuer diese Ware (gleiche Slots auffuellen + leere Slots)
i32 loadHold(Ship& s, const ShipDef& d, i32 good, i32 amount); // laedt bis holdFree; Rueckgabe = tatsaechlich geladen
i32 unloadHold(Ship& s, i32 good, i32 amount);                 // entlaedt bis holdTotal; leere Slots werden frei
bool holdHas(const Ship& s, std::span<const GoodAmount> mats);

// Insel des Anlegers, an dem das Schiff liegt — nur am *eigenen* Anleger und nur, wenn die Partei dort ein
// Kontor hat (Transfer-Partner), sonst 0.
u8 dockedIsland(const World& w, BuildingDefs bdefs, const Ship& s);
// Schiff anhalten: Pfad weg, Docked bei Anleger im Abstand <= 1, sonst Idle.
void dockShip(World& w, BuildingDefs bdefs, Ship& s);

// Kontor gruenden (Command FoundKontor): Kontor-Def (kontorDefIndex) an `origin` wie canPlace mit allowUnbuildable
// fuer die Partei des Schiffs (fremdes Baugebiet blockiert), Insel ohne *eigenes* Kontor (IslandSettled) —
// mehrere Parteien duerfen dieselbe Insel besiedeln —, Schiff nicht unterwegs und im NavDef::foundRadius zum Footprint (ShipTooFar),
// Kontor-cost.materials im Laderaum (NoMaterials). `islandOut` = Insel des Platzes.
PlaceError canFoundKontor(const World& w, BuildingDefs bdefs, ShipDefs sdefs, const NavDef& nav, u16 ship, IVec2 origin,
                          u8* islandOut = nullptr, u8 rot = 0);
// Fuehrt aus (vorher canFoundKontor): Kontor + Anleger setzen, Material aus dem Laderaum, cost.money abziehen,
// Schiff dockt, wenn der neue Anleger nebenan liegt. false, wenn canFoundKontor fehlschlaegt.
bool foundKontor(World& w, BuildingDefs bdefs, ShipDefs sdefs, const NavDef& nav, u16 ship, IVec2 origin, u8 rot = 0);

} // namespace anno::sim
