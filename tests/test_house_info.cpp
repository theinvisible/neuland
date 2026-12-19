// What the house info and the building info say about residents and goods (Devlog 090): one line per good with what it adds,
// what is missing, advance and decline with their reasons, the sign over a house and the warning before a decline.
// Helpers: test_common.h.
#include "test_common.h"

#include <filesystem>
#include <fstream>

namespace {
bool says(const ui::InfoLines& lines, const std::string& text) {
    return std::any_of(lines.begin(), lines.end(), [&](const ui::InfoLine& l) { return l.text.find(text) != std::string::npos; });
}
const ui::InfoLine* lineWith(const ui::InfoLines& lines, const std::string& text) {
    for (const ui::InfoLine& l : lines)
        if (l.text.find(text) != std::string::npos) return &l;
    return nullptr;
}

// One house of the real defs beside a trading post, its state set by hand: the info reads only the snapshot
struct HouseView {
    const data::Defs& defs;
    sim::World w = makeFlatWorld(40, 12);
    sim::BuildingHandle house = 0;
    explicit HouseView(const data::Defs& d) : defs(d) {
        const sim::BuildingDefs bd = defs.buildingDefs();
        sim::initEconomy(w, defs.population());
        REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
        for (i32 x = 1; x <= 8; ++x) sim::placeRoad(w, {x, 4}, 1);
        house = sim::placeBuilding(w, bd, static_cast<u16>(defs.buildingIndex("house")), {5, 5}, 1, 1);
        REQUIRE(house != 0);
        b().status = sim::WorkStatus::Working;
    }
    sim::Building& b() { return w.buildings[house]; }
    usize slot(const char* good) const {
        const i32 g = defs.goodIndex(good);
        const sim::PopulationDef& pop = defs.population();
        for (usize k = 0; k < pop.slots(); ++k)
            for (const i32 x : pop.needs[k].goods)
                if (x == g) return k;
        FAIL("no slot for " << good);
        return 0;
    }
    void stock(std::initializer_list<const char*> goods, u8 amount = 3) {
        for (const char* g : goods) b().needStock[slot(g)] = amount;
    }
    sim::Snapshot snap() {
        sim::Snapshot s;
        sim::RoadScratch scratch;
        sim::publish(w, defs.simDefs(), 1, scratch, s);
        return s;
    }
    ui::InfoLines lines() {
        const sim::Snapshot s = snap();
        return ui::buildingInfoLines(defs, s, s.world.buildings[house], house);
    }
};

const data::Defs& realDefs() {
    static data::Defs d = [] {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        return defs;
    }();
    return d;
}
} // namespace

TEST_CASE("house info: how many live there, what is missing, and what every good adds (Devlog 090)") {
    HouseView h(realDefs());
    h.b().tier = 1;
    h.b().residents = 13;
    h.stock({"fish", "cloth", "smoked_fish", "bread"});
    const ui::InfoLines l = h.lines();
    CHECK(says(l, "Tier: Settlers"));
    const ui::InfoLine* sum = lineWith(l, "13 of 15 residents");
    REQUIRE(sum);
    CHECK(sum->text == "13 of 15 residents · missing: Felt hats");
    CHECK(sum->tone == ui::Tone::Warn);
    const ui::InfoLine* hats = lineWith(l, "Felt hats 0/6");
    REQUIRE(hats);
    CHECK(hats->text == "Felt hats 0/6 · +2 residents");
    CHECK(hats->tone == ui::Tone::Warn);
    CHECK(hats->good == realDefs().goodIndex("felt_hat"));
    const ui::InfoLine* smoked = lineWith(l, "Smoked fish 3/6");
    REQUIRE(smoked);
    CHECK(smoked->text == "Smoked fish 3/6 · +2 residents");
    CHECK(smoked->tone == ui::Tone::Ok);
    CHECK(says(l, "Alcohol/Tobacco 0/6 · to advance to Citizens"));
    CHECK(says(l, "Carriers: "));
    CHECK_FALSE(says(l, "Declines"));

    h.stock({"felt_hat"});
    CHECK(lineWith(h.lines(), "13 of 15 residents")->text == "13 of 15 residents · more are moving in");
    h.b().residents = 15;
    CHECK(lineWith(h.lines(), "15 of 15 residents")->tone == ui::Tone::Ok);
}

TEST_CASE("house info: the advance good is named, the bar only shows while the house advances (Devlog 090)") {
    HouseView h(realDefs());
    h.b().residents = 5;
    h.stock({"fish"});
    ui::InfoLines l = h.lines();
    CHECK(says(l, "5 of 8 residents · missing: Cloth"));
    CHECK(says(l, "Smoked fish 0/6 · to advance to Settlers"));
    CHECK(lineWith(l, "Smoked fish 0/6")->tone == ui::Tone::Dim); // a chance, not a lack
    CHECK(says(l, "Advances to Settlers when full and with Smoked fish"));
    CHECK_FALSE(says(l, "Advancing to"));
    CHECK_FALSE(says(l, "Bread")); // what pioneers do not want yet is not listed

    h.b().residents = 8;
    h.stock({"cloth", "smoked_fish"});
    h.b().advance = static_cast<u32>(realDefs().population().advanceTicks / 2);
    l = h.lines();
    const ui::InfoLine* bar = lineWith(l, "Advancing to Settlers");
    REQUIRE(bar);
    CHECK(bar->progress == doctest::Approx(0.5f).epsilon(0.01));
    CHECK_FALSE(says(l, "Advances to"));
}

TEST_CASE("house info: a coming decline says when and why; taxes that drive people out are named (Devlog 090)") {
    HouseView h(realDefs());
    const sim::PopulationDef& pop = realDefs().population();
    h.b().tier = 1;
    h.b().residents = 7;
    h.stock({"smoked_fish", "bread", "felt_hat"}); // 2 + 3 + 2 = 7, the pioneers held 8
    h.b().unmet = static_cast<u16>(pop.declineTicks / 4);
    ui::InfoLines l = h.lines();
    const ui::InfoLine* d = lineWith(l, "Declines to Pioneers in ");
    REQUIRE(d);
    CHECK(d->tone == ui::Tone::Warn);
    CHECK(d->text.find("the goods make room for only 7, it needs 8") != std::string::npos);
    CHECK(d->progress == doctest::Approx(0.25f).epsilon(0.01));
    CHECK(says(l, "missing: Fish, Cloth"));

    h.w.city(1, 1).taxRate[1] = static_cast<u8>(pop.stayMaxTax + 10);
    CHECK(says(h.lines(), "everybody moves out"));
    h.w.city(1, 1).taxRate[1] = static_cast<u8>(pop.growthMaxTax + 10);
    if (pop.growthMaxTax + 10 <= pop.stayMaxTax) CHECK(says(h.lines(), "nobody moves in"));
}

TEST_CASE("house info: an optional good is marked as such, in the house and in the building info (Devlog 090)") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "neuland_test_house_info";
    fs::remove_all(dir);
    fs::copy(kDefsDir, dir, fs::copy_options::recursive);
    nlohmann::json j = nlohmann::json::parse(std::ifstream(dir / "population.json"), nullptr, true, true);
    j["needs"].push_back({{"goods", {"tobacco"}}, {"residents", 2}, {"fromTier", "settler"}, {"optional", true}, {"perResidentPerMinute", 0.01}});
    std::ofstream(dir / "population.json") << j.dump();
    data::Defs defs;
    REQUIRE(defs.load(dir.string()));
    HouseView h(defs);
    h.b().tier = 1;
    h.b().residents = 15;
    h.stock({"fish", "cloth", "smoked_fish", "bread", "felt_hat"});
    h.b().needStock[defs.population().slots() - 1] = 2;
    const ui::InfoLines l = h.lines();
    CHECK(says(l, "15 of 17 residents · more are moving in"));
    CHECK(says(l, "Tobacco 2/6 · +2 residents (optional)"));
    CHECK(says(ui::buildingDatasheetLines(defs, static_cast<u16>(defs.buildingIndex("house"))), "  optional: Tobacco +2"));
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("house building info: what each tier wants, only what is new on it (Devlog 090)") {
    const data::Defs& defs = realDefs();
    const ui::InfoLines l = ui::buildingDatasheetLines(defs, static_cast<u16>(defs.buildingIndex("house")));
    CHECK(says(l, "Pioneers, up to 8 residents: Fish +5, Cloth +3"));
    CHECK(says(l, "  advance with Smoked fish"));
    const ui::InfoLine* settlers = lineWith(l, "Settlers, up to 15 residents: also ");
    REQUIRE(settlers);
    CHECK(settlers->text.find("Smoked fish +2") != std::string::npos);
    CHECK(settlers->text.find("Bread +3") != std::string::npos);
    CHECK(settlers->text.find("Felt hats +2") != std::string::npos);
    CHECK(settlers->text.find("Fish +5") == std::string::npos);
    CHECK(says(l, "  advance with Alcohol/Tobacco"));
    CHECK(says(l, "Citizens, up to 25 residents: also Alcohol/Tobacco +10"));
    CHECK(says(l, "Carriers: 1, one more per 10 residents"));
}

TEST_CASE("house sign: only a house that loses people is in danger, not one that is not full yet (Devlog 090)") {
    sim::Building b;
    b.residents = 5;
    b.progress = 40; // moving in, cloth missing
    CHECK_FALSE(sim::houseInDanger(b));
    b.progress = 40 | sim::kMovingOut;
    CHECK(sim::houseInDanger(b));
    b.residents = 0; // nobody left to move out
    CHECK_FALSE(sim::houseInDanger(b));
    b.progress = 0;
    b.unmet = 1;
    CHECK(sim::houseInDanger(b));

    // In a running house: without fish the pioneers move out, and the sign goes up
    HouseView h(realDefs());
    h.b().residents = 8;
    h.stock({"cloth"});
    const sim::SimDefs sd = realDefs().simDefsNoAi();
    for (int t = 0; t < 5; ++t) sim::step(h.w, sd, sim::kNoCommands);
    CHECK(sim::houseInDanger(h.b()));
    CHECK(h.b().residents == 8); // nobody has left yet
}

TEST_CASE("decline warning: once when a house is halfway, again only after it was safe; never for others (Devlog 090)") {
    HouseView h(realDefs());
    const sim::PopulationDef& pop = realDefs().population();
    const u16 half = static_cast<u16>(pop.declineTicks / 2);
    h.b().tier = 1;
    h.b().residents = 7;
    h.stock({"cloth", "smoked_fish", "bread", "felt_hat"});
    h.b().unmet = half;
    std::vector<u8> seen;
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 0); // the first look only takes note

    h.b().unmet = 0;
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 0);
    h.b().unmet = static_cast<u16>(half - 1);
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 0); // not halfway yet
    h.b().unmet = half;
    const ui::DeclineNews n = ui::newlyDeclining(realDefs(), h.snap(), seen);
    CHECK(n.houses == 1);
    CHECK(n.island == h.b().island);
    CHECK(n.missing == "Fish");
    h.b().unmet = static_cast<u16>(half + 100);
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 0); // said once

    h.b().unmet = 0; // safe again, then the next time
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 0);
    h.b().unmet = half;
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 1);

    h.b().unmet = 0;
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 0);
    h.b().owner = 2; // somebody else's house
    h.b().unmet = half;
    CHECK(ui::newlyDeclining(realDefs(), h.snap(), seen).houses == 0);
}
