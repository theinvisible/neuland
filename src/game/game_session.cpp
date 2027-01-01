// Game: Sitzung — Speichern, Laden, Weltwechsel, Karten-/Stand-/Szenario-Listen, Szenario starten.
// Aus game.cpp herausgeloest (Review 2026-09).
#include "game/game.h"

#include "core/i18n.h"
#include "core/log.h"
#include "core/text_format.h"
#include "platform/paths.h"
#include "sim/buildings.h"
#include "sim/layout.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/roads.h"
#include "sim/route.h"
#include "sim/scenario.h"
#include "ui/debug_panel.h"
#include "ui/info_model.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstdio>

namespace neuland {

std::string Game::quickSavePath() const { return paths::save(kQuickSaveFile); }

bool Game::saveTo(const std::string& p, const std::string& displayName) {
    data::SaveMeta m;
    // Zeitleiste: aus demselben Snapshot wie die Welt (die Sim-Regel, inkl. "es gibt ein Schiff"), und das Szenario
    // selbst dazu — so laeuft der Stand beim Laden mit *seiner* Zeitleiste weiter (SaveMeta::scenario).
    m.demoActive = snap().scenarioActive;
    m.scenario = demo_; // Game stellt jede Szenario-Anfrage selbst, demo_ ist also das, was der Host faehrt
    m.stockIsland = stockIsland_;
    // Kamera: Ziel-Tile, Winkel, Abstand (Devlog 054). Die Felder der frueheren Iso-Kamera bleiben leer.
    m.camera3 = data::SaveMeta::Camera3{s3_.cam.target.x, s3_.cam.target.y, s3_.cam.yaw, s3_.cam.pitch, s3_.cam.dist};
    m.timeScale = app_->hidden() ? hiddenSpeed_ : sim_.timeScale(); // hidden tab: the speed the player had chosen
    m.mapName = mapName_; // Kartengroesse schreibt save.cpp aus World::size
    m.name = displayName;  // M22: freier Anzeigename, leer bei quick/autosave
    const std::string name = displayName.empty() ? p.substr(p.find_last_of('/') + 1) : displayName;
    // Geschrieben wird aus dem gehaltenen Snapshot — der Sim-Thread tickt dabei weiter, der Snapshot
    // steht still. Genau dafuer wurde `save` in M13 auf den Snapshot umgestellt.
    const bool ok = sim_.save(p, m, snap());
    if (ok) toast(fmt(tr("Saved: %s (tick %llu)"), name, world().tick));
    else toast(fmt(tr("Could not save: %s"), p), true);
    slotInfoNext_ = 0.0; // Slot-Liste neu lesen
    return ok;
}

// Laden ist seit M15 eine **Anfrage** an den Sim-Thread: es ersetzt die ganze Welt und lief bisher mitten
// im SDL-Event (F9) bzw. mitten in prepare() (Spielstand-Panel) — beides waere mit laufendem Sim-Thread
// ein Datenrennen (THREADING.md §10). Ausgefuehrt wird an einer Tick-Grenze, die Antwort kommt in frame().
bool Game::loadFrom(const std::string& path) {
    // Die Zeitleiste muss die Anfrage begleiten: der Sim-Thread liest keine Dateien, und zwischen dem
    // Laden und dem Scharfschalten der Zeitleiste darf kein Tick liegen.
    if (demo_.timeline.empty()) defs_.loadScenario(paths::asset("scenarios/demo.json"), demo_);
    beforeWorldChange();
    sim_.requestLoad(path, demo_);
    if (!sim_.threaded()) { // vor start() (--load) und im Sync-Modus liegt das Ergebnis sofort vor
        SimRunner::LoadResult r;
        if (sim_.pollLoadResult(r)) {
            applyLoadResult(r);
            return r.error == data::LoadError::None;
        }
    }
    return true; // die Antwort kommt in frame() an
}

// The browser hardly lets a hidden tab run, and may throw it away altogether. So the game stops there and saves, as far as the
// player wants autosaves. Runs in event(); frame() writes the savegame right after.
void Game::onTabHidden(bool hidden) {
    audio_.setPaused(hidden);
    if (hidden) {
        hiddenSpeed_ = sim_.timeScale();
        sim_.setTimeScale(0.f);
        if (inGame_ && settings_.gameplay.autosaveMinutes > 0 && pendingSavePath_.empty()) requestSave(paths::save(kAutosaveFile));
    } else if (hiddenSpeed_ > 0.f) {
        sim_.setTimeScale(hiddenSpeed_);
        hiddenSpeed_ = 0.f;
    }
}

void Game::beforeWorldChange() {
    commands_.clear(); // noch nicht abgeschickte Commands gehoeren zur alten Welt (die schon geposteten raeumt der Runner)
    clearSelection();  // auch selectedShip_
    buildMode_.cancel();
    routeDraftShip_ = 0; // Routenentwurf: sonst erschiene er beim Schiff mit derselben Nummer in der neuen Welt
    routeStop_ = 0;
}

void Game::onWorldReplaced() {
    beforeWorldChange();
    depositsSeen_.clear();
    declineSeen_.clear();
    unlockedSeen_.clear();    // what is already unlocked there is no news
    effects_.clear();         // Bau-Blitze an Tiles der alten Welt
    pendingSavePath_.clear(); // ein Autosave, den die alte Welt angestossen hat
    minimapNext_ = 0.0;       // Basisbild sofort neu, nicht erst in 2 s
    cityIslandAuto_ = 0;      // Flankenerkennung der Kamera-Insel neu beginnen
    levelUpMute_ = realTime_ + kLevelUpCooldown; // keine Aufstiegs-Jingles aus dem Wechsel selbst
    resetChunks3d();                             // Gelaendenetze der alten Welt
}

void Game::applyLoadResult(const SimRunner::LoadResult& r) {
    if (r.error != data::LoadError::None) {
        toast(fmt(tr("Could not load: %s"), trName(data::loadErrorName(r.error))), true);
        return;
    }
    lease_ = sim_.acquire(); // die neue Welt
    // Die geladene Welt hat ihre eigenen Stufen. Das Vortick-Bild eicht der SimHost selbst neu, es gibt
    // also keinen Schein-Aufstieg mehr — der Cooldown in onWorldReplaced deckt nur noch echte Aufstiege.
    onWorldReplaced();
    // Aus dem Hauptmenue geladen (M20): die Partie laeuft ab jetzt
    screen_ = Screen::Game;
    inGame_ = true;
    showSaves_ = false;
    setTimeScale(r.meta.timeScale);
    // Der Host faehrt jetzt die Zeitleiste des Stands (falls er eine hatte) — der Spiegel hier muss folgen, sonst
    // schriebe der naechste Spielstand wieder die Zeitleiste dieser Sitzung.
    if (r.meta.scenario) demo_ = *r.meta.scenario;
    stockIsland_ = (r.meta.stockIsland >= 1 && r.meta.stockIsland <= world().islands.size()) ? r.meta.stockIsland : u8{1};
    if (r.meta.camera3) {
        s3_.cam.target = {r.meta.camera3->targetX, r.meta.camera3->targetY};
        s3_.cam.yaw = r.meta.camera3->yaw;
        s3_.cam.pitch = r.meta.camera3->pitch;
        s3_.cam.dist = r.meta.camera3->dist;
        s3_.cam.clamp(); // ein Stand von Hand oder aus einer anderen Fassung: Winkel und Abstand bleiben im Rahmen
        s3_.turning = false;
    } else if (r.meta.zoomLevel >= 0) {
        // Stand aus der Zeit des Sprite-Renderers: dessen Iso-Kamera auf Ziel-Tile und Vierteldrehung umrechnen.
        // Abstand und Neigung gab es dort nicht — sie bleiben, wie sie gerade stehen.
        s3_.cam.target = gfx::legacyIsoCameraTarget(r.meta.camX, r.meta.camY, r.meta.camRot, world().size);
        s3_.cam.yaw = static_cast<f32>(r.meta.camRot & 3) * (gfx::kPi * 0.5f);
        s3_.turning = false;
    }
    // Karte des Stands (M18): der Name kommt aus dem Spielstand, nicht aus den geladenen Defs — ein v5-Stand bleibt
    // "unbekannt", geraten wird nichts. Passt er nicht zur aktiven Karte, ist das erklaerbar statt ein HashMismatch.
    mapName_ = r.meta.mapName;
    const std::string size = std::to_string(world().size.x) + "x" + std::to_string(world().size.y);
    toast(fmt(tr("Loaded: %s %s, tick %llu"), trName(mapName_), size, world().tick) + (r.meta.migrated ? tr(" (migrated)") : ""));
    // An older game under the new needs (Devlog 095): say once what its buildings and citizens are waiting for now
    if (std::string note = ui::oldSaveNote(defs_, snap(), r.meta.version); !note.empty()) toast(std::move(note), true, 12.f);
    if (r.meta.mapName != defs_.mapgen().name)
        log::info("load: Spielstand von Karte '{}' ({}), aktive Kartendefinition ist '{}'", r.meta.mapName, size, defs_.mapgen().name);
}

// Spielstaende auflisten (M22): <pref>/saves/*.sav ohne die zwei festen. Muster wie scanMaps() unten;
// `saveInfo` dekodiert die ganze CBOR-Payload, deshalb ruft nur das offene Panel hier her (1x/Sekunde).
void Game::scanSaves() {
    for (usize i = 0; i < 2; ++i) fixedInfo_[i] = data::saveInfo(paths::save(kFixedSlots[i].file));
    saves_.clear();
    std::error_code ec;
    const std::filesystem::path dir = paths::save(""); // legt das Verzeichnis bei Bedarf an
    std::vector<std::string> files;
    for (const std::filesystem::directory_entry& e : std::filesystem::directory_iterator(dir, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".sav") continue;
        const std::string file = e.path().filename().string();
        if (file == kQuickSaveFile || file == kAutosaveFile) continue; // stehen oben fest
        files.push_back(file);
    }
    std::sort(files.begin(), files.end());
    for (const std::string& f : files) saves_.push_back({f, data::saveInfo(paths::save(f))});
}

void Game::scanMaps() {
    maps_.clear();
    std::error_code ec;
    const std::filesystem::path dir = paths::asset("defs");
    std::vector<std::string> files;
    for (const std::filesystem::directory_entry& e : std::filesystem::directory_iterator(dir, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".json") continue;
        const std::string stem = e.path().stem().string();
        if (stem.rfind("islands", 0) != 0) continue; // islands.json, islands_512.json, ...
        files.push_back(e.path().string());
    }
    std::sort(files.begin(), files.end()); // stabile Reihenfolge im Menue: islands.json zuerst, dann islands_*.json
    for (const std::string& f : files) {
        data::Defs::MapInfo info;
        if (data::Defs::peekMap(f, info)) maps_.push_back(std::move(info));
    }
    log::info("karten: {} Datei(en) fuer die Kartenwahl", maps_.size());
}

// Partie aus --human-island / --opponent (M20): Preset-IDs werden gegen ai.json aufgeloest, unbekannte -> normal.
sim::MatchSetup Game::matchFromOptions() const {
    sim::MatchSetup m = sim::defaultMatch(defs_.simDefs(), !opts_.noAi, defs_.mapgen());
    if (opts_.humanIsland > 0) m.humanIsland = static_cast<u8>(std::clamp(opts_.humanIsland, 1, 255));
    if (opts_.noVillages) m.villages.clear(); // M21
    if (!opts_.villages.empty()) {
        m.villages.clear();
        for (const auto& [island, id] : opts_.villages) {
            const int vd = defs_.villageIndex(id.empty() ? "village_south" : id);
            if (vd < 0) { log::warn("--village {}: unbekanntes Dorf-Profil '{}'", island, id); continue; }
            m.villages.push_back({static_cast<u8>(std::clamp(island, 1, 255)), static_cast<u16>(vd)});
        }
    }
    if (!opts_.opponents.empty()) {
        m.opponents.clear();
        for (const auto& [island, preset] : opts_.opponents) {
            sim::AiProfile p{};
            if (defs_.hasAi()) {
                const sim::AiDef::Preset* pr = defs_.ai().preset(preset.empty() ? "normal" : preset);
                if (pr) p = pr->profile;
                else log::warn("--opponent {}: unbekanntes Preset '{}', normal", island, preset);
            }
            m.opponents.push_back({static_cast<u8>(std::clamp(island, 1, 255)), p});
        }
    }
    return m;
}

// Das Szenario geht komplett an die Sim: sie reiht die Startsiedlung ein (buildSettlement auf einer
// Weltkopie) und laesst die Zeitleiste **im Tick** mitlaufen. Vor M15 tat das Game::tick — damit haette
// der Main-Thread die Zuordnung Command->Tick bestimmt und `--demo --skip N` waere nicht mehr bitgleich
// zu `sim_headless`.
void Game::queueScenario(const sim::Scenario& sc) {
    demo_ = sc;
    sim_.requestScenario(demo_, true, true);
}

// --demo: Szenario aus assets/scenarios/demo.json (oder --scenario <file>) an die Sim geben (Siedlung laeuft im ersten Tick).
void Game::queueDemoSettlement() {
    sim::Scenario sc;
    if (!defs_.loadScenario(opts_.scenarioFile.empty() ? paths::asset("scenarios/demo.json") : opts_.scenarioFile, sc)) return;
    queueScenario(sc);
    log::info("demo: {} Gebaeude-Posten, {} Zeitleisten-Schritte", demo_.items.size(), demo_.timeline.size());
}

void Game::scanScenarios() {
    scenarioPaths_.clear();
    scenarioNames_.clear();
    std::error_code ec;
    const std::filesystem::path dir = paths::asset("scenarios");
    for (const std::filesystem::directory_entry& e : std::filesystem::directory_iterator(dir, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".json") continue;
        scenarioPaths_.push_back(e.path().string());
    }
    if (ec) {
        log::warn("scenarios: {} nicht lesbar ({})", dir.string(), ec.message());
        return;
    }
    std::sort(scenarioPaths_.begin(), scenarioPaths_.end()); // stabile Reihenfolge im Panel
    for (const std::string& p : scenarioPaths_) scenarioNames_.push_back(std::filesystem::path(p).stem().string());
    log::info("scenarios: {} Datei(en) fuer das Debug-Panel", scenarioPaths_.size());
}

// Debug-Panel (F1): Welt verwerfen, Szenario neu aufbauen, vorspulen. Dieselbe Kette wie `--demo --skip`,
// nur zur Laufzeit — fuer manuelle Tests, die sonst jedes Mal von Hand aufgebaut werden muessten.
bool Game::startScenario(const std::string& file, int skipTicks) {
    sim::Scenario sc;
    if (!defs_.loadScenario(file, sc)) { // zuerst laden: schlaegt es fehl, bleibt die laufende Welt unberuehrt
        toast(tr("Could not load the scenario"), true);
        return false;
    }

    beforeWorldChange(); // alles verwerfen, was zur alten Welt gehoerte (wie loadFrom)
    stockIsland_ = cityIsland_ = 1;

    // Drei Anfragen in Reihenfolge; ausgefuehrt werden sie an einer Tick-Grenze auf dem Sim-Thread. Das
    // Lease muss vorher fallen, sonst fehlt dem Runner ein freier Puffer fuer die neue Welt.
    //
    // Waehrend des Vorspulens wird angehalten und danach das Tempo wiederhergestellt: sonst tickt die
    // Sim-Uhr weiter, waehrend der Main-Thread noch wartet, und der Stand waere **nicht** exakt bei
    // `skipTicks`. Der geloggte worldHash soll mit `sim_headless --minutes N` vergleichbar bleiben.
    const f32 restoreSpeed = sim_.timeScale();
    sim_.setTimeScale(0.f);
    lease_.release();
    sim_.requestReset();
    queueScenario(sc);
    sim_.runTicks(static_cast<u64>(std::max(0, skipTicks))); // deterministisch, inkl. Zeitleiste
    sim_.waitIdle();
    lease_ = sim_.acquire();

    // Aufraeumen nach dem Vorspulen: Bau-Blitze und ein evtl. angestossener Autosave gehoeren zu
    // Zwischenzustaenden, die es nie zu sehen gab. realTime_ stand waehrend des Vorspulens — der Jingle-Cooldown
    // aus onWorldReplaced verhindert das Aufstiegs-Gewitter.
    onWorldReplaced();
    stockIsland_ = cityIsland_ = homeIsland();
    if (const sim::Building* k = world().building(world().city(homeIsland(), localPlayer_).kontor))
        centerOnTile({static_cast<f32>(k->origin.x) + 1.5f, static_cast<f32>(k->origin.y) + 1.5f});

    const std::string name = std::filesystem::path(file).stem().string();
    log::info("szenario '{}' geladen, {} Ticks vorgespult, {} Gebaeude, worldHash {:016x}", name, skipTicks,
              world().buildings.size() - 1, sim::worldHash(world()));
    toast(fmt(tr("Scenario '%s' loaded (%d game minutes)"), name, skipTicks / static_cast<int>(sim::kTicksPerMinute)));
    sim_.setTimeScale(restoreSpeed); // erst jetzt weiterlaufen lassen — der Stand oben ist exakt bei skipTicks
    return true;
}

} // namespace neuland
