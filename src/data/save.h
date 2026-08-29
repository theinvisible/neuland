#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/population.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <nlohmann/json_fwd.hpp>

#include <span>
#include <string>
#include <vector>

// Save/Load (M8): kompletter sim::World-Zustand als JSON, Version im Header, Selbstpruefung ueber worldHash.
// Kein SDL — Teil von anno_core, headless testbar. Def-Verweise werden als stabile String-IDs geschrieben
// (BuildingDef::id, GoodDef::id, ShipDef::id, Tier::id); Handles, Free-List und Vektor-Reihenfolgen bleiben 1:1
// erhalten, damit der Hash vor und nach dem Laden identisch ist. Tile::building wird aus den Footprints rekonstruiert.
namespace anno::data {

constexpr int kSaveVersion = 4; // 4: Spieler-/Besitzmodell (World::players, Island::cities, owner) + u32-Handles (M12)
constexpr const char* kSaveMagic = "anno-poc-save";

// Nicht-Sim-Zustand des Spiels, der mitgespeichert wird.
struct SaveMeta {
    bool demoActive = false; // Zeitleiste aus assets/scenarios/demo.json laeuft weiter (Ticks sind absolut)
    u8 stockIsland = 1;      // im Lager-Panel gezeigte Insel
    f32 camX = 0.f, camY = 0.f;
    int zoomLevel = -1;      // -1 = nicht gesetzt
    f32 timeScale = 1.f;     // Spieltempo (0 = Pause)
};

// ID-Aufloesung fuer den Save: Defs-Listen + Waren-IDs (Index = Good). Tests koennen sie ohne JSON bauen.
struct SaveDefs {
    sim::BuildingDefs buildings;
    sim::ShipDefs ships;
    const sim::PopulationDef* population = nullptr; // Tier-IDs; nullptr = Stufen als Zahl
    std::vector<std::string> goodIds;
};

enum class LoadError : u8 { None, FileNotFound, Parse, BadMagic, Version, UnknownId, Corrupt, Checksum, HashMismatch };
const char* loadErrorName(LoadError e); // ASCII

// Dokument-Ebene (JSON-Struktur, fuer Tests/Debugging).
nlohmann::json worldToJson(const sim::World& w, const SaveDefs& defs, const SaveMeta& meta);
// Baut in eine lokale World und tauscht erst bei Erfolg — bei Fehler bleiben `w`/`meta` unveraendert.
LoadError worldFromJson(const nlohmann::json& j, const SaveDefs& defs, sim::World& w, SaveMeta& meta);

// Datei-Ebene: binaerer Container "ANNOSAVE" + Version + Groesse + FNV-1a-Pruefsumme + CBOR-Payload — kein Klartext,
// Aenderungen an der Datei fallen ueber Checksum (Datei) und HashMismatch (Zustand) auf.
std::vector<u8> encodeSave(const nlohmann::json& doc);
LoadError decodeSave(const std::vector<u8>& bytes, nlohmann::json& out); // BadMagic / Version / Corrupt / Checksum / Parse
bool saveGame(const std::string& path, const sim::World& w, const SaveDefs& defs, const SaveMeta& meta);
LoadError loadGame(const std::string& path, const SaveDefs& defs, sim::World& w, SaveMeta& meta);

// Kurzinfo eines Spielstands fuer die Slot-Liste (liest Header + Payload, aber baut keine World).
struct SaveInfo {
    bool exists = false;
    LoadError error = LoadError::None; // FileNotFound, wenn !exists; sonst Container-/Versionsfehler oder None
    u64 tick = 0;
};
SaveInfo saveInfo(const std::string& path);

} // namespace anno::data
