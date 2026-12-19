// The smokehouse (Devlog 087): fish and wood become smoked fish. Helpers: test_common.h.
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

// The test defs plus a fisher that needs no coast (2 fish a trip like the real one) and the real smokehouse, free from the start.
struct SmokeDefs {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    u16 fisher = 0, smokehouse = 0;
    i32 smoked = -1;
    SmokeDefs() {
        // Carts and woodcutter as in buildings.json: with 2 a trip and 10 wood a minute the two carts of the test trading post
        // spend their day on wood, and the houses starve for logistics, not for fish
        defs[kKontor].cartCapacity = 4;
        defs[kHouse].cartCapacity = 4;
        defs[kWoodcutter].production.cycleTicks = 214;
        sim::BuildingDef f = defs[kWoodcutter];
        f.id = "fisher_inland";
        f.resource = {};
        f.production.outputGood = gFish;
        f.production.outputAmount = 2;
        f.production.cycleTicks = 240;
        f.buffer = 8;
        defs.push_back(f);
        fisher = static_cast<u16>(defs.size() - 1);
        sim::BuildingDef s = realDef("smokehouse");
        s.reqTier = -1;
        defs.push_back(s);
        smokehouse = static_cast<u16>(defs.size() - 1);
        smoked = s.production.outputGood;
    }
};

// Smoked fish anywhere: island stock, the buffer of the smokehouse, on carts. Nobody uses it up yet.
i32 smokedInWorld(const sim::World& w, i32 good, sim::BuildingHandle smokehouse) {
    i32 n = w.islands[0].city(1).stock[static_cast<usize>(good)] + w.buildings[smokehouse].outStock;
    for (const sim::Cart& c : w.carts)
        if (c.good == good) n += c.amount;
    return n;
}
} // namespace

TEST_CASE("smokehouse: defs — recipe, unlocked at 50 pioneers, no tools, anywhere inland (Devlog 087)") {
    const data::Defs& defs = realDefs();
    const sim::BuildingDef& d = realDef("smokehouse");
    REQUIRE(d.production.inputs.size() == 2);
    CHECK(d.production.inputs[0] == sim::GoodAmount{defs.goodIndex("fish"), 1});
    CHECK(d.production.inputs[1] == sim::GoodAmount{defs.goodIndex("wood"), 1});
    CHECK(d.production.outputGood == defs.goodIndex("smoked_fish"));
    CHECK(d.production.outputAmount == 2);
    CHECK(d.production.cycleTicks == 480); // 2.5 a minute
    CHECK(d.reqTier == 0);
    CHECK(d.reqResidents == 50);
    for (const sim::GoodAmount& m : d.cost.materials) {
        CHECK(m.first != defs.goodIndex("tools"));
        CHECK(m.first != defs.goodIndex("bricks"));
    }
    CHECK_FALSE(d.coast);
    // New buildings go to the end of buildings.json (the AI keeps def numbers): after everything older, before the villages
    const int idx = defs.buildingIndex("smokehouse");
    CHECK(idx > defs.buildingIndex("toolsmith"));
    for (usize i = 0; i < static_cast<usize>(idx); ++i) CHECK_FALSE(defs.buildings()[i].village.active);
    CHECK(defs.goodIndex("smoked_fish") == defs.goodIndex("bread") + 1);
}

TEST_CASE("smokehouse: one fish and one wood give two smoked fish after 480 ticks, without either it waits (Devlog 087)") {
    const SmokeDefs sd;
    for (const bool withWood : {true, false}) {
        CAPTURE(withWood);
        sim::World w = makeFlatWorld(40, 12);
        REQUIRE(place1(w, sd.defs, kKontor, {1, 1}, 1) == 1);
        for (i32 x = 4; x <= 9; ++x) placeRoad(w, sd.defs, {x, 3});
        const sim::BuildingHandle s = place1(w, sd.defs, sd.smokehouse, {6, 4}, 1);
        REQUIRE(s != 0);
        w.buildings[s].inStock[0] = 1;                // fish
        w.buildings[s].inStock[1] = withWood ? 1 : 0; // wood
        run(w, sd.defs, 470);
        CHECK(smokedInWorld(w, sd.smoked, s) == 0);
        run(w, sd.defs, 60);
        if (withWood) {
            CHECK(smokedInWorld(w, sd.smoked, s) == 2);
            CHECK(w.buildings[s].inStock[0] == 0);
            CHECK(w.buildings[s].inStock[1] == 0);
        } else {
            CHECK(smokedInWorld(w, sd.smoked, s) == 0);
            CHECK(w.buildings[s].status == sim::WorkStatus::MissingInput);
            CHECK(w.buildings[s].inStock[0] == 1); // nothing is used up while it waits
        }
    }
}

TEST_CASE("smokehouse: with fish to spare the houses stay fed and the smokehouse works; no smoked fish is lost (Devlog 087)") {
    const SmokeDefs sd;
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs simDefs{sd.defs, &pop};
    sim::World w = makeFlatWorld(40, 14);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, sd.defs, kKontor, {1, 1}, 1) == 1);
    for (i32 x = 4; x <= 19; ++x) placeRoad(w, sd.defs, {x, 3});
    // Below the road three fishers and the smokehouse right beside the fish, above it four pioneer houses; the woodcutter below
    // the trading post on a road of its own
    std::vector<sim::BuildingHandle> fishers;
    for (const i32 x : {4, 7, 10}) fishers.push_back(place1(w, sd.defs, sd.fisher, {x, 4}, 1));
    placeRoad(w, sd.defs, {2, 4});
    w.at(2, 9).terrain = sim::Terrain::Forest;
    const sim::BuildingHandle wc = place1(w, sd.defs, kWoodcutter, {1, 5}, 1);
    const sim::BuildingHandle s = place1(w, sd.defs, sd.smokehouse, {13, 4}, 1);
    std::vector<sim::BuildingHandle> houses;
    for (const i32 x : {4, 7, 10, 13}) houses.push_back(place1(w, sd.defs, kHouse, {x, 1}, 1));
    for (const sim::BuildingHandle f : fishers) REQUIRE(f != 0);
    REQUIRE(wc != 0);
    REQUIRE(s != 0);
    for (const sim::BuildingHandle h : houses) {
        REQUIRE(h != 0);
        w.buildings[h].residents = 8; // 4 x 8 x 0.25 = 8 fish a minute, the fishers make 15, the smokehouse takes 1.25
        w.buildings[h].needStock[0] = 4;
    }

    // Count the cycles of the smokehouse: each one has to show up as two smoked fish somewhere
    i32 cycles = 0, before = 0;
    u32 lastProgress = 0;
    i32 hungryTicks = 0;
    for (int t = 1; t <= 9000; ++t) {
        sim::step(w, simDefs, sim::kNoCommands);
        const sim::Building& b = w.buildings[s];
        if (b.progress < lastProgress) ++cycles;
        lastProgress = b.progress;
        const i32 now = smokedInWorld(w, sd.smoked, s);
        REQUIRE(now >= before); // nobody uses it up, and nothing goes missing on the way
        before = now;
        if (t > 1200)
            for (const sim::BuildingHandle h : houses) hungryTicks += w.buildings[h].needStock[0] == 0 ? 1 : 0;
    }
    MESSAGE("smokehouse: " << cycles << " cycles, " << before << " smoked fish, houses without fish for " << hungryTicks << " house ticks");
    CHECK(cycles >= 10); // 15 minutes at 48 s a cycle would be 18; it has to wait for its first inputs
    CHECK(before == 2 * cycles);
    for (const sim::BuildingHandle h : houses) CHECK(w.buildings[h].residents == 8);
    CHECK(hungryTicks < 4 * 200); // never long enough for anybody to move out
    CHECK(w.islands[0].city(1).stock[static_cast<usize>(sd.smoked)] > 0); // the trading post carts take it home
}

TEST_CASE("smokehouse: locked below 50 pioneers, free for good from then on (Devlog 087)") {
    const sim::BuildingDef& d = realDef("smokehouse");
    sim::World w = makeFlatWorld(20, 10);
    w.player(1).peakResidents[0] = 49;
    CHECK_FALSE(sim::unlocked(w, d, 1));
    w.player(1).peakResidents[0] = 50;
    CHECK(sim::unlocked(w, d, 1));
    CHECK_FALSE(sim::unlocked(w, d, 2)); // every party counts for itself
}
