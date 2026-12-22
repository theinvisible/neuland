// The AI sails for raw materials (Devlog 097): what a colony sends home follows from the rules, the route is worked out anew
// every round, the kite chain is built as soon as it is unlocked on ground that is kept for it, and a rule that waits for
// material no longer holds the list. Helpers: test_common.h.
#include "test_common.h"
#include "sim/deposits.h"
#include "sim/trade.h"

namespace {
const data::Defs& seaDefs() {
    static data::Defs d = [] {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        return defs;
    }();
    return d;
}

u16 seaDef(const char* id) {
    const int i = seaDefs().buildingIndex(id);
    REQUIRE(i >= 0);
    return static_cast<u16>(i);
}

i32 seaGood(const char* id) {
    const int g = seaDefs().goodIndex(id);
    REQUIRE(g >= 0);
    return g;
}

u32 grows(std::initializer_list<const char*> goods) {
    u32 mask = 0;
    for (const char* g : goods) mask |= 1u << static_cast<u32>(seaGood(g));
    return mask;
}

const sim::AiRule& seaRule(const char* id, usize nth = 0) {
    const sim::AiRule* found = nullptr;
    for (const sim::AiRule& r : seaDefs().ai().rules)
        if (r.def == seaDef(id) && !found && nth-- == 0) found = &r;
    REQUIRE(found);
    return *found;
}

int standingOn(const sim::World& w, u8 island, u16 def, u8 owner = 2) {
    int n = 0;
    for (usize i = 1; i < w.buildings.size(); ++i)
        n += w.buildings[i].alive && w.buildings[i].owner == owner && w.buildings[i].island == island && w.buildings[i].def == def;
    return n;
}

// Two islands with the real defs in a sea of 80x30: A (island 1) x 2..37 and B (island 2) x 46..77, y 3..26. Party 2 is the
// AI with its trading post on A. A home with grain and wool has safflower, tobacco and sugar cane overseas; `warmHome` turns
// that round. Everything is unlocked (the party once had a thousand residents on every tier).
struct SeaWorld {
    sim::World w = makeFlatWorld(80, 30, sim::Terrain::Water);
    sim::BuildingDefs bd = seaDefs().buildingDefs();
    explicit SeaWorld(bool warmHome = false) {
        landBlock(w, {2, 3, 36, 24}, 1);
        landBlock(w, {46, 3, 32, 24}, 2);
        const u32 cold = grows({"grain", "wool"}), warm = grows({"tobacco", "sugar", "safflower"});
        w.islands[0].fertilityMask = warmHome ? warm : cold;
        w.islands[1].fertilityMask = warmHome ? cold : warm;
        sim::initEconomy(w, seaDefs().population());
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        w.player(2).peakResidents.fill(1000);
        REQUIRE(sim::placeBuilding(w, bd, seaDef("kontor"), {10, 12}, 1, 2) != 0);
    }
    void colony() { REQUIRE(sim::placeBuilding(w, bd, seaDef("kontor"), {56, 12}, 2, 2) != 0); }
    void river() { riverColumn(w, 20, 20, 6, 18); } // inside the building area of the trading post (radius 12)
    i32& stock(u8 island, const char* g) { return w.city(island, 2).stock[static_cast<usize>(seaGood(g))]; }
};

i32 amountAt(const sim::RouteStop& stop, const char* good) {
    for (const sim::GoodAmount& g : stop.goods)
        if (g.first == seaGood(good)) return g.second;
    return 0;
}
} // namespace

TEST_CASE("ai sea: what a colony sends home follows from the rules — the good itself or its raw material (Devlog 097)") {
    const sim::SimDefs sd = seaDefs().simDefs();
    std::vector<i32> goods;
    auto names = [&] {
        std::string s;
        for (const i32 g : goods) s += (s.empty() ? "" : " ") + seaDefs().goods()[static_cast<usize>(g)].id;
        return s;
    };
    { // A home with grain and wool, a colony with safflower, tobacco and sugar cane
        SeaWorld s;
        s.colony();
        sim::aiImports(s.w, sd, 2, 1, 2, false, goods);
        // In the order of the needs. Alcohol comes finished: the rules put the distillery overseas. Kites are made at home, the
        // dye works there lacks the safflower; cigars are rolled at home, the cigar maker lacks the tobacco. Paper never sails.
        CHECK(names() == "alcohol safflower tobacco");
    }
    { // The other way round: bread and cloth are made overseas, where grain and wool grow; safflower and tobacco are at home
        SeaWorld s(true);
        s.colony();
        sim::aiImports(s.w, sd, 2, 1, 2, false, goods);
        CHECK(names() == "cloth bread");
    }
    { // A home that has everything needs nothing
        SeaWorld s;
        s.w.islands[0].fertilityMask |= s.w.islands[1].fertilityMask;
        s.colony();
        sim::aiImports(s.w, sd, 2, 1, 2, false, goods);
        // The distillery has a rule for a colony only, so alcohol is still fetched, from sugar cane that grows overseas as well
        CHECK(names() == "alcohol");
    }
}

TEST_CASE("ai sea: forGood — a chain is built once the party can make its good or will with a colony, and has a place by the river (Devlog 097)") {
    const sim::AiProfile normal{2, 2, 2};
    const u32 overseas = grows({"tobacco", "sugar", "safflower"});
    const sim::AiRule &mill = seaRule("paper_mill"), &dye = seaRule("dye_works"), &farm = seaRule("farm_safflower");
    REQUIRE(mill.forGood == seaGood("kite"));
    SeaWorld s;
    auto on = [&](const sim::AiRule& r, u8 island, u32 more) { return sim::ruleApplies(s.w, s.bd, r, island, 2, island == 1, normal, more); };
    CHECK_FALSE(on(mill, 1, overseas)); // no river on the island: nowhere to stand
    CHECK_FALSE(on(dye, 1, overseas));  // and without a mill no paper, so no kites and no dye works either
    s.river();
    CHECK_FALSE(on(mill, 1, 0));        // an AI that does not sail never gets safflower
    CHECK(on(mill, 1, overseas));       // one that does builds the chain when it is unlocked, before the colony stands
    CHECK(on(dye, 1, overseas));
    s.colony();
    CHECK(on(mill, 1, 0));              // with the colony the party has the fertility itself
    CHECK(on(farm, 2, 0));              // and the farm goes where safflower grows
    CHECK_FALSE(on(farm, 1, 0));
    s.w.player(2).peakResidents.fill(0); // locked again: the first check, whatever the rest says
    CHECK_FALSE(on(mill, 1, 0));
}

TEST_CASE("ai sea: targets — perOwn follows the buildings of another kind, and a colony counts the houses at home (Devlog 097)") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    auto built = [&](sim::World& w, u8 island, u16 def) {
        for (int t = 0; t < 400; ++t) sim::step(w, sd, sim::kNoCommands);
        return standingOn(w, island, def);
    };
    { // One bakery per two mills, on top of what the houses give
        sim::AiRule bakery{kBakery, 0, 0, 0};
        bakery.perOwnDef = kMill;
        bakery.perOwn = 2;
        ai.rules = {bakery};
        sim::World w = makeAiWorld(defs, pop);
        CHECK(built(w, 1, kBakery) == 0);
        for (const IVec2 at : {IVec2{14, 6}, IVec2{18, 6}, IVec2{26, 6}}) REQUIRE(sim::placeBuilding(w, defs, kMill, at, 1, 2) != 0);
        CHECK(built(w, 1, kBakery) == 1); // three mills: one, the fourth would make it two
        REQUIRE(sim::placeBuilding(w, defs, kMill, {30, 6}, 1, 2) != 0);
        CHECK(built(w, 1, kBakery) == 2);
    }
    { // A colony has no houses. Its rule counts those of the home island: a woodcutter per two houses of the town
        sim::AiRule cutter{kWoodcutter, 0, 2, 0};
        cutter.where = sim::AiRule::Where::Colony;
        ai.rules = {cutter};
        sim::World w = makeAiWorld(defs, pop);
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {40, 14}, 2, 2) != 0); // island 2 is the right half of the map
        w.city(2, 2).stock[gWood] = 100;
        CHECK(built(w, 2, kWoodcutter) == 0);
        for (const IVec2 at : {IVec2{14, 6}, IVec2{18, 6}, IVec2{26, 6}, IVec2{14, 10}, IVec2{18, 10}}) REQUIRE(sim::placeBuilding(w, defs, kHouse, at, 1, 2) != 0);
        CHECK(built(w, 2, kWoodcutter) == 2); // five houses at home
        CHECK(standingOn(w, 1, kWoodcutter) == 0);
    }
}

TEST_CASE("ai sea: the best site by the river is kept free from the start, and the mill is built exactly there (Devlog 097)") {
    SeaWorld s;
    s.river();
    const u16 mill = seaDef("paper_mill"), house = seaDef("house");
    // Houses as fast as the wood allows, and one paper mill: locked until the party has its hundred settlers
    sim::AiDef ai = seaDefs().ai();
    sim::AiRule millRule{mill, 1, 0, 0}, houseRule{house, 1, 1, 0};
    millRule.where = houseRule.where = sim::AiRule::Where::Home;
    ai.rules = {millRule, houseRule};
    sim::SimDefs sd = seaDefs().simDefs();
    sd.ai = &ai;
    s.w.player(2).peakResidents.fill(0);
    s.stock(1, "wood") = 2000;
    std::vector<IVec2> sites;
    sim::freeRiverSites(s.w, s.bd, mill, 1, 2, sites);
    REQUIRE(!sites.empty());
    const IVec2 site = sites.front();
    CHECK(sim::resourceEfficiency(s.w, s.bd, mill, site, 2) == 100); // best first: four river tiles in its radius
    for (int t = 0; t < 12000; ++t) sim::step(s.w, sd, sim::kNoCommands);
    REQUIRE(standingOn(s.w, 1, house) >= 30); // the building area is full of houses by now
    CHECK(standingOn(s.w, 1, mill) == 0);
    bool free = true;
    for (i32 y = site.y - 1; y <= site.y + 2; ++y)
        for (i32 x = site.x - 1; x <= site.x + 2; ++x) {
            const bool inside = x >= site.x && x < site.x + 2 && y >= site.y && y < site.y + 2;
            if (s.w.buildingAt(x, y) || (inside && s.w.at(x, y).roadOwner != 0)) free = false; // no building on or beside it, no road across it
        }
    CHECK(free);
    sim::freeRiverSites(s.w, s.bd, mill, 1, 2, sites);
    REQUIRE(!sites.empty());
    CHECK(sites.front() == site);
    s.w.player(2).peakResidents.fill(1000); // unlocked
    s.stock(1, "tools") = 10;
    s.stock(1, "bricks") = 20;
    for (int t = 0; t < 600; ++t) sim::step(s.w, sd, sim::kNoCommands);
    REQUIRE(standingOn(s.w, 1, mill) == 1);
    const sim::Building* b = s.w.buildingAt(site.x, site.y);
    REQUIRE(b);
    CHECK(b->def == mill);
    CHECK(b->origin == site);
    CHECK(b->status != sim::WorkStatus::NoRoad);
}

TEST_CASE("ai sea: the route brings home what the houses lack and takes out what the colony's next buildings cost (Devlog 097)") {
    const sim::SimDefs sd = seaDefs().simDefs();
    SeaWorld s;
    s.river();
    REQUIRE(sim::placeBuilding(s.w, s.bd, seaDef("paper_mill"), {18, 10}, 1, 2) != 0); // by the river: the party can make kites
    s.colony();
    sim::Ship ship;
    ship.owner = 2;
    s.w.ships.push_back(ship);
    s.stock(2, "wood") = 30; // what a trading post leaves of the cargo it was founded with
    s.stock(2, "tools") = 3;
    s.stock(1, "wood") = 100;
    s.stock(1, "tools") = 10;
    s.stock(1, "bricks") = 30;
    sim::TradeRoute r = sim::aiRoute(s.w, sd, 2, 1, 2, 1);
    REQUIRE(r.active);
    REQUIRE(r.stops.size() == 2);
    CHECK(r.stops[0].island == 1); // home first: a route set under way sends the ship to stop 0
    CHECK(r.stops[1].island == 2);
    const i32 amount = seaDefs().ai().expansion[1].routeAmount;
    for (const char* g : {"alcohol", "safflower", "tobacco"}) {
        CHECK(amountAt(r.stops[1], g) == amount);
        CHECK(amountAt(r.stops[0], g) == -amount);
    }
    CHECK(amountAt(r.stops[1], "kite") == 0);
    // Due overseas: a safflower farm (4 wood, 2 tools, 4 bricks) and a sugar cane farm (4 wood). Wood and tools are there,
    // the bricks are not: four of them sail, and whatever is on board goes ashore in the colony.
    CHECK(amountAt(r.stops[0], "bricks") == 4);
    CHECK(amountAt(r.stops[1], "bricks") < 0);
    CHECK(amountAt(r.stops[0], "tools") == 0);
    CHECK(amountAt(r.stops[0], "wood") == 0);
    // The home comes first. Dye works and kite maker are still missing, and nobody at home makes bricks: 16 stay for them.
    s.stock(1, "bricks") = 18;
    r = sim::aiRoute(s.w, sd, 2, 1, 2, 1);
    CHECK(amountAt(r.stops[0], "bricks") == 2);
    s.stock(1, "bricks") = 16;
    r = sim::aiRoute(s.w, sd, 2, 1, 2, 1);
    CHECK(amountAt(r.stops[0], "bricks") == 0);
    CHECK(amountAt(r.stops[1], "bricks") == 0);
    // What is on board already was taken for the colony: the entry stays until it is delivered
    s.w.ships[0].hold[0] = {seaGood("bricks"), 4};
    r = sim::aiRoute(s.w, sd, 2, 1, 2, 1);
    CHECK(amountAt(r.stops[0], "bricks") == 4);
    CHECK(amountAt(r.stops[1], "bricks") < 0);
    // Delivered: the entry is gone
    s.w.ships[0].hold[0] = {};
    s.stock(2, "bricks") = 4;
    s.stock(1, "bricks") = 30;
    r = sim::aiRoute(s.w, sd, 2, 1, 2, 1);
    CHECK(amountAt(r.stops[0], "bricks") == 0);
    // Left in the hold and on no list any more (the building is no longer due): ashore at home, or it blocks a hold for good
    s.w.ships[0].hold[1] = {seaGood("smoked_fish"), 7};
    r = sim::aiRoute(s.w, sd, 2, 1, 2, 1);
    CHECK(amountAt(r.stops[0], "smoked_fish") < 0);
    CHECK(amountAt(r.stops[1], "smoked_fish") == 0);
}

TEST_CASE("ai sea: a colony short of material does not stop the home island, and a chain short of tools does not hold the houses (Devlog 097)") {
    auto defs = makeAiDefs();
    defs[kKontor].radius = 12;
    defs[kMill].cost.materials = {{gTools, 2}};
    defs[kBakery].cost.materials = {{gTools, 1}};
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi();
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    const u32 think = ai.economy[1].thinkTicks;
    sim::AiRule house{kHouse, 1, 1, 0}, mill{kMill, 1, 0, 0}, bakery{kBakery, 1, 0, 0};
    house.where = sim::AiRule::Where::Home;
    SUBCASE("colony") {
        // The mill overseas has no tools. In every other round the colony plans first: it used to hang on the mill there,
        // and the home island built nothing in that round.
        mill.where = sim::AiRule::Where::Colony;
        ai.rules = {mill, house};
        sim::World w = makeAiWorld(defs, pop);
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {40, 14}, 2, 2) != 0);
        for (const u64 tick : {u64{0}, u64{think}}) { // home first, colony first
            w.tick = tick;
            sim::AiState st;
            const std::vector<sim::Command> cmds = aiRound(w, sd, st);
            CHECK(countDef(cmds, kHouse) == 1);
            CHECK(countDef(cmds, kMill) == 0);
            CHECK(st.fails == 0);
        }
        w.city(2, 2).stock[gTools] = 2; // the ship has been
        w.tick = think;
        sim::AiState st;
        CHECK(countDef(aiRound(w, sd, st), kMill) == 1);
    }
    SUBCASE("home") {
        // Flour can be made on this island (grain grows there), so the mill is a chain of its own good. It lacks tools, which
        // a house does not cost: the house behind it is built, and the tool that is there stays for the mill.
        mill.where = bakery.where = sim::AiRule::Where::Home;
        mill.forGood = gFlour;
        ai.rules = {mill, bakery, house};
        sim::World w = makeAiWorld(defs, pop);
        w.city(1, 2).stock[gTools] = 1;
        sim::AiState st;
        std::vector<sim::Command> cmds = aiRound(w, sd, st);
        CHECK(countDef(cmds, kMill) == 0);
        CHECK(countDef(cmds, kBakery) == 0); // it would take the tool the mill waits for
        CHECK(countDef(cmds, kHouse) == 1);
        CHECK(st.fails == 0);
        w.city(1, 2).stock[gTools] = 3; // enough for both: the mill first, it stands earlier in the list
        st = {};
        cmds = aiRound(w, sd, st);
        CHECK(countDef(cmds, kMill) == 1);
        // Without forGood the old rule holds: the first of its kind is waited for, and nothing behind it is built
        mill.forGood = -1;
        ai.rules = {mill, house};
        w.city(1, 2).stock[gTools] = 1;
        st = {};
        cmds = aiRound(w, sd, st);
        CHECK(countDef(cmds, kHouse) == 0);
        CHECK(st.fails == 1);
    }
}

TEST_CASE("ai sea: a market house for land that runs short — but not before the first buildings stand (Devlog 097)") {
    auto defs = makeAiDefs(); // trading post with radius 3: 72 free tiles around it, fewer than minFree from the first round on
    const auto pop = makeTestPop();
    sim::AiDef ai = makeTestAi();
    for (sim::AiEconomyDef& e : ai.economy) e.maxCommands = 64; // the roads to what the test sets down must not end the round
    sim::AiRule hub{kMarkthaus, 0, 4, 0}, house{kHouse, 1, 1, 0}; // by the houses: a market house for every four
    hub.expand = true;
    hub.minGain = 1;
    hub.minFree = 80;
    ai.rules = {hub, house};
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    sim::World w = makeAiWorld(defs, pop);
    const IVec2 sites[4] = {{19, 11}, {22, 11}, {25, 11}, {19, 17}};
    auto hubsWanted = [&](const sim::World& v) { // market houses in one round of thought, from a fresh memory
        sim::AiState st;
        return countDef(aiRound(v, sd, st), kMarkthaus);
    };
    // Nothing stands yet: the wood of the start is for the first buildings. A trading post in the woods had little grass from
    // the first round on, and two market houses took the wood before there was a woodcutter.
    CHECK(hubsWanted(w) == 0);
    for (int i = 0; i < 3; ++i) REQUIRE(sim::placeBuilding(w, defs, kHouse, sites[i], 1, 2) != 0);
    CHECK(hubsWanted(w) == 0); // three houses, 60 tiles free: still none
    REQUIRE(sim::placeBuilding(w, defs, kHouse, sites[3], 1, 2) != 0);
    CHECK(hubsWanted(w) == 1); // the fourth house brings the first market house, as it always did

    // Played on until that one stands. By the houses it is enough until there are eight of them.
    for (int t = 0; t < 200 && standingOn(w, 1, kMarkthaus) == 0; ++t) sim::step(w, sd, sim::kNoCommands);
    REQUIRE(standingOn(w, 1, kMarkthaus) == 1);
    REQUIRE(standingOn(w, 1, kHouse) < 8);
    auto inTwoRounds = [&] { // beyond the target one building area is searched per round, in turn
        sim::World v = w;
        int n = 0;
        for (int i = 0; i < 2; ++i) {
            n += hubsWanted(v);
            v.tick += 10;
        }
        return n;
    };
    ai.rules[0].minFree = 0; // without the rule the houses alone decide
    CHECK(inTwoRounds() == 0);
    ai.rules[0].minFree = 10000; // whatever is free counts as short: the list wants a house, so another market house comes
    CHECK(inTwoRounds() >= 1);
    ai.rules[1] = sim::AiRule{kHouse, 0, 0, 0}; // ... and not when nothing is left to build: land nobody wants is not short
    CHECK(inTwoRounds() == 0);
}

TEST_CASE("ai sea: a market house towards the site of the mine — measured to the site, not to the ore (Devlog 097)") {
    // The deposit lies just inside the radius of the trading post, the only place for the mine one tile outside it. Measured to
    // the ore the AI took the deposit for reached and never built the mine: no tools for the whole game on the default map.
    SeaWorld s;
    const u16 mine = seaDef("iron_mine"), hubDef = seaDef("markthaus");
    for (i32 y = 10; y <= 16; ++y)
        for (i32 x = 22; x <= 24; ++x) s.w.at(x, y).terrain = sim::Terrain::Mountain; // a wall of rock, the ore in its east face
    s.w.deposits.push_back({{24, 13}, seaGood("iron_ore"), 100, 100});
    std::vector<IVec2> sites;
    sim::freeMineSites(s.w, s.bd, s.bd[mine], s.w.deposits[0], 0, sites);
    REQUIRE(!sites.empty());
    for (const IVec2 at : sites) CHECK(at.x >= 25); // only east of the rock, and the trading post (x 10..12) reaches as far as x 24
    sites.clear();
    sim::freeMineSites(s.w, s.bd, s.bd[mine], s.w.deposits[0], 2, sites);
    REQUIRE(sites.empty());
    sim::AiDef ai = seaDefs().ai();
    sim::AiRule mineRule{mine, 1, 0, 0}, hub = seaRule("markthaus");
    mineRule.where = sim::AiRule::Where::Home;
    ai.rules = {mineRule, hub};
    sim::SimDefs sd = seaDefs().simDefs();
    sd.ai = &ai;
    s.stock(1, "wood") = 200;
    for (int t = 0; t < 3000 && standingOn(s.w, 1, mine) == 0; ++t) sim::step(s.w, sd, sim::kNoCommands);
    CHECK(standingOn(s.w, 1, hubDef) == 1); // no house stands, so by the houses there would be none
    CHECK(standingOn(s.w, 1, mine) == 1);
}

TEST_CASE("ai sea: an extra founds no colony — with kites at home the AI stays in port (default map, 40 min, Devlog 097)") {
    const data::Defs& defs = seaDefs();
    const sim::SimDefs sd = defs.simDefs();
    const u16 kontor = seaDef("kontor"), pier = seaDef("pier");
    auto colonyAfter = [&](bool kites) {
        sim::World w;
        sim::generateWorld(w, defs.mapgen());
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, true), kontor, pier) == 1); // normal AI on Ostwacht (3), grain and wool
        for (u64 t = 0; t < 40 * sim::kTicksPerMinute; ++t) {
            // Kites from nowhere: the advance good is there, what the island cannot make is alcohol and cigars, both extras
            if (kites) w.city(3, 2).stock[static_cast<usize>(seaGood("kite"))] = 20;
            sim::step(w, sd, sim::kNoCommands);
        }
        return w.city(2, 2).kontor != 0;
    };
    CHECK(colonyAfter(false)); // for the safflower its kites need
    CHECK_FALSE(colonyAfter(true));
}

TEST_CASE("ai sea: acceptance — a home without grain and wool gets bread and cloth from its colony and comes to citizens (default map, 90 min, Devlog 097)") {
    const data::Defs& defs = seaDefs();
    const sim::SimDefs sd = defs.simDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    sim::MatchSetup m = sim::defaultMatch(sd, true, defs.mapgen()); // with the villages of the map, as the game sets it up
    REQUIRE(m.opponents.size() == 1);
    m.opponents[0].island = 2; // Suedgold: tobacco, sugar cane, safflower
    REQUIRE(sim::setupMatch(w, sd, m, seaDef("kontor"), seaDef("pier")) == 1);
    u64 firstCitizen = 0;
    for (u64 t = 0; t < 90 * sim::kTicksPerMinute; ++t) {
        sim::step(w, sd, sim::kNoCommands);
        if (!firstCitizen && t % 10 == 0)
            for (usize i = 1; i < w.buildings.size(); ++i)
                if (w.buildings[i].alive && w.buildings[i].owner == 2 && w.buildings[i].tier >= 2 && w.buildings[i].residents > 0) { firstCitizen = w.tick; break; }
    }
    const u8 home = sim::homeIslandOf(w, 2), colony = w.aiState(2).sea.island;
    REQUIRE(home == 2);
    REQUIRE(colony != 0);
    REQUIRE(w.city(colony, 2).kontor != 0);
    CHECK((w.islands[colony - 1].fertilityMask & grows({"wool"})) != 0);
    MESSAGE("warm home: colony on island " << int(colony) << ", first citizen at minute " << firstCitizen / sim::kTicksPerMinute);
    CHECK(firstCitizen > 0);
    // Overseas what grows there, for the houses at home; at home the kite chain with its own safflower
    for (const char* id : {"farm_sheep", "weaver", "farm_grain", "mill", "bakery"}) {
        CHECK(standingOn(w, colony, seaDef(id)) >= 1);
        CHECK(standingOn(w, home, seaDef(id)) == 0);
    }
    for (const char* id : {"paper_mill", "dye_works", "kite_maker", "farm_safflower"}) CHECK(standingOn(w, home, seaDef(id)) >= 1);
    CHECK(standingOn(w, colony, seaDef("house")) == 0);
    const sim::TradeRoute& route = w.ships[1].route;
    REQUIRE(route.active);
    CHECK(route.stops[0].island == home);
    CHECK(amountAt(route.stops[1], "cloth") > 0);
    CHECK(amountAt(route.stops[1], "bread") > 0);
}

TEST_CASE("ai sea: a site for a colony needs ground of its own, the area of an older hub stays with that hub (Devlog 101)") {
    SeaWorld s;
    IVec2 origin, pier;
    REQUIRE(sim::kontorSpot(s.w, s.bd, 2, 2, origin, pier, 200)); // the island is empty: room for everybody
    // Party 1 settles in the east part of island 2. Its area (radius 12) reaches x 48..74, which leaves a strip of two columns in
    // the west and three in the east, wide enough for a trading post and nothing else.
    REQUIRE(sim::placeBuilding(s.w, s.bd, seaDef("kontor"), {60, 12}, 2, 1) != 0);
    REQUIRE(sim::kontorSpot(s.w, s.bd, 2, 2, origin, pier));
    CHECK(origin.x == 75);
    const u16 kontor = seaDef("kontor");
    sim::RoadScratch rs;
    sim::roadReach(s.w, s.bd, rs);
    const i32 land = sim::hubGain(s.w, s.bd, kontor, origin, 2, rs.hubActive);
    CHECK(land < 80);
    CHECK_FALSE(sim::kontorSpot(s.w, s.bd, 2, 2, origin, pier, 80));
    CHECK(sim::kontorSpot(s.w, s.bd, 2, 2, origin, pier, land)); // exactly what there is will do
}

TEST_CASE("ai sea: after a failed voyage the ship goes home, and a blocked island gets another chance (Devlog 101)") {
    const sim::SimDefs sd = seaDefs().simDefs();
    const u64 timeout = seaDefs().ai().expansion[1].phaseTimeoutTicks;
    SeaWorld s;
    REQUIRE(sim::placeStartKontor(s.w, s.bd, seaDef("kontor"), seaDef("pier"), 2, 3)); // somebody else overseas, with a pier of their own
    const sim::BuildingHandle pier = sim::placePierNextTo(s.w, s.bd, {2, 12}, {1, 1}, 1, seaDef("pier"), 2);
    REQUIRE(pier != 0);
    const u16 ship = sim::spawnShip(s.w, sd.ships, 0, {42, 14}, 0, 2); // off the foreign coast, at anchor
    REQUIRE(ship != 0);
    auto sentHome = [&](const std::vector<sim::Command>& cmds) {
        int n = 0;
        for (const sim::Command& c : cmds)
            if (const auto* m = std::get_if<sim::MoveShip>(&c); m && m->ship == ship && m->target == s.w.buildings[pier].origin) ++n;
        return n;
    };
    s.w.tick = 100000;
    for (const sim::AiSeaPhase phase : {sim::AiSeaPhase::Failed, sim::AiSeaPhase::Idle}) {
        sim::AiState st;
        st.sea.phase = phase;
        st.sea.island = 2;
        st.sea.since = s.w.tick;
        st.sea.failedMask = u64{1} << 2;
        CHECK(sentHome(aiRound(s.w, sd, st)) == 1);
        CHECK(st.sea.failedMask != 0); // blocked just now
        s.w.tick += timeout + 1;       // ... and free again later, whichever way the AI gave up
        aiRound(s.w, sd, st);
        CHECK(st.sea.failedMask == 0);
        CHECK(st.sea.phase == sim::AiSeaPhase::Idle);
    }
    // Under way it is left alone, and at its pier it stays
    sim::NavScratch nav;
    sim::orderMove(s.w, s.bd, sd.ships, sd.navDef(), ship, s.w.buildings[pier].origin, nav);
    REQUIRE(s.w.ships[ship - 1].state == sim::ShipState::Moving);
    sim::AiState st;
    CHECK(sentHome(aiRound(s.w, sd, st)) == 0);
    for (int t = 0; t < 1000 && s.w.ships[ship - 1].state == sim::ShipState::Moving; ++t) sim::updateShips(s.w, s.bd, sd.ships);
    REQUIRE(sim::dockedIsland(s.w, s.bd, s.w.ships[ship - 1]) == 1);
    st = {};
    CHECK(sentHome(aiRound(s.w, sd, st)) == 0);
}

TEST_CASE("ai sea: the coast is taken while the ship is on its way — it comes home and founds the colony later (default map, Devlog 101)") {
    const data::Defs& defs = seaDefs();
    const sim::SimDefs sd = defs.simDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::setupMatch(w, sd, sim::defaultMatch(sd, true), seaDef("kontor"), seaDef("pier")) == 1);
    const sim::AiSea& sea = w.aiState(2).sea;
    const sim::Ship& ship = w.ships[1];
    auto until = [&](u64 minutes, auto&& done) {
        for (u64 t = 0; t < minutes * sim::kTicksPerMinute && !done(); ++t) sim::step(w, sd, sim::kNoCommands);
        return done();
    };
    REQUIRE(until(60, [&] { return sea.phase == sim::AiSeaPhase::Sailing; }));
    std::vector<IVec2> taken; // roads of party 1 all over the island: a stand-in for parties that were faster
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x)
            if (w.at(x, y).island == 2 && w.at(x, y).building == 0 && w.at(x, y).roadOwner == 0 && sim::placeRoad(w, {x, y}, 1)) taken.push_back({x, y});
    REQUIRE(until(5, [&] { return sea.phase == sim::AiSeaPhase::Failed; }));
    CHECK(sim::dockedIsland(w, sd.buildings, ship) != 3);
    CHECK(until(5, [&] { return sim::dockedIsland(w, sd.buildings, ship) == 3; }));
    CHECK(sim::holdTotal(ship, seaGood("tools")) == 8); // the cargo came back with it
    for (const IVec2 t : taken) sim::removeRoad(w, t);
    CHECK(until(20, [&] { return w.city(2, 2).kontor != 0; }));
}

TEST_CASE("ai sea: two parties share the warm island, and the colony of the second one has ground to build on (seed 1015, Devlog 101)") {
    // Until Devlog 100 the second party founded its colony in the south of Suedgold, all of it in the area of the first: not one
    // free tile was its own, nothing was ever built there, and its kites waited for the safflower for the rest of the game.
    const data::Defs& defs = seaDefs();
    const sim::SimDefs sd = defs.simDefs();
    sim::MapGenConfig map = defs.mapgen();
    map.seed = 1015;
    sim::World w;
    sim::generateWorld(w, map);
    sim::initEconomy(w, defs.population());
    sim::MatchSetup m = sim::defaultMatch(sd, true, map);
    REQUIRE(m.opponents.size() == 1);
    m.opponents = {{2, m.opponents[0].profile}, {3, m.opponents[0].profile}};
    REQUIRE(sim::setupMatch(w, sd, m, seaDef("kontor"), seaDef("pier")) == 2);
    for (u64 t = 0; t < 60 * sim::kTicksPerMinute && w.city(2, 3).kontor == 0; ++t) sim::step(w, sd, sim::kNoCommands);
    const sim::Building* k = w.building(w.city(2, 3).kontor);
    REQUIRE(k);
    sim::RoadScratch rs;
    sim::roadReach(w, sd.buildings, rs);
    const i32 radius = sd.buildings[k->def].radius;
    int own = 0;
    for (i32 y = std::max(0, k->origin.y - radius); y < std::min(w.size.y, k->origin.y + 3 + radius); ++y)
        for (i32 x = std::max(0, k->origin.x - radius); x < std::min(w.size.x, k->origin.x + 3 + radius); ++x) {
            const sim::Tile& t = w.at(x, y);
            const bool ground = t.terrain == sim::Terrain::Grass || t.terrain == sim::Terrain::Beach || t.terrain == sim::Terrain::Forest;
            own += ground && t.island == 2 && t.building == 0 && t.roadOwner == 0 &&
                   sim::territoryCheck(w, sd.buildings, 2, 3, {x, y}, {1, 1}, rs.hubActive) == sim::Territory::Ok;
        }
    CHECK(own >= 100); // minColonyLand less the ground the trading post itself stands on
    for (u64 t = 0; t < 15 * sim::kTicksPerMinute; ++t) sim::step(w, sd, sim::kNoCommands);
    int working = 0; // not the safflower farm: it opens at 100 settlers, much later on this map
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        working += b.alive && b.owner == 3 && b.island == 2 && sd.buildings[b.def].production.active();
    }
    CHECK(working >= 3);
}

namespace {
// A ship of party 2 at its pier on island 1
u16 shipAtHome(SeaWorld& s, const sim::SimDefs& sd) {
    const sim::BuildingHandle pier = sim::placePierNextTo(s.w, s.bd, {2, 12}, {1, 1}, 1, seaDef("pier"), 2);
    REQUIRE(pier != 0);
    const u16 ship = sim::spawnShip(s.w, sd.ships, 0, {42, 14}, 0, 2);
    REQUIRE(ship != 0);
    sim::NavScratch nav;
    sim::orderMove(s.w, s.bd, sd.ships, sd.navDef(), ship, s.w.buildings[pier].origin, nav);
    for (int t = 0; t < 1000 && s.w.ships[ship - 1].state == sim::ShipState::Moving; ++t) sim::updateShips(s.w, s.bd, sd.ships);
    REQUIRE(sim::dockedIsland(s.w, s.bd, s.w.ships[ship - 1]) == 1);
    return ship;
}
} // namespace

TEST_CASE("ai sea: what goes on board is not spent a second time in the same round (Devlog 102)") {
    sim::AiDef ai = seaDefs().ai();
    const u16 house = seaDef("house");
    sim::AiRule houseRule{house, 1, 1, 0};
    houseRule.where = sim::AiRule::Where::Home;
    ai.rules = {houseRule};
    sim::SimDefs sd = seaDefs().simDefs();
    sd.ai = &ai;
    for (const i32 left : {2, 10}) { // a house takes 3 wood
        SeaWorld s;
        const u16 ship = shipAtHome(s, sd);
        s.stock(1, "wood") = 50 + left;
        s.stock(1, "tools") = 8;
        sim::AiState st;
        st.sea.phase = sim::AiSeaPhase::Loading;
        st.sea.island = 2;
        const std::vector<sim::Command> cmds = aiRound(s.w, sd, st);
        CHECK(std::any_of(cmds.begin(), cmds.end(), [](const sim::Command& c) { return std::holds_alternative<sim::Transfer>(c); }));
        CHECK(countDef(cmds, house) == (left >= 3 ? 1 : 0));
        s.w.player(2).kind = sim::PlayerKind::Human; // carry out exactly these commands
        std::vector<sim::PlayerCommand> all;
        for (const sim::Command& c : cmds) all.push_back({2, c});
        sim::step(s.w, sd, all);
        CHECK(standingOn(s.w, 1, house) == (left >= 3 ? 1 : 0));
        CHECK(sim::holdTotal(s.w.ships[ship - 1], seaGood("wood")) == 50);
    }
}

TEST_CASE("ai sea: houses wait for the cargo of a colony, but not for a voyage that leads nowhere (Devlog 102)") {
    sim::AiDef ai = seaDefs().ai();
    const u16 house = seaDef("house");
    sim::AiRule houseRule{house, 1, 1, 0};
    houseRule.where = sim::AiRule::Where::Home;
    ai.rules = {houseRule};
    ai.expansion[1].saveHouses = ai.expansion[1].triggerHouses = 1;
    ai.expansion[1].trade = false;
    sim::SimDefs sd = seaDefs().simDefs();
    sd.ai = &ai;
    enum class Overseas { Open, Barren, Blocked, Taken };
    for (const Overseas o : {Overseas::Open, Overseas::Barren, Overseas::Blocked, Overseas::Taken}) {
        SeaWorld s;
        shipAtHome(s, sd);
        const sim::BuildingHandle h = sim::placeBuilding(s.w, s.bd, house, {14, 9}, 1, 2);
        REQUIRE(h != 0);
        s.w.buildings[h].tier = 1; // settlers want what grows overseas
        s.w.buildings[h].residents = 100;
        s.stock(1, "wood") = 10; // not enough for the cargo, enough for a house
        sim::AiState st;
        if (o == Overseas::Barren) s.w.islands[1].fertilityMask = s.w.islands[0].fertilityMask;
        if (o == Overseas::Blocked) st.sea.failedMask = u64{1} << 2;
        if (o == Overseas::Taken) // the whole island belongs to somebody else: no site
            for (const i32 x : {52, 70}) REQUIRE(sim::placeBuilding(s.w, s.bd, seaDef("kontor"), {x, 12}, 2, x == 52 ? u8{1} : u8{3}) != 0);
        CAPTURE(static_cast<int>(o));
        const std::vector<sim::Command> cmds = aiRound(s.w, sd, st);
        CHECK(countDef(cmds, house) == (o == Overseas::Open ? 0 : 1));
        CHECK(st.sea.phase == sim::AiSeaPhase::Idle);
        CHECK((st.sea.failedMask != 0) == (o == Overseas::Blocked || o == Overseas::Taken));
    }
}

TEST_CASE("ai sea: ground for the kite chain is kept where the AI may build, off the wood of its own woodcutters (Devlog 102)") {
    SeaWorld s;
    s.river();
    const sim::SimDefs sd = seaDefs().simDefs();
    const u16 cutter = seaDef("woodcutter");
    std::vector<sim::AiKept> kept;
    sim::aiKeptGround(s.w, sd, 2, kept);
    auto chain = [&](const sim::AiKept& k) { return k.forDef == seaDef("dye_works") || k.forDef == seaDef("kite_maker"); };
    REQUIRE(std::count_if(kept.begin(), kept.end(), chain) == 2);
    // A wood over all of that ground, and a woodcutter it feeds
    IVec2 at{-1, -1};
    for (const sim::AiKept& k : kept)
        if (chain(k)) at = {k.area.x, k.area.y};
    for (i32 y = at.y - 3; y <= at.y + 4; ++y)
        for (i32 x = at.x - 3; x <= at.x + 4; ++x)
            if (s.w.inBounds(x, y) && s.w.at(x, y).terrain == sim::Terrain::Grass && s.w.at(x, y).building == 0) s.w.at(x, y).terrain = sim::Terrain::Forest;
    sim::BuildingHandle h = 0;
    for (i32 r = 1; r <= 3 && h == 0; ++r)
        for (i32 dy = -r; dy <= r && h == 0; ++dy)
            for (i32 dx = -r; dx <= r && h == 0; ++dx)
                if (sim::footprintDistance({at.x + dx, at.y + dy}, {2, 2}, at, {2, 2}) >= 1) h = sim::placeBuilding(s.w, s.bd, cutter, {at.x + dx, at.y + dy}, 1, 2);
    REQUIRE(h != 0);
    REQUIRE(sim::footprintOnOwnForest(s.w, s.bd, at, {2, 2}, 1, 2));
    sim::aiKeptGround(s.w, sd, 2, kept);
    int found = 0;
    for (const sim::AiKept& k : kept) {
        if (!chain(k)) continue;
        ++found;
        CHECK_FALSE(sim::footprintOnOwnForest(s.w, s.bd, {k.area.x, k.area.y}, {k.area.w, k.area.h}, 1, 2));
    }
    CHECK(found == 2);
    // And the AI does not plant it up: the woodcutter wants more trees than it has, none of them goes onto kept ground
    for (i32 y = 0; y < s.w.size.y; ++y)
        for (i32 x = 0; x < s.w.size.x; ++x)
            if (s.w.at(x, y).terrain == sim::Terrain::Forest) s.w.at(x, y).terrain = sim::Terrain::Grass;
    s.w.buildings[h].efficiency = 0;
    sim::aiKeptGround(s.w, sd, 2, kept);
    REQUIRE(!kept.empty());
    sim::AiState st;
    int planted = 0;
    for (const sim::Command& c : aiRound(s.w, sd, st))
        if (const auto* p = std::get_if<sim::PlantForest>(&c)) {
            ++planted;
            for (const sim::AiKept& k : kept) CHECK_FALSE((p->tile.x >= k.area.x && p->tile.x < k.area.right() && p->tile.y >= k.area.y && p->tile.y < k.area.bottom()));
        }
    CHECK(planted > 0);
}

namespace {
// Four islands: home (1) in the northwest, B (2) next to it, C (3) south of B, D (4) far in the east. The settlers of party 2
// miss kites, and safflower grows on all three of the others. Parties 1 and 3 are there to be faster.
struct Archipelago {
    sim::World w = makeFlatWorld(150, 64, sim::Terrain::Water);
    sim::BuildingDefs bd = seaDefs().buildingDefs();
    const sim::SimDefs sd = seaDefs().simDefs();
    u16 ship = 0;
    explicit Archipelago(u32 homeGrows = grows({"grain", "wool"})) {
        const IRect box[4] = {{2, 3, 36, 24}, {46, 3, 32, 24}, {46, 36, 32, 24}, {110, 3, 32, 24}};
        w.islands.resize(4);
        for (u8 k = 0; k < 4; ++k) {
            landBlock(w, box[k], static_cast<u8>(k + 1));
            w.islands[k].id = static_cast<u8>(k + 1);
            w.islands[k].name = std::string(1, static_cast<char>('A' + k));
            w.islands[k].bbox = box[k];
            w.islands[k].fertilityMask = k == 0 ? homeGrows : grows({"tobacco", "sugar", "safflower"});
        }
        sim::initEconomy(w, seaDefs().population());
        w.player(1).kind = sim::PlayerKind::Human;
        w.player(2).kind = w.player(3).kind = sim::PlayerKind::Ai;
        w.player(2).money = 100000;
        w.player(2).peakResidents.fill(1000);
        w.aiState(3).nextThink = ~u64{0}; // party 3 only stands there
        REQUIRE(sim::placeBuilding(w, bd, seaDef("kontor"), {10, 12}, 1, 2) != 0);
        const sim::BuildingHandle h = sim::placeBuilding(w, bd, seaDef("house"), {14, 9}, 1, 2);
        REQUIRE(h != 0);
        w.buildings[h].tier = 1;
        w.buildings[h].residents = 100;
        const sim::BuildingHandle h2 = sim::placeBuilding(w, bd, seaDef("house"), {17, 9}, 1, 2); // the normal AI wants two full houses
        REQUIRE(h2 != 0);
        w.buildings[h2].tier = 1;
        w.buildings[h2].residents = 100;
        const sim::BuildingHandle pier = sim::placePierNextTo(w, bd, {2, 12}, {1, 1}, 1, seaDef("pier"), 2);
        REQUIRE(pier != 0);
        ship = sim::spawnShip(w, sd.ships, 0, {42, 14}, 0, 2);
        REQUIRE(ship != 0);
        sim::NavScratch nav;
        sim::orderMove(w, bd, sd.ships, sd.navDef(), ship, w.buildings[pier].origin, nav);
        for (int t = 0; t < 1000 && w.ships[ship - 1].state == sim::ShipState::Moving; ++t) sim::updateShips(w, bd, sd.ships);
        REQUIRE(sim::dockedIsland(w, bd, w.ships[ship - 1]) == 1);
        w.city(1, 2).stock[static_cast<usize>(seaGood("wood"))] = 90;
        w.city(1, 2).stock[static_cast<usize>(seaGood("tools"))] = 20;
    }
    // A trading post in the west of the island, which leaves enough ground in the east for one more
    void settle(u8 island, u8 player) {
        const IRect& b = w.islands[island - 1].bbox;
        REQUIRE(sim::placeBuilding(w, bd, seaDef("kontor"), {b.x + (player == 1 ? 1 : 5), b.y + (player == 1 ? 3 : 16)}, island, player) != 0);
    }
    void loadCargo() {
        for (const sim::GoodAmount& g : seaDefs().ai().expansion[1].cargo) sim::loadHold(w.ships[ship - 1], sd.ships[0], g.first, g.second);
        REQUIRE(sim::holdHas(w.ships[ship - 1], seaDefs().ai().expansion[1].cargo));
    }
    // Where does the AI want to go?
    u8 target(u64 blocked = 0) {
        sim::AiState st;
        st.sea.failedMask = blocked;
        aiRound(w, sd, st);
        CHECK(st.sea.phase == sim::AiSeaPhase::Loading);
        return st.sea.island;
    }
};

const sim::MoveShip* moveIn(const std::vector<sim::Command>& cmds) {
    for (const sim::Command& c : cmds)
        if (const auto* m = std::get_if<sim::MoveShip>(&c)) return m;
    return nullptr;
}
} // namespace

TEST_CASE("ai sea: a colony goes to an empty island first, and to the one with the fewest parties if there is none (Devlog 103)") {
    SUBCASE("nobody anywhere: the nearest") {
        Archipelago a;
        CHECK(a.target() == 2);
    }
    SUBCASE("the near one is taken, by the person or by another AI") {
        for (const u8 who : {u8{1}, u8{3}}) {
            Archipelago a;
            a.settle(2, who);
            CHECK(a.target() == 3);
            a.settle(3, who == 1 ? 3 : 1);
            CHECK(a.target() == 4);                 // far away, but empty
            CHECK(a.target(u64{1} << 4) == 2);      // blocked: then with one other, the nearer of the two
        }
    }
    SUBCASE("none is empty: the one with the fewest") {
        Archipelago a;
        a.settle(2, 1);
        a.settle(2, 3);
        a.settle(3, 1);
        a.settle(4, 1);
        a.settle(4, 3);
        CHECK(a.target() == 3);
    }
    SUBCASE("natives are no party") {
        Archipelago a;
        a.w.player(8).kind = sim::PlayerKind::Neutral;
        REQUIRE(sim::placeBuilding(a.w, a.bd, seaDef("village_north"), {60, 8}, 2, 8) != 0);
        CHECK(a.target() == 2);
    }
    SUBCASE("an empty island that helps less is no better") {
        Archipelago a(0); // nothing grows at home: bread, cloth and kites are missing
        a.w.islands[1].fertilityMask = grows({"grain", "wool", "safflower"});
        a.w.islands[2].fertilityMask = a.w.islands[3].fertilityMask = grows({"grain"});
        a.settle(2, 1);
        CHECK(a.target() == 2);
    }
}

TEST_CASE("ai sea: a ship turns aside to an empty island when somebody else was faster (Devlog 103)") {
    for (const sim::AiSeaPhase phase : {sim::AiSeaPhase::Loading, sim::AiSeaPhase::Sailing, sim::AiSeaPhase::Founding}) {
        CAPTURE(static_cast<int>(phase));
        Archipelago a;
        a.loadCargo();
        sim::AiState st;
        st.sea.phase = phase;
        st.sea.island = 2;
        st.sea.origin = {60, 12};
        if (phase != sim::AiSeaPhase::Loading) {
            sim::NavScratch nav;
            sim::orderMove(a.w, a.bd, a.sd.ships, a.sd.navDef(), a.ship, {44, 14}, nav);
            REQUIRE(a.w.ships[a.ship - 1].state == sim::ShipState::Moving);
            sim::AiState quiet = st;
            if (phase == sim::AiSeaPhase::Sailing) {
                CHECK(moveIn(aiRound(a.w, a.sd, quiet)) == nullptr); // the island is still empty: straight on
                CHECK(quiet.sea.island == 2);
            }
        }
        a.settle(2, 3);
        const std::vector<sim::Command> cmds = aiRound(a.w, a.sd, st);
        CHECK(st.sea.island == 3);
        CHECK(st.sea.phase == sim::AiSeaPhase::Sailing);
        const sim::MoveShip* move = moveIn(cmds);
        REQUIRE(move);
        CHECK(move->target.y >= 34); // towards C
        // It gets there and stays with it
        a.w.aiState(2) = st;
        std::vector<sim::PlayerCommand> all;
        for (const sim::Command& c : cmds) all.push_back({2, c});
        sim::step(a.w, a.sd, all);
        for (int t = 0; t < 3000 && a.w.city(3, 2).kontor == 0; ++t) sim::step(a.w, a.sd, sim::kNoCommands);
        CHECK(a.w.city(3, 2).kontor != 0);
        CHECK(a.w.city(2, 2).kontor == 0);
    }
    // Everywhere else it is as full: no reason to turn round
    Archipelago a;
    a.loadCargo();
    for (const u8 island : {u8{2}, u8{3}, u8{4}}) a.settle(island, 3);
    sim::AiState st;
    st.sea.phase = sim::AiSeaPhase::Loading;
    st.sea.island = 2;
    CHECK(moveIn(aiRound(a.w, a.sd, st)));
    CHECK(st.sea.island == 2);
    CHECK(st.sea.failedMask == 0);
}

TEST_CASE("ai sea: two AIs from cold islands get a warm one each (large map, Devlog 103)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    REQUIRE(defs.loadIslands(std::string(kDefsDir) + "/islands_512.json"));
    const sim::SimDefs sd = defs.simDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    sim::MatchSetup m = sim::defaultMatch(sd, true, defs.mapgen());
    REQUIRE(m.opponents.size() == 1);
    m.opponents = {{3, m.opponents[0].profile}, {5, m.opponents[0].profile}};
    REQUIRE(sim::setupMatch(w, sd, m, seaDef("kontor"), seaDef("pier")) == 2);
    auto colonyOf = [&](u8 player, u8 home) {
        for (const sim::Island& isl : w.islands)
            if (isl.id != home && isl.city(player).kontor != 0) return isl.id;
        return u8{0};
    };
    for (u64 t = 0; t < 60 * sim::kTicksPerMinute && (colonyOf(2, 3) == 0 || colonyOf(3, 5) == 0); ++t) sim::step(w, sd, sim::kNoCommands);
    const u8 first = colonyOf(2, 3), second = colonyOf(3, 5);
    MESSAGE("sea: colonies on islands " << int{first} << " and " << int{second} << " after " << w.tick / sim::kTicksPerMinute << " min");
    CHECK(first != 0);
    CHECK(second != 0);
    CHECK(first != second);
}

namespace {
// Party 2 of the archipelago with a colony on B (2): its settlers want cloth and bread, grain and wool grow on the other islands
// only. A second ship is optional. The ship in the constructor is on the route between the two and lies at home.
struct Fleet : Archipelago {
    i32 cloth = seaGood("cloth"), bread = seaGood("bread"), wood = seaGood("wood"), tools = seaGood("tools");
    u16 yard = seaDef("shipyard");
    Fleet() : Archipelago(grows({"tobacco", "sugar", "safflower"})) {
        for (usize k = 1; k < 4; ++k) w.islands[k].fertilityMask = grows({"grain", "wool"});
        colony(2);
        const sim::TradeRoute r = sim::aiRoute(w, sd, 2, 1, 2, ship);
        REQUIRE(sim::validateRoute(w, sd, ship, r));
        w.ships[ship - 1].route = r;
        w.aiState(2).profile = {2, 2, 2};
        w.aiState(2).sea.phase = sim::AiSeaPhase::Trading;
        w.aiState(2).sea.island = 2;
    }
    void colony(u8 island) {
        const IRect& b = w.islands[island - 1].bbox;
        REQUIRE(sim::placeBuilding(w, bd, seaDef("kontor"), {b.x + 2, b.y + 10}, island, 2) != 0);
        REQUIRE(sim::placePierNextTo(w, bd, {b.x, b.y + 11}, {1, 1}, island, seaDef("pier"), 2) != 0);
    }
    i32& at(u8 island, i32 good) { return w.city(island, 2).stock[static_cast<usize>(good)]; }
    void jam() { at(2, cloth) = at(2, bread) = 160; at(1, cloth) = at(1, bread) = 0; }
    int yards() const { return standingOn(w, 1, yard); }
    std::vector<sim::Command> round(const sim::SimDefs& d, sim::AiState* out = nullptr) {
        sim::AiState st = w.aiState(2);
        std::vector<sim::Command> c = aiRound(w, d, st);
        if (out) *out = st;
        return c;
    }
    std::vector<sim::Command> round() { return round(sd); }
};
} // namespace

TEST_CASE("ai sea: a jam in the colony builds a shipyard, and nothing less does (Devlog 108)") {
    { // Goods pile up overseas, home is out of them, wood and tools are there
        Fleet f;
        f.jam();
        CHECK(countDef(f.round(), f.yard) == 1);
    }
    { // Nothing piles up
        Fleet f;
        CHECK(countDef(f.round(), f.yard) == 0);
    }
    { // Home has enough
        Fleet f;
        f.jam();
        f.at(1, f.cloth) = f.at(1, f.bread) = 40;
        CHECK(countDef(f.round(), f.yard) == 0);
    }
    { // A ship without work can take it
        Fleet f;
        f.jam();
        REQUIRE(sim::spawnShip(f.w, f.sd.ships, 0, {42, 20}, 0, 2) != 0);
        CHECK(countDef(f.round(), f.yard) == 0);
    }
    { // Easy waits for a larger pile (Devlog 109)
        for (const i32 pile : {60, 160}) {
            Fleet f;
            f.jam();
            f.at(2, f.cloth) = f.at(2, f.bread) = pile;
            f.w.ships[f.ship - 1].route.next = 0; // on its way home: it takes none of the pile now
            CHECK(countDef(f.round(), f.yard) == 1);
            f.w.aiState(2).profile = {1, 1, 1};
            CHECK(countDef(f.round(), f.yard) == (pile >= 100 ? 1 : 0));
        }
    }
    { // An AI whose defs turn it off never builds one
        Fleet f;
        f.jam();
        sim::AiDef ai = seaDefs().ai();
        ai.expansion[1].shipBacklog = 0;
        sim::SimDefs off = f.sd;
        off.ai = &ai;
        CHECK(countDef(f.round(off), f.yard) == 0);
    }
    { // Too little wood: it is saved for the yard, the houses wait. Without a jam they are built with it.
        for (const bool jam : {true, false}) {
            Fleet f;
            if (jam) f.jam();
            f.at(1, f.wood) = 10;
            sim::AiDef ai = seaDefs().ai();
            sim::AiRule house{seaDef("house"), 1, 1, 0};
            house.where = sim::AiRule::Where::Home;
            ai.rules.push_back(house);
            std::erase_if(ai.rules, [&](const sim::AiRule& r) { return r.where != sim::AiRule::Where::Any && r.def != house.def; });
            sim::SimDefs sd = f.sd;
            sd.ai = &ai;
            const std::vector<sim::Command> cmds = f.round(sd);
            CHECK(countDef(cmds, f.yard) == 0);
            CHECK((countDef(cmds, house.def) > 0) == !jam);
        }
    }
}

TEST_CASE("ai sea: the shipyard stands on the open sea, one ship at a time leaves it and gets a route with imports only (Devlog 108)") {
    Fleet f;
    int open = 0, second = 0;
    for (u64 t = 0; t < 40 * sim::kTicksPerMinute && second == 0; ++t) {
        f.at(2, f.cloth) = f.at(2, f.bread) = 160;
        f.at(1, f.wood) = std::max(f.at(1, f.wood), 40);
        if (f.w.ships.size() > 1) f.at(1, f.cloth) = f.at(1, f.bread) = 0; // two houses do not use up what a ship brings
        sim::step(f.w, f.sd, sim::kNoCommands);
        for (usize i = 1; i < f.w.buildings.size(); ++i)
            if (const sim::Building& b = f.w.buildings[i]; b.alive && b.def == f.yard) {
                open = std::max(open, static_cast<int>(b.residents));
                const IVec2 slip = sim::waterNextTo(f.w, b.origin, sim::footprintOf(f.bd, b));
                CHECK(sim::openSea(f.w)[static_cast<usize>(slip.y * f.w.size.x + slip.x)] != 0);
            }
        if (f.w.ships.size() > 1 && f.w.ships[1].route.active) second = 2;
    }
    CHECK(f.yards() == 1);
    CHECK(open == 1); // never two orders
    REQUIRE(second == 2);
    CHECK(f.w.ships[0].route.active);
    const sim::TradeRoute& r = f.w.ships[1].route;
    REQUIRE(r.stops.size() == 2);
    CHECK(r.stops[1].island == 2);
    CHECK_FALSE(r.stops[0].goods.empty());
    for (const sim::GoodAmount& g : r.stops[0].goods) CHECK(g.second < 0); // no building material: the first ship brings that
}

TEST_CASE("ai sea: a lake is no place for a shipyard (Devlog 108)") {
    SeaWorld s;
    for (i32 y = 14; y < 18; ++y)
        for (i32 x = 18; x < 22; ++x) {
            s.w.at(x, y).terrain = sim::Terrain::Water;
            s.w.at(x, y).island = 0;
        }
    std::vector<IVec2> sites;
    sim::freeSeaSites(s.w, s.bd, seaDef("shipyard"), 1, 2, {10, 12}, 1000, sites);
    REQUIRE(!sites.empty());
    for (const IVec2 at : sites) CHECK(sim::footprintDistance(at, {3, 2}, {18, 14}, {4, 4}) > 1);
    sim::freeSeaSites(s.w, s.bd, seaDef("shipyard"), 1, 2, {10, 12}, 3, sites);
    CHECK(sites.size() == 3);
}

TEST_CASE("ai sea: a second colony when the first is full and sends too little (Devlog 108)") {
    const sim::AiDef& ai = seaDefs().ai();
    REQUIRE(ai.expansion[1].maxColonies == 2);
    enum class Case { Wanted, NoShip, Jam, Young, Barren, Two };
    for (const Case c : {Case::Wanted, Case::NoShip, Case::Jam, Case::Young, Case::Barren, Case::Two}) {
        CAPTURE(static_cast<int>(c));
        Fleet f;
        if (c != Case::NoShip) { // a free one at the pier
            sim::Ship free = f.w.ships[f.ship - 1];
            free.route = {};
            f.w.ships.push_back(free);
        }
        for (const i32 g : {f.wood, f.tools, seaGood("bricks")}) f.at(2, g) = 100; // nothing waits for material
        f.at(1, f.wood) = f.at(1, f.tools) = 90;
        f.w.tick = u64{ai.economy[1].thinkTicks} * 8 * 100;
        if (c == Case::Young) f.w.buildings[f.w.city(2, 2).kontor].builtTick = static_cast<u32>(f.w.tick);
        if (c == Case::Jam) f.jam();
        if (c == Case::Barren) f.w.islands[2].fertilityMask = f.w.islands[3].fertilityMask = 0;
        if (c == Case::Two) f.colony(3);
        sim::AiState st;
        const std::vector<sim::Command> cmds = f.round(f.sd, &st);
        CHECK((st.sea.phase == sim::AiSeaPhase::Loading) == (c == Case::Wanted));
        if (c == Case::Wanted) CHECK(st.sea.island == 3);
        CHECK(countDef(cmds, f.yard) == (c == Case::NoShip ? 1 : 0));
    }
}

TEST_CASE("ai sea: the second colony gets its own ship and route while the first goes on; a save in between continues alike (Devlog 108)") {
    Fleet f;
    sim::Ship free = f.w.ships[f.ship - 1];
    free.route = {};
    f.w.ships.push_back(free);
    f.w.aiState(2).sea.phase = sim::AiSeaPhase::Loading;
    f.w.aiState(2).sea.island = 3;
    f.at(1, f.wood) = f.at(1, f.tools) = 90;
    bool saved = false;
    sim::World copy;
    u64 at = 0;
    for (u64 t = 0; t < 15 * sim::kTicksPerMinute; ++t) {
        sim::step(f.w, f.sd, sim::kNoCommands);
        CHECK(f.w.ships[0].route.active);
        if (saved || f.w.aiState(2).sea.phase != sim::AiSeaPhase::Sailing) continue;
        saved = true;
        at = t;
        const data::SaveDefs saveDefs = seaDefs().saveDefs();
        data::SaveMeta meta;
        const nlohmann::json doc = data::worldToJson(f.w, saveDefs, meta);
        REQUIRE(data::worldFromJson(doc, saveDefs, copy, meta) == data::LoadError::None);
        REQUIRE(sim::worldHash(copy) == sim::worldHash(f.w));
    }
    REQUIRE(saved);
    REQUIRE(f.w.city(3, 2).kontor != 0);
    CHECK(f.w.ships[1].route.active);
    CHECK(f.w.ships[1].route.stops[1].island == 3);
    CHECK(f.w.ships[0].route.stops[1].island == 2);
    for (u64 t = at + 1; t < 15 * sim::kTicksPerMinute; ++t) sim::step(copy, f.sd, sim::kNoCommands);
    CHECK(sim::worldHash(copy) == sim::worldHash(f.w));
}

TEST_CASE("ai sea: two colonies alike both send their goods home (Devlog 108)") {
    Fleet f;
    f.colony(3);
    for (const u8 island : {u8{2}, u8{3}}) {
        const sim::TradeRoute r = sim::aiRoute(f.w, f.sd, 2, 1, island, f.ship);
        CHECK(amountAt(r.stops[1], "cloth") > 0);
        CHECK(amountAt(r.stops[1], "bread") > 0);
    }
}

TEST_CASE("ai sea: a failed second voyage brings the ship home and leaves the first colony alone (Devlog 108)") {
    Fleet f;
    const u16 no = sim::spawnShip(f.w, f.sd.ships, 0, {42, 30}, 0, 2);
    REQUIRE(no != 0);
    f.w.tick = 100000;
    f.w.ships[no - 1].noPath = true;
    f.w.aiState(2).sea = {};
    f.w.aiState(2).sea.phase = sim::AiSeaPhase::Sailing;
    f.w.aiState(2).sea.island = 3;
    f.w.aiState(2).sea.since = f.w.tick;
    sim::AiState st;
    f.round(f.sd, &st);
    CHECK(st.sea.phase == sim::AiSeaPhase::Idle);
    CHECK((st.sea.failedMask & (u64{1} << 3)) != 0);
    f.w.aiState(2) = st;
    f.w.ships[no - 1].noPath = false;
    f.w.tick += 1000; // the next round
    bool home = false;
    for (const sim::Command& c : f.round())
        if (const auto* m = std::get_if<sim::MoveShip>(&c)) { CHECK(m->ship == no); home = true; }
    CHECK(home);
    CHECK(f.w.ships[f.ship - 1].route.active);
}

TEST_CASE("ai sea: the easy AI founds one colony, once its town has grown (Devlog 109)") {
    // Eight full houses at home. Whether it goes to sea depends on the number of houses, then on how many of them are full.
    enum class Case { Sails, SmallTown, NotFull };
    for (const Case c : {Case::Sails, Case::SmallTown, Case::NotFull}) {
        CAPTURE(static_cast<int>(c));
        Archipelago a;
        const u16 house = seaDef("house");
        for (const IVec2 at : {IVec2{14, 6}, IVec2{17, 6}, IVec2{11, 6}, IVec2{11, 9}, IVec2{14, 18}, IVec2{17, 18}}) {
            const sim::BuildingHandle h = sim::placeBuilding(a.w, a.bd, house, at, 1, 2);
            REQUIRE(h != 0);
            a.w.buildings[h].tier = 1;
            a.w.buildings[h].residents = 100;
        }
        if (c == Case::NotFull) a.w.buildings.back().residents = 0;
        sim::AiDef ai = seaDefs().ai();
        REQUIRE(ai.expansion[0].triggerHouses == 8);
        ai.expansion[0].seaHouses = c == Case::SmallTown ? 9 : 8;
        sim::SimDefs sd = a.sd;
        sd.ai = &ai;
        sim::AiState st;
        st.profile = {1, 1, 1};
        aiRound(a.w, sd, st);
        CHECK((st.sea.phase == sim::AiSeaPhase::Loading) == (c == Case::Sails));
    }
    // Never a second colony, where the normal AI wants one: the case Wanted of the test above
    for (const u8 level : {u8{1}, u8{2}}) {
        Fleet f;
        f.w.aiState(2).profile = {level, level, level};
        sim::Ship free = f.w.ships[f.ship - 1];
        free.route = {};
        f.w.ships.push_back(free);
        for (const i32 g : {f.wood, f.tools, seaGood("bricks")}) f.at(2, g) = 100;
        f.at(1, f.wood) = f.at(1, f.tools) = 90;
        f.w.tick = u64{seaDefs().ai().economy[1].thinkTicks} * 8 * 100;
        sim::AiState st;
        f.round(f.sd, &st);
        CHECK((st.sea.phase == sim::AiSeaPhase::Loading) == (level == 2));
    }
}

TEST_CASE("ai sea: acceptance — the easy AI leaves a home without grain and wool and comes to settlers (default map, Devlog 109)") {
    const sim::SimDefs sd = seaDefs().simDefs();
    sim::World w;
    sim::generateWorld(w, seaDefs().mapgen());
    sim::initEconomy(w, seaDefs().population());
    sim::MatchSetup m = sim::defaultMatch(sd, true, seaDefs().mapgen());
    REQUIRE(m.opponents.size() == 1);
    m.opponents[0] = {2, {1, 1, 1}}; // Suedgold: tobacco, sugar cane, safflower
    REQUIRE(sim::setupMatch(w, sd, m, seaDef("kontor"), seaDef("pier")) == 1);
    u64 settlers = 0;
    for (u64 t = 0; t < 90 * sim::kTicksPerMinute && !settlers; ++t) {
        sim::step(w, sd, sim::kNoCommands);
        if (t % 10 == 0 && std::any_of(w.buildings.begin() + 1, w.buildings.end(), [](const sim::Building& b) { return b.alive && b.owner == 2 && b.tier >= 1 && b.residents > 0; })) settlers = w.tick;
    }
    MESSAGE("easy, warm home: colony on island " << int{w.aiState(2).sea.island} << ", first settler at minute " << settlers / sim::kTicksPerMinute);
    CHECK(settlers > 0);
    CHECK(w.ships[1].route.active);
}
