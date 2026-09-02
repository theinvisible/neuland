#pragma once
#include "core/types.h"
#include "data/audio_defs.h"
#include "sim/buildings.h"
#include "sim/mapgen.h"
#include "sim/population.h"
#include "data/save.h"
#include "sim/ai.h"
#include "sim/scenario.h"
#include "sim/ship.h"

#include <string>
#include <string_view>
#include <vector>

namespace anno::data {

// Terrain <-> Name ("deep_water", "water", "beach", "grass", "forest", "mountain"), -1 bei unbekanntem Namen.
const char* terrainName(sim::Terrain t);
int terrainByName(std::string_view name);

struct GoodDef {
    std::string id;    // stabiler Bezeichner, z.B. "grain"
    std::string name;  // Anzeigename, z.B. "Getreide"
    bool fertility = false; // kann eine Insel-Fruchtbarkeit sein
};

// Laedt alle JSON-Definitionen aus assets/defs. Kein SDL — auch headless nutzbar.
class Defs {
public:
    bool load(const std::string& defsDir);

    const std::vector<GoodDef>& goods() const { return goods_; }
    int goodIndex(std::string_view id) const;
    const GoodDef* good(std::string_view id) const;
    // Anzeigename einer Ware per Index ("?" wenn ungueltig)
    const char* goodName(i32 index) const;

    const sim::MapGenConfig& mapgen() const { return mapgen_; }
    // Andere Karte (islands.json-Format) statt <defs>/islands.json — `--map` in anno und sim_headless (M18).
    // Erst nach load() rufen: die Fruchtbarkeiten werden gegen die geladenen Waren aufgeloest.
    bool loadIslands(const std::string& file);
    // Kopfdaten einer Kartendatei ohne Def-Aufloesung (Kartenmenue, M18): Name, Groesse, Inselzahl; seit M20 dazu die
    // Inselliste (Name, Fruchtbarkeits-IDs) fuer die Neues-Spiel-Seite — reines JSON-Lesen, die Karte bleibt ungeladen.
    struct IslandPeek {
        std::string name;
        std::vector<std::string> fertility; // Waren-IDs wie in der Datei ("grain", "wool")
    };
    struct MapInfo {
        std::string path, name;
        IVec2 size{};
        int islands = 0;
        std::vector<IslandPeek> islandList;
    };
    static bool peekMap(const std::string& file, MapInfo& out);

    // Gebaeude: Index in buildings() = Building::def. Sprite-Namen prueft Game::init (braucht die SpriteLibrary).
    const std::vector<sim::BuildingDef>& buildings() const { return buildings_; }
    sim::BuildingDefs buildingDefs() const { return buildings_; }
    int buildingIndex(std::string_view id) const;
    const std::vector<std::string>& categories() const { return categories_; }

    // Bevoelkerung (population.json): Stufen, Beduerfnisse, Wirtschaftswerte. simDefs() buendelt alles fuer sim::step.
    const sim::PopulationDef& population() const { return population_; }
    sim::SimDefs simDefs() const { return {buildings_, &population_, ships_, &nav_, aiValid_ ? &ai_ : nullptr}; }
    // Wie simDefs(), aber ohne Gegner (--no-ai): dieselbe Welt, nur denkt niemand.
    sim::SimDefs simDefsNoAi() const { return {buildings_, &population_, ships_, &nav_}; }

    // Schiffe (ships.json): Typen + Navigationswerte. Index in ships() = Ship::def.
    const std::vector<sim::ShipDef>& ships() const { return ships_; }
    sim::ShipDefs shipDefs() const { return ships_; }
    int shipIndex(std::string_view id) const;
    const sim::NavDef& nav() const { return nav_; }

    // Gegner-KI (ai.json): Denkintervall, Prioritaetsliste, Startinseln. Fehlt die Datei, gibt es keine Gegner.
    const sim::AiDef& ai() const { return ai_; }
    bool hasAi() const { return aiValid_; }

    // Ton (audio.json): Playlist, Ambiente-Layer, Lautstaerken. Fehlt die Datei, bleibt valid == false
    // und das Spiel laeuft stumm weiter - Ton ist nie eine Startbedingung.
    const AudioDefs& audio() const { return audio_; }

    // Szenario (assets/scenarios/*.json) mit aufgeloesten Def-Indizes. false bei Datei-/Parse-Fehler.
    bool loadScenario(const std::string& file, sim::Scenario& out) const;

    // ID-Aufloesung fuer Savegames (data/save.h).
    SaveDefs saveDefs() const;

    // "Getreide, Wolle" aus einer Fruchtbarkeits-Maske
    std::string fertilityNames(u32 mask) const;

private:
    bool loadGoods(const std::string& file);
    bool loadBuildings(const std::string& file);
    bool loadPopulation(const std::string& file);
    bool loadShips(const std::string& file);
    void loadAi(const std::string& file);
    void loadAudio(const std::string& file);

    std::vector<GoodDef> goods_;
    sim::MapGenConfig mapgen_;
    std::vector<sim::BuildingDef> buildings_;
    std::vector<std::string> categories_;
    sim::PopulationDef population_;
    std::vector<sim::ShipDef> ships_;
    sim::NavDef nav_;
    sim::AiDef ai_;
    bool aiValid_ = false;
    AudioDefs audio_;
};

} // namespace anno::data
