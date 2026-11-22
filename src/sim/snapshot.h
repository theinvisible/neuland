#pragma once
#include "core/types.h"
#include "sim/population.h"
#include "sim/roads.h"
#include "sim/world.h"

#include <array>
#include <vector>

// Was die Sim ihren Lesern zeigt (M13). Renderer, HUD, Panels, Textmodell und Ton lesen ab hier eine
// *Kopie* der Welt, nie die lebende — Voraussetzung fuer den Sim-Thread (THREADING.md §4, R2/R11).
// Ohne Threads ist das noch nicht sichtbar, aber die Naht ist ab jetzt vom Compiler erzwungen:
// die lebende World liegt privat in game::SimHost, ausgegeben wird nur `const Snapshot&`.
//
// Dazu kommt, was heute jeder Leser sich selbst ausgerechnet hat: `hubActive` (ein kartenweiter
// Strassen-BFS!) und die Kennzahlen der Sicht-Partei. Beides einmal je Veroeffentlichung statt
// mehrfach je Frame.
//
// Kein SDL, kein Zustand: rein abgeleitet aus World + Defs, geht nie in den worldHash zurueck.
namespace neuland::sim {

struct Snapshot {
    World world; // Kopie zum Veroeffentlichungszeitpunkt

    // Index = Building-Handle, 1 = Hub zaehlt (Kontor immer; Markthaus nur mit eigener Strasse zum
    // eigenen Kontor). Aus roadReach — die Ergebnis-Haelfte, ohne den Arbeitsspeicher der Suche.
    std::vector<u8> hubActive;

    // Kennzahlen der *Sicht-Partei* (viewPlayer), frueher Game::stats_.
    std::array<TierStats, kMaxTiers> tiers{}; // Haeuser/Einwohner je Stufe, ueber alle Inseln
    i64 taxH = 0, upkeepH = 0;                // Hundertstel Gold je Spielminute
    std::vector<i32> capacity;                // Lagerkapazitaet je Ware, Index = Island::id (0 unbenutzt)
    u8 viewPlayer = 1;
    // Laeuft eine Zeitleiste? Einziges Feld, das nicht aus World + Defs abgeleitet ist: es ist Zustand des SimHost
    // (game/sim_host.h) und wird dort nach sim::publish gesetzt. Der Spielstand (SaveMeta::demoActive) schreibt es
    // aus demselben Snapshot wie die Welt — der Main-Thread raet nicht mehr mit eigener Regel mit.
    bool scenarioActive = false;

    u64 tick() const { return world.tick; }
    i32 islandCapacity(u8 island) const {
        return island < capacity.size() ? capacity[island] : 0;
    }
    // Zaehlt ein Hub? Handles ausserhalb der Liste gelten als inaktiv (tote/neue Slots).
    bool hubIsActive(BuildingHandle h) const { return h < hubActive.size() && hubActive[h] != 0; }
};

// Fuellt `out` aus `w`. `scratch` gehoert dem Aufrufer — Scratch ist thread-gebunden (THREADING.md R7),
// Muster wie roadReach(w, defs, s) und produce(..., ProduceScratch&).
//
// Puffer-Wiederverwendung ist Teil des Vertrags: `out` wird ueberschrieben, nie neu angelegt. Nach dem
// Aufwaermen laeuft publish() ohne eine einzige Allokation. `out` deshalb nie zuruecksetzen oder
// per Wert herumreichen.
void publish(const World& w, const SimDefs& d, u8 viewPlayer, RoadScratch& scratch, Snapshot& out);

} // namespace neuland::sim
