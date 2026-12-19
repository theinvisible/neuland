// The rule for residents (Devlog 089): every good in stock raises the limit of a house, the advance good of a tier triggers the
// advance, a missing good only costs its share. Helpers: test_common.h.
#include "test_common.h"

#include <filesystem>
#include <fstream>

namespace {
const data::Defs& realDefs() {
    static data::Defs d = [] {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        return defs;
    }();
    return d;
}

i32 good(const char* id) {
    const int g = realDefs().goodIndex(id);
    REQUIRE(g >= 0);
    return g;
}

// The real needs of population.json in the small test world: one house beside the trading post.
struct House {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    sim::PopulationDef pop;
    sim::World w = makeFlatWorld(40, 12);
    sim::BuildingHandle house = 0;
    explicit House(const sim::PopulationDef& p, u8 tier = 0, u16 residents = 0) : pop(p) {
        sim::initEconomy(w, pop);
        REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
        house = place1(w, defs, kHouse, {4, 4}, 1);
        REQUIRE(house != 0);
        placeRoad(w, defs, {4, 3});
        w.buildings[house].tier = tier;
        w.buildings[house].residents = residents;
    }
    sim::SimDefs sd() const { return sim::SimDefs{defs, &pop}; }
    const sim::Building& b() const { return w.buildings[house]; }
    sim::IslandCity& city() { return w.islands[0].city(1); }
    void give(std::initializer_list<const char*> ids) {
        for (const char* id : ids) city().stock[static_cast<usize>(good(id))] = 100;
    }
    // The good is gone at once: from the island stock, from the house and from the walkers on their way
    void take(const char* id) {
        const i32 g = good(id);
        city().stock[static_cast<usize>(g)] = 0;
        for (usize k = 0; k < pop.slots(); ++k)
            for (const i32 x : pop.needs[k].goods)
                if (x == g) w.buildings[house].needStock[k] = 0;
        for (sim::Cart& c : w.carts)
            if (c.home == house && c.good == g) c.amount = 0;
    }
    void run(int ticks) { ::run(w, sd(), ticks); }
    // Steps until `done` holds, at most `limit` ticks; returns the ticks taken or -1
    template <class F> int runUntil(F done, int limit) {
        for (int t = 1; t <= limit; ++t) {
            sim::step(w, sd(), sim::kNoCommands);
            if (done()) return t;
        }
        return -1;
    }
    int walkers() const {
        return static_cast<int>(std::count_if(w.carts.begin(), w.carts.end(), [&](const sim::Cart& c) { return c.home == house; }));
    }
};

constexpr std::initializer_list<const char*> kSettlerGoods = {"fish", "cloth", "smoked_fish", "bread", "felt_hat"};
} // namespace

TEST_CASE("residents: fish makes room for 5, cloth for 8, smoked fish lets the pioneers advance (Devlog 089)") {
    House h(realDefs().population());
    h.give({"fish"});
    h.run(1500);
    CHECK(h.b().residents == 5);
    CHECK(sim::residentCap(h.pop, h.b()) == 5);
    CHECK(h.b().status == sim::WorkStatus::MissingInput); // cloth is missing
    h.give({"cloth"});
    h.run(600);
    CHECK(h.b().residents == 8);
    CHECK(h.b().status == sim::WorkStatus::Working);
    h.run(1500);
    CHECK(h.b().tier == 0); // a full house, but no advance without smoked fish
    h.give({"smoked_fish"});
    const int took = h.runUntil([&] { return h.b().tier == 1; }, 1500);
    MESSAGE("advanced after " << took << " ticks");
    CHECK(took > h.pop.advanceTicks - 100);
}

TEST_CASE("residents: every good away and back — the house loses its share and gets it back, nothing more (Devlog 089)") {
    House h(realDefs().population(), 1, 15);
    h.give(kSettlerGoods);
    h.run(600);
    REQUIRE(h.b().residents == 15);
    REQUIRE(h.b().status == sim::WorkStatus::Working);
    for (const char* id : kSettlerGoods) {
        CAPTURE(id);
        i32 share = 0;
        for (usize k = 0; k < h.pop.slots(); ++k)
            if (h.pop.needs[k].goods[0] == good(id)) share = h.pop.needs[k].residents;
        h.take(id);
        CHECK(h.runUntil([&] { return h.b().residents == 15 - share; }, share * h.pop.moveOutTicks + 100) > 0);
        h.run(600);
        CHECK(h.b().residents == 15 - share); // only its share
        CHECK(h.b().tier == 1);               // at least 10 is more than a pioneer house holds: no decline
        CHECK(h.b().status == sim::WorkStatus::MissingInput);
        h.give({id});
        CHECK(h.runUntil([&] { return h.b().residents == 15; }, share * h.pop.moveInTicks + 300) > 0);
    }
}

TEST_CASE("residents: a short gap lets nobody leave, not even right after somebody moved in (Devlog 089)") {
    House h(realDefs().population());
    h.give({"fish", "cloth"});
    h.run(1500);
    REQUIRE(h.b().residents == 8);
    h.take("fish");
    h.run(h.pop.moveOutTicks - 50);
    CHECK(h.b().residents == 8);
    h.give({"fish"});
    h.run(300);
    CHECK(h.b().residents == 8);

    // On the way in: the timer had counted 90 ticks towards the next one; a gap starts the count for leaving from 0
    House g(realDefs().population(), 0, 7);
    g.give({"fish", "cloth"});
    REQUIRE(g.runUntil([&] { return g.b().residents == 8; }, 300) > 0);
    g.w.buildings[g.house].residents = 7;
    g.run(90);
    REQUIRE(g.b().residents == 7);
    g.take("fish");
    g.run(g.pop.moveOutTicks - 50);
    CHECK(g.b().residents == 7);
}

TEST_CASE("residents: decline below what the tier before holds, then advance again (E1, Devlog 089)") {
    // Fish and cloth make 8, as much as a pioneer house: the settlers keep their tier
    House keep(realDefs().population(), 1, 15);
    keep.give({"fish", "cloth"});
    keep.run(keep.pop.declineTicks + 600);
    CHECK(keep.b().tier == 1);
    CHECK(keep.b().residents == 8);

    // Fish alone makes 5: after declineTicks they are pioneers again
    House h(realDefs().population(), 1, 15);
    h.give({"fish"});
    const int fell = h.runUntil([&] { return h.b().tier == 0; }, h.pop.declineTicks + 100);
    CHECK(fell >= h.pop.declineTicks);
    CHECK(h.b().residents <= 8);
    h.give({"cloth", "smoked_fish"});
    CHECK(h.runUntil([&] { return h.b().tier == 1; }, 3000) > 0);
}

TEST_CASE("residents: an extra good raises the limit on top, but counts neither for advance nor decline (Devlog 089)") {
    sim::PopulationDef pop = realDefs().population();
    pop.needs.push_back({{good("tobacco")}, 10, 2, 1, -1, true}); // an extra of its own, as alcohol and cigars are
    CHECK(pop.role(pop.needs.size() - 1, 0) == sim::NeedRole::None);
    CHECK(pop.role(pop.needs.size() - 1, 1) == sim::NeedRole::Extra);
    House h(pop, 1, 15);
    h.give(kSettlerGoods);
    h.give({"tobacco"});
    CHECK(h.runUntil([&] { return h.b().residents == 17; }, 600) > 0);
    CHECK(sim::residentCap(pop, h.b(), false) == 15);
    h.take("tobacco");
    h.run(600);
    CHECK(h.b().residents == 15);
    CHECK(h.b().status == sim::WorkStatus::Working); // it is not missed

    // Tobacco alone on top of fish does not save a settler house from falling back
    House d(pop, 1, 15);
    d.give({"fish", "tobacco"});
    CHECK(d.runUntil([&] { return d.b().tier == 0; }, pop.declineTicks + 100) > 0);
}

TEST_CASE("residents: one walker per 10 residents more; one leaves only empty at home, no goods get lost (Devlog 089)") {
    sim::PopulationDef pop = realDefs().population();
    for (sim::PopulationDef::Need& n : pop.needs) n.rateM = 0; // nothing is used up: every unit has to stay somewhere
    House h(pop, 2, 0);
    h.give({"fish", "cloth", "alcohol", "bread", "smoked_fish", "felt_hat"});
    CHECK(h.walkers() == 1);
    h.w.buildings[h.house].residents = 12;
    h.run(1);
    CHECK(h.walkers() == 2);
    h.w.buildings[h.house].residents = 25;
    h.run(1);
    CHECK(h.walkers() == 3);
    h.run(40); // all three on their way
    auto total = [&] {
        i64 n = 0;
        for (const i32 g : {good("fish"), good("cloth"), good("alcohol"), good("bread"), good("smoked_fish"), good("felt_hat")}) {
            n += h.city().stock[static_cast<usize>(g)];
            for (const sim::Cart& c : h.w.carts)
                if (c.good == g) n += c.amount;
        }
        for (usize k = 0; k < h.pop.slots(); ++k) n += h.b().needStock[k];
        return n;
    };
    const i64 before = total();
    h.w.buildings[h.house].residents = 5;
    int fewer = -1;
    for (int t = 1; t <= 600; ++t) {
        h.run(1);
        REQUIRE(total() == before);
        if (fewer < 0 && h.walkers() == 1) fewer = t;
    }
    CHECK(fewer > 0);
}

TEST_CASE("residents: two walkers of one house never fetch the same need at once, and never over the buffer (Devlog 089)") {
    House h(realDefs().population(), 2, 25);
    // Walkers carry 4 as in population.json (the test defs say 2): one load reaches the reorder point. With 2 a second walker
    // rightly goes for the rest, which this test would count as twice.
    h.defs[kHouse].cartCapacity = 4;
    h.give({"fish", "cloth", "alcohol", "bread", "smoked_fish", "felt_hat"});
    int most = 0;
    for (int t = 0; t < 3000; ++t) {
        h.run(1);
        std::array<int, sim::kMaxNeeds> onWay{};
        for (const sim::Cart& c : h.w.carts)
            if (c.home == h.house && c.state != sim::CartState::Idle && c.inputSlot >= 0) ++onWay[static_cast<usize>(c.inputSlot)];
        for (usize k = 0; k < sim::kMaxNeeds; ++k) {
            REQUIRE(onWay[k] <= 1);
            REQUIRE(h.b().needStock[k] <= h.pop.houseBuffer);
        }
        for (usize k = 0; k < sim::kMaxNeeds; ++k) { // what is in the house and on the way never goes over the buffer
            i32 coming = 0;
            for (const sim::Cart& c : h.w.carts)
                if (c.home == h.house && c.inputSlot == static_cast<i32>(k)) coming += c.state == sim::CartState::ToHome ? c.amount : c.reserved;
            REQUIRE(h.b().needStock[k] + coming <= h.pop.houseBuffer);
        }
        most = std::max(most, h.walkers());
    }
    CHECK(most == 3);
}

TEST_CASE("residents: the basic goods of a tier have to add up to its maxResidents; otherwise their sum counts (Devlog 089)") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "neuland_test_residents";
    fs::remove_all(dir);
    fs::copy(kDefsDir, dir, fs::copy_options::recursive);
    nlohmann::json j = nlohmann::json::parse(std::ifstream(dir / "population.json"), nullptr, true, true);
    j["tiers"][1]["maxResidents"] = 14;
    std::ofstream(dir / "population.json") << j.dump();
    data::Defs defs;
    REQUIRE(defs.load(dir.string()));
    CHECK(defs.population().tiers[1].maxResidents == 15);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("residents: citizens of an older savegame shrink to what their goods allow; without all basic goods they decline (Devlog 095)") {
    const sim::PopulationDef& pop = realDefs().population();
    // Until Devlog 095 alcohol or tobacco made a citizen house 25. Now kites do: with every other good it stays at 15 + 2 for the
    // alcohol and keeps its tier; a house from before smoked fish and felt hats falls back to settlers.
    struct Case { std::initializer_list<const char*> goods; std::initializer_list<usize> slots; u8 tier; i32 residents; int walkers; };
    const Case cases[] = {{{"fish", "cloth", "alcohol", "bread", "smoked_fish", "felt_hat"}, {0, 1, 2, 3, 4, 5}, 2, 17, 2},
                          {{"fish", "cloth", "alcohol", "bread"}, {0, 1, 2, 3}, 1, 13, 2}};
    for (const Case& c : cases) {
        House h(pop, 2, 25);
        h.give(c.goods);
        for (const usize k : c.slots) h.w.buildings[h.house].needStock[k] = 6;

        data::SaveDefs saveDefs;
        saveDefs.buildings = h.defs;
        saveDefs.population = &pop;
        for (const auto& g : realDefs().goods()) saveDefs.goodIds.push_back(g.id);
        data::SaveMeta meta;
        const nlohmann::json doc = data::worldToJson(h.w, saveDefs, meta);
        sim::World loaded;
        REQUIRE(data::worldFromJson(doc, saveDefs, loaded, meta) == data::LoadError::None);
        h.w = std::move(loaded);
        CHECK(h.b().residents == 25);

        h.run(pop.declineTicks + 2000);
        CHECK(h.b().tier == c.tier);
        CHECK(h.b().residents == c.residents);
        CHECK(h.walkers() == c.walkers);
    }
}
