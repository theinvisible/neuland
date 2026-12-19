#include "sim/population.h"

#include "sim/roads.h"
#include "sim/stats.h"

#include <algorithm>

namespace neuland::sim {

const PopulationDef kNoPopulation{};
const NavDef kDefaultNav{};

bool needMet(const Building& b, usize slot) { return b.residents == 0 || (slot < kMaxNeeds && b.needStock[slot] > 0); }

i32 residentCap(const PopulationDef& pop, const Building& house, bool extras) {
    if (house.tier >= pop.tiers.size()) return 0;
    i32 cap = 0;
    for (usize k = 0; k < pop.slots(); ++k) {
        const NeedRole r = pop.role(k, house.tier);
        if ((r == NeedRole::Basic || (extras && r == NeedRole::Extra)) && house.needStock[k] > 0) cap += pop.needs[k].residents;
    }
    return cap;
}

i32 walkersFor(const PopulationDef& pop, i32 residents) {
    return 1 + (pop.residentsPerWalker > 0 ? std::max(0, residents) / pop.residentsPerWalker : 0);
}

namespace {
// Building::progress of a house is the timer for moving in or out; this bit says it runs for moving out. A change of direction
// starts it again, so a short gap never lets somebody leave at once, not even right after a long wait for the next one to come.
constexpr u32 kMovingOut = 1u << 31;

// One more walker per residentsPerWalker residents (Devlog 089). A new one goes to the end of World::carts, like the carts of an
// upgrade (applyUpgrade). One too many leaves only when it stands empty at home, so no goods vanish; the last of the house first.
void fitWalkers(World& w, const SimDefs& defs) {
    const PopulationDef& pop = defs.pop();
    const BuildingDefs bd = defs.buildings;
    thread_local std::vector<u16> have;
    thread_local std::vector<i32> spare; // per house: index in w.carts of the last idle, empty walker
    have.assign(w.buildings.size(), 0);
    spare.assign(w.buildings.size(), -1);
    for (usize ci = 0; ci < w.carts.size(); ++ci) {
        const Cart& c = w.carts[ci];
        if (c.home >= w.buildings.size()) continue;
        ++have[c.home];
        if (c.state == CartState::Idle && c.amount == 0 && c.reserved == 0) spare[c.home] = static_cast<i32>(ci);
    }
    thread_local std::vector<u8> drop;
    drop.assign(w.carts.size(), 0);
    bool dropAny = false;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].residence) continue;
        const i32 want = std::max(walkersFor(pop, b.residents), bd[b.def].carts);
        for (i32 k = have[i]; k < want; ++k) {
            Cart c;
            c.home = static_cast<BuildingHandle>(i);
            w.carts.push_back(std::move(c));
        }
        if (have[i] > want && spare[i] >= 0) {
            drop[static_cast<usize>(spare[i])] = 1;
            dropAny = true;
        }
    }
    if (!dropAny) return;
    usize ci = 0;
    std::erase_if(w.carts, [&](const Cart&) { const bool gone = ci < drop.size() && drop[ci]; ++ci; return gone; });
}
} // namespace

void updatePopulation(World& w, const SimDefs& defs, ProduceScratch& s) {
    const PopulationDef& pop = defs.pop();
    if (!pop.active()) return;
    const BuildingDefs bd = defs.buildings;
    if (s.roads.reach.size() != w.tiles.size()) roadReach(w, bd, s.roads);

    std::array<std::array<i32, kMaxTiers>, kMaxPlayers> living{}; // residents by party and tier

    for (usize i = 1; i < w.buildings.size(); ++i) {
        Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].residence || b.island == 0) continue;
        if (b.tier >= pop.tiers.size()) b.tier = static_cast<u8>(pop.tiers.size() - 1);
        const PopulationDef::Tier& t = pop.tiers[b.tier];
        const usize n = pop.slots();

        // Connected like a workshop: an active hub in range and a road there (the resident has to walk to the market), through
        // the hub list of the tick (M18.4) instead of inHubReach over all buildings — same result (test)
        const IVec2 fp = footprintOf(defs.buildings, b);
        const bool connected = hubConnected(s, b.island, b.owner, b.origin, fp);
        const bool road = connected && hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, fp);

        // Consumption from the stock of the house (only when connected: without a market there is nothing to consume), only of
        // what this tier wants
        if (road) {
            for (usize k = 0; k < n; ++k) {
                if (pop.role(k, b.tier) == NeedRole::None) continue;
                b.needAcc[k] += static_cast<u32>(b.residents) * static_cast<u32>(std::max(0, pop.needs[k].rateM));
                if (b.needAcc[k] >= kNeedScale) {
                    if (b.needStock[k] > 0) {
                        --b.needStock[k];
                        b.needAcc[k] -= kNeedScale;
                    } else {
                        b.needAcc[k] = kNeedScale; // capped: no debts, one unit is used as soon as goods arrive
                    }
                }
            }
        }
        bool basicAll = road, advanceOk = false, hasAdvance = false;
        for (usize k = 0; k < n; ++k) {
            const NeedRole r = pop.role(k, b.tier);
            if (r == NeedRole::Basic && b.needStock[k] == 0) basicAll = false;
            if (r == NeedRole::Advance) {
                advanceOk = hasAdvance ? advanceOk && b.needStock[k] > 0 : b.needStock[k] > 0;
                hasAdvance = true;
            }
        }
        const i32 capBase = road ? residentCap(pop, b, false) : 0;
        const i32 cap = road ? residentCap(pop, b, true) : 0;
        const i32 tax = w.taxRateOf(b.island, b.owner, b.tier); // tax rate of the own city

        // Moving in and out, towards the limit the goods in stock make (Devlog 089); a tax above stayMaxTax drives everybody out,
        // one above growthMaxTax lets nobody in. The timer lives in Building::progress (houses produce nothing).
        const i32 target = tax > pop.stayMaxTax ? 0 : cap;
        const bool wasOut = (b.progress & kMovingOut) != 0;
        u32 timer = b.progress & ~kMovingOut;
        if (b.residents > target) {
            if (!wasOut) timer = 0;
            if (++timer >= static_cast<u32>(std::max(1, pop.moveOutTicks))) {
                --b.residents;
                timer = 0;
            }
            b.progress = timer | kMovingOut;
        } else if (b.residents < target && tax <= pop.growthMaxTax) {
            if (wasOut) timer = 0;
            if (++timer >= static_cast<u32>(std::max(1, pop.moveInTicks))) {
                ++b.residents;
                timer = 0;
            }
            b.progress = timer;
        } else {
            b.progress = 0;
        }

        // Advance: a full house with every basic good and the advance good in stock, moderate tax
        if (basicAll && hasAdvance && advanceOk && b.residents >= t.maxResidents && tax <= pop.growthMaxTax && b.tier + 1u < pop.tiers.size()) {
            if (++b.advance >= static_cast<u32>(std::max(1, pop.advanceTicks))) {
                ++b.tier;
                b.advance = 0;
            }
        } else {
            b.advance = 0;
        }
        // Decline (E1 of the plan): the limit without extras stays below the most the tier before can hold
        const i32 below = b.tier > 0 ? pop.tiers[b.tier - 1u].maxResidents : 0;
        if (b.tier > 0 && capBase < below) b.unmet = static_cast<u16>(std::min<u32>(b.unmet + 1u, 0xFFFFu));
        else b.unmet = 0;
        if (b.tier > 0 && b.unmet >= static_cast<u16>(std::clamp(pop.declineTicks, 1, 0xFFFF))) {
            --b.tier;
            if (validPlayer(b.owner)) ++simStats().declines[b.owner - 1]; // counter only, not hashed
            b.unmet = 0;
            b.advance = 0;
            b.residents = static_cast<u16>(std::min<i32>(b.residents, pop.tiers[b.tier].maxResidents));
        }

        if (validPlayer(b.owner)) living[b.owner - 1][std::min<usize>(b.tier, kMaxTiers - 1)] += b.residents;

        if (!connected) b.status = WorkStatus::NotConnected;
        else if (!road) b.status = WorkStatus::NoRoad;
        else if (!basicAll) b.status = WorkStatus::MissingInput;
        else b.status = WorkStatus::Working;
    }
    fitWalkers(w, defs);

    // What the party has reached for good (Devlog 081): higher tiers count for the lower ones too, as in residentsAtLeast.
    for (usize p = 0; p < kMaxPlayers; ++p) {
        i32 sum = 0;
        for (usize t = kMaxTiers; t-- > 0;) {
            sum += living[p][t];
            w.players[p].peakResidents[t] = std::max(w.players[p].peakResidents[t], sum);
        }
    }
}

void tierStats(const World& w, const SimDefs& defs, std::array<TierStats, kMaxTiers>& out, u8 island, u8 player) {
    out.fill({});
    const BuildingDefs bd = defs.buildings;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].residence || b.tier >= kMaxTiers) continue;
        if (island != 0 && b.island != island) continue;
        if (player != 0 && b.owner != player) continue;
        TierStats& ts = out[b.tier];
        ++ts.houses;
        ts.residents += b.residents;
        if (defs.population) ts.capacity += residentCap(*defs.population, b);
        if (b.status == WorkStatus::Working) ++ts.satisfied;
    }
}

} // namespace neuland::sim
