#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/deposits.h"
#include "sim/population.h"
#include "sim/scenario.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Save/Load (M8): kompletter sim::World-Zustand als JSON, Version im Header, Selbstpruefung ueber worldHash.
// Kein SDL — Teil von neuland_core, headless testbar. Def-Verweise werden als stabile String-IDs geschrieben
// (BuildingDef::id, GoodDef::id, ShipDef::id, Tier::id); Handles, Free-List und Vektor-Reihenfolgen bleiben 1:1
// erhalten, damit der Hash vor und nach dem Laden identisch ist. Tile::building wird aus den Footprints rekonstruiert.
namespace neuland::data {

// Versionen: 5 = KI-Gedaechtnis (World::ai) und dritte Insel (M14); 6 = Kartenname/-groesse in meta (M18, Inhalt
// unveraendert, belegt die **Migrationsnaht**); 7 = Strassen sind Tile-Bytes statt Gebaeude (M19): eigenes Feld
// world.roads (RLE-Paare owner/run), Strassen fehlen in world.buildings; 8 = Building.builtTick und AiState mit
// profile/sea/demolish (M20: KI-Profil, Expansion zur See, Territorium "wer zuerst da war"); 9 = Handel (M21):
// IslandCity.trade je Stadt, Routen mit 2..8 Stops und Wartebedingung je Stop (route.stops variabel, stop.wait);
// 10 = surface per road tile (Devlog 071): world.roadTypes, RLE like world.roads.
// 11 = stock of a house apart from the buffers of workshops (Devlog 079): building.needStock and needAcc, up to the last slot in use.
// 12 = ore deposits (Devlog 080): world.deposits. Older worlds get theirs on loading, by the rule of the map (SaveDefs::deposits).
// 13 = most residents a party ever had, per tier (Devlog 081): players[].peak. Older worlds count who lives there now.
// 14 = the good "food" is "fish" (Devlog 086).
// 15 = safflower (Devlog 091): every island with the fertility tobacco or sugar cane gets safflower as well.
// 16 = new needs (Devlog 095): the number tells older games apart. Their distilleries wait for coal, their tobacco farms for
//      paper and their citizens for kites; the game says so once after loading (SaveMeta::version). The only change of the data:
//      the sugar cane in a distillery moves to its new input slot.
// 17 = cigars (Devlog 096): the tobacco farm grows raw tobacco again and takes no paper, a cigar maker rolls cigars from both.
//      The carts of standing tobacco farms go, the paper in their input is dropped. Slot 7 of a house was tobacco and is cigars:
//      what lies there stays and counts as cigars. Tobacco in an island stock stays tobacco, a raw material now.
// Saves from kMinReadableVersion on are read through the chain migrate5to6 -> ... -> migrate16to17; their stored worldHash
// counts as not comparable there (SaveMeta::migrated). For version == kSaveVersion the worldHash check stays strict.
constexpr int kSaveVersion = 17;
constexpr int kMinReadableVersion = 5;
constexpr const char* kSaveMagic = "neuland-save";

// Nicht-Sim-Zustand des Spiels, der mitgespeichert wird. Neue Felder werden **angehaengt** (positionale Init in Tests).
struct SaveMeta {
    bool demoActive = false; // Zeitleiste aus assets/scenarios/demo.json laeuft weiter (Ticks sind absolut)
    u8 stockIsland = 1;      // im Lager-Panel gezeigte Insel
    f32 camX = 0.f, camY = 0.f;
    int zoomLevel = -1;      // -1 = nicht gesetzt
    f32 timeScale = 1.f;     // Spieltempo (0 = Pause)
    std::string mapName = "unbekannt"; // M18 (v6): Name der Karte (islands.json "name"); v5-Staende: "unbekannt"
    IVec2 mapSize{};                   // M18 (v6): beim Schreiben immer World::size, beim Lesen aus world.size (auch v5)
    bool migrated = false;             // nur beim Lesen: Stand kam ueber die Migrationskette, worldHash nicht geprueft
    std::string name;                  // M22: freier Anzeigename des Spielstands; leer => Panel zeigt den Dateistamm.
                                       // Angehaengtes, *optionales* Feld — kein Versionssprung, v5..v9 lesen es als ""
    int camRot = 0;                    // Kartendrehung 0..3 (Devlog 034): Blick, kein Sim-Zustand. camX/camY sind View-Welt-
                                       // Pixel und gelten nur zusammen mit ihr. Optional wie `name`; aeltere Staende: 0
    // Szenario samt Zeitleiste, unter dem der Stand lief (Review 2026-09). Die Zeitleiste ist Tick-Zustand: ohne sie
    // liefe ein geladener Stand mit der Zeitleiste der *ladenden* Sitzung weiter. Optional wie `name` — kein
    // Versionssprung, nicht im worldHash; aeltere Staende haben keins (nullopt), dann entscheidet der Aufrufer wie bisher.
    // Neue Staende schreiben es immer, auch leer: "lief ohne Szenario" ist etwas anderes als "weiss nicht".
    std::optional<sim::Scenario> scenario;
    // 3D-Kamera (Devlog 054), optional angehaengt wie `name`: Ziel auf der Bodenebene in Welt-Tiles, Yaw und Neigung
    // im Bogenmass, Abstand in Tiles. Staende davor haben nur die Iso-Kamera oben (camX/camY/zoomLevel/camRot) —
    // die wird beim Laden umgerechnet (gfx::legacyIsoCameraTarget) und von neuen Staenden nicht mehr geschrieben.
    struct Camera3 {
        f32 targetX = 0.f, targetY = 0.f, yaw = 0.f, pitch = 0.f, dist = 0.f;
    };
    std::optional<Camera3> camera3;
    int version = 0; // only when reading: the version the document was written with (Devlog 095), before any migration
};

// ID-Aufloesung fuer den Save: Defs-Listen + Waren-IDs (Index = Good). Tests koennen sie ohne JSON bauen.
struct SaveDefs {
    sim::BuildingDefs buildings;
    sim::ShipDefs ships;
    const sim::PopulationDef* population = nullptr; // Tier-IDs; nullptr = Stufen als Zahl
    std::vector<std::string> goodIds;
    std::vector<sim::DepositRule> deposits; // what worlds from before v12 get, empty = nothing
};

enum class LoadError : u8 { None, FileNotFound, Parse, BadMagic, Version, UnknownId, Corrupt, Checksum, HashMismatch };
const char* loadErrorName(LoadError e); // ASCII

// Dokument-Ebene (JSON-Struktur, fuer Tests/Debugging).
nlohmann::json worldToJson(const sim::World& w, const SaveDefs& defs, const SaveMeta& meta);
// Baut in eine lokale World und tauscht erst bei Erfolg — bei Fehler bleiben `w`/`meta` unveraendert.
LoadError worldFromJson(const nlohmann::json& j, const SaveDefs& defs, sim::World& w, SaveMeta& meta);

// Datei-Ebene: binaerer Container "NEULANDS" + Version + Groesse + FNV-1a-Pruefsumme + CBOR-Payload — kein Klartext,
// Aenderungen an der Datei fallen ueber Checksum (Datei) und HashMismatch (Zustand) auf.
std::vector<u8> encodeSave(const nlohmann::json& doc);
// BadMagic / Version (ausserhalb [kMinReadableVersion, kSaveVersion]) / Corrupt / Checksum / Parse. `versionOut`
// (optional) erhaelt die Container-Version — loadGame/saveInfo pruefen sie gegen die Dokument-Version.
LoadError decodeSave(const std::vector<u8>& bytes, nlohmann::json& out, int* versionOut = nullptr);
bool saveGame(const std::string& path, const sim::World& w, const SaveDefs& defs, const SaveMeta& meta);
LoadError loadGame(const std::string& path, const SaveDefs& defs, sim::World& w, SaveMeta& meta);

// Kurzinfo eines Spielstands fuer die Slot-Liste (liest Header + Payload, aber baut keine World).
struct SaveInfo {
    bool exists = false;
    LoadError error = LoadError::None; // FileNotFound, wenn !exists; sonst Container-/Versionsfehler oder None
    u64 tick = 0;
    int version = 0;                   // M18: Dokument-Version (< kSaveVersion => wird beim Laden migriert)
    std::string mapName = "unbekannt"; // M18: Karte des Stands (v5: "unbekannt")
    IVec2 mapSize{};                   // M18: Kartengroesse aus world.size
    std::string name;                  // M22: Anzeigename aus meta.name (leer bei aelteren Staenden)
};
SaveInfo saveInfo(const std::string& path);

// Dateistamm fuer einen frei getippten Anzeigenamen (M22): asciiFold (Umlaute -> ae/oe/ue), alles ausser
// [A-Za-z0-9-_ ] wird '_', Mehrfach-Unterstriche und Rand-Leerzeichen fallen weg, auf 48 Bytes gekappt.
// Leeres oder voellig unbrauchbares Ergebnis -> "spielstand"; die belegten Staemme "quick" und "autosave"
// werden nie geliefert. Enge std::string -> std::filesystem::path deutet MSVC als ANSI, deshalb ASCII.
std::string saveSlug(std::string_view displayName);

} // namespace neuland::data
