#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/production.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

// Population (M5): houses (BuildingDef::residence) have a tier (Building::tier), residents and a stock per need
// (Building::needStock[k], slot k = PopulationDef::Tier::needs[k], up to kMaxNeeds). The resident is a cart (World::carts,
// home = the house) that fetches goods from the island stock at the active trading post or market house in range
// (sim/logistics.h). Consumption, moving in and out, advance and decline happen here, taxes in sim/economy.h.
// All integers: rates in thousandths per resident and minute, accumulators in kNeedScale.
namespace neuland::sim {

// One unit is used up when needAcc (+= residents * rateM per tick) reaches kNeedScale.
constexpr u32 kNeedScale = 1000 * kTicksPerMinute; // thousandths * ticks per minute = 600000

struct PopulationDef {
    struct Need {
        std::vector<i32> goods; // alternatives (good indices): the first one in stock is fetched (citizens: alcohol or tobacco)
        i32 rateM = 0;          // consumption in thousandths of a unit per resident and minute (steps of 0.001 in population.json)
        bool forAdvance = false; // does not count as a basic need, but for the advance
    };
    struct Tier {
        std::string id, name;
        i32 maxResidents = 8;
        i32 taxH = 100;          // tax in hundredths of gold per resident and minute at 100 %
        std::vector<Need> needs; // keep the order of the slots the same in all tiers (the stock stays when a house advances)
    };
    std::vector<Tier> tiers;     // Index = Building::tier
    i64 startMoney = 0;
    std::vector<GoodAmount> startStock; // starting stock per party (M20): goes into the stock of the starting island with the first trading post
    i32 moveInTicks = 100;       // +1 resident while the basic needs are met and the tax is <= growthMaxTax
    i32 moveOutTicks = 200;      // -1 resident while a basic need is missing or the tax is > stayMaxTax
    i32 advanceTicks = 900;      // all needs met in a full house for this long -> next tier
    i32 declineTicks = 1200;     // a basic need unmet for this long -> one tier back
    i32 houseBuffer = 4;         // stock per need (units): reorder threshold **and** upper limit — below it the resident
                                 // sets off and loads only what still fits (Devlog 040)
    i32 growthMaxTax = 120;      // percent
    i32 stayMaxTax = 160;        // percent
    // Sharing scarce goods (Devlog 043). Both 0 = off, exactly the behaviour before — old sets of defs and the test population
    // stay as they were.
    i32 houseReorder = 0;        // reorder threshold: the resident only sets off when the stock is **below** it.
                                 // 0 = houseBuffer (no hysteresis)
    i32 houseShareStep = 0;      // per island: how far a house may be ahead of the poorest reachable house of the same
                                 // city, in units. It also caps the load per trip and so limits the throughput — 1 would
                                 // literally be "nobody gets a second one before everybody has the first", but it
                                 // chokes distant houses (Devlog 043).
    i32 reorderPoint() const { return houseReorder > 0 ? std::min(houseReorder, houseBuffer) : houseBuffer; }
    bool active() const { return !tiers.empty(); }
};

// Everything the sim needs per tick. `population == nullptr` = no population (houses do nothing, old tests).
struct AiDef; // sim/ai.h — needed as a pointer only

struct TradeDef;
struct SimDefs {
    BuildingDefs buildings;
    const PopulationDef* population = nullptr;
    ShipDefs ships;                       // empty = no ships (old tests)
    const NavDef* nav = nullptr;          // nullptr = default NavDef
    const AiDef* ai = nullptr;            // nullptr = no AI (M14)
    const TradeDef* trade = nullptr;      // nullptr = no prices, no trade (M21)
    const NavDef& navDef() const;
    const PopulationDef& pop() const;
};
extern const PopulationDef kNoPopulation;
inline const PopulationDef& SimDefs::pop() const { return population ? *population : kNoPopulation; }
extern const NavDef kDefaultNav;
inline const NavDef& SimDefs::navDef() const { return nav ? *nav : kDefaultNav; }

// One step of the population (after runCarts): consumption from the stock of the houses, contentment, moving in and out,
// advance and decline, status (Working / MissingInput / NotConnected / NoRoad). Expects s.roads from produce().
void updatePopulation(World& w, const SimDefs& defs, ProduceScratch& s);

struct TierStats {
    i32 houses = 0, residents = 0, satisfied = 0; // satisfied = houses with their basic needs met
};
// island = 0: all islands, else only the houses of this island / city. player = 0: all parties, else only the houses of this
// party (signature like taxPerMinuteH) — otherwise the top bar would count the residents of others.
void tierStats(const World& w, const SimDefs& defs, std::array<TierStats, kMaxTiers>& out, u8 island = 0, u8 player = 0);

// Is need k of the house met (stock > 0 or no residents)?
bool needMet(const Building& b, usize slot);

} // namespace neuland::sim
