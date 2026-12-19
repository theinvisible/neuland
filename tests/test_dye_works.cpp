// Dye works (Devlog 093): cloth and safflower become dyed cloth. Cloth is a need of the houses and an input at the same time; as
// with fish and the smokehouse (Devlog 087) the houses have no priority. Helpers: test_common.h.
#include "test_common.h"

namespace {
const data::Defs& realDefs() {
    static data::Defs d = [] {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        return defs;
    }();
    return d;
}

const sim::BuildingDef& realDef(const char* id) {
    const data::Defs& d = realDefs();
    const int i = d.buildingIndex(id);
    REQUIRE(i >= 0);
    return d.buildings()[static_cast<usize>(i)];
}

i32 good(const char* id) {
    const int g = realDefs().goodIndex(id);
    REQUIRE(g >= 0);
    return g;
}

// The test defs plus the real weaver, dye works, safflower farm and field, free from the start and without cost. Carts as in
// buildings.json (see SmokeDefs in test_smokehouse.cpp: with 2 a trip the trading post carts cannot keep up).
struct DyeDefs {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    u16 weaver = 0, dye = 0, farm = 0, field = 0;
    DyeDefs() {
        defs[kKontor].cartCapacity = 4;
        defs[kHouse].cartCapacity = 4;
        auto add = [&](const char* id) {
            sim::BuildingDef d = realDef(id);
            d.reqTier = -1;
            d.cost = {};
            defs.push_back(d);
            return static_cast<u16>(defs.size() - 1);
        };
        weaver = add("weaver");
        dye = add("dye_works");
        farm = add("farm_safflower");
        field = add("field_safflower");
        defs[farm].resource.buildingDefs = {field};
        defs[field].fieldFor = farm;
    }
};

// Dyed cloth anywhere: island stock, the buffer of the dye works, on carts. Nobody uses it up yet.
i32 dyedInWorld(const sim::World& w, sim::BuildingHandle dye) {
    const i32 g = good("dyed_cloth");
    i32 n = w.islands[0].city(1).stock[static_cast<usize>(g)] + w.buildings[dye].outStock;
    for (const sim::Cart& c : w.carts)
        if (c.good == g) n += c.amount;
    return n;
}

// Cycles of `h` while the world runs `ticks` more ticks; `each` runs before every tick
template <class F>
int cyclesOf(sim::World& w, const sim::SimDefs& sd, sim::BuildingHandle h, int ticks, F each) {
    int n = 0;
    u32 last = w.buildings[h].progress;
    for (int t = 0; t < ticks; ++t) {
        each(t);
        sim::step(w, sd, sim::kNoCommands);
        if (w.buildings[h].progress < last) ++n;
        last = w.buildings[h].progress;
    }
    return n;
}
} // namespace

TEST_CASE("dye works: defs — cloth and safflower into dyed cloth in 20 s, tools and bricks, any island, 100 settlers (Devlog 093)") {
    const data::Defs& defs = realDefs();
    const sim::BuildingDef& d = realDef("dye_works");
    REQUIRE(d.production.inputs.size() == 2);
    CHECK(d.production.inputs[0] == sim::GoodAmount{good("cloth"), 1});
    CHECK(d.production.inputs[1] == sim::GoodAmount{good("safflower"), 1});
    CHECK(d.production.outputGood == good("dyed_cloth"));
    CHECK(d.production.outputAmount == 1);
    CHECK(d.production.cycleTicks == 200);
    CHECK(d.carts >= 1);
    CHECK(d.reqTier == 1);
    CHECK(d.reqResidents == 100);
    CHECK(d.fertilityGood < 0); // on the cold and the warm islands
    CHECK_FALSE(d.coast);
    CHECK_FALSE(d.river);
    auto amount = [&](const char* g) {
        for (const sim::GoodAmount& m : d.cost.materials)
            if (m.first == good(g)) return m.second;
        return 0;
    };
    CHECK(amount("tools") == 2);
    CHECK(amount("bricks") == 8);
    CHECK_FALSE(defs.goods()[static_cast<usize>(good("dyed_cloth"))].fertility);
    CHECK(good("dyed_cloth") > good("paper")); // new goods go to the end
    // New buildings go to the end; only the villages come after them
    const int idx = defs.buildingIndex("dye_works");
    CHECK(idx > defs.buildingIndex("paper_mill"));
    for (usize i = static_cast<usize>(idx) + 1; i < defs.buildings().size(); ++i) CHECK(defs.buildings()[i].village.active);
    for (const sim::BuildingDef& b : defs.buildings())
        for (const sim::BuildingDef::Village::Good& g : b.village.goods) CHECK_FALSE((g.good == good("dyed_cloth") && g.sell));
    sim::World w = makeFlatWorld(20, 10);
    w.player(1).peakResidents[1] = 99;
    CHECK_FALSE(sim::unlocked(w, d, 1));
    w.player(1).peakResidents[1] = 100;
    CHECK(sim::unlocked(w, d, 1));
}

TEST_CASE("dye works: one cloth and one safflower give a dyed cloth after 200 ticks, without either it waits (Devlog 093)") {
    const DyeDefs dd;
    for (const int missing : {-1, 0, 1}) {
        CAPTURE(missing);
        sim::World w = makeFlatWorld(40, 12);
        REQUIRE(place1(w, dd.defs, kKontor, {1, 1}, 1) == 1);
        for (i32 x = 4; x <= 9; ++x) placeRoad(w, dd.defs, {x, 3});
        const sim::BuildingHandle d = place1(w, dd.defs, dd.dye, {6, 4}, 1);
        REQUIRE(d != 0);
        w.buildings[d].inStock[0] = missing == 0 ? 0 : 1; // cloth
        w.buildings[d].inStock[1] = missing == 1 ? 0 : 1; // safflower
        run(w, dd.defs, 190);
        CHECK(dyedInWorld(w, d) == 0);
        run(w, dd.defs, 30);
        if (missing < 0) {
            CHECK(dyedInWorld(w, d) == 1);
            CHECK(w.buildings[d].inStock[0] == 0);
            CHECK(w.buildings[d].inStock[1] == 0);
        } else {
            CHECK(dyedInWorld(w, d) == 0);
            CHECK(w.buildings[d].status == sim::WorkStatus::MissingInput);
            CHECK(w.buildings[d].inStock[1 - missing] == 1); // nothing is used up while it waits
        }
    }
}

TEST_CASE("dye works: with cloth to spare the houses keep their cloth and the dye works runs; no dyed cloth is lost (Devlog 093)") {
    const DyeDefs dd;
    sim::PopulationDef pop = makeTestPop();
    pop.advanceTicks = 1'000'000; // the houses stay pioneers, their cloth use stays the same
    const sim::SimDefs simDefs{dd.defs, &pop};
    sim::World w = makeFlatWorld(40, 14);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, dd.defs, kKontor, {1, 1}, 1) == 1);
    for (i32 x = 4; x <= 19; ++x) placeRoad(w, dd.defs, {x, 3});
    // Below the road two weavers and the dye works beside them, above it four pioneer houses
    const sim::BuildingHandle w1 = place1(w, dd.defs, dd.weaver, {4, 4}, 1);
    const sim::BuildingHandle w2 = place1(w, dd.defs, dd.weaver, {7, 4}, 1);
    const sim::BuildingHandle d = place1(w, dd.defs, dd.dye, {10, 4}, 1);
    std::vector<sim::BuildingHandle> houses;
    for (const i32 x : {4, 7, 10, 13}) houses.push_back(place1(w, dd.defs, kHouse, {x, 1}, 1));
    REQUIRE(w1 != 0);
    REQUIRE(w2 != 0);
    REQUIRE(d != 0);
    for (const sim::BuildingHandle h : houses) {
        REQUIRE(h != 0);
        w.buildings[h].residents = 8; // 4 x 8 x 0.25 = 8 cloth a minute; the weavers make 13, the dye works takes 3
        w.buildings[h].needStock[0] = 4;
        w.buildings[h].needStock[1] = 4;
    }
    sim::IslandCity& city = w.islands[0].city(1);
    // Wool, fish and safflower come by ship: the stock never runs dry
    auto refill = [&](int) {
        for (const i32 g : {good("wool"), static_cast<i32>(gFish), good("safflower")}) city.stock[static_cast<usize>(g)] = 40;
    };
    i32 before = 0, without = 0, cycles = 0, used = 0;
    u32 last = 0;
    std::vector<u16> had(houses.size(), 4);
    for (int t = 1; t <= 9000; ++t) {
        refill(t);
        sim::step(w, simDefs, sim::kNoCommands);
        if (w.buildings[d].progress < last) ++cycles;
        last = w.buildings[d].progress;
        const i32 now = dyedInWorld(w, d);
        REQUIRE(now >= before); // nobody uses it up, and nothing goes missing on the way
        before = now;
        for (usize k = 0; k < houses.size(); ++k) { // the houses really use their cloth
            const u16 cloth = w.buildings[houses[k]].needStock[1];
            if (cloth < had[k]) used += had[k] - cloth;
            had[k] = cloth;
        }
        if (t > 1200)
            for (const sim::BuildingHandle h : houses) without += w.buildings[h].needStock[1] == 0 ? 1 : 0;
    }
    MESSAGE("dye works: " << cycles << " cycles, " << before << " dyed cloth, houses used " << used << " cloth and were without it for "
                          << without << " house ticks");
    CHECK(used >= 100); // 8 a minute for 15 minutes
    CHECK(cycles >= 36); // 15 minutes at 20 s a cycle would be 45; it waits for its first inputs
    CHECK(before == cycles);
    for (const sim::BuildingHandle h : houses) CHECK(w.buildings[h].residents == 8);
    CHECK(without < 4 * 7800 / 50); // less than 2 % of the time
    CHECK(city.stock[static_cast<usize>(good("dyed_cloth"))] > 0); // the trading post carts take it home
}

TEST_CASE("dye works: works on a cold island with shipped safflower and on a warm one with shipped cloth (Devlog 093)") {
    const DyeDefs dd;
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs simDefs{dd.defs, &pop};
    SUBCASE("cold island: a weaver beside it, the safflower in the stock") {
        sim::World w = makeFlatWorld(40, 12);
        sim::initEconomy(w, pop);
        REQUIRE(place1(w, dd.defs, kKontor, {1, 1}, 1) == 1);
        for (i32 x = 4; x <= 12; ++x) placeRoad(w, dd.defs, {x, 3});
        REQUIRE(place1(w, dd.defs, dd.weaver, {4, 4}, 1) != 0);
        const sim::BuildingHandle d = place1(w, dd.defs, dd.dye, {7, 4}, 1);
        REQUIRE(d != 0);
        sim::IslandCity& city = w.islands[0].city(1);
        city.stock[static_cast<usize>(good("safflower"))] = 30;
        const int n = cyclesOf(w, simDefs, d, 6000, [&](int) { city.stock[static_cast<usize>(good("wool"))] = 30; });
        CHECK(n >= 24); // 10 minutes at 20 s are 30
        CHECK(city.stock[static_cast<usize>(good("safflower"))] < 30);
    }
    SUBCASE("warm island: a safflower farm with its fields beside it, the cloth in the stock") {
        sim::World w = makeFlatWorld(40, 12);
        sim::initEconomy(w, pop);
        w.islands[0].fertilityMask |= 1u << static_cast<u32>(good("safflower"));
        REQUIRE(place1(w, dd.defs, kKontor, {1, 1}, 1) == 1);
        for (i32 x = 4; x <= 14; ++x) placeRoad(w, dd.defs, {x, 3});
        REQUIRE(place1(w, dd.defs, dd.farm, {6, 4}, 1) != 0);
        for (i32 y = 6; y <= 8; ++y)
            for (i32 x = 4; x <= 7; ++x) REQUIRE(place1(w, dd.defs, dd.field, {x, y}, 1) != 0);
        const sim::BuildingHandle d = place1(w, dd.defs, dd.dye, {11, 4}, 1);
        REQUIRE(d != 0);
        sim::IslandCity& city = w.islands[0].city(1);
        city.stock[static_cast<usize>(gCloth)] = 40;
        const int n = cyclesOf(w, simDefs, d, 6000, [](int) {});
        CHECK(n >= 24); // the farm makes one every 19 s, the dye works needs one every 20 s
        CHECK(city.stock[static_cast<usize>(gCloth)] < 40);
    }
}
