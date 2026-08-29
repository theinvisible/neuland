#include "sim/economy.h"

namespace anno::sim {

void initEconomy(World& w, const PopulationDef& pop) {
    w.money = pop.startMoney;
    w.moneyAcc = 0;
    for (Island& isl : w.islands) isl.taxRate.fill(100);
}

void updateEconomy(World& w, const SimDefs& defs) {
    const PopulationDef& pop = defs.pop();
    const BuildingDefs bd = defs.buildings;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const BuildingDef& d = bd[b.def];
        w.moneyAcc -= static_cast<i64>(d.upkeepH) * 100;
        if (d.residence && b.tier < pop.tiers.size() && b.island != 0)
            w.moneyAcc += static_cast<i64>(b.residents) * pop.tiers[b.tier].taxH * w.taxRateOf(b.island, b.tier);
    }
    const i64 whole = w.moneyAcc / kMoneyScale; // rundet gegen null, Rest bleibt im Akkumulator
    w.money += whole;
    w.moneyAcc -= whole * kMoneyScale;
}

i64 taxPerMinuteH(const World& w, const SimDefs& defs, u8 island) {
    const PopulationDef& pop = defs.pop();
    const BuildingDefs bd = defs.buildings;
    i64 sum = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].residence || b.tier >= pop.tiers.size() || b.island == 0) continue;
        if (island != 0 && b.island != island) continue;
        sum += static_cast<i64>(b.residents) * pop.tiers[b.tier].taxH * w.taxRateOf(b.island, b.tier);
    }
    return sum / 100;
}

i64 upkeepPerMinuteH(const World& w, BuildingDefs defs) {
    i64 sum = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.def < defs.size()) sum += defs[b.def].upkeepH;
    }
    return sum;
}

} // namespace anno::sim
