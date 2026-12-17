// Mines: a source that is used up (Devlog 082, sim/deposits.h: mineSite, depositOf). Helpers: test_common.h.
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
    CHECK(sim::mineRot(w, defs[kMine], {5, 11}, 3) == 3); // nothing to turn to
    CHECK(sim::mineRot(w, defs[kMill], {10, 6}, 3) == 3); // not a mine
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
