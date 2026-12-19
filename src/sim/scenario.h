#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/world.h"

#include <span>
#include <vector>

// Szenarien: eine Siedlung deterministisch als Command-Liste erzeugen (Demo im Spiel, sim_headless,
// Tests). Die Def-Aufloesung (id -> Index) macht data/Defs::loadScenario aus assets/scenarios/*.json.
namespace neuland::sim {

struct ScenarioItem {
    u16 def = 0;
    i32 count = 1;
};

// Zeitleiste (M7): Schritte zu festen Sim-Ticks fuer Schiff 1 — Handel und Besiedelung der zweiten Insel skriptbar
// (--demo, sim_headless, Abnahmetest). Ziele sind symbolisch (Insel) und werden erst beim Ausfuehren aus der Welt
// aufgeloest (kontorSpot / Anleger), damit das Szenario nicht an Koordinaten haengt.
struct TimelineStep {
    enum class Kind : u8 { Sail, Found, Load, Unload, Build, Route };
    Kind kind = Kind::Sail;
    u64 tick = 0;                    // World::tick, bei dem die Commands angewendet werden
    u8 island = 0;                   // Sail: Anleger der Insel (unbesiedelt: prospektiver) · Found/Build: Insel
    IVec2 tile{-1, -1};              // Sail: explizites Ziel statt Insel
    std::vector<GoodAmount> goods;   // Load/Unload (Transfer +/-)
    std::vector<ScenarioItem> items; // Build: Siedlung um das Kontor der Insel (buildSettlement)
    bool roads = true;               // Build
    // Build (Devlog 089): `items` are totals on the island. From `tick` on, every kEnsureEvery ticks, the step places what is
    // missing of them, as far as it is unlocked and affordable. Steps of fixed ticks lost a building for good when it was still
    // locked at their tick; this one waits for it, and it never builds anything twice. Only from the state of the world, so it
    // stays deterministic.
    bool ensure = false;
    IRect window{0, 0, 0, 0};        // Build: eigenes Suchfenster (M18); w == 0 -> das des Szenarios. Kontor B liegt oft
                                     // an einer anderen Kueste als Kontor A, das Fenster muss dann in eine andere Richtung zeigen.
    TradeRoute route;                // Route (M9): Handelsroute setzen (SetRoute, active) — Stops mit load/unload
};

struct Scenario {
    u8 player = 1; // Partei, fuer die das Szenario gebaut wird (M12)
    u8 island = 1;
    bool roads = true;
    // Suchfenster fuer Bauplaetze, relativ zum Kontor-Ursprung (M18): JSON "window": {"x","y","w","h"}. Der Default
    // ist das bisher fest verdrahtete Fenster — bestehende Szenarien und ihre Hashes bleiben unveraendert. Grosse
    // Inseln mit Kuesten-Kontor brauchen mehr, sonst passen nur Fischer und Haeuser hinein und der Rest faellt still aus.
    IRect window{-10, -8, 21, 19};
    std::vector<ScenarioItem> items;
    bool quiet = false; // no warning for what does not fit (an `ensure` step simply tries again later)
    std::vector<TimelineStep> timeline;
};

constexpr u64 kEnsureEvery = 60; // how often an `ensure` step looks again, in ticks

// Commands aller Zeitleisten-Schritte mit step.tick == tick fuer Schiff `ship` (Nr. + 1), an `out` angehaengt; `ensure` steps
// from their tick on every kEnsureEvery ticks.
// Aufruf pro Tick vor sim::step mit w.tick.
void timelineCommands(const World& w, const SimDefs& d, const Scenario& sc, u64 tick, u16 ship, std::vector<Command>& out);

// Setzt die Gebaeude der Liste in Zeilenreihenfolge um das Kontor der Insel (Suchfenster ~10 Tiles), mit
// einem Tile Abstand zueinander. Mit `roads` bekommt jedes Gebaeude per BFS eine Strasse zum naechsten Hub
// bzw. zum bestehenden Netz (Spots ohne Strassenweg werden uebersprungen). Alle Commands wurden auf einer
// Kopie der Welt vorab geprueft.
std::vector<Command> buildSettlement(const World& w, BuildingDefs defs, const Scenario& sc);

} // namespace neuland::sim
