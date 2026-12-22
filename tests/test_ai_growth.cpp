// What kept the AI from growing, and how it makes its own tools (Devlog 085). Helpers: test_common.h.
#include "test_common.h"

#include "sim/deposits.h"

namespace {
int standing(const sim::World& w, u16 def, u8 owner = 2) {
    int n = 0;
    for (const sim::Building& b : w.buildings) n += b.alive && b.owner == owner && b.def == def;
    return n;
}
bool overlap(IRect a, IRect b) { return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom(); }
// A trading post of the AI at {20,8} with a closed ring of its own fields around it: plenty of land, no way out.
sim::World makeWalledWorld(const std::vector<sim::BuildingDef>& defs, const sim::PopulationDef& pop) {
    sim::World w = makeFlatWorld(90, 20);
    sim::initEconomy(w, pop);
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(2).money = 100000;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {20, 8}, 1, 2) != 0);
    w.city(1, 2).stock[gWood] = 100;
    for (i32 y = 6; y <= 12; ++y)
        for (i32 x = 18; x <= 24; ++x)
            if (x == 18 || x == 24 || y == 6 || y == 12) REQUIRE(sim::placeBuilding(w, defs, kField, {x, y}, 1, 2) != 0);
    return w;
}
} // namespace

TEST_CASE("layout: a road network walled in by own fields gets out across one of them, and only if asked to (Devlog 085)") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    const sim::World w = makeWalledWorld(defs, pop);
    sim::LayoutScratch ls;
    IVec2 origin{};
    std::vector<IVec2> route;
    const IRect east{26, 4, 5, 12};
    CHECK_FALSE(sim::findBuildSpot(w, defs, kHouse, 1, 2, east, 0, 0, true, kRoad, ls, origin, route));
    CHECK(ls.hitField); // and that is why
    REQUIRE(sim::findBuildSpot(w, defs, kHouse, 1, 2, east, 0, 0, true, kRoad, ls, origin, route, false, true));
    int fields = 0;
    for (const IVec2 t : route) fields += sim::ownFieldAt(w, defs, t, 2);
    CHECK(fields >= 1);
    // Somebody else's fields are no way out
    sim::World foreign = w;
    for (sim::Building& b : foreign.buildings)
        if (b.alive && b.def == kField) b.owner = 1;
    ls.hitField = false;
    CHECK_FALSE(sim::findBuildSpot(foreign, defs, kHouse, 1, 2, east, 0, 0, true, kRoad, ls, origin, route, false, true));
    CHECK_FALSE(ls.hitField);
}

TEST_CASE("ai: walled in by its own fields it tears one down for the road instead of standing still (Devlog 085)") {
    const auto defs = makeFieldDefs();
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi();
    ai.rules = {{kHouse, 1, 0, 1}};
    for (sim::AiEconomyDef& e : ai.economy) e.maxCommands = 20;
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    sim::World w = makeWalledWorld(defs, pop);
    const int before = standing(w, kField);
    run(w, sd, 100);
    REQUIRE(standing(w, kHouse) == 1);
    CHECK(standing(w, kField) == before - 1);
    for (const sim::Building& b : w.buildings)
        if (b.alive && b.def == kHouse) CHECK(b.status != sim::WorkStatus::NoRoad);
}

TEST_CASE("ai: rules that can never be met do not starve the ones behind them (Devlog 085)") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    defs[kMill].terrainMask = sim::terrainBit(sim::Terrain::Mountain); // there is none
    defs[kBakery].terrainMask = sim::terrainBit(sim::Terrain::Mountain);
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi();
    ai.rules = {{kMill, 1, 0, 1}, {kBakery, 1, 0, 1}, {kHouse, 1, 1, 6}};
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    sim::World w = makeAiWorld(defs, pop);
    w.player(2).money = 100000;
    run(w, sd, 600);
    CHECK(standing(w, kHouse) >= 3); // it was none at all: mill and bakery took turns as the goal, and neither gave up
}

TEST_CASE("ai: a woodcutter needs trees or room to plant them, a beach is no place for one (Devlog 085)") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    defs[kWoodcutter].resource.tiles = 20;
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi(); // neither resourceCheck nor several samples, like the easy AI
    ai.rules = {{kWoodcutter, 1, 0, 1}};
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    for (const bool meadow : {true, false}) {
        sim::World w = makeAiWorld(defs, pop);
        w.player(2).money = 100000;
        for (sim::Tile& t : w.tiles) t.terrain = sim::Terrain::Beach;
        if (meadow)
            for (i32 y = 4; y < 12; ++y)
                for (i32 x = 12; x < 20; ++x) w.at(x, y).terrain = sim::Terrain::Grass;
        run(w, sd, 400);
        CHECK(standing(w, kWoodcutter) == (meadow ? 1 : 0));
        for (const sim::Building& b : w.buildings)
            if (b.alive && b.def == kWoodcutter) CHECK(b.efficiency >= 50); // planted up in the meantime
    }
}

TEST_CASE("ai: the easy AI puts no stonemason where no mountain is in reach (Devlog 099)") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    sim::BuildingDef mason;
    mason.id = "stonemason";
    mason.footprint = {2, 2};
    mason.terrainMask = sim::terrainBit(sim::Terrain::Grass);
    mason.resource.terrainMask = sim::terrainBit(sim::Terrain::Mountain);
    mason.resource.radius = 3;
    mason.resource.tiles = 6;
    mason.production.outputGood = gTools;
    mason.production.outputAmount = 1;
    mason.production.cycleTicks = 207;
    defs.push_back(mason);
    const u16 masonDef = static_cast<u16>(defs.size() - 1);
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi(); // no resourceCheck, one sample: like the easy AI
    ai.rules = {{masonDef, 1, 0, 1}};
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    for (const bool mountain : {false, true}) {
        INFO("mountain in reach: " << mountain);
        sim::World w = makeAiWorld(defs, pop);
        w.player(2).money = 100000;
        if (mountain)
            for (i32 y = 2; y < 6; ++y)
                for (i32 x = 26; x < 30; ++x) w.at(x, y).terrain = sim::Terrain::Mountain;
        run(w, sd, 400);
        CHECK(standing(w, masonDef) == (mountain ? 1 : 0)); // it was one at 0 % without the mountain, built by the trading post
        for (const sim::Building& b : w.buildings)
            if (b.alive && b.def == masonDef) CHECK(b.efficiency > 0);
    }
}

TEST_CASE("ai: houses wait while a market house is due and only lacks wood (Devlog 085)") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 6;
    defs[kMarkthaus].cost.materials = {{gWood, 10}};
    const auto pop = makeTestPop();
    for (const bool saves : {false, true}) {
        sim::AiDef ai = makeExpandAi(20, 0, 1);
        ai.rules[0].saveHouses = saves ? 0 : -1;
        ai.rules.push_back({kHouse, 1, 1, 6});
        sim::SimDefs sd{defs, &pop};
        sd.ai = &ai;
        sim::World w = makeAiWorld(defs, pop);
        w.player(2).money = 100000;
        REQUIRE(sim::placeBuilding(w, defs, kHouse, {18, 14}, 1, 2) != 0);
        w.city(1, 2).stock[gWood] = 8; // enough for two houses, not for the market house
        sim::AiState st;
        CHECK(countDef(aiRound(w, sd, st), kHouse) == (saves ? 0 : 1));
        w.city(1, 2).stock[gWood] = 10;
        sim::AiState st2;
        CHECK(countDef(aiRound(w, sd, st2), kMarkthaus) == 1);
    }
}

TEST_CASE("ai: the last tools stay for the trading post of the colony, the first workshop of its kind may have them (Devlog 085)") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    defs[kMill].cost.materials = {{gTools, 2}};
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi();
    for (sim::AiExpansionDef& e : ai.expansion) {
        e.sea = true;
        e.maxColonies = 1;
        e.cargo = {{gTools, 8}};
    }
    u32 overseas = 3; // fertility of the other island: one more than at home
    u64 blocked = 0;
    i32 onBoard = 0;
    auto mills = [&](i32 tools, i32 atLeast, int toolmaker) { // 0 = none, 1 = one that stands, 2 = one that works
        auto d2 = defs;
        if (toolmaker) d2[kWoodcutter].production.outputGood = gTools;
        sim::SimDefs sd2{d2, &pop};
        ai.rules = {{kMill, atLeast, 1, 3}};
        sd2.ai = &ai;
        sim::World w = makeAiWorld(d2, pop);
        REQUIRE(sim::placeBuilding(w, d2, kHouse, {18, 14}, 1, 2) != 0);
        if (toolmaker) {
            const sim::BuildingHandle h = sim::placeBuilding(w, d2, kWoodcutter, {18, 17}, 1, 2);
            REQUIRE(h != 0);
            w.buildings[h].efficiency = 100; // no round spent on planting trees
            if (toolmaker > 1) w.buildings[h].status = sim::WorkStatus::Working;
        }
        w.city(1, 2).stock[gTools] = tools;
        w.islands[0].fertilityMask = 1;
        w.islands[1].fertilityMask = overseas;
        if (onBoard > 0) {
            sim::Ship ship;
            ship.owner = 2;
            ship.hold[0] = {gTools, onBoard};
            w.ships.push_back(ship);
        }
        sim::AiState st;
        st.sea.failedMask = blocked;
        return countDef(aiRound(w, sd2, st), kMill);
    };
    CHECK(mills(10, 0, 0) == 1); // 8 are left
    CHECK(mills(9, 0, 0) == 0);
    CHECK(mills(9, 1, 0) == 1); // without its first one there is no settlement to send a ship from
    CHECK(mills(9, 0, 2) == 1); // somebody makes new ones
    CHECK(mills(9, 0, 1) == 0); // Devlog 097: one that only stands makes none, a toolsmith without a smelter for example
    // Devlog 102: what is on board already is not kept a second time ...
    onBoard = 8;
    CHECK(mills(2, 0, 0) == 1);
    onBoard = 5;
    CHECK(mills(5, 0, 0) == 1);
    CHECK(mills(4, 0, 0) == 0);
    onBoard = 0;
    // ... and nothing is kept for a voyage that leads nowhere
    blocked = u64{1} << 2;
    CHECK(mills(2, 0, 0) == 1);
    blocked = 0;
    overseas = 1;
    CHECK(mills(2, 0, 0) == 1);
}

TEST_CASE("ai: rules for the tool chain — stock, partner and ore that can be reached (Devlog 085)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    auto id = [&](const char* s) { return static_cast<u16>(defs.buildingIndex(s)); };
    const sim::AiRule *burner = nullptr, *mine = nullptr, *smelter = nullptr, *smith = nullptr;
    for (const sim::AiRule& r : defs.ai().rules) {
        if (r.def == id("charcoal_burner") && r.where == sim::AiRule::Where::Home) burner = &r; // the colony has one for its distillery (Devlog 095)
        if (r.def == id("iron_mine")) mine = &r;
        if (r.def == id("smelter")) smelter = &r;
        if (r.def == id("toolsmith")) smith = &r;
    }
    REQUIRE((burner && mine && smelter && smith));
    const i32 ore = defs.goodIndex("iron_ore"), bricks = defs.goodIndex("bricks"), tools = defs.goodIndex("tools");
    sim::World w = makeFlatWorld(60, 20);
    sim::initEconomy(w, defs.population());
    w.player(2).kind = sim::PlayerKind::Ai;
    w.player(2).peakResidents.fill(1000);
    w.at(15, 8).terrain = sim::Terrain::Mountain;
    w.deposits.push_back({{15, 8}, ore, 100, 100});
    REQUIRE(sim::placeBuilding(w, bd, id("kontor"), {8, 8}, 1, 2) != 0);
    auto& stock = w.city(1, 2).stock;
    auto on = [&](const sim::AiRule* r) { return sim::ruleApplies(w, bd, *r, 1, 2, true, {}); };
    stock[static_cast<usize>(bricks)] = 50;
    stock[static_cast<usize>(tools)] = 4;
    CHECK(on(burner)); // it goes first ...
    CHECK_FALSE(on(mine));
    CHECK_FALSE(on(smelter));
    stock[static_cast<usize>(tools)] = 50; // ... but only if tools run low
    CHECK_FALSE(on(burner));
    stock[static_cast<usize>(tools)] = 16; // Devlog 097: which is as soon as the first weaver and bakery have theirs
    CHECK(on(burner));
    stock[static_cast<usize>(tools)] = 4;
    stock[static_cast<usize>(bricks)] = 0; // without bricks too (Devlog 097): burner and mine cost wood, and the forest does not wait
    CHECK(on(burner));
    stock[static_cast<usize>(bricks)] = 50;
    w.deposits[0].amount = 0; // but not without ore
    CHECK_FALSE(on(burner));
    w.deposits[0].amount = 100;
    REQUIRE(sim::placeBuilding(w, bd, id("charcoal_burner"), {4, 14}, 1, 2) != 0);
    CHECK(on(mine));
    CHECK_FALSE(on(smelter));
    const sim::BuildingHandle m = sim::placeBuilding(w, bd, id("iron_mine"), {15, 9}, 1, 2);
    REQUIRE(m != 0);
    CHECK(on(smelter));
    CHECK_FALSE(on(smith)); // Devlog 097: the toolsmith after the smelter; one without it passed for a source of tools
    stock[static_cast<usize>(bricks)] = 7; // the smelter once its bricks are there
    CHECK_FALSE(on(smelter));
    stock[static_cast<usize>(bricks)] = 50;
    REQUIRE(sim::placeBuilding(w, bd, id("smelter"), {20, 14}, 1, 2) != 0);
    CHECK(on(smith));
    w.buildings[m].status = sim::WorkStatus::Exhausted;
    CHECK_FALSE(on(smelter));
}

TEST_CASE("deposits: freeMineSite — beside the ore, a tile away from buildings, also in a forest, in reach of an own hub (Devlog 085)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::BuildingDef& mine = bd[static_cast<usize>(defs.buildingIndex("iron_mine"))];
    sim::World w = makeFlatWorld(60, 20, sim::Terrain::Forest);
    w.at(15, 8).terrain = sim::Terrain::Mountain;
    w.deposits.push_back({{15, 8}, mine.depositGood, 100, 100});
    const IVec2 at = sim::freeMineSite(w, bd, mine, w.deposits[0], 0);
    REQUIRE(at.x >= 0);
    CHECK(sim::mineSite(w, bd, mine, at, mine.footprint) == sim::PlaceError::None);
    CHECK_FALSE(sim::depositInReach(w, bd, mine, 1, 2)); // no hub yet
    REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(defs.buildingIndex("kontor")), {7, 8}, 1, 2) != 0);
    CHECK(sim::depositInReach(w, bd, mine, 1, 2));
    CHECK_FALSE(sim::depositInReach(w, bd, mine, 1, 1));
    const u16 house = static_cast<u16>(defs.buildingIndex("house"));
    for (const IVec2 h : {IVec2{12, 8}, IVec2{15, 4}, IVec2{18, 8}, IVec2{15, 11}}) REQUIRE(sim::placeBuilding(w, bd, house, h, 1, 2) != 0);
    CHECK(sim::freeMineSite(w, bd, mine, w.deposits[0], 0).x < 0); // all around it is too close to a house
}

TEST_CASE("layout: ground that is kept free gets neither a building nor a road (Devlog 085)") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(60, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 4}, 1) != 0);
    sim::LayoutScratch ls;
    ls.keepFree = {{6, 4, 2, 2}};
    IVec2 origin{};
    std::vector<IVec2> route;
    for (u32 at = 0; at < 12 * 12; ++at) {
        if (!sim::findBuildSpot(w, defs, kHouse, 1, kP1, {0, 0, 12, 12}, at, 0, true, kRoad, ls, origin, route)) continue;
        CHECK_FALSE(overlap({origin.x, origin.y, 2, 2}, {5, 3, 4, 4}));
        for (const IVec2 t : route) CHECK_FALSE(overlap({t.x, t.y, 1, 1}, {6, 4, 2, 2}));
    }
}

TEST_CASE("ai: acceptance — it makes its own tools and clears the chain away once the ore is gone (default map, 100 min, Devlog 085)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::SimDefs sd = defs.simDefs();
    const u8 ai = 2;
    const u16 chain[4] = {static_cast<u16>(defs.buildingIndex("iron_mine")), static_cast<u16>(defs.buildingIndex("charcoal_burner")),
                          static_cast<u16>(defs.buildingIndex("smelter")), static_cast<u16>(defs.buildingIndex("toolsmith"))};
    const auto tools = static_cast<usize>(defs.goodIndex("tools"));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    sim::setupMatch(w, sd, sim::defaultMatch(sd, true, defs.mapgen()), static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")));
    const u8 home = sim::homeIslandOf(w, ai);
    // At home only: the charcoal burner of the colony stays, it feeds the distillery (Devlog 095)
    auto atHome = [&](u16 d) { return std::any_of(w.buildings.begin(), w.buildings.end(), [&](const sim::Building& b) { return b.alive && b.owner == ai && b.island == home && b.def == d; }); };
    auto all = [&](bool want) { return std::all_of(std::begin(chain), std::end(chain), [&](u16 d) { return atHome(d) == want; }); };
    u64 built = 0, gone = 0;
    i32 least = 1000;
    while (w.tick < 100 * sim::kTicksPerMinute && !gone) {
        sim::step(w, sd, sim::kNoCommands);
        least = std::min(least, w.city(home, ai).stock[tools]);
        if (!built && all(true)) {
            built = w.tick;
            for (sim::Deposit& o : w.deposits) o.amount = std::min(o.amount, 30); // do not wait for all of it
        }
        if (built && all(false)) gone = w.tick;
    }
    MESSAGE("tool chain complete after " << built / sim::kTicksPerMinute << " min, cleared after " << gone / sim::kTicksPerMinute << " min, fewest tools " << least
                                         << ", now " << w.city(home, ai).stock[tools]);
    REQUIRE(built > 0);
    CHECK(gone > built);
    // Devlog 097: the twenty tools of the start are all spoken for (the first weaver and bakery, the cargo of the colony, the
    // kite chain), so the stock may touch zero before the toolsmith delivers; before, it never fell below 14 because there was
    // nothing to build with them. What counts is that new ones come. Devlog 102: counted with those in the buildings that stand,
    // not in the stock alone. The chain is done ten minutes earlier now, and by then a second kite chain has taken the tools.
    CHECK(least >= 0);
    i32 owned = w.city(home, ai).stock[tools];
    for (const sim::Building& b : w.buildings)
        if (b.alive && b.owner == ai)
            for (const sim::GoodAmount& m : sd.buildings[b.def].cost.materials)
                if (m.first == static_cast<i32>(tools)) owned += m.second;
    CHECK(owned >= 40); // twice what the party began with
}
