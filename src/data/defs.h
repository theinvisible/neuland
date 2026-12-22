#pragma once
#include "core/types.h"
#include "data/anim_defs.h"
#include "data/audio_defs.h"
#include "data/model_defs.h"
#include "sim/buildings.h"
#include "sim/mapgen.h"
#include "sim/population.h"
#include "data/save.h"
#include "sim/ai.h"
#include "sim/scenario.h"
#include "sim/ship.h"
#include "sim/trade.h"

#include <string>
#include <string_view>
#include <vector>

namespace neuland::data {

// Terrain <-> Name ("deep_water", "water", "beach", "grass", "forest", "mountain"), -1 bei unbekanntem Namen.
const char* terrainName(sim::Terrain t);
int terrainByName(std::string_view name);

struct GoodDef {
    std::string id;    // stabiler Bezeichner, z.B. "grain"
    std::string name;  // English display name, e.g. "Grain" (translated in the HUD, core/i18n.h)
    bool fertility = false; // kann eine Insel-Fruchtbarkeit sein
    bool warm = false;      // grows on warm islands only: gives an island with this fertility its southern look (Devlog 104)
    i32 price = 0;          // M21: Kaufpreis beim Dorf je Einheit, 0 = nicht handelbar
};

// Laedt alle JSON-Definitionen aus assets/defs. Kein SDL — auch headless nutzbar.
class Defs {
public:
    bool load(const std::string& defsDir);

    const std::vector<GoodDef>& goods() const { return goods_; }
    // Bit = index of a good marked "warm": an island is warm if its fertilityMask holds one of them. For the looks only (Devlog 104).
    u32 warmGoods() const;
    int goodIndex(std::string_view id) const;
    const GoodDef* good(std::string_view id) const;
    // Anzeigename einer Ware per Index ("?" wenn ungueltig)
    const char* goodName(i32 index) const;

    const sim::MapGenConfig& mapgen() const { return mapgen_; }
    // --no-rivers (Devlog 029): Kontrollkarte ohne Fluesse — reproduziert die Referenzhashes bis M21
    void disableRivers() { for (sim::IslandGenDef& i : mapgen_.islands) i.rivers = 0; }
    // Andere Karte (islands.json-Format) statt <defs>/islands.json — `--map` in neuland und sim_headless (M18).
    // Erst nach load() rufen: die Fruchtbarkeiten werden gegen die geladenen Waren aufgeloest.
    bool loadIslands(const std::string& file);
    // Kopfdaten einer Kartendatei ohne Def-Aufloesung (Kartenmenue, M18): Name, Groesse, Inselzahl; seit M20 dazu die
    // Inselliste (Name, Fruchtbarkeits-IDs) fuer die Neues-Spiel-Seite — reines JSON-Lesen, die Karte bleibt ungeladen.
    struct IslandPeek {
        std::string name;
        std::vector<std::string> fertility; // Waren-IDs wie in der Datei ("grain", "wool")
        std::string village;                // M21: Dorf-Profil-ID der Karte, leer = keins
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
    // Groups of the build menu (Devlog 098): each a list of category indices; one group per category without "menu".
    const std::vector<std::vector<u8>>& menuGroups() const { return menuGroups_; }

    // Bevoelkerung (population.json): Stufen, Beduerfnisse, Wirtschaftswerte. simDefs() buendelt alles fuer sim::step.
    const sim::PopulationDef& population() const { return population_; }
    sim::SimDefs simDefs() const { return {buildings_, &population_, ships_, &nav_, aiValid_ ? &ai_ : nullptr, &trade_}; }
    // Wie simDefs(), aber ohne Gegner (--no-ai): dieselbe Welt, nur denkt niemand.
    sim::SimDefs simDefsNoAi() const { return {buildings_, &population_, ships_, &nav_, nullptr, &trade_}; }

    // Handel (trade.json + goods.json price, M21): Preise, Verkaufsanteil. Die Dorf-Profile aus trade.json stehen als
    // Gebaeude-Defs hinten in buildings() (village.active); fehlt die Datei, gibt es keine Doerfer und keinen Handel.
    const sim::TradeDef& trade() const { return trade_; }
    // Def-Index des Dorf-Profils `id`, -1 wenn unbekannt.
    int villageIndex(std::string_view id) const;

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

    // Modelle der 3D-Szene (models.json, Devlog 053). Fehlt die Datei oder ein Eintrag, zeichnet der Renderer
    // einen Ersatzquader. Oeffentlich, weil das F1-Panel die Datei im Betrieb neu laedt — reine Ansichtsdaten,
    // die Sim sieht sie nie.
    const ModelDefs& models() const { return models_; }
    void loadModels(const std::string& file);

    // Szenario (assets/scenarios/*.json) mit aufgeloesten Def-Indizes. false bei Datei-/Parse-Fehler.
    bool loadScenario(const std::string& file, sim::Scenario& out) const;

    // ID-Aufloesung fuer Savegames (data/save.h).
    SaveDefs saveDefs() const;

    // "Getreide, Wolle" aus einer Fruchtbarkeits-Maske
    std::string fertilityNames(u32 mask) const;

private:
    // Die eigentlichen Leser hinter loadIslands/peekMap/loadScenario. Die oeffentlichen Einstiege fangen
    // json-Typfehler (String statt Zahl ...) ab und lassen bei Fehlschlag den vorigen Zustand stehen.
    bool loadIslandsFrom(const std::string& file);
    static bool peekMapFrom(const std::string& file, MapInfo& out);
    bool loadScenarioFrom(const std::string& file, sim::Scenario& out) const;
    bool loadGoods(const std::string& file);
    bool loadBuildings(const std::string& file);
    bool loadPopulation(const std::string& file);
    bool loadShips(const std::string& file);
    void loadAi(const std::string& file);
    void loadAudio(const std::string& file);
    void loadTrade(const std::string& file);
    void resolveDefs(); // Werft -> Schiffstyp, Insel -> Dorf-Def, Ausbaustufe -> Bevoelkerungsstufe (nach loadShips/loadTrade/loadPopulation)

    std::vector<GoodDef> goods_;
    sim::MapGenConfig mapgen_;
    std::vector<sim::BuildingDef> buildings_;
    std::vector<std::string> categories_;
    std::vector<std::vector<u8>> menuGroups_;
    sim::PopulationDef population_;
    std::vector<sim::ShipDef> ships_;
    sim::NavDef nav_;
    sim::AiDef ai_;
    bool aiValid_ = false;
    sim::TradeDef trade_;
    std::vector<std::pair<usize, std::string>> pendingShipyards_; // Werft-Def -> Schiffs-ID, aufgeloest in resolveDefs
    struct PendingUpgradeTier {
        usize building = 0;
        i32 upgrade = -1; // index into upgrades, -1 = the building itself (Devlog 081)
        std::string tier;
    };
    std::vector<PendingUpgradeTier> pendingUpgradeTiers_; // requires.tier of upgrades (Devlog 065) and buildings, resolved in resolveDefs
    AudioDefs audio_;
    ModelDefs models_;
};

} // namespace neuland::data
