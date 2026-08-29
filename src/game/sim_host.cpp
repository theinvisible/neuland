#include "game/sim_host.h"

#include "core/log.h"
#include "sim/ai.h"
#include "sim/buildings.h"
#include "sim/economy.h"
#include "sim/mapgen.h"
#include "sim/ship.h"

#include <chrono>

namespace anno {

sim::SimDefs SimHost::simDefs() const {
    if (!defs_) return {};
    return aiEnabled_ ? defs_->simDefs() : defs_->simDefsNoAi();
}

void SimHost::init(const data::Defs* defs, u8 viewPlayer, bool ai) {
    defs_ = defs;
    viewPlayer_ = viewPlayer;
    aiEnabled_ = ai;
    publish();
}

void SimHost::reset() {
    if (!defs_) return;
    sim::generateWorld(world_, defs_->mapgen());
    sim::initEconomy(world_, defs_->population());
    const int kontorDef = defs_->buildingIndex("kontor");
    const int pierDef = defs_->buildingIndex("pier");
    if (kontorDef >= 0 && !world_.islands.empty())
        sim::placeStartKontor(world_, defs_->buildingDefs(), static_cast<u16>(kontorDef),
                              pierDef >= 0 ? static_cast<u16>(pierDef) : u16{0xFFFF}, 1, viewPlayer_);
    if (!defs_->ships().empty() && !world_.islands.empty() &&
        !sim::placeStartShip(world_, defs_->buildingDefs(), defs_->shipDefs(), 0, 1, viewPlayer_))
        log::warn("kein Startschiff (kein Wasser am Kontor?)");
    // Gegner (M14): je Insel aus ai.json eine KI-Partei mit Kontor. Ohne Schiff — M14 spielt an Land.
    if (kontorDef >= 0 && aiEnabled_) {
        const int n = sim::setupOpponents(world_, simDefs(), static_cast<u16>(kontorDef),
                                          pierDef >= 0 ? static_cast<u16>(pierDef) : u16{0xFFFF});
        if (n > 0) log::info("{} Gegner aufgesetzt", n);
    }
    publish();
}

data::LoadError SimHost::load(const std::string& path, data::SaveMeta& meta) {
    if (!defs_) return data::LoadError::FileNotFound;
    const data::LoadError e = data::loadGame(path, defs_->saveDefs(), world_, meta);
    if (e == data::LoadError::None) publish(); // bei Fehler bleibt die alte Welt stehen, der Snapshot auch
    return e;
}

bool SimHost::save(const std::string& path, const data::SaveMeta& meta) const {
    return defs_ && data::saveGame(path, snap_.world, defs_->saveDefs(), meta);
}

void SimHost::step(std::span<const sim::Command> cmds, u8 player) {
    if (!defs_) return;
    sim::step(world_, simDefs(), cmds, player);
    publish();
}

void SimHost::publish() {
    if (!defs_) return;
    const auto t0 = std::chrono::steady_clock::now();
    sim::publish(world_, simDefs(), viewPlayer_, scratch_, snap_);
    publishMs_ = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace anno
