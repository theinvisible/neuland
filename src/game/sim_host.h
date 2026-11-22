#pragma once
#include "data/defs.h"
#include "data/save.h"
#include "sim/commands.h"
#include "sim/ai.h"
#include "sim/match.h"
#include "sim/roads.h"
#include "sim/scenario.h"
#include "sim/snapshot.h"
#include "sim/world.h"

#include <span>
#include <string>
#include <vector>

namespace neuland {

// Was ein Tick dem Spiel meldet. Ton und Dateisystem gehoeren nicht in den Sim-Tick (THREADING.md §10) —
// seit M15 laeuft er auf einem eigenen Thread, wo beides verboten ist. Der Tick stellt deshalb nur fest,
// *dass* etwas passiert ist; ausgefuehrt wird es im Main-Thread.
struct TickEvent {
    enum class Kind : u8 { LevelUp, Autosave };
    Kind kind = Kind::LevelUp;
    u64 tick = 0;
};

// Einziger Besitzer der lebenden `sim::World` (M13). Nach aussen gibt es nur `sim::Snapshot` —
// dass kein Leser die lebende Welt anfasst, ist damit eine **Compiler**-Zusage und keine Disziplinfrage
// (THREADING.md R2/R11, dieselbe Begruendung wie beim Anti-Cheat aus M12).
//
// Der Host bleibt bewusst **single-threaded und ohne Threading-Code**: er beantwortet nur, *was* ein Tick
// ist. Wann und auf welchem Thread getickt wird, entscheidet `SimRunner` (game/sim_runner.h). Deshalb
// besitzt der Host seit M15 auch keinen Snapshot-Puffer mehr — jede mutierende Methode veroeffentlicht in
// einen Puffer, den der Aufrufer stellt. Der Ring aus mehreren Puffern lebt damit vollstaendig im Runner.
class SimHost {
public:
    // `defs` muss den Host ueberleben (gehoert Game). `viewPlayer` = Partei, deren Kennzahlen der
    // Snapshot traegt (Gold, Steuern, Lager) — der Rest der Welt ist fuer alle gleich.
    // `ai` = Gegner aus ai.json aufsetzen und denken lassen (--no-ai schaltet sie ab).
    void init(const data::Defs* defs, u8 viewPlayer, bool ai, sim::Snapshot& out);

    // Frische Welt: Karte, Wirtschaft, Startkontor + Anleger, Startschiff. Genau der Startzustand — mit der Default-Partie
    // (Mensch Insel 1, Gegner aus ai.json) oder einem Partie-Setup aus dem Hauptmenue (M20, sim/match.h).
    void reset(sim::Snapshot& out);
    void reset(const sim::MatchSetup& setup, sim::Snapshot& out);

    // Spielstand laden. Bei Fehler bleiben Welt und Snapshot unveraendert (worldFromJson tauscht erst
    // bei Erfolg), es wird also auch nicht neu veroeffentlicht.
    data::LoadError load(const std::string& path, data::SaveMeta& meta, sim::Snapshot& out);

    // Weltzustand uebernehmen — fuer den Replay-Pruefer (SimRunner::verifyReplay), der einen zweiten Host
    // auf den Ursprung des Journals setzt und von dort nachfaehrt.
    void adoptWorld(const sim::World& w, sim::Snapshot& out);

    // Speichern liest den **Snapshot**, nicht die Welt: das Schreiben laeuft im Main-Thread nebenlaeufig
    // zum Sim-Thread, und der Snapshot ist der Zustand an einer Tick-Grenze.
    bool save(const std::string& path, const data::SaveMeta& meta, const sim::Snapshot& snap) const;

    // Szenario (--demo, F1-Panel, Tests): die Startsiedlung wird sofort eingereiht, die Zeitleiste laeuft
    // ab jetzt **im Tick** mit. Beides muss sim-seitig passieren, sonst haengt die Zuordnung Command->Tick
    // am Main-Thread und `neuland --demo --skip N` verliert seine Bitgleichheit mit `sim_headless`.
    // Veroeffentlicht wie jede mutierende Methode: Snapshot::scenarioActive muss den neuen Stand tragen, sonst
    // schriebe ein Spielstand direkt danach noch den alten.
    void setScenario(const sim::Scenario& sc, bool active, bool queueSettlement, sim::Snapshot& out);
    void clearScenario();
    const sim::Scenario& scenario() const { return scenario_; }
    bool scenarioActive() const { return scenarioActive_; }

    // Ein Sim-Tick. Reihenfolge wie vor M15: eingereihte Szenario-Commands, dann `cmds` (Absender
    // `player`, M12-Huelle in sim::step), dann die Zeitleiste dieses Ticks. Die KI denkt dabei **im Tick**
    // — der Weg von sim_headless, den Tests und `--sync-ai`.
    void step(std::span<const sim::Command> cmds, u8 player, sim::Snapshot& out);

    // Derselbe Tick, aber die KI hat schon gedacht (M16): `plans` kommt von den KI-Threads, die auf dem
    // Snapshot des Vorticks gerechnet haben — also auf genau der Welt, die `aiThink` hier am Tickanfang
    // laese. Gleiche Eingabe, gleicher Anwendungspunkt, nur ein anderer Rechenzeitpunkt.
    void stepWithPlans(std::span<const sim::Command> cmds, u8 player, std::span<const sim::AiPlan> plans,
                       sim::Snapshot& out);

    // Autosave-Intervall in Ticks (0 = aus). Die Schwelle wird sim-seitig geprueft, weil der Main-Thread
    // nicht mehr jeden Tick sieht und `tick % n == 0` sonst ueberspringbar waere.
    void setAutosaveTicks(u64 t) { autosaveTicks_ = t; }
    // Aus beim Vorspulen: die Ereignisse gehoeren zu Zwischenzustaenden, die es nie zu sehen gab.
    void setEventsEnabled(bool on) { eventsOn_ = on; }
    std::vector<TickEvent>& events() { return events_; }

    // Reine Messung fuers F1-Panel — nichts entscheidet danach (THREADING.md R5).
    f64 lastPublishMs() const { return publishMs_; }
    f64 lastStepMs() const { return stepMs_; }
    u8 viewPlayer() const { return viewPlayer_; }
    bool aiEnabled() const { return aiEnabled_; }
    sim::SimDefs simDefs() const; // mit oder ohne KI, je nach aiEnabled_

private:
    void stepImpl(std::span<const sim::Command> cmds, u8 player, const std::span<const sim::AiPlan>* plans,
                  sim::Snapshot& out);
    void publish(sim::Snapshot& out);
    // Nach jedem Weltwechsel: das Vortick-Bild der Bevoelkerungsstufen neu eichen, sonst haelt der
    // Aufstiegsvergleich den Unterschied zur alten Welt faelschlich fuer einen Aufstieg.
    void rebaseTiers(const sim::Snapshot& out);

    const data::Defs* defs_ = nullptr;
    sim::World world_;         // die lebende Welt — privat, niemand sonst sieht sie
    sim::RoadScratch scratch_; // Arbeitsspeicher fuer publish(); gehoert dem Host (THREADING.md R7)
    std::vector<sim::Command> work_;          // Commands dieses Ticks (Szenario + Spieler + Zeitleiste)
    std::vector<sim::PlayerCommand> merged_;  // dieselben plus die KI-Plaene, in Lockstep-Ordnung
    std::vector<sim::Command> queued_; // Startsiedlung, wartet auf den naechsten Tick
    sim::Scenario scenario_;
    bool scenarioActive_ = false;
    std::array<u32, sim::kMaxTiers> tierSeen_{}; // Haeuser je Stufe im Vortick (Aufstiegs-Erkennung)
    std::vector<TickEvent> events_;
    u64 autosaveTicks_ = 0;
    bool eventsOn_ = true;
    u8 viewPlayer_ = 1;
    bool aiEnabled_ = true;
    f64 publishMs_ = 0.0;
    f64 stepMs_ = 0.0;
};

} // namespace neuland
