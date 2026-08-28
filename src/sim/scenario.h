#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/world.h"

#include <span>
#include <vector>

// Szenarien: eine Siedlung deterministisch als Command-Liste erzeugen (Demo im Spiel, sim_headless,
// Tests). Die Def-Aufloesung (id -> Index) macht data/Defs::loadScenario aus assets/scenarios/*.json.
namespace anno::sim {

struct ScenarioItem {
    u16 def = 0;
    i32 count = 1;
};

struct Scenario {
    u8 island = 1;
    bool roads = true;
    std::vector<ScenarioItem> items;
};

// Setzt die Gebaeude der Liste in Zeilenreihenfolge um das Kontor der Insel (Suchfenster ~10 Tiles), mit
// einem Tile Abstand zueinander. Mit `roads` bekommt jedes Gebaeude per BFS eine Strasse zum naechsten Hub
// bzw. zum bestehenden Netz (Spots ohne Strassenweg werden uebersprungen). Alle Commands wurden auf einer
// Kopie der Welt vorab geprueft.
std::vector<Command> buildSettlement(const World& w, BuildingDefs defs, const Scenario& sc);

} // namespace anno::sim
