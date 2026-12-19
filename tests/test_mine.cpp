// The tool chain: mines, a source that is used up (Devlog 082, sim/deposits.h: mineSite, depositOf), and the charcoal burner (083). Helpers: test_common.h.
#include "test_common.h"

#include "sim/deposits.h"

namespace {
constexpr i32 gIronOre = 11;
// makeTestDefs() plus a mine, def kMine
constexpr u16 kMine = 16;
std::vector<sim::BuildingDef> makeMineDefs() {
    auto defs = makeTestDefs();
    sim::BuildingDef m;
    m.id = "mine";
    m.footprint = {2, 2};
    m.terrainMask = sim::terrainBit(sim::Terrain::Grass);
    m.depositGood = gIronOre;
    m.production.outputGood = gIronOre;
    m.production.outputAmount = 1;
    m.production.cycleTicks = 10;
    m.buffer = 4;
    defs.push_back(m);
    return defs;
}
// Trading post at {1,1}, a deposit in a lone mountain tile at {10,5}, a road along y = 8 from the trading post
sim::World makeMineWorld(const std::vector<sim::BuildingDef>& defs, i32 ore) {
    sim::World w = makeFlatWorld(60, 16);
    w.at(10, 5).terrain = sim::Terrain::Mountain;
    w.deposits.push_back({{10, 5}, gIronOre, ore, ore});
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    for (i32 y = 4; y <= 8; ++y) placeRoad(w, defs, {2, y});
    for (i32 x = 3; x <= 16; ++x) placeRoad(w, defs, {x, 8});
    w.player(2).kind = sim::PlayerKind::Human;
    return w;
}
i32 oreAbove(const sim::World& w) { // in storage, in buffers and on carts
    i32 n = w.city(1, 1).stock[static_cast<usize>(gIronOre)];
    for (const sim::Building& b : w.buildings)
        if (b.alive && b.def == kMine) n += b.outStock;
    for (const sim::Cart& c : w.carts)
        if (c.good == gIronOre) n += c.amount;
    return n;
}
} // namespace

TEST_CASE("mine: only along the edge of a deposit that holds something and that nobody works yet (Devlog 082)") {
    const auto defs = makeMineDefs();
    sim::World w = makeMineWorld(defs, 100);
    auto at = [&](IVec2 o) { return canPlace1(w, defs, kMine, o); };
    CHECK(at({10, 6}) == sim::PlaceError::None); // south of it
    CHECK(at({9, 6}) == sim::PlaceError::None);
    CHECK(at({8, 5}) == sim::PlaceError::None);  // west
    CHECK(at({11, 4}) == sim::PlaceError::None); // east
    CHECK(at({10, 3}) == sim::PlaceError::None); // north
    CHECK(at({11, 6}) == sim::PlaceError::NoDeposit); // only the corner
    CHECK(at({8, 3}) == sim::PlaceError::NoDeposit);
    CHECK(at({5, 5}) == sim::PlaceError::NoDeposit);
    CHECK(at({9, 5}) == sim::PlaceError::BadTerrain); // on top of it
    CHECK(canPlace1(w, defs, kMill, {5, 5}) == sim::PlaceError::None); // nobody else cares
    w.deposits[0].good = gGrain; // a deposit of something else
    CHECK(at({10, 6}) == sim::PlaceError::NoDeposit);
    w.deposits[0].good = gIronOre;

    REQUIRE(place1(w, defs, kMine, {10, 6}, 1) != 0);
    CHECK(at({8, 5}) == sim::PlaceError::DepositTaken);
    CHECK(at({10, 3}) == sim::PlaceError::DepositTaken);
    sim::demolish(w, defs, w.at(10, 6).building);
    CHECK(at({8, 5}) == sim::PlaceError::None);
    w.deposits[0].amount = 0;
    CHECK(at({8, 5}) == sim::PlaceError::DepositEmpty);
}

TEST_CASE("mine: exactly as much comes out as was in the ground, then it is exhausted — also after demolishing and rebuilding (Devlog 082)") {
    const auto defs = makeMineDefs();
    const sim::SimDefs sd{defs, nullptr};
    sim::World w = makeMineWorld(defs, 100);
    sim::BuildingHandle m = place1(w, defs, kMine, {10, 6}, 1);
    REQUIRE(m != 0);
    run(w, sd, 9);
    CHECK(w.deposits[0].amount == 100);
    run(w, sd, 1); // the cycle is done: one out of the ground, one in the buffer
    CHECK(w.deposits[0].amount == 99);
    CHECK(w.buildings[m].outStock == 1);
    for (int t = 0; t < 300; ++t) {
        run(w, sd, 1);
        REQUIRE(oreAbove(w) + w.deposits[0].amount == 100); // nothing is lost and nothing appears from nowhere
    }
    // Torn down and built again elsewhere along the deposit: it goes on where it stopped. Only what lay in the buffer is lost.
    const i32 lost = w.buildings[m].outStock;
    const i32 left = w.deposits[0].amount;
    CHECK(left < 100);
    CHECK(left > 0);
    sim::demolish(w, defs, m);
    run(w, sd, 200);
    CHECK(w.deposits[0].amount == left);
    m = place1(w, defs, kMine, {9, 6}, 1);
    REQUIRE(m != 0);
    run(w, sd, 6000);
    CHECK(w.deposits[0].amount == 0);
    CHECK(w.city(1, 1).stock[static_cast<usize>(gIronOre)] == 100 - lost);
    CHECK(w.buildings[m].status == sim::WorkStatus::Exhausted);
    CHECK(w.buildings[m].progress == 0);
    CHECK(canPlace1(w, defs, kMine, {10, 3}) == sim::PlaceError::DepositEmpty);
    // The last rest, where a cycle would bring more than there is
    auto big = defs;
    big[kMine].production.outputAmount = 3;
    sim::World r = makeMineWorld(big, 4);
    REQUIRE(place1(r, big, kMine, {10, 6}, 1) != 0);
    run(r, sim::SimDefs{big, nullptr}, 2000);
    CHECK(r.deposits[0].amount == 0);
    CHECK(r.city(1, 1).stock[static_cast<usize>(gIronOre)] == 4);
}

TEST_CASE("mine: a deposit belongs to the mine that was there first (Devlog 082)") {
    const auto defs = makeMineDefs();
    const sim::SimDefs sd{defs, nullptr};
    sim::World w = makeMineWorld(defs, 100);
    const sim::BuildingHandle first = sim::placeBuilding(w, defs, kMine, {10, 6}, 1, 1); // placed past the checks
    run(w, sd, 1);
    const sim::BuildingHandle second = sim::placeBuilding(w, defs, kMine, {8, 5}, 1, 1);
    CHECK(sim::depositOf(w, defs, first) == 0);
    CHECK(sim::depositOf(w, defs, second) == -1);
    CHECK(sim::depositOf(w, defs, 1) == -1); // the trading post
    for (i32 y = 7; y < 8; ++y) placeRoad(w, defs, {8, y});
    run(w, sd, 100);
    CHECK(w.buildings[second].status == sim::WorkStatus::NoResource);
    CHECK(w.buildings[second].outStock == 0);
    sim::demolish(w, defs, first);
    run(w, sd, 1);
    CHECK(w.buildings[second].status == sim::WorkStatus::Working);
}

TEST_CASE("mine: it turns its back to the mountain, whatever the player chose (Devlog 082)") {
    const auto defs = makeMineDefs();
    const std::pair<IVec2, u8> sides[] = {{{10, 6}, u8{0}}, {{9, 6}, u8{0}}, {{11, 5}, u8{1}}, {{11, 4}, u8{1}}, {{10, 3}, u8{2}}, {{8, 4}, u8{3}}};
    for (const auto& [origin, rot] : sides)
        for (u8 chosen = 0; chosen < 4; ++chosen) {
            CAPTURE(origin.x);
            CAPTURE(origin.y);
            sim::World w = makeMineWorld(defs, 100);
            const sim::BuildingHandle m = sim::placeBuilding(w, defs, kMine, origin, 1, 1, chosen);
            CHECK(w.buildings[m].rot == rot);
        }
    const sim::World w = makeMineWorld(defs, 100);
    CHECK(sim::siteRot(w, defs[kMine], {5, 11}, 3) == 3); // nothing to turn to
    CHECK(sim::siteRot(w, defs[kMill], {10, 6}, 3) == 3); // not a mine
}

TEST_CASE("mine: iron_mine in buildings.json, its texts and the state in a savegame (Devlog 082)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const i32 mine = defs.buildingIndex("iron_mine");
    REQUIRE(mine >= 0);
    const sim::BuildingDef& d = bd[static_cast<usize>(mine)];
    CHECK(d.depositGood == defs.goodIndex("iron_ore"));
    CHECK(d.production.outputGood == d.depositGood);
    CHECK(d.reqTier == 1);
    CHECK(d.reqResidents == 50);
    for (const sim::GoodAmount& m : d.cost.materials) CHECK(m.first != defs.goodIndex("tools")); // otherwise nobody who has run out gets any

    sim::World w = makeFlatWorld(60, 16);
    sim::initEconomy(w, defs.population());
    w.at(10, 5).terrain = sim::Terrain::Mountain;
    w.deposits.push_back({{10, 5}, d.depositGood, 2, 100});
    REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
    for (i32 y = 4; y <= 8; ++y) sim::placeRoad(w, {2, y}, 1);
    for (i32 x = 3; x <= 12; ++x) sim::placeRoad(w, {x, 8}, 1);
    auto snapshot = [&] {
        sim::Snapshot snap;
        sim::RoadScratch scratch;
        sim::publish(w, defs.simDefs(), 1, scratch, snap);
        return snap;
    };
    auto says = [](const ui::InfoLines& lines, const std::string& text) {
        return std::any_of(lines.begin(), lines.end(), [&](const ui::InfoLine& l) { return l.text.find(text) != std::string::npos; });
    };
    ui::GhostEfficiency g = ui::ghostEfficiency(defs, snapshot(), static_cast<u16>(mine), {10, 6}, 1);
    CHECK(g.show);
    CHECK(g.title.text == "Iron ore");
    CHECK(g.detail.text == "2/100 left");
    CHECK_FALSE(ui::ghostEfficiency(defs, snapshot(), static_cast<u16>(mine), {5, 10}, 1).show);
    CHECK(says(ui::buildingDatasheetLines(defs, static_cast<u16>(mine)), "needs a deposit at the mountain: Iron ore"));

    const sim::BuildingHandle h = sim::placeBuilding(w, bd, static_cast<u16>(mine), {10, 6}, 1, 1);
    std::vector<i32> seen;
    CHECK(ui::newlyExhausted(defs, snapshot(), seen).empty());
    CHECK(says(ui::buildingInfoLines(defs, snapshot(), w.buildings[h], h), "Deposit: Iron ore 2/100"));
    CHECK(ui::ghostEfficiency(defs, snapshot(), static_cast<u16>(mine), {8, 5}, 1).detail.text == "another mine works this deposit");
    run(w, defs.simDefsNoAi(), d.production.cycleTicks + 1);
    CHECK(w.deposits[0].amount == 1);
    CHECK(ui::newlyExhausted(defs, snapshot(), seen).empty());
    run(w, defs.simDefsNoAi(), d.production.cycleTicks + 1);
    CHECK(w.deposits[0].amount == 0);
    CHECK(w.buildings[h].status == sim::WorkStatus::Exhausted);
    CHECK(ui::newlyExhausted(defs, snapshot(), seen) == std::vector<i32>{d.depositGood});
    CHECK(ui::newlyExhausted(defs, snapshot(), seen).empty()); // said once
    CHECK(says(ui::buildingInfoLines(defs, snapshot(), w.buildings[h], h), "Exhausted"));
    CHECK(says(ui::buildingInfoLines(defs, snapshot(), w.buildings[h], h), "demolish the mine"));

    const data::SaveDefs save = defs.saveDefs();
    w.player(1).peakResidents = {50, 50, 0, 0};
    sim::World back;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(data::worldToJson(w, save, {}), save, back, meta) == data::LoadError::None);
    CHECK(back.buildings[h].status == sim::WorkStatus::Exhausted);
    CHECK(sim::worldHash(back) == sim::worldHash(w));
}

TEST_CASE("charcoal burner: coal from the forest around it, and no tree works for two (Devlog 083, 084)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const u16 burner = static_cast<u16>(defs.buildingIndex("charcoal_burner")), cutter = static_cast<u16>(defs.buildingIndex("woodcutter"));
    const usize coal = static_cast<usize>(defs.goodIndex("coal")), wood = static_cast<usize>(defs.goodIndex("wood"));
    REQUIRE(burner < bd.size());
    CHECK(bd[burner].production.inputs.empty()); // the wood comes out of the forest, not out of the storage
    CHECK(bd[burner].reqTier == 1);
    CHECK(bd[burner].reqResidents == 50);
    for (const sim::GoodAmount& m : bd[burner].cost.materials) CHECK(m.first != defs.goodIndex("tools"));

    sim::World w = makeFlatWorld(80, 20);
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
    w.city(1, 1).stock[wood] = 50;
    for (i32 y = 4; y <= 8; ++y) sim::placeRoad(w, {2, y}, 1);
    for (i32 x = 3; x <= 14; ++x) sim::placeRoad(w, {x, 8}, 1);
    CHECK(sim::canPlace(w, bd, burner, {8, 9}, 1) == sim::PlaceError::Locked);
    w.player(1).peakResidents = {50, 50, 0, 0};
    CHECK(sim::canPlace(w, bd, burner, {8, 9}, 1) == sim::PlaceError::None);

    const sim::BuildingHandle a = sim::placeBuilding(w, bd, burner, {8, 9}, 1, 1);
    run(w, defs.simDefsNoAi(), 2);
    CHECK(w.buildings[a].status == sim::WorkStatus::NoResource); // no tree far and wide
    // Forest can be planted in its range, and only there.
    CHECK(sim::canPlantForest(w, bd, {8, 14}, 1) == sim::PlaceError::NoResourceOwner);
    CHECK(sim::canPlantForest(w, bd, {8, 12}, 1) == sim::PlaceError::None);
    for (i32 y = 11; y <= 13; ++y)
        for (i32 x = 5; x <= 12; ++x) {
            const sim::Command plant = sim::PlantForest{{x, y}};
            sim::step(w, defs.simDefsNoAi(), std::span<const sim::Command>{&plant, 1});
        }
    run(w, defs.simDefsNoAi(), 1);
    CHECK(w.buildings[a].efficiency == 100); // 24 tiles in range, 20 are enough
    CHECK(w.buildings[a].status == sim::WorkStatus::Working);

    // A woodcutter beside it only gets the trees the older burner leaves, and the preview says so before it is built.
    const i32 all = sim::countResourceTiles(w, bd, {10, 9}, {2, 2}, bd[cutter].resource, 1);
    CHECK(all == 18);
    const u8 preview = sim::resourceEfficiency(w, bd, cutter, {10, 9}, 1);
    const sim::BuildingHandle c = sim::placeBuilding(w, bd, cutter, {10, 9}, 1, 1);
    run(w, defs.simDefsNoAi(), 1);
    CHECK(w.buildings[a].efficiency == 100);
    CHECK(w.buildings[c].efficiency == preview);
    std::vector<IVec2> mine, others;
    sim::claimedResourceTileList(w, bd, burner, {8, 9}, 1, a, mine);
    sim::claimedResourceTileList(w, bd, cutter, {10, 9}, 1, c, others);
    CHECK(mine.size() == 20);
    CHECK(others.size() == 4); // 24 trees in all
    for (const IVec2 t : others) CHECK(std::find(mine.begin(), mine.end(), t) == mine.end());
    // The other way round: once the burner is gone the woodcutter has them all, and a new burner gets what is left.
    sim::demolish(w, bd, a);
    run(w, defs.simDefsNoAi(), 1);
    CHECK(w.buildings[c].efficiency == 90);
    const sim::BuildingHandle b = sim::placeBuilding(w, bd, burner, {8, 9}, 1, 1);
    run(w, defs.simDefsNoAi(), 1);
    CHECK(w.buildings[c].efficiency == 90);
    CHECK(w.buildings[b].efficiency == 30); // 6 of 20
    sim::demolish(w, bd, c);
    run(w, defs.simDefsNoAi(), 1);
    CHECK(w.buildings[b].efficiency == 100);

    const i32 before = w.city(1, 1).stock[coal];
    run(w, defs.simDefsNoAi(), 2400);
    const i32 made = w.city(1, 1).stock[coal] - before;
    CHECK(made >= 8); // one in 240 ticks, the last ones may still be on the way
    CHECK(made <= 11);
    CHECK(countTerrain(w, sim::Terrain::Forest) == 24); // the forest stays
}

TEST_CASE("tool chain: nothing on the way to a tool costs a tool, and all of it opens together (Devlog 084)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const i32 tools = defs.goodIndex("tools");
    std::vector<i32> wanted{tools};
    std::vector<std::string> chain;
    for (usize i = 0; i < wanted.size(); ++i)
        for (const sim::BuildingDef& d : defs.buildings()) {
            if (d.production.outputGood != wanted[i]) continue;
            CAPTURE(d.id);
            chain.push_back(d.id);
            for (const sim::GoodAmount& m : d.cost.materials) CHECK(m.first != tools); // whoever has run out would never get any again
            CHECK(d.reqTier == 1);
            CHECK(d.reqResidents == 50);
            CHECK(d.production.inputs.size() <= 2); // carts fetch no third ingredient
            for (const sim::GoodAmount& in : d.production.inputs)
                if (std::find(wanted.begin(), wanted.end(), in.first) == wanted.end()) wanted.push_back(in.first);
        }
    std::sort(chain.begin(), chain.end());
    CHECK(chain == std::vector<std::string>{"charcoal_burner", "iron_mine", "smelter", "toolsmith"});
}

TEST_CASE("tool chain: from the mountain to the tool, one for every ore (Devlog 084)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    auto def = [&](const char* id) { return static_cast<u16>(defs.buildingIndex(id)); };
    auto good = [&](const char* id) { return static_cast<usize>(defs.goodIndex(id)); };
    sim::World w = makeFlatWorld(80, 24);
    sim::initEconomy(w, defs.population());
    w.at(12, 4).terrain = sim::Terrain::Mountain;
    w.deposits.push_back({{12, 4}, defs.goodIndex("iron_ore"), 12, 12});
    for (i32 y = 12; y < 18; ++y)
        for (i32 x = 4; x < 12; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
    for (i32 y = 4; y <= 8; ++y) sim::placeRoad(w, {2, y}, 1);
    for (i32 x = 3; x <= 16; ++x) sim::placeRoad(w, {x, 8}, 1);
    const sim::BuildingHandle mine = sim::placeBuilding(w, bd, def("iron_mine"), {12, 5}, 1, 1);
    sim::placeRoad(w, {12, 7}, 1);
    sim::placeBuilding(w, bd, def("charcoal_burner"), {6, 9}, 1, 1);
    const sim::BuildingHandle smelter = sim::placeBuilding(w, bd, def("smelter"), {9, 6}, 1, 1), smith = sim::placeBuilding(w, bd, def("toolsmith"), {5, 6}, 1, 1);
    auto total = [&](usize g) { // in storage, buffers and on carts
        i32 n = w.city(1, 1).stock[g];
        for (const sim::Building& b : w.buildings) {
            if (!b.alive) continue;
            const sim::BuildingDef::Production& p = bd[b.def].production;
            if (p.outputGood == static_cast<i32>(g)) n += b.outStock;
            for (usize k = 0; k < p.inputs.size(); ++k)
                if (p.inputs[k].first == static_cast<i32>(g)) n += b.inStock[k];
        }
        for (const sim::Cart& c : w.carts)
            if (c.good == static_cast<i32>(g)) n += c.amount;
        return n;
    };
    auto iron = [&] { // every unit of iron there is, in whatever form
        return w.deposits[0].amount + total(good("iron_ore")) + (w.buildings[smelter].progress > 0 ? 1 : 0) + total(good("iron_bar")) + (w.buildings[smith].progress > 0 ? 1 : 0) + total(good("tools"));
    };
    for (int t = 0; t < 8000; ++t) {
        run(w, defs.simDefsNoAi(), 1);
        REQUIRE(iron() == 12);
    }
    CHECK(w.city(1, 1).stock[good("tools")] == 12);
    CHECK(w.buildings[mine].status == sim::WorkStatus::Exhausted);
    CHECK(w.buildings[smelter].status == sim::WorkStatus::MissingInput);
}

TEST_CASE("tool chain: ore and coal go by ship, the tools are made on another island (Devlog 084)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = defs.simDefsNoAi();
    const u16 kontor = static_cast<u16>(sim::kontorDefIndex(bd)), pier = static_cast<u16>(sim::pierDefIndex(bd));
    const i32 ore = defs.goodIndex("iron_ore"), coal = defs.goodIndex("coal"), bar = defs.goodIndex("iron_bar"), tools = defs.goodIndex("tools");
    sim::World w = makeTwoIslands();
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeStartKontor(w, bd, kontor, pier, 1, 1));
    REQUIRE(sim::placeStartKontor(w, bd, kontor, pier, 2, 1));
    REQUIRE(sim::placeStartShip(w, bd, defs.shipDefs(), 0, 1) == 1);
    w.city(1, 1).stock[static_cast<usize>(ore)] = 20;
    w.city(1, 1).stock[static_cast<usize>(coal)] = 20;
    // Both workshops wherever there is room beside the trading post of island 2, and a road around everything
    int built = 0;
    for (const char* id : {"smelter", "toolsmith"}) {
        bool done = false;
        for (i32 y = 7; y < 12 && !done; ++y)
            for (i32 x = 27; x < 35 && !done; ++x) {
                bool free = true;
                for (i32 dy = -1; dy <= 2; ++dy)
                    for (i32 dx = -1; dx <= 2; ++dx) free = free && w.inBounds(x + dx, y + dy) && w.at(x + dx, y + dy).island == 2 && w.at(x + dx, y + dy).building == 0;
                if (free) done = sim::placeBuilding(w, bd, static_cast<u16>(defs.buildingIndex(id)), {x, y}, 2, 1) != 0;
            }
        built += done;
    }
    REQUIRE(built == 2);
    for (i32 y = 6; y < 15; ++y)
        for (i32 x = 26; x < 37; ++x)
            if (w.at(x, y).island == 2 && w.at(x, y).building == 0) sim::placeRoad(w, {x, y}, 1);
    sim::TradeRoute r;
    r.active = true;
    r.stops[0] = {1, {{ore, 20}, {coal, 20}, {bar, -50}}};
    r.stops[1] = {2, {{ore, -50}, {coal, -50}}};
    const sim::Command go = sim::SetRoute{1, r};
    sim::step(w, sd, std::span<const sim::Command>{&go, 1});
    run(w, sd, 12000);
    CHECK(w.city(1, 1).stock[static_cast<usize>(ore)] == 0);
    CHECK(w.city(2, 1).stock[static_cast<usize>(tools)] == 20);
}
