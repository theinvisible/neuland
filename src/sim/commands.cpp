#include "sim/commands.h"

#include "sim/ai.h"

#include "core/log.h"
#include "sim/economy.h"
#include "sim/logistics.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/roads.h"
#include "sim/route.h"
#include "sim/trade.h"
#include "sim/ship.h"

#include <algorithm>

namespace neuland::sim {

namespace {

struct Applier {
    World& w;
    const SimDefs& sd;
    BuildingDefs defs;
    NavScratch& nav;
    u8 player; // Absender, 1-basiert — jede Pruefung laeuft gegen ihn

    // Eigenes Schiff zur Nummer (Nr. + 1), sonst nullptr. Fremde Schiffe sind fuer jeden Command tabu.
    Ship* ownShip(u16 no, const char* what) const {
        if (no == 0 || no > w.ships.size()) return nullptr;
        Ship& s = w.ships[no - 1];
        if (s.owner != player) {
            log::debug("cmd {} Schiff {}: gehoert Partei {}, nicht {}", what, no, s.owner, player);
            return nullptr;
        }
        return &s;
    }

    void operator()(const PlaceBuilding& c) const {
        u8 island = 0;
        const PlaceError err = canPlace(w, defs, c.def, c.origin, player, false, &island, c.rot);
        if (err != PlaceError::None) {
            log::debug("cmd PlaceBuilding {} @ {}/{} abgelehnt: {}", c.def, c.origin.x, c.origin.y, placeErrorName(err));
            return;
        }
        placeAny(w, defs, c.def, c.origin, island, player, c.rot); // Strasse -> Tile-Byte, sonst Building (M19)
        payCost(w, defs[c.def], island, player, c.origin); // Bruecke kostet bridgeCost (Devlog 029)
    }

    void operator()(const SetTax& c) const {
        if (c.tier >= kMaxTiers || c.island == 0 || c.island > w.islands.size()) return;
        // Jede Partei stellt nur ihre eigene Stadt ein.
        w.city(c.island, player).taxRate[c.tier] = static_cast<u8>(std::min<int>(c.percent, 200));
    }

    void operator()(const Demolish& c) const {
        if (!w.inBounds(c.tile.x, c.tile.y)) return;
        const BuildingHandle h = w.at(c.tile.x, c.tile.y).building;
        if (h == 0) {
            // Strasse (M19): kein Gebaeude, ein Byte im Tile — dieselbe Eigentumsregel wie beim Gebaeude
            const u8 roadOwner = w.at(c.tile.x, c.tile.y).roadOwner;
            if (roadOwner == 0) return;
            if (roadOwner != player) {
                log::debug("cmd Demolish @ {}/{} abgelehnt: {}", c.tile.x, c.tile.y, placeErrorName(PlaceError::NotOwner));
                return;
            }
            removeRoad(w, c.tile);
            return;
        }
        const Building* b = w.building(h);
        if (!b) return;
        if (b->owner != player) {
            log::debug("cmd Demolish @ {}/{} abgelehnt: {}", c.tile.x, c.tile.y, placeErrorName(PlaceError::NotOwner));
            return;
        }
        if (!demolish(w, defs, h)) log::debug("cmd Demolish @ {}/{} abgelehnt", c.tile.x, c.tile.y);
    }

    void operator()(const PlantForest& c) const {
        const PlaceError err = canPlantForest(w, defs, c.tile, player);
        if (err != PlaceError::None) {
            log::debug("cmd PlantForest @ {}/{} abgelehnt: {}", c.tile.x, c.tile.y, placeErrorName(err));
            return;
        }
        w.at(c.tile.x, c.tile.y).terrain = Terrain::Forest; // Effizienz der Holzfaeller folgt im selben Tick (produce)
    }

    void operator()(const ClearForest& c) const {
        const PlaceError err = canClearForest(w, defs, c.tile, player);
        if (err != PlaceError::None) {
            log::debug("cmd ClearForest @ {}/{} abgelehnt: {}", c.tile.x, c.tile.y, placeErrorName(err));
            return;
        }
        w.at(c.tile.x, c.tile.y).terrain = Terrain::Grass; // Effizienz der Holzfaeller sinkt im selben Tick (produce)
    }

    void operator()(const MoveShip& c) const {
        Ship* s = ownShip(c.ship, "MoveShip");
        if (!s) return;
        s->route.active = false; // manueller Befehl stoppt die Route
        orderMove(w, defs, sd.ships, sd.navDef(), c.ship, c.target, nav);
    }

    void operator()(const Transfer& c) const {
        Ship* sp = ownShip(c.ship, "Transfer");
        if (!sp || c.good < 0 || c.good >= static_cast<i32>(kMaxGoods) || c.amount == 0) return;
        Ship& s = *sp;
        if (s.def >= sd.ships.size()) return;
        const u8 island = dockedIsland(w, defs, s);
        if (island == 0) {
            log::debug("cmd Transfer Schiff {}: nicht an einem eigenen Kontor-Anleger", c.ship);
            return;
        }
        transferAtDock(w, defs, sd.ships[s.def], s, island, c.good, c.amount);
    }

    void operator()(const FoundKontor& c) const {
        Ship* s = ownShip(c.ship, "FoundKontor");
        if (!s) return;
        s->route.active = false;
        foundKontor(w, defs, sd.ships, sd.navDef(), c.ship, c.origin, c.rot);
    }

    void operator()(const SetRoute& c) const {
        if (!ownShip(c.ship, "SetRoute")) return;
        const char* why = nullptr;
        if (!validateRoute(w, sd, c.ship, c.route, &why)) {
            log::debug("cmd SetRoute Schiff {} abgelehnt: {}", c.ship, why ? why : "?");
            return;
        }
        Ship& s = w.ships[c.ship - 1];
        s.route = c.route;
        s.route.timer = 0;
        s.route.next = 0; // liegt das Schiff schon an einem Stop, dort beginnen (M21: erster Treffer in der Liste)
        const u8 at = dockedIsland(w, defs, s);
        for (usize k = 0; k < s.route.stops.size(); ++k)
            if (at != 0 && s.route.stops[k].island == at) { s.route.next = static_cast<u8>(k); break; }
    }

    void operator()(const SetTrade& c) const {
        if (c.island == 0 || c.island > w.islands.size() || c.good < 0 || c.good >= static_cast<i32>(kMaxGoods) || !validTrade(c.trade)) return;
        IslandCity& city = w.city(c.island, player);
        if (!w.building(city.kontor)) {
            log::debug("cmd SetTrade Insel {} Ware {}: Partei {} hat dort kein Kontor", c.island, c.good, player);
            return;
        }
        city.trade[static_cast<usize>(c.good)] = c.trade;
    }

    void operator()(const BuildShip& c) const {
        if (!w.inBounds(c.origin.x, c.origin.y)) return;
        const BuildingHandle h = w.at(c.origin.x, c.origin.y).building;
        Building* b = h != 0 && h < w.buildings.size() && w.buildings[h].alive ? &w.buildings[h] : nullptr;
        if (!b || b->def >= defs.size() || defs[b->def].production.ship < 0) return;
        if (b->owner != player) {
            log::debug("cmd BuildShip @ {}/{} abgelehnt: {}", c.origin.x, c.origin.y, placeErrorName(PlaceError::NotOwner));
            return;
        }
        const i32 shipDef = defs[b->def].production.ship;
        if (static_cast<usize>(shipDef) >= sd.ships.size() || b->residents >= kMaxShipOrders) return;
        w.player(player).money -= sd.ships[static_cast<usize>(shipDef)].costMoney;
        ++b->residents;
    }

    void operator()(const UpgradeBuilding& c) const {
        if (!w.inBounds(c.tile.x, c.tile.y)) return;
        const BuildingHandle h = w.at(c.tile.x, c.tile.y).building;
        const UpgradeError e = canUpgrade(w, defs, h, player);
        if (e != UpgradeError::None) {
            log::debug("cmd UpgradeBuilding @ {}/{} abgelehnt: {}", c.tile.x, c.tile.y, upgradeErrorName(e));
            return;
        }
        const Building& b = w.buildings[h];
        payCost(w, nextUpgrade(defs[b.def], b.level)->cost, b.island, player);
        applyUpgrade(w, defs, h);
    }

    void operator()(const ClearRoute& c) const {
        Ship* s = ownShip(c.ship, "ClearRoute");
        if (!s) return;
        s->route = TradeRoute{};
    }
};

} // namespace

void lockstepSort(std::vector<PlayerCommand>& cmds) { std::stable_sort(cmds.begin(), cmds.end(), lockstepBefore); }

void applyCommands(World& w, const SimDefs& defs, std::span<const PlayerCommand> cmds) {
    static thread_local NavScratch nav; // nur Arbeitsspeicher
    for (const PlayerCommand& pc : cmds) {
        if (!validPlayer(pc.player)) continue;
        const Applier apply{w, defs, defs.buildings, nav, pc.player};
        std::visit(apply, pc.cmd);
    }
}

void applyCommands(World& w, BuildingDefs defs, std::span<const PlayerCommand> cmds) {
    applyCommands(w, SimDefs{defs, nullptr}, cmds);
}

void applyCommands(World& w, const SimDefs& defs, std::span<const Command> cmds, u8 player) {
    if (!validPlayer(player)) return;
    static thread_local NavScratch nav;
    const Applier apply{w, defs, defs.buildings, nav, player};
    for (const Command& c : cmds) std::visit(apply, c);
}

void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds, u8 player) {
    applyCommands(w, SimDefs{defs, nullptr}, cmds, player);
}

namespace {
// Der Tick hinter allen step()-Varianten — nur die Command-Anwendung unterscheidet sie.
void stepRest(World& w, const SimDefs& defs) {
    static thread_local ProduceScratch scratch; // nur Arbeitsspeicher, kein Sim-Zustand
    static thread_local NavScratch routeNav;
    produce(w, defs.buildings, scratch);
    runCarts(w, defs, scratch);
    updatePopulation(w, defs, scratch);
    updateEconomy(w, defs);
    updateTrade(w, defs); // M21: Dorf-Nachwuchs, Stapellaeufe
    updateShips(w, defs.buildings, defs.ships);
    updateRoutes(w, defs, routeNav);
    ++w.tick;
}
} // namespace

// KI-Phase (M14): die Gegner planen auf dem Zustand vom Ende des Vorticks — genau der Zustand, den auch
// ein Snapshot-Leser sieht. Ihre Commands werden angehaengt und die Liste danach in `(tick, slot, seq)`
// gebracht (THREADING.md R4) — wie im Thread-Pfad (`SimHost::stepWithPlans`). Ohne das Sortieren stimmten
// beide nur, solange der Mensch Slot 1 ist. M16 hebt nur die Erzeugung auf Threads, nicht die Ordnung.
// Ohne KI-Def oder ohne KI-Partei kostet das nichts.
namespace {
std::span<const PlayerCommand> withAi(World& w, const SimDefs& defs, std::span<const PlayerCommand> cmds,
                                     std::vector<PlayerCommand>& merged) {
    if (!defs.ai) return cmds;
    merged.assign(cmds.begin(), cmds.end());
    aiThink(w, defs, merged);
    if (merged.size() > cmds.size()) lockstepSort(merged); // nur, wenn die KI etwas beigetragen hat
    return merged;
}
} // namespace

// Tick-Reihenfolge: KI -> Commands -> Produktion -> Karren/Einwohner (Logistik) -> Bevoelkerung -> Wirtschaft -> Schiffe -> Routen -> tick++
void step(World& w, const SimDefs& defs, std::span<const PlayerCommand> cmds) {
    static thread_local std::vector<PlayerCommand> merged; // nur Arbeitsspeicher (R7)
    applyCommands(w, defs, withAi(w, defs, cmds, merged));
    stepRest(w, defs);
}

void step(World& w, BuildingDefs defs, std::span<const PlayerCommand> cmds) { step(w, SimDefs{defs, nullptr}, cmds); }

void step(World& w, const SimDefs& defs, std::span<const Command> cmds, u8 player) {
    if (defs.ai) { // KI im Spiel: ueber die Huellen-Variante, damit die Absender stimmen
        static thread_local std::vector<PlayerCommand> tagged;
        tagged.clear();
        u32 seq = 0;
        for (const Command& c : cmds) tagged.push_back(PlayerCommand{player, c, seq++});
        step(w, defs, std::span<const PlayerCommand>{tagged});
        return;
    }
    applyCommands(w, defs, cmds, player);
    stepRest(w, defs);
}

void step(World& w, BuildingDefs defs, std::span<const Command> cmds, u8 player) { step(w, SimDefs{defs, nullptr}, cmds, player); }

} // namespace neuland::sim
