#include "sim/economy.h"

namespace neuland::sim {

void initEconomy(World& w, const PopulationDef& pop) {
    // Einspieler-Default: hat noch niemand eine Partei gesetzt, ist Partei 1 der Mensch. Mehrspieler-Welten
    // (M14) setzen `kind` vorher selbst; hier wird dann nichts ueberschrieben.
    bool any = false;
    for (const Player& p : w.players) any = any || p.active();
    if (!any) w.player(1).kind = PlayerKind::Human;

    for (Player& p : w.players) {
        p.money = p.economic() ? pop.startMoney : 0;
        p.moneyAcc = 0;
    }
    for (Island& isl : w.islands)
        for (IslandCity& c : isl.cities) c.taxRate.fill(100);
}

void updateEconomy(World& w, const SimDefs& defs) {
    const PopulationDef& pop = defs.pop();
    const BuildingDefs bd = defs.buildings;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !validPlayer(b.owner)) continue;
        Player& p = w.player(b.owner);
        if (!p.economic()) continue; // Neutrale (Eingeborene) zahlen keinen Unterhalt und ziehen keine Steuern
        const BuildingDef& d = bd[b.def];
        p.moneyAcc -= static_cast<i64>(upkeepAt(d, b.level)) * 100; // Ausbaustufe (Devlog 065)
        if (d.residence && b.tier < pop.tiers.size() && b.island != 0)
            p.moneyAcc += static_cast<i64>(b.residents) * pop.tiers[b.tier].taxH * w.taxRateOf(b.island, b.owner, b.tier);
    }
    for (Player& p : w.players) {
        const i64 whole = p.moneyAcc / kMoneyScale; // rundet gegen null, Rest bleibt im Akkumulator
        p.money += whole;
        p.moneyAcc -= whole * kMoneyScale;
    }
}

i64 taxPerMinuteH(const World& w, const SimDefs& defs, u8 player, u8 island) {
    const PopulationDef& pop = defs.pop();
    const BuildingDefs bd = defs.buildings;
    i64 sum = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].residence || b.tier >= pop.tiers.size() || b.island == 0) continue;
        if (player != 0 && b.owner != player) continue;
        if (island != 0 && b.island != island) continue;
        sum += static_cast<i64>(b.residents) * pop.tiers[b.tier].taxH * w.taxRateOf(b.island, b.owner, b.tier);
    }
    return sum / 100;
}

i64 upkeepPerMinuteH(const World& w, BuildingDefs defs, u8 player) {
    i64 sum = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size()) continue;
        if (player != 0 && b.owner != player) continue;
        sum += upkeepAt(defs[b.def], b.level);
    }
    return sum;
}

} // namespace neuland::sim
