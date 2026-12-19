// Cigar maker (Devlog 096): the tobacco farm grows raw tobacco again, without paper and without a cart; the cigar maker rolls two
// tobacco and one paper into two cigars, the smoke the settlers and citizens want as an extra. Helpers: test_common.h.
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

// The input slot of a good in a recipe (the inputs come in the order of their ids)
usize slotOf(const sim::BuildingDef& d, const char* id) {
    for (usize k = 0; k < d.production.inputs.size(); ++k)
        if (d.production.inputs[k].first == good(id)) return k;
    FAIL("no such input: " << id);
    return 0;
}

// An island with the real defs: trading post at (1,1), a road along y = 4, a market house so that everything is in reach.
// Warm = tobacco and sugar cane grow there, cold = grain and wool.
struct CigarIsland {
    sim::World w = makeFlatWorld(80, 24);
    sim::BuildingDefs bd = realDefs().buildingDefs();
    explicit CigarIsland(bool warm = true) {
        const data::Defs& defs = realDefs();
        sim::initEconomy(w, defs.population());
        for (i32& p : w.player(1).peakResidents) p = 1000;
        auto bit = [](const char* g) { return 1u << static_cast<u32>(good(g)); };
        w.islands[0].fertilityMask = warm ? bit("tobacco") | bit("sugar") : bit("grain") | bit("wool");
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
    // Woodcutter under two rows of forest, the paper mill below it at a river east of it
    sim::BuildingHandle paperMill() {
        for (i32 y = 0; y <= 1; ++y)
            for (i32 x = 16; x <= 23; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
        riverColumn(w, 19, 20, 5, 12);
        REQUIRE(place1(w, bd, defIndex("woodcutter"), {17, 2}, 1) != 0);
        const sim::BuildingHandle mill = place1(w, bd, defIndex("paper_mill"), {17, 5}, 1);
        REQUIRE(mill != 0);
        return mill;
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
} // namespace

TEST_CASE("cigar maker: defs — 2 tobacco and 1 paper into 2 cigars in 60 s, tools and bricks, any island, 100 settlers (Devlog 096)") {
    const data::Defs& defs = realDefs();
    const sim::BuildingDef& d = realDef("cigar_maker");
    REQUIRE(d.production.inputs.size() == 2);
    CHECK(std::count(d.production.inputs.begin(), d.production.inputs.end(), sim::GoodAmount{good("tobacco"), 2}) == 1);
    CHECK(std::count(d.production.inputs.begin(), d.production.inputs.end(), sim::GoodAmount{good("paper"), 1}) == 1);
    CHECK(d.production.outputGood == good("cigars"));
    CHECK(d.production.outputAmount == 2);
    CHECK(d.production.cycleTicks == 600); // 2 a minute: at 0.010 per resident enough for 200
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
    CHECK_FALSE(defs.goods()[static_cast<usize>(good("cigars"))].fertility);
    CHECK(defs.goods()[static_cast<usize>(good("tobacco"))].fertility); // the leaf still grows on the warm islands only
    CHECK(good("cigars") > good("kite")); // new goods go to the end
    // New buildings go to the end; only the villages come after them
    const int idx = defs.buildingIndex("cigar_maker");
    CHECK(idx > defs.buildingIndex("kite_maker"));
    for (usize i = static_cast<usize>(idx) + 1; i < defs.buildings().size(); ++i) CHECK(defs.buildings()[i].village.active);
    sim::World w = makeFlatWorld(20, 10);
    w.player(1).peakResidents[1] = 99;
    CHECK_FALSE(sim::unlocked(w, d, 1));
    w.player(1).peakResidents[1] = 100;
    CHECK(sim::unlocked(w, d, 1));

    // The houses want cigars, as an extra from the settlers on; nobody wants the raw leaf
    const sim::PopulationDef& pop = defs.population();
    REQUIRE(pop.slots() == 8);
    CHECK(pop.needs[7].goods == std::vector<i32>{good("cigars")}); // the slot tobacco had: savegames keep their stock by slot
    CHECK(pop.needs[7].residents == 2);
    CHECK(pop.needs[7].rateM == 10);
    CHECK(pop.role(7, 0) == sim::NeedRole::None);
    CHECK(pop.role(7, 1) == sim::NeedRole::Extra);
    CHECK(pop.role(7, 2) == sim::NeedRole::Extra);
    for (const sim::PopulationDef::Need& n : pop.needs) CHECK(std::count(n.goods.begin(), n.goods.end(), good("tobacco")) == 0);

    // A village sells the finished good, like alcohol; none trades the leaf
    bool sold = false;
    for (const sim::BuildingDef& b : defs.buildings())
        for (const sim::BuildingDef::Village::Good& g : b.village.goods) {
            CHECK_FALSE(g.good == good("tobacco"));
            sold = sold || (g.sell && g.good == good("cigars"));
        }
    CHECK(sold);
    CHECK(defs.trade().price[static_cast<usize>(good("cigars"))] == 40);
    CHECK(defs.trade().price[static_cast<usize>(good("tobacco"))] == 15);
}

TEST_CASE("cigar maker: the tobacco farm is a plain farm again — no paper, no cart, a leaf every 19 s (Devlog 096)") {
    const sim::BuildingDef& d = realDef("farm_tobacco");
    CHECK(d.production.inputs.empty());
    CHECK_FALSE(d.production.processor());
    CHECK(d.resource.active());
    CHECK(d.carts == 0);
    CHECK(d.production.outputGood == good("tobacco"));
    CHECK(d.production.outputAmount == 1);
    CHECK(d.production.cycleTicks == 190);
    CigarIsland k;
    const sim::BuildingHandle farm = k.farm("farm_tobacco", "field_tobacco", {6, 5});
    CHECK(k.cartsOf(farm) == 0);
    int cycles = 0;
    k.run(6000, {{farm, &cycles}});
    CHECK(k.w.buildings[farm].efficiency == 100);
    CHECK(cycles >= 30); // 10 minutes at 19 s a cycle are 31
    CHECK(k.total("tobacco") == cycles);
    CHECK(k.stock("tobacco") > 0); // the carts of the hubs take it away
    CHECK(k.total("cigars") == 0); // and nobody rolls it by itself
}

TEST_CASE("cigar maker: two tobacco and one paper give two cigars after 600 ticks, short of either it waits (Devlog 096)") {
    const sim::BuildingDef& d = realDef("cigar_maker");
    const usize paper = slotOf(d, "paper"), tobacco = slotOf(d, "tobacco");
    for (const int missing : {-1, 0, 1}) { // nothing, the paper, the second leaf
        CAPTURE(missing);
        CigarIsland k;
        const sim::BuildingHandle h = place1(k.w, k.bd, defIndex("cigar_maker"), {6, 5}, 1);
        REQUIRE(h != 0);
        k.w.buildings[h].inStock[paper] = missing == 0 ? 0 : 1;
        k.w.buildings[h].inStock[tobacco] = missing == 1 ? 1 : 2;
        run(k.w, realDefs().simDefsNoAi(), 599);
        CHECK(k.total("cigars") == 0);
        run(k.w, realDefs().simDefsNoAi(), 30);
        if (missing < 0) {
            CHECK(k.total("cigars") == 2);
            CHECK(k.w.buildings[h].inStock[paper] == 0);
            CHECK(k.w.buildings[h].inStock[tobacco] == 0);
        } else {
            CHECK(k.total("cigars") == 0);
            CHECK(k.w.buildings[h].status == sim::WorkStatus::MissingInput);
            CHECK(k.w.buildings[h].inStock[paper] == (missing == 0 ? 0 : 1)); // nothing is used up while it waits
            CHECK(k.w.buildings[h].inStock[tobacco] == (missing == 1 ? 1 : 2));
        }
    }
}

TEST_CASE("cigar maker: a warm island alone — tobacco farm, paper mill by a river, cigar maker, and no leaf gets lost (Devlog 096)") {
    CigarIsland k;
    const sim::BuildingHandle mill = k.paperMill();
    const sim::BuildingHandle farm = k.farm("farm_tobacco", "field_tobacco", {23, 5});
    const sim::BuildingHandle maker = place1(k.w, k.bd, defIndex("cigar_maker"), {9, 5}, 1);
    REQUIRE(maker != 0);
    int leaves = 0, cycles = 0;
    k.run(9000, {{farm, &leaves}, {maker, &cycles}});
    MESSAGE("warm island in 15 minutes: " << leaves << " tobacco, " << cycles << " cycles of the cigar maker, " << k.stock("cigars")
                                          << " cigars at the trading post");
    CHECK(k.w.buildings[mill].efficiency == 100);
    CHECK(cycles >= 12); // 15 minutes at 60 s a cycle would be 15; the first paper takes a while
    CHECK(k.total("cigars") == 2 * cycles);
    CHECK(k.stock("cigars") > 0);
    // Every leaf is in a stock, in a buffer, on a cart or rolled: two a cycle, the one that is running included
    CHECK(leaves - k.total("tobacco") == 2 * (cycles + (k.w.buildings[maker].progress > 0 ? 1 : 0)));
}

TEST_CASE("cigar maker: on a cold island the tobacco comes by ship; paper from the own mill or from the stock (Devlog 096)") {
    {
        CigarIsland k(false);
        u8 isl = 0;
        CHECK(canPlace1(k.w, k.bd, defIndex("farm_tobacco"), {30, 5}, false, &isl) == sim::PlaceError::NoFertility);
        k.paperMill();
        const sim::BuildingHandle maker = place1(k.w, k.bd, defIndex("cigar_maker"), {9, 5}, 1);
        REQUIRE(maker != 0);
        k.stock("tobacco") = 40;
        int cycles = 0;
        k.run(6000, {{maker, &cycles}});
        CHECK(cycles >= 7); // 10 minutes at 60 s are 10; wood and paper have to come first
        CHECK(k.stock("tobacco") < 40);
        CHECK(k.total("tobacco") == 40 - 2 * (cycles + (k.w.buildings[maker].progress > 0 ? 1 : 0)));
        CHECK(k.total("cigars") == 2 * cycles);
    }
    {
        CigarIsland k(false);
        const sim::BuildingHandle maker = place1(k.w, k.bd, defIndex("cigar_maker"), {6, 5}, 1);
        REQUIRE(maker != 0);
        k.stock("tobacco") = 40;
        k.stock("paper") = 30;
        int cycles = 0;
        k.run(6000, {{maker, &cycles}});
        CHECK(cycles >= 9);
        CHECK(k.stock("paper") < 30);
        CHECK(k.total("cigars") == 2 * cycles);
    }
}

TEST_CASE("cigar maker: a savegame of version 16 loads as 17 — the tobacco farm loses its cart and its paper, the player is told (Devlog 096)") {
    const data::Defs& defs = realDefs();
    CigarIsland k;
    riverColumn(k.w, 19, 20, 5, 12);
    const sim::BuildingHandle mill = place1(k.w, k.bd, defIndex("paper_mill"), {17, 5}, 1);
    const sim::BuildingHandle farm = k.farm("farm_tobacco", "field_tobacco", {23, 5});
    const sim::BuildingHandle house = place1(k.w, k.bd, defIndex("house"), {6, 5}, 1);
    REQUIRE(mill != 0);
    REQUIRE(house != 0);
    // As version 16 had it: the farm takes paper, has one sheet in its input, and its cart is on the way to the mill for the next
    // and has reserved it there
    sim::Cart cart;
    cart.home = farm;
    cart.source = mill;
    cart.sourceOrigin = k.w.buildings[mill].origin;
    cart.state = sim::CartState::ToSource;
    cart.good = good("paper");
    cart.reserved = 1;
    cart.inputSlot = 0;
    k.w.carts.push_back(cart);
    k.w.buildings[mill].outStock = 2;
    k.w.buildings[mill].outReserved = 1;
    k.w.buildings[farm].inStock[0] = 1;
    k.w.buildings[house].tier = 1;
    k.w.buildings[house].needStock[7] = 3; // tobacco then, cigars now
    const usize cartsBefore = k.w.carts.size();
    const data::SaveDefs saveDefs = defs.saveDefs();
    data::SaveMeta meta;
    nlohmann::json doc = data::worldToJson(k.w, saveDefs, meta);
    CHECK(doc["version"] == 17);
    doc["version"] = 16;
    sim::World loaded;
    REQUIRE(data::worldFromJson(doc, saveDefs, loaded, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(meta.version == 16);
    k.w = std::move(loaded);
    CHECK(k.cartsOf(farm) == 0);
    CHECK(k.w.carts.size() == cartsBefore - 1); // only that one cart went
    CHECK(k.w.buildings[mill].outStock == 2);
    CHECK(k.w.buildings[mill].outReserved == 0); // the sheet is free for somebody else
    CHECK(k.w.buildings[farm].inStock[0] == 0);
    CHECK(k.w.buildings[house].needStock[7] == 3); // what the house had counts as cigars
    CHECK(data::worldToJson(k.w, saveDefs, meta)["version"] == 17);
    // The farm goes on by itself
    int leaves = 0;
    k.run(600, {{farm, &leaves}});
    CHECK(leaves >= 2);
    CHECK(k.w.buildings[farm].status == sim::WorkStatus::Working);

    auto note = [&](int version) {
        sim::Snapshot s;
        sim::RoadScratch scratch;
        sim::publish(k.w, defs.simDefs(), 1, scratch, s);
        return ui::oldSaveNote(defs, s, version);
    };
    CHECK(note(16) == "New rules: citizens need kites, distilleries need coal, and tobacco is rolled into cigars with paper");
    CHECK(note(15) == note(16));
    CHECK(note(17).empty()); // a game of today knows
    // Kites and coal are no news for a game of version 16, only the cigars are
    sim::demolish(k.w, k.bd, farm);
    CHECK(note(16).empty());
    k.w.buildings[house].tier = 2;
    CHECK(note(16).empty());
    CHECK_FALSE(note(15).empty());
}
