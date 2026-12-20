// Build menu (Devlog 098): groups of categories, fields follow their farm, the minimap gives way in a low window.
#include "test_common.h"

#include "game/build_mode.h"

#include <filesystem>
#include <fstream>
#include <set>

TEST_CASE("build menu: every buildable def except fields stands in exactly one group, and each field's farm in one") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const std::vector<std::vector<u16>> groups = BuildMode::menuGroups(defs);
    REQUIRE(groups.size() == 3);
    const auto& b = defs.buildings();
    std::map<u16, int> seen;
    for (const auto& g : groups) {
        CHECK(!g.empty());
        for (const u16 d : g) ++seen[d];
    }
    for (usize i = 0; i < b.size(); ++i) {
        const u16 d = static_cast<u16>(i);
        INFO(b[i].id);
        if (b[i].field) {
            CHECK(seen.count(d) == 0);
            REQUIRE(b[i].fieldFor >= 0);
            CHECK(seen[static_cast<u16>(b[i].fieldFor)] == 1);
            CHECK(BuildMode::fieldOf(defs.buildingDefs(), static_cast<u16>(b[i].fieldFor)) == static_cast<i32>(i));
        } else if (b[i].buildable) {
            CHECK(seen[d] == 1);
        } else {
            CHECK(seen.count(d) == 0);
        }
    }
    // The first group holds infrastructure and housing, roads first: key 1 is still the dirt road
    CHECK(b[groups[0].front()].id == "road");
    bool house = false;
    for (const u16 d : groups[0]) house |= b[d].id == "house";
    CHECK(house);
    CHECK(b[groups[1].front()].id == "woodcutter");
    for (const u16 d : groups[2]) CHECK(defs.categories()[b[d].category] == "processing");
    CHECK(BuildMode::fieldOf(defs.buildingDefs(), static_cast<u16>(defs.buildingIndex("woodcutter"))) == -1);
}

TEST_CASE("build menu: without \"menu\" each category is a group, a stray name only warns") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "neuland_test_build_menu";
    std::filesystem::remove_all(dir);
    std::filesystem::copy(kDefsDir, dir, std::filesystem::copy_options::recursive);
    nlohmann::json j = nlohmann::json::parse(std::ifstream(dir / "buildings.json"), nullptr, true, true);
    j.erase("menu");
    std::ofstream(dir / "buildings.json") << j.dump();
    data::Defs plain;
    REQUIRE(plain.load(dir.string()));
    CHECK(plain.menuGroups().size() == plain.categories().size());
    CHECK(BuildMode::menuGroups(plain).size() == plain.categories().size());

    j["menu"] = {{"processing", "no such category"}, {"processing"}};
    std::ofstream(dir / "buildings.json") << j.dump();
    data::Defs odd;
    REQUIRE(odd.load(dir.string()));
    // processing once, the other three categories alone after it
    REQUIRE(odd.menuGroups().size() == 4);
    CHECK(odd.menuGroups()[0] == std::vector<u8>{3});
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_CASE("build menu: a farm that fits is followed by its field, a red spot keeps the farm") {
    const auto defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.player(1).money = 10000;
    w.city(1, 1).stock[gWood] = 100;
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    auto snapOf = [&]() {
        sim::RoadScratch scratch;
        sim::Snapshot snap;
        sim::publish(w, sd, 1, scratch, snap);
        return snap;
    };
    std::vector<sim::Command> cmds;

    // A red spot (on the trading post): the farm stays selected
    BuildMode bm;
    bm.select(kFarm);
    bm.leftUp({2, 2}, {-1, -1}, snapOf(), defs, cmds);
    CHECK(bm.mode() == BuildMode::Mode::Place);
    CHECK(bm.selectedDef() == kFarm);

    // A free spot: the farm goes into the command, then the field is selected; a drag lays out several
    cmds.clear();
    bm.leftUp({6, 6}, {-1, -1}, snapOf(), defs, cmds);
    REQUIRE(cmds.size() == 1);
    CHECK(std::get<sim::PlaceBuilding>(cmds[0]).def == kFarm);
    CHECK(bm.selectedDef() == kField);
    sim::step(w, sd, cmds);
    REQUIRE(w.buildingAt(6, 6) != nullptr);
    cmds.clear();
    bm.leftDown({8, 6}, defs);
    bm.hover({8, 7});
    bm.leftUp({8, 7}, {-1, -1}, snapOf(), defs, cmds);
    CHECK(cmds.size() == 2);
    CHECK(bm.selectedDef() == kField); // fields stay fields

    // A building without a field stays selected
    cmds.clear();
    bm.select(kWoodcutter);
    bm.leftUp({12, 2}, {-1, -1}, snapOf(), defs, cmds);
    CHECK(cmds.size() == 1);
    CHECK(bm.selectedDef() == kWoodcutter);
}

TEST_CASE("build menu: the minimap takes at most a quarter of a low window, a tall one keeps it whole") {
    const ui::HudMetrics m;
    const ui::HudLayout low = ui::computeLayout(1280, 720, 1.5f, m);
    CHECK(low.minimap.h == 180.f); // a quarter of 720 px, not 270
    const ui::HudLayout before = ui::computeLayout(1280, 720, 1.f, m);
    CHECK(before.minimap.h == 180.f);
    const ui::HudLayout tall = ui::computeLayout(1920, 1080, 1.f, m);
    CHECK(tall.minimap.h == 180.f);
    const ui::HudLayout big = ui::computeLayout(1600, 1000, 1.25f, m);
    CHECK(big.minimap.h == 225.f);
    // The tab gets the room: at 720 px and 150 % it is 90 px taller than with the full minimap
    CHECK(low.content.h >= 250.f);
    CHECK(low.compass.bottom() == low.minimap.y - ui::lp(8.f, 1.5f));
}
