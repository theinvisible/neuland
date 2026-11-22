#include "sim/route.h"

#include "core/log.h"
#include "sim/production.h"

#include <algorithm>

namespace neuland::sim {

BuildingHandle islandPier(const World& w, BuildingDefs bdefs, u8 island, u8 player) {
    if (island == 0) return 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.island == island && b.owner == player && b.def < bdefs.size() && bdefs[b.def].pier)
            return static_cast<BuildingHandle>(i);
    }
    return 0;
}

i32 transferAtDock(World& w, BuildingDefs bdefs, const ShipDef& d, Ship& s, u8 island, i32 good, i32 amount) {
    if (amount >= 0) return transferAtDock(w, bdefs, d, s, island, good, amount, {}); // Laden braucht keine Kapazitaet
    static thread_local RoadScratch rs; // Einzelaufruf (Command Transfer): Reichweite hier, nur fuers Entladen
    roadReach(w, bdefs, rs);
    return transferAtDock(w, bdefs, d, s, island, good, amount, rs.hubActive);
}

i32 transferAtDock(World& w, BuildingDefs bdefs, const ShipDef& d, Ship& s, u8 island, i32 good, i32 amount,
                   std::span<const u8> hubActive) {
    if (island == 0 || island > w.islands.size() || good < 0 || good >= static_cast<i32>(kMaxGoods) || amount == 0) return 0;
    if (!validPlayer(s.owner)) return 0;
    // Umgeschlagen wird immer mit dem Lager der Partei, der das Schiff gehoert (M12).
    i32& stock = w.city(island, s.owner).stock[static_cast<usize>(good)];
    if (amount > 0) {
        const i32 n = std::min({amount, stock, holdFree(s, d, good)});
        if (n <= 0) return 0;
        const i32 moved = loadHold(s, d, good, n);
        stock -= moved;
        return moved;
    }
    const i32 room = std::max(0, islandCapacity(w, bdefs, island, s.owner, hubActive) - stock);
    const i32 n = std::min({-amount, holdTotal(s, good), room});
    if (n <= 0) return 0;
    const i32 moved = unloadHold(s, good, n);
    stock += moved;
    return moved;
}

bool validateRoute(const World& w, const SimDefs& d, u16 ship, const TradeRoute& r, const char** why) {
    auto fail = [&](const char* msg) {
        if (why) *why = msg;
        return false;
    };
    if (ship == 0 || ship > w.ships.size()) return fail("kein Schiff");
    const Ship& s = w.ships[ship - 1];
    if (s.def >= d.ships.size()) return fail("Schiffstyp unbekannt");
    const i32 maxHold = holdSlotsUsable(d.ships[s.def]) * d.ships[s.def].slotCapacity;
    if (r.stops.size() < 2 || r.stops.size() > kMaxRouteStops) return fail("2 bis 8 Stops");
    for (usize k = 0; k < r.stops.size(); ++k) {
        const RouteStop& st = r.stops[k];
        if (st.island == 0 || st.island > w.islands.size()) return fail("Stop ohne Insel");
        if (!w.building(w.city(st.island, s.owner).kontor)) return fail("dort kein eigenes Kontor");
        if (!islandPier(w, d.buildings, st.island, s.owner)) return fail("dort kein eigener Anleger");
        for (usize i = 0; i < st.goods.size(); ++i) {
            const GoodAmount& g = st.goods[i];
            if (g.first < 0 || g.first >= static_cast<i32>(kMaxGoods)) return fail("unbekannte Ware");
            if (g.second == 0) return fail("Menge 0");
            if (std::abs(g.second) > maxHold) return fail("Menge groesser als der Laderaum");
            for (usize j = 0; j < i; ++j)
                if (st.goods[j].first == g.first) return fail("Ware doppelt an einem Stop");
        }
        if (st.waitGood >= 0) { // M21: Wartebedingung
            if (st.waitGood >= static_cast<i32>(kMaxGoods)) return fail("unbekannte Warte-Ware");
            if (st.waitAmount <= 0 || st.waitAmount > maxHold) return fail("Wartemenge ungueltig");
        }
    }
    for (usize k = 0; k < r.stops.size(); ++k)
        if (r.stops[k].island == r.stops[(k + 1) % r.stops.size()].island)
            return fail(r.stops.size() == 2 ? "beide Stops auf derselben Insel" : "zwei aufeinanderfolgende Stops auf derselben Insel");
    if (why) *why = "ok";
    return true;
}

void updateRoutes(World& w, const SimDefs& d, NavScratch& nav) {
    // Hub-Reichweite fuer die Lagerkapazitaet beim Entladen: einmal je Aufruf und erst beim ersten Entladen. Hier
    // aendern sich weder Strassen noch Gebaeude (nur Ware und Schiffe), das Ergebnis ist fuer alle Schiffe dasselbe —
    // vorher lief roadReach ueber die ganze Karte bei *jedem* Umschlag (512x512: 262k Tiles).
    static thread_local RoadScratch reach; // nur Arbeitsspeicher (R7)
    bool reachReady = false;
    const auto hubActive = [&]() -> std::span<const u8> {
        if (!reachReady) {
            roadReach(w, d.buildings, reach);
            reachReady = true;
        }
        return reach.hubActive;
    };
    for (usize i = 0; i < w.ships.size(); ++i) {
        Ship& s = w.ships[i];
        TradeRoute& r = s.route;
        if (!r.active || s.def >= d.ships.size()) continue;
        if (s.state == ShipState::Moving) continue;
        if (r.timer > 0) {
            --r.timer;
            continue;
        }
        if (r.stops.size() < 2) { // nur aus kaputten Staenden moeglich
            r.active = false;
            continue;
        }
        if (r.next >= r.stops.size()) r.next = 0;
        const RouteStop& stop = r.stops[r.next];
        const ShipDef& def = d.ships[s.def];
        if (dockedIsland(w, d.buildings, s) == stop.island && stop.island != 0) { // am Zielstop: umschlagen
            for (const GoodAmount& g : stop.goods)
                if (g.second < 0) transferAtDock(w, d.buildings, def, s, stop.island, g.first, g.second, hubActive());
            for (const GoodAmount& g : stop.goods)
                if (g.second > 0) transferAtDock(w, d.buildings, def, s, stop.island, g.first, g.second - holdTotal(s, g.first), {});
            // M21: Wartebedingung — liegen bleiben und nach der Liegezeit erneut umschlagen, bis genug an Bord ist.
            // Entladen wiederholt sich dabei folgenlos (die Ware ist schon von Bord), Laden fuellt nur auf.
            if (stop.waitGood >= 0 && holdTotal(s, stop.waitGood) < stop.waitAmount) {
                r.timer = kRouteDwellTicks;
                continue;
            }
            r.next = static_cast<u8>((r.next + 1) % r.stops.size());
            r.timer = kRouteDwellTicks;
            continue;
        }
        const BuildingHandle pier = islandPier(w, d.buildings, stop.island, s.owner);
        if (!pier) { // Insel verloren (kein Anleger mehr) -> Route stoppen
            log::debug("route Schiff {}: Insel {} ohne Anleger, Route gestoppt", i + 1, stop.island);
            r.active = false;
            continue;
        }
        orderMove(w, d.buildings, d.ships, d.navDef(), static_cast<u16>(i + 1), w.buildings[pier].origin, nav);
        if (s.state != ShipState::Moving) r.timer = kRouteRetryTicks; // kein Weg / steht schon dort ohne Dock -> spaeter erneut
    }
}

} // namespace neuland::sim
