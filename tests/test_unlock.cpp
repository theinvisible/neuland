// Buildings unlocked by residents (Devlog 081, sim/buildings.h: unlocked). Helpers: test_common.h.
#include "test_common.h"

#include <filesystem>
#include <fstream>

namespace {
// The shipped defs, the weaver at 20 pioneers and the distillery at 50 settlers (since Devlog 089 they ship that way), the mill
// with an unknown tier
struct LockedDefs {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "neuland_test_unlock";
    data::Defs defs;
    LockedDefs() {
        std::filesystem::remove_all(dir);
        std::filesystem::copy(kDefsDir, dir, std::filesystem::copy_options::recursive);
        nlohmann::json j = nlohmann::json::parse(std::ifstream(dir / "buildings.json"), nullptr, true, true);
        for (nlohmann::json& b : j["buildings"]) {
            if (b["id"] == "weaver") b["requires"] = {{"tier", "pioneer"}, {"residents", 20}};
            if (b["id"] == "distillery") b["requires"] = {{"tier", "settler"}, {"residents", 50}};
            if (b["id"] == "mill") b["requires"] = {{"tier", "nobody"}, {"residents", 50}}; // unknown tier: a warning, no requirement
        }
        std::ofstream(dir / "buildings.json") << j.dump();
        REQUIRE(defs.load(dir.string()));
    }
    ~LockedDefs() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};
sim::Snapshot snapshotOf(const sim::World& w, const sim::SimDefs& sd, u8 player) {
    sim::Snapshot snap;
    sim::RoadScratch scratch;
    sim::publish(w, sd, player, scratch, snap);
    return snap;
}
} // namespace

TEST_CASE("unlock: a building opens at the required number of residents and stays open for good, each party for itself (Devlog 081)") {
    auto defs = makeTestDefs();
    defs[kMill].reqTier = 1; // 50 settlers
    defs[kMill].reqResidents = 50;
    auto pop = makeTestPop();
    pop.tiers[1].maxResidents = 60; // one house can hold them
    pop.moveInTicks = pop.moveOutTicks = 1 << 20; // nobody moves by itself
    const sim::SimDefs sd{defs, &pop};
    sim::World w = makeFlatWorld(60, 12);
    sim::initEconomy(w, pop);
    w.player(2).kind = sim::PlayerKind::Human;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    const sim::BuildingHandle a = place1(w, defs, kHouse, {6, 1}, 1), b = place1(w, defs, kHouse, {9, 1}, 1);
    REQUIRE(a != 0);
    REQUIRE(b != 0);
    auto state = [&] { return canPlace1(w, defs, kMill, {6, 6}); };
    CHECK(state() == sim::PlaceError::Locked);
    CHECK(canPlace1(w, defs, kMill, {-5, -5}) == sim::PlaceError::Locked); // the reason that counts everywhere
    CHECK(canPlace1(w, defs, kBakery, {6, 6}) == sim::PlaceError::None);

    // Pioneers do not count as settlers, however many there are.
    w.buildings[b].residents = 60;
    run(w, sd, 1);
    CHECK(w.player(1).peakResidents[0] == 60);
    CHECK(w.player(1).peakResidents[1] == 0);
    CHECK(state() == sim::PlaceError::Locked);
    // 49 are not enough, and the command is turned down as well.
    w.buildings[a].tier = 1;
    w.buildings[a].residents = 49;
    run(w, sd, 1);
    CHECK(w.player(1).peakResidents[0] == 109); // settlers count among the pioneers
    CHECK(w.player(1).peakResidents[1] == 49);
    CHECK(state() == sim::PlaceError::Locked);
    const sim::Command mill = sim::PlaceBuilding{kMill, {6, 6}};
    const usize count = w.buildings.size();
    sim::step(w, sd, std::span<const sim::Command>{&mill, 1});
    CHECK(w.buildings.size() == count);
    // 50 are.
    w.buildings[a].residents = 50;
    run(w, sd, 1);
    CHECK(state() == sim::PlaceError::None);
    // They all leave: it stays open.
    w.buildings[a].residents = 0;
    w.buildings[b].residents = 0;
    run(w, sd, 5);
    CHECK(sim::residentsAtLeast(w, defs, 1, 0) == 0);
    CHECK(w.player(1).peakResidents[1] == 50);
    CHECK(state() == sim::PlaceError::None);
    sim::step(w, sd, std::span<const sim::Command>{&mill, 1});
    CHECK(w.buildingAt(6, 6) != nullptr);
    // The other party has gained nothing by it.
    CHECK(w.player(2).peakResidents[0] == 0);
    CHECK_FALSE(sim::unlocked(w, defs[kMill], 2));
    CHECK(sim::unlocked(w, defs[kBakery], 2));
    // The peak is state, but only where there is one.
    const u64 h = sim::worldHash(w);
    w.player(1).peakResidents[1] = 51;
    CHECK(sim::worldHash(w) != h);
}

TEST_CASE("unlock: the peaks are saved, and older worlds count who lives there and what stands there (Devlog 081)") {
    auto defs = makeTestDefs();
    const auto pop = makeTestPop();
    sim::World w = makeFlatWorld(60, 12);
    sim::initEconomy(w, pop);
    w.player(2).kind = sim::PlayerKind::Human;
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) != 0);
    const sim::BuildingHandle a = place1(w, defs, kHouse, {6, 1}, 1), b = place1(w, defs, kHouse, {9, 1}, 1);
    REQUIRE(place1(w, defs, kMill, {6, 6}, 1) != 0);
    w.buildings[a].tier = 1;
    w.buildings[a].residents = 11;
    w.buildings[b].residents = 7;
    w.player(1).peakResidents = {140, 60, 0, 0};
    const data::SaveDefs sd = makeTestSaveDefs(defs, {}, &pop);
    const nlohmann::json good = data::worldToJson(w, sd, {});
    sim::World loaded;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(good, sd, loaded, meta) == data::LoadError::None);
    CHECK(loaded.player(1).peakResidents == w.player(1).peakResidents);
    CHECK(sim::worldHash(loaded) == sim::worldHash(w));

    nlohmann::json old = good;
    old["version"] = 12;
    for (nlohmann::json& p : old["world"]["players"]) p.erase("peak");
    REQUIRE(data::worldFromJson(old, sd, loaded, meta) == data::LoadError::None);
    CHECK(loaded.player(1).peakResidents == std::array<i32, sim::kMaxTiers>{18, 11, 0, 0});
    CHECK(loaded.player(2).peakResidents == std::array<i32, sim::kMaxTiers>{});

    // The mill gets a requirement later on: who has one may go on building them, in a save of any version.
    defs[kMill].reqTier = 1;
    defs[kMill].reqResidents = 50;
    const data::SaveDefs later = makeTestSaveDefs(defs, {}, &pop);
    REQUIRE(data::worldFromJson(old, later, loaded, meta) == data::LoadError::None);
    CHECK(loaded.player(1).peakResidents == std::array<i32, sim::kMaxTiers>{50, 50, 0, 0});
    CHECK(sim::unlocked(loaded, defs[kMill], 1));
    CHECK_FALSE(sim::unlocked(loaded, defs[kMill], 2));

    auto refused = [&](const nlohmann::json& peak) {
        nlohmann::json j = good;
        j["world"]["players"][0]["peak"] = peak;
        sim::World x;
        CHECK(data::worldFromJson(j, sd, x, meta) == data::LoadError::Corrupt);
    };
    refused(nullptr);
    refused(5);
    refused({1, 2, 3, 4, 5});
    refused({-1});
    refused({"many"});
}

TEST_CASE("unlock: buildings.json requires, what the menu says and the message when something opens (Devlog 081)") {
    LockedDefs locked;
    const data::Defs& defs = locked.defs;
    const u16 weaver = static_cast<u16>(defs.buildingIndex("weaver")), distillery = static_cast<u16>(defs.buildingIndex("distillery"));
    CHECK(defs.buildings()[weaver].reqTier == 0);
    CHECK(defs.buildings()[weaver].reqResidents == 20);
    CHECK(defs.buildings()[distillery].reqTier == 1);
    CHECK(defs.buildings()[static_cast<usize>(defs.buildingIndex("mill"))].reqTier == -1);
    CHECK(defs.buildings()[static_cast<usize>(defs.buildingIndex("kontor"))].upgrades[0].reqTier == 1); // the upgrades keep theirs

    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, defs.population());
    REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
    const sim::BuildingHandle h = sim::placeBuilding(w, bd, static_cast<u16>(defs.buildingIndex("house")), {6, 1}, 1, 1);
    w.buildings[h].residents = 8;
    std::vector<u8> seen;
    CHECK(ui::newlyUnlocked(defs, snapshotOf(w, defs.simDefs(), 1), seen).empty()); // a new world is no news
    {
        const sim::Snapshot snap = snapshotOf(w, defs.simDefs(), 1);
        CHECK(ui::lockInfo(defs, snap, weaver).text == "Requires 20 Pioneers (you have 8)");
        CHECK(ui::lockInfo(defs, snap, distillery).text == "Requires 50 Settlers (you have 0)");
        CHECK_FALSE(ui::lockInfo(defs, snap, static_cast<u16>(defs.buildingIndex("fisher"))));
        CHECK(ui::lockInfo(defs, snap, weaver).have == 8);
        CHECK(ui::lockInfo(defs, snap, weaver).need == 20);
        CHECK(ui::placeLine(defs, snap, weaver, {10, 6}, 1).text == "Requires 20 Pioneers (you have 8)");
    }
    w.player(1).peakResidents = {25, 0, 0, 0};
    const sim::Snapshot snap = snapshotOf(w, defs.simDefs(), 1);
    CHECK_FALSE(ui::lockInfo(defs, snap, weaver));
    // Since Devlog 089 the shipped defs open the whole cloth chain at 20 pioneers, sheep farm and pasture with the weaver
    const std::vector<u16> cloth{static_cast<u16>(defs.buildingIndex("farm_sheep")), static_cast<u16>(defs.buildingIndex("pasture")), weaver};
    CHECK(ui::newlyUnlocked(defs, snap, seen) == cloth);
    CHECK(ui::newlyUnlocked(defs, snap, seen).empty()); // said once
}

TEST_CASE("unlock: the AI passes over what is locked and builds it once it is open (Devlog 081)") {
    LockedDefs locked;
    const sim::SimDefs sd = locked.defs.simDefs();
    const sim::BuildingDefs bd = sd.buildings;
    const u16 weaver = static_cast<u16>(locked.defs.buildingIndex("weaver"));
    sim::World w;
    sim::generateWorld(w, locked.defs.mapgen());
    sim::setupMatch(w, sd, sim::defaultMatch(sd, true, locked.defs.mapgen()), static_cast<u16>(sim::kontorDefIndex(bd)), static_cast<u16>(sim::pierDefIndex(bd)));
    const u8 ai = 2;
    REQUIRE(w.player(ai).kind == sim::PlayerKind::Ai);
    auto has = [&](u16 def) { return std::any_of(w.buildings.begin(), w.buildings.end(), [&](const sim::Building& b) { return b.alive && b.owner == ai && b.def == def; }); };
    int opened = -1, built = -1;
    for (int t = 0; t < 30 * 600 && built < 0; ++t) {
        sim::step(w, sd, sim::kNoCommands);
        if (opened < 0 && sim::unlocked(w, bd[weaver], ai)) opened = t;
        if (has(weaver)) built = t;
        if (opened < 0) CHECK_FALSE(w.aiState(ai).goalDef == weaver); // it does not save up for it or count failures
    }
    MESSAGE("weaver open at tick " << opened << ", built at tick " << built);
    CHECK(opened > 0);
    CHECK(built >= opened);
}
