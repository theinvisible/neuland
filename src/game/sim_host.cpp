#include "game/sim_host.h"

#include "core/log.h"
#include "sim/ai.h"
#include "sim/buildings.h"
#include "sim/economy.h"
#include "sim/mapgen.h"
#include "sim/match.h"
#include "sim/ship.h"

#include <chrono>

namespace neuland {
namespace {
f64 msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
} // namespace

sim::SimDefs SimHost::simDefs() const {
    if (!defs_) return {};
    return aiEnabled_ ? defs_->simDefs() : defs_->simDefsNoAi();
}

void SimHost::init(const data::Defs* defs, u8 viewPlayer, bool ai, sim::Snapshot& out) {
    defs_ = defs;
    viewPlayer_ = viewPlayer;
    aiEnabled_ = ai;
    publish(out);
    rebaseTiers(out);
}

void SimHost::reset(sim::Snapshot& out) {
    if (!defs_) return;
    sim::MatchSetup m = sim::defaultMatch(simDefs(), aiEnabled_, defs_->mapgen()); // inkl. Doerfer der Karte (M21)
    m.humanPlayer = viewPlayer_;
    reset(m, out);
}

void SimHost::reset(const sim::MatchSetup& setup, sim::Snapshot& out) {
    if (!defs_) return;
    sim::generateWorld(world_, defs_->mapgen());
    sim::initEconomy(world_, defs_->population());
    // Startsequenz (M20: sim/match.h) — dieselbe wie in sim_headless und den Tests, damit Spiel und Headless
    // bitgleich starten. Ohne KI (aiEnabled_ false) werden die Gegner des Setups nicht aufgesetzt.
    const int kontorDef = defs_->buildingIndex("kontor");
    const int pierDef = defs_->buildingIndex("pier");
    if (kontorDef >= 0 && !world_.islands.empty()) {
        sim::MatchSetup m = setup;
        if (!aiEnabled_) m.opponents.clear();
        const int n = sim::setupMatch(world_, simDefs(), m, static_cast<u16>(kontorDef), pierDef >= 0 ? static_cast<u16>(pierDef) : u16{0xFFFF});
        if (n > 0) log::info("{} Gegner aufgesetzt", n);
    }
    queued_.clear();
    clearScenario();
    publish(out);
    rebaseTiers(out);
}

data::LoadError SimHost::load(const std::string& path, data::SaveMeta& meta, sim::Snapshot& out) {
    if (!defs_) return data::LoadError::FileNotFound;
    const data::LoadError e = data::loadGame(path, defs_->saveDefs(), world_, meta);
    if (e != data::LoadError::None) return e; // bei Fehler bleibt die alte Welt stehen, der Snapshot auch
    queued_.clear();
    publish(out);
    rebaseTiers(out);
    return e;
}

void SimHost::adoptWorld(const sim::World& w, sim::Snapshot& out) {
    if (!defs_) return;
    world_ = w;
    queued_.clear();
    publish(out);
    rebaseTiers(out);
}

bool SimHost::save(const std::string& path, const data::SaveMeta& meta, const sim::Snapshot& snap) const {
    return defs_ && data::saveGame(path, snap.world, defs_->saveDefs(), meta);
}

void SimHost::setScenario(const sim::Scenario& sc, bool active, bool queueSettlement, sim::Snapshot& out) {
    if (!defs_) return;
    scenario_ = sc;
    // Die Startsiedlung wird auf einer Kopie der Welt vorgeprueft und als Command-Liste eingereiht; sie
    // laeuft im naechsten Tick, genau wie vor M15 (Game::queueScenario). Nach einem Spielstand-Laden wird
    // sie **nicht** eingereiht — dort laeuft nur die Zeitleiste weiter.
    if (queueSettlement) queued_ = sim::buildSettlement(world_, defs_->buildingDefs(), scenario_);
    scenarioActive_ = active && !scenario_.timeline.empty() && !world_.ships.empty();
    publish(out);
}

void SimHost::clearScenario() {
    scenario_ = {};
    scenarioActive_ = false;
}

void SimHost::step(std::span<const sim::Command> cmds, u8 player, sim::Snapshot& out) {
    stepImpl(cmds, player, nullptr, out);
}

void SimHost::stepWithPlans(std::span<const sim::Command> cmds, u8 player, std::span<const sim::AiPlan> plans,
                            sim::Snapshot& out) {
    stepImpl(cmds, player, &plans, out);
}

// `plans == nullptr`: die KI denkt im Tick (sim_headless, Tests, --sync-ai). Sonst hat sie schon auf dem
// Snapshot des Vorticks gedacht — auf eigenen Threads, im Runner — und liefert hier nur noch ab. Beide
// Wege muessen bitgleich sein; das ist die Abnahme von M16.
void SimHost::stepImpl(std::span<const sim::Command> cmds, u8 player, const std::span<const sim::AiPlan>* plans,
                       sim::Snapshot& out) {
    if (!defs_) return;
    const auto t0 = std::chrono::steady_clock::now();

    // Reihenfolge exakt wie vor M15 (Game::tick): erst die eingereihte Startsiedlung bzw. die Commands des
    // Spielers, dann die Zeitleiste dieses Ticks. Sie ist Teil der Determinismus-Zusage — `--demo --skip N`
    // muss bitgleich zu `sim_headless` bleiben.
    work_.clear();
    if (!queued_.empty()) {
        work_.insert(work_.end(), queued_.begin(), queued_.end());
        queued_.clear();
    }
    work_.insert(work_.end(), cmds.begin(), cmds.end());
    if (scenarioActive_) sim::timelineCommands(world_, simDefs(), scenario_, world_.tick, 1, work_);

    if (plans) {
        // Der Mensch zuerst (Slot 1), dann die KI-Parteien aufsteigend — dieselbe Ordnung, die `aiThink`
        // im Tick erzeugt. `lockstepSort` ist dabei ein No-op und steht hier als Zusicherung, nicht als
        // Umsortierung: bricht die Reihenfolge je auseinander, greift R4 trotzdem.
        merged_.clear();
        u32 seq = 0;
        for (const sim::Command& c : work_) merged_.push_back(sim::PlayerCommand{player, c, seq++});
        sim::aiApply(world_, *plans, merged_);
        sim::lockstepSort(merged_);
        // Ohne KI-Def im Anwendungspfad: die Gegner haben bereits gedacht, `sim::step` darf sie nicht
        // ein zweites Mal denken lassen.
        sim::step(world_, defs_->simDefsNoAi(), std::span<const sim::PlayerCommand>{merged_});
    } else {
        sim::step(world_, simDefs(), std::span<const sim::Command>{work_}, player);
    }
    publish(out);
    stepMs_ = msSince(t0);

    if (!eventsOn_) {
        rebaseTiers(out); // Vorspulen: kein Ereignis, aber das Vortick-Bild muss mitlaufen
        return;
    }
    // Aufstieg meldbar machen: die Sim kennt keine Ereignisse, also vergleichen wir mit dem Vortick.
    // Gezaehlt werden **Haeuser** je Stufe, nicht Einwohner — Einwohner wachsen auch durch normalen Zuzug,
    // das feuerte den Jingle im Sekundentakt. Ein neu gebautes Haus startet immer auf Stufe 0, mehr Haeuser
    // auf einer hoeheren Stufe heisst also: da ist eines aufgestiegen.
    for (usize t = 1; t < sim::kMaxTiers; ++t)
        if (static_cast<u32>(out.tiers[t].houses) > tierSeen_[t]) {
            events_.push_back({TickEvent::Kind::LevelUp, world_.tick});
            break;
        }
    rebaseTiers(out);
    if (autosaveTicks_ > 0 && world_.tick % autosaveTicks_ == 0)
        events_.push_back({TickEvent::Kind::Autosave, world_.tick});
}

void SimHost::publish(sim::Snapshot& out) {
    if (!defs_) return;
    const auto t0 = std::chrono::steady_clock::now();
    sim::publish(world_, simDefs(), viewPlayer_, scratch_, out);
    out.scenarioActive = scenarioActive_;
    publishMs_ = msSince(t0);
}

void SimHost::rebaseTiers(const sim::Snapshot& out) {
    for (usize t = 0; t < sim::kMaxTiers; ++t) tierSeen_[t] = static_cast<u32>(out.tiers[t].houses);
}

} // namespace neuland
