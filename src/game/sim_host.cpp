#include "game/sim_host.h"

#include "core/log.h"
#include "sim/buildings.h"
#include "sim/economy.h"
#include "sim/mapgen.h"
#include "sim/ship.h"

#include <chrono>

namespace anno {

void SimHost::init(const data::Defs* defs, u8 viewPlayer) {
    defs_ = defs;
    viewPlayer_ = viewPlayer;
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
    sim::step(world_, defs_->simDefs(), cmds, player);
    publish();
}

void SimHost::publish() {
    if (!defs_) return;
    const auto t0 = std::chrono::steady_clock::now();
    sim::publish(world_, defs_->simDefs(), viewPlayer_, scratch_, snap_);
    publishMs_ = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace anno
