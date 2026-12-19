// Kite maker (Devlog 094): paper and dyed cloth become a kite, the end of the chain of stage 3. Nobody uses kites up until the
// houses need them (step 3.5 of docs/plan-warenketten.md). Helpers: test_common.h.
#include "test_common.h"
#include "data/model_defs.h"
#include "gfx/model_mesh.h"

#include <fstream>
#include <iterator>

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

u16 defIndex(const char* id) {
    const int i = realDefs().buildingIndex(id);
    REQUIRE(i >= 0);
    return static_cast<u16>(i);
}

i32 good(const char* id) {
    const int g = realDefs().goodIndex(id);
    REQUIRE(g >= 0);
    return g;
}

// Kites anywhere: island stock, the buffer of the kite maker, on carts
i32 kitesInWorld(const sim::World& w, sim::BuildingHandle maker) {
    const i32 g = good("kite");
    i32 n = w.islands[0].city(1).stock[static_cast<usize>(g)] + w.buildings[maker].outStock;
    for (const sim::Cart& c : w.carts)
        if (c.good == g) n += c.amount;
    return n;
}

// A flat island with the real defs: trading post at (1,1), a road below it along y = 4, enough residents for anything
struct KiteWorld {
    sim::World w = makeFlatWorld(60, 20);
    sim::BuildingDefs bd = realDefs().buildingDefs();
    KiteWorld() {
        const data::Defs& defs = realDefs();
        sim::initEconomy(w, defs.population());
        for (i32& p : w.player(1).peakResidents) p = 1000;
        REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
        for (i32 x = 1; x <= 24; ++x) sim::placeRoad(w, {x, 4}, 1); // along the bottom of the trading post
    }
    sim::IslandCity& city() { return w.islands[0].city(1); }
    i32& stock(const char* g) { return city().stock[static_cast<usize>(good(g))]; }
};
} // namespace

TEST_CASE("kite maker: defs — paper and dyed cloth into a kite in 24 s, tools and bricks, any island, 100 settlers (Devlog 094)") {
    const data::Defs& defs = realDefs();
    const sim::BuildingDef& d = realDef("kite_maker");
    REQUIRE(d.production.inputs.size() == 2);
    for (const char* g : {"paper", "dyed_cloth"}) { // the inputs come in the order of their ids
        CAPTURE(g);
        CHECK(std::count(d.production.inputs.begin(), d.production.inputs.end(), sim::GoodAmount{good(g), 1}) == 1);
    }
    CHECK(d.production.outputGood == good("kite"));
    CHECK(d.production.outputAmount == 1);
    CHECK(d.production.cycleTicks == 240);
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
    CHECK_FALSE(defs.goods()[static_cast<usize>(good("kite"))].fertility);
    CHECK(good("kite") > good("dyed_cloth")); // new goods go to the end
    // New buildings go to the end: after it come only the cigar maker (Devlog 096) and the villages
    const int idx = defs.buildingIndex("kite_maker");
    CHECK(idx > defs.buildingIndex("dye_works"));
    CHECK(defs.buildingIndex("cigar_maker") == idx + 1);
    for (usize i = static_cast<usize>(idx) + 2; i < defs.buildings().size(); ++i) CHECK(defs.buildings()[i].village.active);
    for (const sim::BuildingDef& b : defs.buildings())
        for (const sim::BuildingDef::Village::Good& g : b.village.goods) CHECK_FALSE(g.good == good("kite"));
    sim::World w = makeFlatWorld(20, 10);
    w.player(1).peakResidents[1] = 99;
    CHECK_FALSE(sim::unlocked(w, d, 1));
    w.player(1).peakResidents[1] = 100;
    CHECK(sim::unlocked(w, d, 1));
}

TEST_CASE("kite maker: one paper and one dyed cloth give a kite after 240 ticks, without either it waits (Devlog 094)") {
    for (const int missing : {-1, 0, 1}) {
        CAPTURE(missing);
        KiteWorld k;
        const sim::BuildingHandle h = place1(k.w, k.bd, defIndex("kite_maker"), {6, 5}, 1);
        REQUIRE(h != 0);
        k.w.buildings[h].inStock[0] = missing == 0 ? 0 : 1; // dyed cloth (the inputs come in the order of their ids)
        k.w.buildings[h].inStock[1] = missing == 1 ? 0 : 1; // paper
        run(k.w, realDefs().simDefsNoAi(), 230);
        CHECK(kitesInWorld(k.w, h) == 0);
        run(k.w, realDefs().simDefsNoAi(), 30);
        if (missing < 0) {
            CHECK(kitesInWorld(k.w, h) == 1);
            CHECK(k.w.buildings[h].inStock[0] == 0);
            CHECK(k.w.buildings[h].inStock[1] == 0);
        } else {
            CHECK(kitesInWorld(k.w, h) == 0);
            CHECK(k.w.buildings[h].status == sim::WorkStatus::MissingInput);
            CHECK(k.w.buildings[h].inStock[1 - missing] == 1); // nothing is used up while it waits
        }
    }
}

TEST_CASE("kite maker: the whole chain on one island — weaver, dye works, paper mill by a river, kite maker (Devlog 094)") {
    KiteWorld k;
    // Below the road: weaver, dye works, the paper mill with the river east of it, the kite maker beyond the river
    riverColumn(k.w, 12, 13, 5, 10);
    REQUIRE(place1(k.w, k.bd, defIndex("weaver"), {4, 5}, 1) != 0);
    REQUIRE(place1(k.w, k.bd, defIndex("dye_works"), {7, 5}, 1) != 0);
    const sim::BuildingHandle mill = place1(k.w, k.bd, defIndex("paper_mill"), {10, 5}, 1);
    const sim::BuildingHandle maker = place1(k.w, k.bd, defIndex("kite_maker"), {15, 5}, 1);
    REQUIRE(mill != 0);
    REQUIRE(maker != 0);
    // Wool, safflower and wood come by ship: the stock never runs dry. Paper and dyed cloth are not in it.
    i32 before = 0, cycles = 0;
    u32 last = 0;
    for (int t = 1; t <= 9000; ++t) {
        for (const char* g : {"wool", "safflower", "wood"}) k.stock(g) = 40;
        sim::step(k.w, realDefs().simDefsNoAi(), sim::kNoCommands);
        if (k.w.buildings[maker].progress < last) ++cycles;
        last = k.w.buildings[maker].progress;
        const i32 now = kitesInWorld(k.w, maker);
        REQUIRE(now >= before); // nobody uses them up, and nothing goes missing on the way
        before = now;
    }
    MESSAGE("kite maker: " << cycles << " cycles in 15 minutes, " << before << " kites, " << k.stock("kite") << " of them at the trading post");
    CHECK(k.w.buildings[mill].efficiency == 100);
    CHECK(cycles >= 33); // 15 minutes at 24 s a cycle would be 37; the chain needs a while to fill (35 in Devlog 094)
    CHECK(before == cycles);
    CHECK(k.stock("kite") > 0); // the trading post carts take them home
}

TEST_CASE("kite maker: paper and dyed cloth that came by ship are fetched from the trading post (Devlog 094)") {
    KiteWorld k;
    const sim::BuildingHandle maker = place1(k.w, k.bd, defIndex("kite_maker"), {6, 5}, 1);
    REQUIRE(maker != 0);
    k.stock("paper") = 30;
    k.stock("dyed_cloth") = 30;
    int cycles = 0;
    u32 last = 0;
    for (int t = 0; t < 6000; ++t) {
        sim::step(k.w, realDefs().simDefsNoAi(), sim::kNoCommands);
        if (k.w.buildings[maker].progress < last) ++cycles;
        last = k.w.buildings[maker].progress;
    }
    CHECK(cycles >= 22); // 10 minutes at 24 s are 25
    CHECK(k.stock("paper") < 30);
    CHECK(k.stock("dyed_cloth") < 30);
    CHECK(kitesInWorld(k.w, maker) == cycles);
}

TEST_CASE("kite maker: the kite flies high over the roof, the status icon stays over the roof ('marker', Devlog 094)") {
    std::ifstream f(kDefsDir + "/models.json", std::ios::binary);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    data::ModelDefs md;
    std::vector<std::string> warn;
    REQUIRE(data::parseModels(text, md, warn, data::meshLoaderFromDir(kDefsDir + "/../models")));
    const data::ModelDef* def = md.find("kite_maker");
    REQUIRE(def != nullptr);
    gfx::ModelSet set;
    const gfx::CompiledModel& cm = set.models[set.add(*def)];
    CHECK(cm.hi.y > 2.f);          // the kite, over all frames of its loop
    CHECK(cm.marker > 0.8f);       // the ridge with its mast
    CHECK(cm.marker < 1.2f);
    CHECK(md.find("dye_works")->marker == 0.f); // without "marker" the icon sits on the top of the model, as before

    // A wrong value is named and ignored
    warn.clear();
    REQUIRE(data::parseModels(R"({"models": {"a": {"parts": [{"box": [0, 0, 1, 1], "y": [0, 1], "color": "#ffffff"}], "marker": 7}}})", md, warn));
    REQUIRE(md.find("a") != nullptr);
    CHECK(md.find("a")->marker == 0.f);
    CHECK(warn.size() == 1);
}
