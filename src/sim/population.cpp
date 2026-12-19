#include "sim/population.h"

#include "sim/roads.h"
#include "sim/stats.h"

#include <algorithm>

namespace neuland::sim {

const PopulationDef kNoPopulation{};
const NavDef kDefaultNav{};

bool needMet(const Building& b, usize slot) { return b.residents == 0 || (slot < kMaxNeeds && b.needStock[slot] > 0); }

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
        const usize n = std::min(t.needs.size(), kMaxNeeds);

        // Connected like a workshop: an active hub in range and a road there (the resident has to walk to the market), through
        // the hub list of the tick (M18.4) instead of inHubReach over all buildings — same result (test)
        const IVec2 fp = footprintOf(defs.buildings, b);
        const bool connected = hubConnected(s, b.island, b.owner, b.origin, fp);
        const bool road = connected && hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, fp);

        // Consumption from the stock of the house (only when connected: without a market there is nothing to consume)
        if (road) {
            for (usize k = 0; k < n; ++k) {
                b.needAcc[k] += static_cast<u32>(b.residents) * static_cast<u32>(std::max(0, t.needs[k].rateM));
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
        bool baseMet = road, allMet = road;
        for (usize k = 0; k < n; ++k) {
            if (needMet(b, k)) continue;
            allMet = false;
            if (!t.needs[k].forAdvance) baseMet = false;
        }
        const i32 tax = w.taxRateOf(b.island, b.owner, b.tier); // tax rate of the own city

        // Moving in and out (timer in Building::progress — houses produce nothing)
        if (baseMet && tax <= pop.growthMaxTax) {
            b.unmet = 0;
            if (b.residents < t.maxResidents) {
                if (++b.progress >= static_cast<u32>(std::max(1, pop.moveInTicks))) {
                    ++b.residents;
                    b.progress = 0;
                }
            } else {
                b.progress = 0;
            }
        } else if (!baseMet || tax > pop.stayMaxTax) {
            if (++b.progress >= static_cast<u32>(std::max(1, pop.moveOutTicks))) {
                if (b.residents > 0) --b.residents;
                b.progress = 0;
            }
            if (!baseMet) b.unmet = static_cast<u16>(std::min<u32>(b.unmet + 1u, 0xFFFFu));
            else b.unmet = 0;
        } else {
            b.progress = 0; // tax between growthMaxTax and stayMaxTax: nobody comes, nobody leaves
            b.unmet = 0;
        }

        // Advance: full house, all needs met (forAdvance too), moderate tax
        if (allMet && b.residents >= t.maxResidents && tax <= pop.growthMaxTax && b.tier + 1u < pop.tiers.size()) {
            if (++b.advance >= static_cast<u32>(std::max(1, pop.advanceTicks))) {
                ++b.tier;
                b.advance = 0;
            }
        } else {
            b.advance = 0;
        }
        // Decline: a basic need unmet for long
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
        else if (!baseMet) b.status = WorkStatus::MissingInput;
        else b.status = WorkStatus::Working;
    }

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
        if (b.status == WorkStatus::Working) ++ts.satisfied;
    }
}

} // namespace neuland::sim
