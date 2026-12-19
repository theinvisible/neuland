// Fish and bread instead of food (Devlog 086). Helpers: test_common.h.
#include "test_common.h"

namespace {
// The real needs of population.json in the small test world: a full pioneer house beside the trading post.
struct HouseWorld {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    sim::PopulationDef pop;
    sim::World w = makeFlatWorld(40, 12);
    sim::BuildingHandle house = 0;
    explicit HouseWorld(const sim::PopulationDef& real) : pop(real) {
        sim::initEconomy(w, pop);
        REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
        house = place1(w, defs, kHouse, {4, 4}, 1);
        REQUIRE(house != 0);
        placeRoad(w, defs, {4, 3});
        w.buildings[house].residents = 8;
        sim::IslandCity& c = w.islands[0].city(1);
        c.stock[gFish] = 100;
        c.stock[gCloth] = 100;
    }
    sim::SimDefs sd() const { return sim::SimDefs{defs, &pop}; }
    const sim::Building& b() const { return w.buildings[house]; }
    // Steps until the house has reached the tier, at most `limit` ticks; returns the ticks taken or -1
    int runUntilTier(u8 tier, int limit) {
        const sim::SimDefs s = sd();
        for (int t = 1; t <= limit; ++t) {
            sim::step(w, s, sim::kNoCommands);
            if (b().tier == tier) return t;
        }
        return -1;
    }
};
} // namespace

TEST_CASE("population: pioneers advance with smoked fish, settlers without bread keep their tier (Devlog 086, 089)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::PopulationDef& real = defs.population();
    REQUIRE(defs.goodIndex("fish") == gFish);
    REQUIRE(defs.goodIndex("cloth") == gCloth);
    REQUIRE(defs.goodIndex("bread") == gBread);
    const usize smoked = static_cast<usize>(defs.goodIndex("smoked_fish")), hats = static_cast<usize>(defs.goodIndex("felt_hat"));

    // Fish and cloth fill the pioneer house, but without smoked fish nobody advances (Devlog 089; before, cloth did that)
    HouseWorld a(real);
    CHECK(a.runUntilTier(1, 3000) < 0);
    CHECK(a.b().residents == 8);
    // With smoked fish they advance; bread does not come into it
    a.w.islands[0].city(1).stock[smoked] = 100;
    REQUIRE(a.runUntilTier(1, 3000) > 0);
    run(a.w, a.sd(), 20);
    CHECK(a.b().status == sim::WorkStatus::MissingInput); // the settlers want bread and felt hats
    CHECK(a.b().needStock[3] == 0);
    // ... but fish, cloth and smoked fish make room for 10, more than a pioneer house: no decline (Devlog 086 had one here)
    run(a.w, a.sd(), real.declineTicks + 600);
    CHECK(a.b().tier == 1);
    CHECK(a.b().residents == 10);

    // With bread and felt hats they grow to the full settler house
    HouseWorld b(real);
    b.w.islands[0].city(1).stock[smoked] = 100;
    b.w.islands[0].city(1).stock[gBread] = 100;
    b.w.islands[0].city(1).stock[hats] = 100;
    REQUIRE(b.runUntilTier(1, 3000) > 0);
    run(b.w, b.sd(), 3000);
    CHECK(b.b().tier == 1);
    CHECK(b.b().status == sim::WorkStatus::Working);
    CHECK(b.b().residents == real.tiers[1].maxResidents);
    CHECK(b.b().needStock[3] > 0);
    CHECK(b.w.islands[0].city(1).stock[gBread] < 100); // bread was fetched and eaten
}

TEST_CASE("ai: a rule with fromTier waits for the first settlers and keeps going when they are gone (Devlog 086)") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 20);
    w.player(2).kind = sim::PlayerKind::Ai;
    REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 1}, 1, 2) != 0);
    const sim::AiProfile normal{};
    sim::AiRule bakery{kBakery, 1, 0, 0};
    CHECK(sim::ruleApplies(w, defs, bakery, 1, 2, true, normal)); // no condition: as before
    bakery.fromTier = 1;
    CHECK_FALSE(sim::ruleApplies(w, defs, bakery, 1, 2, true, normal));
    w.player(2).peakResidents[0] = 40; // pioneers alone are not enough
    CHECK_FALSE(sim::ruleApplies(w, defs, bakery, 1, 2, true, normal));
    w.player(1).peakResidents[1] = 15; // nor are the settlers of somebody else
    CHECK_FALSE(sim::ruleApplies(w, defs, bakery, 1, 2, true, normal));
    w.player(2).peakResidents[1] = 1;
    CHECK(sim::ruleApplies(w, defs, bakery, 1, 2, true, normal));
    // The peak is what counts: settlers that declined again leave it standing (Devlog 081), so the chain is not
    // torn down and built anew with every flicker
    CHECK(sim::ruleApplies(w, defs, bakery, 1, 2, true, normal));
    bakery.fromTier = static_cast<i32>(sim::kMaxTiers); // out of range: never
    CHECK_FALSE(sim::ruleApplies(w, defs, bakery, 1, 2, true, normal));
}

TEST_CASE("production: two a cycle fill a buffer of 8 and never run over it (fisher, Devlog 086)") {
    auto defs = makeTestDefs();
    defs[kKontor].storage = 2;
    defs[kWoodcutter].production.outputAmount = 2;
    defs[kWoodcutter].buffer = 8;
    sim::World w = makeFlatWorld(40, 12);
    w.at(5, 8).terrain = sim::Terrain::Forest;
    place1(w, defs, kKontor, {1, 1}, 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {4, 4}, 1);
    placeRoad(w, defs, {4, 3});
    for (int t = 1; t <= 1200; ++t) {
        sim::step(w, defs, sim::kNoCommands);
        REQUIRE(w.buildings[wc].outStock <= 8);
        REQUIRE(w.islands[0].city(1).stock[gWood] <= 2);
    }
    CHECK(w.buildings[wc].outStock == 8);
    CHECK(w.buildings[wc].status == sim::WorkStatus::StorageFull);
    CHECK(w.islands[0].city(1).stock[gWood] == 2);
}

TEST_CASE("save: v13 -> v14 turns food into fish wherever a good is stored (Devlog 086)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const data::SaveDefs saveDefs = defs.saveDefs();
    const i32 fish = defs.goodIndex("fish");
    REQUIRE(fish >= 0);
    REQUIRE(defs.goodIndex("food") < 0);

    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeStartKontor(w, bd, static_cast<u16>(defs.buildingIndex("kontor")), static_cast<u16>(defs.buildingIndex("pier")), 1, kP1));
    sim::giveStartStock(w, 1, 1, defs.population().startStock); // 30 fish
    REQUIRE(sim::placeStartShip(w, bd, defs.shipDefs(), 0, 1) == 1);
    sim::IslandCity& city = w.islands[0].city(1);
    REQUIRE(city.stock[static_cast<usize>(fish)] == 30);
    city.trade[static_cast<usize>(fish)] = 25;      // a trade order
    w.ships[0].hold[1] = sim::HoldSlot{fish, 7};     // in the hold
    sim::TradeRoute& route = w.ships[0].route;       // in a route, as a good and as the wait condition
    route.stops[0].island = 1;
    route.stops[0].goods = {{fish, 20}};
    route.stops[0].waitGood = fish;
    route.stops[0].waitAmount = 5;
    route.stops[1].island = 2;
    route.stops[1].goods = {{fish, -20}};
    REQUIRE_FALSE(w.carts.empty());                  // on a cart
    w.carts[0].good = fish;
    w.carts[0].amount = 1;
    const u64 hash = sim::worldHash(w);

    data::SaveMeta meta;
    sim::Scenario sc; // and in the timeline of a scenario
    sim::TimelineStep step;
    step.kind = sim::TimelineStep::Kind::Load;
    step.island = 1;
    step.goods = {{fish, 10}};
    sc.timeline.push_back(step);
    meta.scenario = sc;
    nlohmann::json doc = data::worldToJson(w, saveDefs, meta);

    // How v13 wrote it: "food" where "fish" is now, everything else as it is
    int renamed = 0;
    const std::function<void(nlohmann::json&)> back = [&](nlohmann::json& j) {
        if (j.is_object()) {
            if (j.contains("fish")) {
                j["food"] = j["fish"];
                j.erase("fish");
                ++renamed;
            }
            for (auto& [key, v] : j.items()) back(v);
        } else if (j.is_array()) {
            for (nlohmann::json& v : j) back(v);
        } else if (j.is_string() && j.get<std::string>() == "fish") {
            j = "food";
            ++renamed;
        }
    };
    nlohmann::json v13 = doc;
    v13["version"] = 13;
    back(v13);
    CHECK(renamed >= 8); // stock, trade, hold, two stops, wait, cart, timeline — not one of them may be left out

    sim::World loaded;
    data::SaveMeta metaOut;
    REQUIRE(data::worldFromJson(v13, saveDefs, loaded, metaOut) == data::LoadError::None);
    CHECK(metaOut.migrated);
    CHECK(sim::worldHash(loaded) == hash);
    REQUIRE(metaOut.scenario.has_value());
    REQUIRE(metaOut.scenario->timeline.size() == 1);
    CHECK(metaOut.scenario->timeline[0].goods == std::vector<sim::GoodAmount>{{fish, 10}});

    // A v14 game with "food" in it is broken, not old
    nlohmann::json broken = doc;
    broken["world"]["islands"][0]["cities"][0]["stock"]["food"] = 3;
    CHECK(data::worldFromJson(broken, saveDefs, loaded, metaOut) == data::LoadError::UnknownId);
}
