// Alpaca farm, alpaca pasture and hatter (Devlog 088): alpaca wool becomes felt hats. Helpers: test_common.h.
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

// The test defs plus the real alpaca farm, pasture and hatter, free from the start. Their links to each other point at the real
// def numbers and are moved to the numbers here.
struct HatDefs {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    u16 farm = 0, pasture = 0, hatter = 0;
    i32 wool = -1, hats = -1;
    HatDefs() {
        for (const char* id : {"farm_alpaca", "alpaca_pasture", "hatter"}) {
            sim::BuildingDef d = realDef(id);
            d.reqTier = -1;
            d.cost = {}; // tests do not pay
            defs.push_back(d);
        }
        farm = static_cast<u16>(defs.size() - 3);
        pasture = static_cast<u16>(defs.size() - 2);
        hatter = static_cast<u16>(defs.size() - 1);
        defs[farm].resource.buildingDefs = {pasture};
        defs[pasture].fieldFor = farm;
        wool = defs[farm].production.outputGood;
        hats = defs[hatter].production.outputGood;
    }
};

// A good anywhere: island stock, output buffers, input buffers, on carts.
i32 inWorld(const sim::World& w, sim::BuildingDefs defs, i32 good) {
    i32 n = w.islands[0].city(1).stock[static_cast<usize>(good)];
    for (const sim::Building& b : w.buildings) {
        if (!b.alive || b.def >= defs.size()) continue;
        const sim::BuildingDef& d = defs[b.def];
        if (d.production.outputGood == good) n += b.outStock;
        for (usize k = 0; k < d.production.inputs.size() && k < sim::kMaxInputs; ++k)
            if (d.production.inputs[k].first == good) n += b.inStock[k];
    }
    for (const sim::Cart& c : w.carts)
        if (c.good == good) n += c.amount;
    return n;
}
} // namespace

TEST_CASE("felt hats: defs — alpaca farm with its own pasture, hatter, unlocked at 50 settlers, no tools (Devlog 088)") {
    const data::Defs& defs = realDefs();
    const sim::BuildingDef& farm = realDef("farm_alpaca");
    const sim::BuildingDef& pasture = realDef("alpaca_pasture");
    const sim::BuildingDef& hatter = realDef("hatter");
    const int wool = defs.goodIndex("alpaca_wool"), hats = defs.goodIndex("felt_hat");
    REQUIRE(wool >= 0);
    REQUIRE(hats >= 0);
    CHECK(wool != defs.goodIndex("wool"));
    CHECK_FALSE(defs.goods()[static_cast<usize>(wool)].fertility); // alpacas live on every island
    CHECK(farm.fertilityGood == -1);
    CHECK(farm.production.inputs.empty());
    CHECK(farm.production.outputGood == wool);
    CHECK(farm.production.cycleTicks == 185); // 3.2 a minute: one farm for one hatter
    REQUIRE(farm.resource.buildingDefs.size() == 1);
    CHECK(farm.resource.buildingDefs[0] == static_cast<u16>(defs.buildingIndex("alpaca_pasture")));
    CHECK(pasture.field);
    CHECK(pasture.fieldFor == defs.buildingIndex("farm_alpaca"));
    REQUIRE(hatter.production.inputs.size() == 1);
    CHECK(hatter.production.inputs[0] == sim::GoodAmount{wool, 1});
    CHECK(hatter.production.outputGood == hats);
    CHECK(hatter.production.outputAmount == 1);
    CHECK(hatter.production.cycleTicks == 185);
    for (const sim::BuildingDef* d : {&farm, &pasture, &hatter}) {
        CAPTURE(d->id);
        CHECK(d->reqTier == 1);
        CHECK(d->reqResidents == 50);
        for (const sim::GoodAmount& m : d->cost.materials) CHECK(m.first != defs.goodIndex("tools"));
    }
    // New buildings and goods go to the end (the AI and old saves keep their numbers); only the villages come after them
    const int last = defs.buildingIndex("hatter");
    CHECK(defs.buildingIndex("farm_alpaca") == last - 2);
    CHECK(defs.buildingIndex("alpaca_pasture") == last - 1);
    for (usize i = static_cast<usize>(last) + 1; i < defs.buildings().size(); ++i) CHECK(defs.buildings()[i].village.active);
    CHECK(wool == static_cast<int>(defs.goods().size()) - 2);
    CHECK(hats == static_cast<int>(defs.goods().size()) - 1);
}

TEST_CASE("felt hats: an alpaca pasture only goes next to an alpaca farm, and only alpaca pastures feed it (Devlog 088)") {
    const HatDefs hd;
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, hd.defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle grain = place1(w, hd.defs, kFarm, {6, 1}, 1);  // radius 3: x 3..10
    REQUIRE(grain != 0);
    CHECK(canPlace1(w, hd.defs, hd.pasture, {9, 0}) == sim::PlaceError::NoResourceOwner); // a farm, but not for alpacas
    const sim::BuildingHandle farm = place1(w, hd.defs, hd.farm, {13, 1}, 1);              // radius 3: x 10..17
    REQUIRE(farm != 0);
    CHECK(canPlace1(w, hd.defs, hd.pasture, {11, 0}) == sim::PlaceError::None);
    CHECK(canPlace1(w, hd.defs, hd.pasture, {13, 6}) == sim::PlaceError::NoResourceOwner); // 4 away
    // A grain field at 10 lies in reach of both farms; it counts for the grain farm, not for the alpacas
    const sim::Command field[1] = {sim::PlaceBuilding{kField, {10, 0}}};
    sim::step(w, hd.defs, field);
    REQUIRE(w.buildingAt(10, 0) != nullptr);
    CHECK(w.buildings[farm].efficiency == 0);
    CHECK(w.buildings[grain].efficiency > 0);
    const sim::Command pasture[1] = {sim::PlaceBuilding{hd.pasture, {11, 0}}};
    sim::step(w, hd.defs, pasture);
    CHECK(w.buildings[farm].efficiency == 100 / hd.defs[hd.farm].resource.tiles); // one pasture of twelve
}

TEST_CASE("felt hats: alpaca farm with 12 pastures and a hatter make hats on an island without wool; nothing is lost (Devlog 088)") {
    const HatDefs hd;
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs simDefs{hd.defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE((w.islands[0].fertilityMask & (1u << realDefs().goodIndex("wool"))) == 0);
    REQUIRE(place1(w, hd.defs, kKontor, {1, 1}, 1) == 1);
    for (i32 x = 4; x <= 14; ++x) placeRoad(w, hd.defs, {x, 3});
    const sim::BuildingHandle farm = place1(w, hd.defs, hd.farm, {6, 4}, 1); // 6..7 x 4..5, pastures up to 3 away
    const sim::BuildingHandle hatter = place1(w, hd.defs, hd.hatter, {12, 4}, 1);
    REQUIRE(farm != 0);
    REQUIRE(hatter != 0);

    // Without pastures the farm stands still
    run(w, simDefs, 400);
    CHECK(w.buildings[farm].efficiency == 0);
    CHECK(w.buildings[farm].status == sim::WorkStatus::NoResource);
    CHECK(inWorld(w, hd.defs, hd.wool) == 0);

    for (i32 y = 6; y <= 8; ++y)
        for (i32 x = 4; x <= 7; ++x) REQUIRE(place1(w, hd.defs, hd.pasture, {x, y}, 1) != 0);
    run(w, simDefs, 1);
    CHECK(w.buildings[farm].efficiency == 100);

    // Every cycle of the farm is one wool, every cycle of the hatter takes one and gives one hat: count them all
    i32 woolCycles = 0, hatCycles = 0;
    u32 farmLast = w.buildings[farm].progress, hatterLast = w.buildings[hatter].progress;
    for (int t = 1; t <= 9000; ++t) {
        sim::step(w, simDefs, sim::kNoCommands);
        const sim::Building& f = w.buildings[farm];
        const sim::Building& h = w.buildings[hatter];
        if (f.progress < farmLast) ++woolCycles;
        if (h.progress < hatterLast) ++hatCycles;
        farmLast = f.progress;
        hatterLast = h.progress;
        REQUIRE(inWorld(w, hd.defs, hd.hats) == hatCycles);
        // wool in the world plus the one in the hatter's work = what the farm made minus what the hatter finished
        REQUIRE(inWorld(w, hd.defs, hd.wool) + (h.progress > 0 ? 1 : 0) == woolCycles - hatCycles);
    }
    MESSAGE("alpaca farm: " << woolCycles << " wool, hatter: " << hatCycles << " hats, " << w.islands[0].city(1).stock[static_cast<usize>(hd.hats)]
                            << " in the stock");
    CHECK(woolCycles >= 45); // 15 minutes at 18.5 s a cycle are 48
    CHECK(hatCycles >= 40);  // it waits for its first wool
    CHECK(w.islands[0].city(1).stock[static_cast<usize>(hd.hats)] > 0); // the trading post carts take the hats home
}

TEST_CASE("felt hats: alpaca farm, pasture and hatter locked below 50 settlers (Devlog 088)") {
    for (const char* id : {"farm_alpaca", "alpaca_pasture", "hatter"}) {
        CAPTURE(id);
        const sim::BuildingDef& d = realDef(id);
        sim::World w = makeFlatWorld(20, 10);
        w.player(1).peakResidents[0] = 500; // pioneers do not count
        w.player(1).peakResidents[1] = 49;
        CHECK_FALSE(sim::unlocked(w, d, 1));
        w.player(1).peakResidents[1] = 50;
        CHECK(sim::unlocked(w, d, 1));
    }
}
