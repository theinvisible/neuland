// The needs after stage 3 (Devlog 095): kites let the settlers advance and are what citizens live on, alcohol and tobacco are
// extras, the distillery burns coal and the tobacco farm rolls its tobacco in paper. Helpers: test_common.h.
#include "test_common.h"
#include "ui/info_model.h"

namespace {
const data::Defs& realDefs() {
    static data::Defs d = [] {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        return defs;
    }();
    return d;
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

// A house at a trading post, with the test buildings and the real needs; what it wants lies in the island stock
struct House {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    const sim::PopulationDef& pop = realDefs().population();
    sim::World w = makeFlatWorld(40, 12);
    sim::BuildingHandle house = 0;
    explicit House(u8 tier, u16 residents) {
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
    void give(std::initializer_list<const char*> ids) {
        for (const char* id : ids) w.islands[0].city(1).stock[static_cast<usize>(good(id))] = 100;
    }
    // The good is gone at once: from the island stock, from the house and from the walkers on their way
    void take(const char* id) {
        const i32 g = good(id);
        w.islands[0].city(1).stock[static_cast<usize>(g)] = 0;
        for (usize k = 0; k < pop.slots(); ++k)
            if (pop.needs[k].goods.front() == g) w.buildings[house].needStock[k] = 0;
        for (sim::Cart& c : w.carts)
            if (c.home == house && c.good == g) c.amount = 0;
    }
    void run(int ticks) { ::run(w, sd(), ticks); }
};

constexpr std::initializer_list<const char*> kSettlerGoods = {"fish", "cloth", "smoked_fish", "bread", "felt_hat"};

// A warm island with the real defs: trading post at (1,1), a road along y = 4, a market house so that everything is in reach
struct WarmIsland {
    sim::World w = makeFlatWorld(80, 24);
    sim::BuildingDefs bd = realDefs().buildingDefs();
    WarmIsland() {
        const data::Defs& defs = realDefs();
        sim::initEconomy(w, defs.population());
        for (i32& p : w.player(1).peakResidents) p = 1000;
        w.islands[0].fertilityMask = (1u << static_cast<u32>(good("tobacco"))) | (1u << static_cast<u32>(good("sugar")));
        REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
        for (i32 x = 1; x <= 36; ++x) sim::placeRoad(w, {x, 4}, 1);
        REQUIRE(place1(w, bd, defIndex("markthaus"), {13, 2}, 1) != 0);
    }
    i32& stock(const char* g) { return w.islands[0].city(1).stock[static_cast<usize>(good(g))]; }
    sim::BuildingHandle farm(const char* id, const char* field, IVec2 at) { // 2x2 below the road with its 12 fields below it
        const sim::BuildingHandle h = place1(w, bd, defIndex(id), at, 1);
        REQUIRE(h != 0);
        for (i32 y = at.y + 2; y <= at.y + 4; ++y)
            for (i32 x = at.x - 1; x <= at.x + 2; ++x) REQUIRE(place1(w, bd, defIndex(field), {x, y}, 1) != 0);
        return h;
    }
    void forest(i32 x0, i32 x1) { // two rows above the road
        for (i32 y = 0; y <= 1; ++y)
            for (i32 x = x0; x <= x1; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    }
    int cartsOf(sim::BuildingHandle h) const {
        return static_cast<int>(std::count_if(w.carts.begin(), w.carts.end(), [&](const sim::Cart& c) { return c.home == h; }));
    }
    // The good anywhere on the island: stock, buffers of the buildings that make or take it, carts
    i32 total(const char* id) const {
        const i32 g = good(id);
        i32 n = w.islands[0].city(1).stock[static_cast<usize>(g)];
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const sim::Building& b = w.buildings[i];
            if (!b.alive) continue;
            const sim::BuildingDef::Production& p = bd[b.def].production;
            if (p.outputGood == g) n += b.outStock;
            for (usize k = 0; k < p.inputs.size() && k < sim::kMaxInputs; ++k)
                if (p.inputs[k].first == g) n += b.inStock[k];
        }
        for (const sim::Cart& c : w.carts)
            if (c.good == g) n += c.amount;
        return n;
    }
    // Steps the world and counts the finished cycles of the buildings in `watch`
    void run(int ticks, std::initializer_list<std::pair<sim::BuildingHandle, int*>> watch) {
        std::vector<u32> last;
        for (const auto& [h, n] : watch) last.push_back(w.buildings[h].progress);
        for (int t = 0; t < ticks; ++t) {
            sim::step(w, realDefs().simDefsNoAi(), sim::kNoCommands);
            usize i = 0;
            for (const auto& [h, n] : watch) {
                if (w.buildings[h].progress < last[i]) ++*n;
                last[i++] = w.buildings[h].progress;
            }
        }
    }
};

// Is the requirement of `maker` met no later than that of `user`? Tiers first, then residents; no requirement is always in time.
bool openInTime(const sim::BuildingDef& maker, const sim::BuildingDef& user) {
    if (maker.reqResidents <= 0) return true;
    if (user.reqResidents <= 0) return false;
    return maker.reqTier < user.reqTier || (maker.reqTier == user.reqTier && maker.reqResidents <= user.reqResidents);
}
} // namespace

TEST_CASE("needs: a settler house advances with kites; alcohol and tobacco only add two residents each (Devlog 095)") {
    {
        House h(1, 15);
        h.give(kSettlerGoods);
        h.give({"alcohol", "tobacco"});
        h.run(h.pop.advanceTicks + 3000);
        CHECK(h.b().tier == 1); // full, with both extras, for five minutes: no kites, no citizens
        CHECK(h.b().residents == 19);
        CHECK(sim::residentCap(h.pop, h.b(), false) == 15);
        h.give({"kite"});
        h.run(h.pop.advanceTicks + 400); // the walker has to fetch it first
        CHECK(h.b().tier == 2);
    }
    {
        House h(1, 15); // the extras are not needed for it
        h.give(kSettlerGoods);
        h.give({"kite"});
        h.run(h.pop.advanceTicks + 400);
        CHECK(h.b().tier == 2);
        h.run(3000);
        CHECK(h.b().residents == 25); // 15 and the kites: 10 until stage 4
    }
}

TEST_CASE("needs: citizens are 25 with kites and 29 with alcohol and tobacco; without the extras nobody declines (Devlog 095)") {
    House h(2, 25);
    h.give(kSettlerGoods);
    h.give({"kite", "alcohol", "tobacco"});
    h.run(2000);
    CHECK(h.b().residents == 29);
    h.take("alcohol");
    h.run(1000);
    CHECK(h.b().residents == 27);
    h.take("tobacco");
    h.run(h.pop.declineTicks + 1000);
    CHECK(h.b().residents == 25);
    CHECK(h.b().tier == 2);
    CHECK(h.b().unmet == 0);
    CHECK(h.b().status == sim::WorkStatus::Working); // an extra that is missing is no lack
    CHECK_FALSE(sim::houseInDanger(h.b()));
    // Without kites they shrink to what the settlers' goods hold and stay citizens: 15 is not below the settlers' 15
    h.take("kite");
    h.run(h.pop.declineTicks + 3000);
    CHECK(h.b().residents == 15);
    CHECK(h.b().tier == 2);
    // ... but with one more good gone they fall back
    h.take("felt_hat");
    h.run(h.pop.declineTicks + 100);
    CHECK(h.b().tier == 1);
}

TEST_CASE("needs: on a cold island without the sea a settler house fills up to 15 and does not advance (bis_buerger.json, Devlog 095)") {
    const data::Defs& defs = realDefs();
    const HeadlessRun r = playHeadless(defs, defs.mapgen(), std::string(NEULAND_SOURCE_DIR) + "/assets/scenarios/bis_buerger.json", false,
                                       45 * sim::kTicksPerMinute, 0);
    int full = 0, citizens = 0;
    for (usize i = 1; i < r.world.buildings.size(); ++i) {
        const sim::Building& b = r.world.buildings[i];
        if (!b.alive || b.owner != 1 || !defs.buildings()[b.def].residence) continue;
        full += b.tier == 1 && b.residents == 15;
        citizens += b.tier >= 2;
    }
    CHECK(full >= 6); // 8 of 8 in Devlog 095
    CHECK(citizens == 0);
    CHECK(r.firstCitizenTick == 0);
    CHECK(r.world.islands[0].city(1).stock[static_cast<usize>(good("kite"))] == 0); // no safflower grows on Nordland
}

TEST_CASE("needs: when a chain opens, a maker of every input is open too, back to the raw material (Devlog 095)") {
    const data::Defs& defs = realDefs();
    const auto& all = defs.buildings();
    for (const sim::BuildingDef& d : all) {
        if (d.reqResidents <= 0 || d.village.active) continue;
        CAPTURE(d.id);
        for (const sim::GoodAmount& in : d.production.inputs) {
            CAPTURE(defs.goods()[static_cast<usize>(in.first)].id);
            // some maker of the input opens in time; its own inputs are checked when the loop comes to it
            CHECK(std::any_of(all.begin(), all.end(), [&](const sim::BuildingDef& m) {
                return m.buildable && !m.village.active && m.production.outputGood == in.first && openInTime(m, d);
            }));
        }
        for (const u16 f : d.resource.buildingDefs) CHECK(openInTime(all[f], d)); // and the fields of a farm
    }
    // The two that changed: coal for the distillery, paper for the tobacco farm
    CHECK(openInTime(all[defIndex("charcoal_burner")], all[defIndex("distillery")]));
    CHECK(openInTime(all[defIndex("paper_mill")], all[defIndex("farm_tobacco")]));
}

TEST_CASE("needs: the distillery burns coal — 2 sugar cane and 1 coal make 2 alcohol in 48 s, without coal it waits (Devlog 095)") {
    const sim::BuildingDef& d = realDefs().buildings()[defIndex("distillery")];
    REQUIRE(d.production.inputs.size() == 2);
    usize coal = 0, sugar = 1; // the inputs come in the order of their ids
    REQUIRE(d.production.inputs[coal].first == good("coal"));
    REQUIRE(d.production.inputs[sugar].first == good("sugar"));
    for (const bool withCoal : {true, false}) {
        CAPTURE(withCoal);
        WarmIsland k;
        const sim::BuildingHandle h = place1(k.w, k.bd, defIndex("distillery"), {6, 5}, 1);
        REQUIRE(h != 0);
        k.w.buildings[h].inStock[sugar] = 2;
        k.w.buildings[h].inStock[coal] = withCoal ? 1 : 0;
        run(k.w, realDefs().simDefsNoAi(), 479);
        CHECK(k.total("alcohol") == 0);
        run(k.w, realDefs().simDefsNoAi(), 30);
        if (withCoal) {
            CHECK(k.total("alcohol") == 2);
            CHECK(k.w.buildings[h].inStock[sugar] == 0);
            CHECK(k.w.buildings[h].inStock[coal] == 0);
        } else {
            CHECK(k.total("alcohol") == 0);
            CHECK(k.w.buildings[h].status == sim::WorkStatus::MissingInput);
            CHECK(k.w.buildings[h].inStock[sugar] == 2); // nothing is used up while it waits
        }
    }
}

TEST_CASE("needs: the tobacco farm has a cart, fetches paper and rolls 2 tobacco from 1 paper in 60 s; no paper, no tobacco (Devlog 095)") {
    const sim::BuildingDef& d = realDefs().buildings()[defIndex("farm_tobacco")];
    CHECK(d.production.processor());
    CHECK(d.resource.active()); // still a farm with fields
    CHECK(d.carts == 1);
    for (const int paper : {0, 20}) {
        CAPTURE(paper);
        WarmIsland k;
        const sim::BuildingHandle farm = k.farm("farm_tobacco", "field_tobacco", {6, 5});
        CHECK(k.cartsOf(farm) == 1); // the first farm with a cart of its own
        k.stock("paper") = paper;
        int cycles = 0;
        k.run(6000, {{farm, &cycles}});
        CHECK(k.w.buildings[farm].efficiency == 100);
        if (paper == 0) {
            CHECK(cycles == 0);
            CHECK(k.total("tobacco") == 0);
            CHECK(k.w.buildings[farm].status == sim::WorkStatus::MissingInput);
        } else {
            CHECK(cycles >= 9); // 10 minutes at 60 s a cycle are 10
            CHECK(k.total("tobacco") == 2 * cycles);
            // one paper a cycle, the one of the cycle that is running included
            CHECK(paper - k.total("paper") == cycles + (k.w.buildings[farm].progress > 0 ? 1 : 0));
            CHECK(k.stock("tobacco") > 0); // the carts of the hubs take it away
        }
    }
}

TEST_CASE("needs: a warm island makes alcohol and tobacco on its own — forest for the coal, a river for the paper (Devlog 095)") {
    WarmIsland k;
    // Left of the market house: charcoal burner under its forest, sugar cane and the distillery. Right of it: woodcutter under
    // its forest, the paper mill at the river, the tobacco farm beyond it.
    k.forest(3, 10);
    k.forest(16, 23);
    riverColumn(k.w, 19, 20, 5, 12);
    const sim::BuildingHandle burner = place1(k.w, k.bd, defIndex("charcoal_burner"), {5, 2}, 1);
    const sim::BuildingHandle distillery = place1(k.w, k.bd, defIndex("distillery"), {5, 5}, 1);
    k.farm("farm_sugar", "field_sugar", {9, 5});
    const sim::BuildingHandle cutter = place1(k.w, k.bd, defIndex("woodcutter"), {17, 2}, 1);
    const sim::BuildingHandle mill = place1(k.w, k.bd, defIndex("paper_mill"), {17, 5}, 1);
    const sim::BuildingHandle farm = k.farm("farm_tobacco", "field_tobacco", {23, 5});
    REQUIRE(burner != 0);
    REQUIRE(distillery != 0);
    REQUIRE(cutter != 0);
    REQUIRE(mill != 0);
    int alcohol = 0, tobacco = 0;
    k.run(9000, {{distillery, &alcohol}, {farm, &tobacco}});
    MESSAGE("warm island in 15 minutes: " << alcohol << " cycles of the distillery, " << tobacco << " of the tobacco farm; charcoal burner "
                                          << static_cast<int>(k.w.buildings[burner].efficiency) << " %, woodcutter "
                                          << static_cast<int>(k.w.buildings[cutter].efficiency) << " %");
    CHECK(k.w.buildings[mill].efficiency == 100);
    CHECK(alcohol >= 15); // 15 minutes at 48 s a cycle would be 18 (17 in Devlog 095)
    CHECK(tobacco >= 12); // 15 minutes at 60 s a cycle would be 15 (13 in Devlog 095)
    CHECK(k.total("alcohol") == 2 * alcohol);
    CHECK(k.total("tobacco") == 2 * tobacco);
    CHECK(k.stock("alcohol") > 0);
    CHECK(k.stock("tobacco") > 0);
}

TEST_CASE("needs: coal and paper that came by ship are fetched from the trading post (Devlog 095)") {
    WarmIsland k;
    const sim::BuildingHandle distillery = place1(k.w, k.bd, defIndex("distillery"), {5, 5}, 1);
    k.farm("farm_sugar", "field_sugar", {9, 5});
    const sim::BuildingHandle farm = k.farm("farm_tobacco", "field_tobacco", {23, 5});
    REQUIRE(distillery != 0);
    k.stock("coal") = 30;
    k.stock("paper") = 30;
    int alcohol = 0, tobacco = 0;
    k.run(6000, {{distillery, &alcohol}, {farm, &tobacco}});
    CHECK(alcohol >= 10); // 10 minutes at 48 s are 12
    CHECK(tobacco >= 9);
    CHECK(k.stock("coal") < 30);
    CHECK(k.stock("paper") < 30);
}

TEST_CASE("needs: a savegame of version 15 loads as 16 — a cart for the tobacco farm, the sugar cane in its new slot, a note for the player (Devlog 095)") {
    const data::Defs& defs = realDefs();
    WarmIsland k;
    const sim::BuildingHandle farm = k.farm("farm_tobacco", "field_tobacco", {6, 5});
    const sim::BuildingHandle house = place1(k.w, k.bd, defIndex("house"), {16, 5}, 1);
    REQUIRE(house != 0);
    // A distillery whose cart is on its way for sugar cane: input slot 1 today, after coal
    const sim::BuildingHandle distillery = place1(k.w, k.bd, defIndex("distillery"), {10, 5}, 1);
    REQUIRE(distillery != 0);
    k.stock("sugar") = 20;
    auto cartOf = [&](const sim::World& w) {
        return std::find_if(w.carts.begin(), w.carts.end(), [&](const sim::Cart& c) { return c.home == distillery; });
    };
    for (int t = 0; t < 50 && cartOf(k.w)->inputSlot != 1; ++t) sim::step(k.w, defs.simDefsNoAi(), sim::kNoCommands);
    REQUIRE(cartOf(k.w)->inputSlot == 1);
    // As version 15 wrote it: a farm without a cart, and the sugar cane of the distillery in slot 0, its only input then
    std::erase_if(k.w.carts, [&](const sim::Cart& c) { return c.home == farm; });
    REQUIRE(k.cartsOf(farm) == 0);
    const data::SaveDefs saveDefs = defs.saveDefs();
    data::SaveMeta meta;
    nlohmann::json doc = data::worldToJson(k.w, saveDefs, meta);
    CHECK(doc["version"] == 16);
    doc["version"] = 15;
    doc["world"]["buildings"][distillery]["inStock"] = {3, 0, 0};
    for (nlohmann::json& c : doc["world"]["carts"])
        if (c["home"] == distillery) c["inputSlot"] = 0;
    sim::World loaded;
    REQUIRE(data::worldFromJson(doc, saveDefs, loaded, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(meta.version == 15);
    k.w = std::move(loaded);
    CHECK(k.cartsOf(farm) == 1);
    CHECK(k.w.buildings[distillery].inStock[0] == 0); // no coal out of sugar cane
    CHECK(k.w.buildings[distillery].inStock[1] == 3);
    CHECK(cartOf(k.w)->inputSlot == 1);
    CHECK(data::worldToJson(k.w, saveDefs, meta)["version"] == 16);

    auto note = [&](int version) {
        sim::Snapshot s;
        sim::RoadScratch scratch;
        sim::publish(k.w, defs.simDefs(), 1, scratch, s);
        return ui::oldSaveNote(defs, s, version);
    };
    CHECK(note(15) == "New rules: citizens need kites, distilleries need coal and tobacco farms need paper");
    CHECK(note(16).empty()); // a game of today knows
    // Whoever has neither of the two workshops nor citizens has nothing to learn
    sim::demolish(k.w, k.bd, farm);
    CHECK_FALSE(note(15).empty()); // the distillery
    sim::demolish(k.w, k.bd, distillery);
    CHECK(note(15).empty());
    k.w.buildings[house].tier = 2;
    CHECK_FALSE(note(15).empty());
    k.w.buildings[house].owner = 2; // somebody else's citizens
    CHECK(note(15).empty());
}
