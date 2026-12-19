// Safflower (Devlog 091): a raw material only the warm islands grow, the farm with its fields, and savegames from before it.
// Helpers: test_common.h.
#include "test_common.h"

#include "sim/pathfind.h"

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

u32 bit(const char* good) {
    const int g = realDefs().goodIndex(good);
    REQUIRE(g >= 0);
    return 1u << static_cast<u32>(g);
}

// The test defs plus the real safflower farm and field, free from the start; their links point at the numbers here
struct SafflowerDefs {
    std::vector<sim::BuildingDef> defs = makeTestDefs();
    u16 farm = 0, field = 0;
    SafflowerDefs() {
        for (const char* id : {"farm_safflower", "field_safflower"}) {
            sim::BuildingDef d = realDef(id);
            d.reqTier = -1;
            d.cost = {};
            defs.push_back(d);
        }
        farm = static_cast<u16>(defs.size() - 2);
        field = static_cast<u16>(defs.size() - 1);
        defs[farm].resource.buildingDefs = {field};
        defs[field].fieldFor = farm;
    }
};
} // namespace

TEST_CASE("safflower: defs — a fertility, farm and field after the tobacco pattern, unlocked at 100 settlers (Devlog 091)") {
    const data::Defs& defs = realDefs();
    const int good = defs.goodIndex("safflower");
    REQUIRE(good >= 0);
    CHECK(defs.goods()[static_cast<usize>(good)].fertility);
    CHECK(good == static_cast<int>(defs.goods().size()) - 1); // new goods go to the end
    const sim::BuildingDef& farm = realDef("farm_safflower");
    const sim::BuildingDef& field = realDef("field_safflower");
    CHECK(farm.fertilityGood == good);
    CHECK(farm.production.inputs.empty());
    CHECK(farm.production.outputGood == good);
    CHECK(farm.production.outputAmount == 1);
    CHECK(farm.production.cycleTicks == 190);
    REQUIRE(farm.resource.buildingDefs.size() == 1);
    CHECK(farm.resource.buildingDefs[0] == static_cast<u16>(defs.buildingIndex("field_safflower")));
    CHECK(farm.resource.tiles == 12);
    CHECK(field.field);
    CHECK(field.fieldFor == defs.buildingIndex("farm_safflower"));
    for (const sim::BuildingDef* d : {&farm, &field}) {
        CAPTURE(d->id);
        CHECK(d->reqTier == 1);
        CHECK(d->reqResidents == 100);
    }
    // New buildings go to the end; only the villages come after them
    const int last = defs.buildingIndex("field_safflower");
    CHECK(defs.buildingIndex("farm_safflower") == last - 1);
    for (usize i = static_cast<usize>(last) + 1; i < defs.buildings().size(); ++i) CHECK(defs.buildings()[i].village.active);
    // E5: no village sells it, or nobody would need the warm island
    for (const sim::BuildingDef& d : defs.buildings())
        for (const sim::BuildingDef::Village::Good& g : d.village.goods) CHECK_FALSE((g.good == good && g.sell));
}

TEST_CASE("safflower: farm and field locked below 100 settlers (Devlog 091)") {
    for (const char* id : {"farm_safflower", "field_safflower"}) {
        CAPTURE(id);
        const sim::BuildingDef& d = realDef(id);
        sim::World w = makeFlatWorld(20, 10);
        w.player(1).peakResidents[0] = 500;
        w.player(1).peakResidents[1] = 99;
        CHECK_FALSE(sim::unlocked(w, d, 1));
        w.player(1).peakResidents[1] = 100;
        CHECK(sim::unlocked(w, d, 1));
    }
}

TEST_CASE("safflower: grows exactly on the warm islands of both maps, and the player's ship reaches each of them (Devlog 091)") {
    for (const char* map : {"islands.json", "islands_512.json"}) {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        REQUIRE(defs.loadIslands(std::string(kDefsDir) + "/" + map));
        const sim::BuildingDefs bd = defs.buildingDefs();
        const u32 saff = 1u << static_cast<u32>(defs.goodIndex("safflower"));
        const u32 tobacco = 1u << static_cast<u32>(defs.goodIndex("tobacco"));
        sim::MapGenConfig cfg = defs.mapgen();
        for (u64 k = 0; k < 20; ++k) {
            cfg.seed = defs.mapgen().seed + k * 7919;
            INFO(map << ", seed " << cfg.seed);
            sim::World w;
            sim::generateWorld(w, cfg);
            sim::setupMatch(w, defs.simDefs(), sim::defaultMatch(defs.simDefs(), true, cfg), static_cast<u16>(sim::kontorDefIndex(bd)),
                            static_cast<u16>(sim::pierDefIndex(bd)));
            int warm = 0;
            for (const sim::Island& isl : w.islands) {
                CHECK(((isl.fertilityMask & saff) != 0) == ((isl.fertilityMask & tobacco) != 0));
                warm += (isl.fertilityMask & saff) ? 1 : 0;
            }
            CHECK(warm >= 1);
            const sim::Ship* ship = nullptr;
            for (const sim::Ship& s : w.ships)
                if (s.owner == 1) ship = &s;
            REQUIRE(ship);
            const IVec2 from = sim::posTile(ship->pos);
            sim::NavScratch scratch;
            std::vector<IVec2> path;
            for (const sim::Island& isl : w.islands) {
                if (!(isl.fertilityMask & saff)) continue;
                // Water beside the island, nearest to the ship first: a lagoon may be closed, the open coast is not
                std::vector<IVec2> coast;
                for (i32 y = 1; y + 1 < w.size.y; ++y)
                    for (i32 x = 1; x + 1 < w.size.x; ++x) {
                        if (!sim::isWater(w.at(x, y).terrain)) continue;
                        for (const IVec2 d : {IVec2{1, 0}, IVec2{-1, 0}, IVec2{0, 1}, IVec2{0, -1}})
                            if (w.at(x + d.x, y + d.y).island == isl.id && !sim::isWater(w.at(x + d.x, y + d.y).terrain)) {
                                coast.push_back({x, y});
                                break;
                            }
                    }
                REQUIRE_FALSE(coast.empty());
                std::sort(coast.begin(), coast.end(), [&](IVec2 a, IVec2 b) {
                    return std::abs(a.x - from.x) + std::abs(a.y - from.y) < std::abs(b.x - from.x) + std::abs(b.y - from.y);
                });
                bool reached = false;
                for (usize c = 0; c < coast.size() && c < 8 && !reached; ++c) reached = sim::findWaterPath(w, defs.simDefs().navDef(), from, coast[c], scratch, path);
                CHECK_MESSAGE(reached, "island " << isl.name);
            }
        }
    }
}

TEST_CASE("safflower: the farm only goes on a warm island; with 12 fields it makes one every 19 s (Devlog 091)") {
    const SafflowerDefs sd;
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs simDefs{sd.defs, &pop};
    sim::World w = makeFlatWorld(40, 12);
    sim::initEconomy(w, pop);
    REQUIRE(place1(w, sd.defs, kKontor, {1, 1}, 1) == 1);
    for (i32 x = 4; x <= 14; ++x) placeRoad(w, sd.defs, {x, 3});
    w.islands[0].fertilityMask = bit("tobacco") | bit("sugar"); // warm, but from before safflower
    CHECK(canPlace1(w, sd.defs, sd.farm, {6, 4}) == sim::PlaceError::NoFertility);
    w.islands[0].fertilityMask |= bit("safflower");
    const sim::BuildingHandle farm = place1(w, sd.defs, sd.farm, {6, 4}, 1);
    REQUIRE(farm != 0);
    for (i32 y = 6; y <= 8; ++y)
        for (i32 x = 4; x <= 7; ++x) REQUIRE(place1(w, sd.defs, sd.field, {x, y}, 1) != 0);
    run(w, simDefs, 1);
    CHECK(w.buildings[farm].efficiency == 100);
    int cycles = 0;
    u32 last = w.buildings[farm].progress;
    for (int t = 1; t <= 6000; ++t) {
        sim::step(w, simDefs, sim::kNoCommands);
        if (w.buildings[farm].progress < last) ++cycles;
        last = w.buildings[farm].progress;
    }
    CHECK(cycles >= 30); // 10 minutes at 19 s a cycle are 31
    CHECK(cycles <= 32);
    CHECK(w.islands[0].city(1).stock[static_cast<usize>(realDefs().goodIndex("safflower"))] > 0);
}

TEST_CASE("safflower: savegames from before v15 grow it on their warm islands, the cold ones stay as they were (Devlog 091)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::MapGenConfig cfg = defs.mapgen();
    sim::World w;
    sim::generateWorld(w, cfg);
    sim::setupMatch(w, defs.simDefs(), sim::defaultMatch(defs.simDefs(), true, cfg), static_cast<u16>(sim::kontorDefIndex(bd)),
                    static_cast<u16>(sim::pierDefIndex(bd)));
    const data::SaveDefs saveDefs = defs.saveDefs();
    data::SaveMeta meta;
    nlohmann::json doc = data::worldToJson(w, saveDefs, meta);
    CHECK(doc["version"] == 15);
    // As a v14 save wrote it: no safflower anywhere
    doc["version"] = 14;
    int stripped = 0;
    for (nlohmann::json& isl : doc["world"]["islands"]) {
        nlohmann::json kept = nlohmann::json::array();
        for (const nlohmann::json& f : isl["fertility"]) {
            if (f == "safflower") ++stripped;
            else kept.push_back(f);
        }
        isl["fertility"] = kept;
    }
    REQUIRE(stripped >= 1);
    sim::World loaded;
    data::SaveMeta lm;
    REQUIRE(data::worldFromJson(doc, saveDefs, loaded, lm) == data::LoadError::None);
    CHECK(lm.migrated);
    CHECK(sim::worldHash(loaded) == sim::worldHash(w)); // the fertility is not part of the hash
    const u32 saff = 1u << static_cast<u32>(defs.goodIndex("safflower"));
    const u32 warm = (1u << static_cast<u32>(defs.goodIndex("tobacco"))) | (1u << static_cast<u32>(defs.goodIndex("sugar")));
    REQUIRE(loaded.islands.size() == w.islands.size());
    for (usize i = 0; i < w.islands.size(); ++i) {
        CAPTURE(w.islands[i].name);
        CHECK(loaded.islands[i].fertilityMask == w.islands[i].fertilityMask);
        CHECK(((loaded.islands[i].fertilityMask & saff) != 0) == ((loaded.islands[i].fertilityMask & warm) != 0));
    }
}

namespace {
// Is the water tile connected to the edge of the map?
bool atOpenSea(const sim::World& w, IVec2 from) {
    if (!w.inBounds(from.x, from.y) || !sim::isWater(w.at(from.x, from.y).terrain)) return false;
    std::vector<u8> seen(static_cast<usize>(w.size.x) * static_cast<usize>(w.size.y), 0);
    std::vector<IVec2> q{from};
    seen[static_cast<usize>(from.y * w.size.x + from.x)] = 1;
    for (usize h = 0; h < q.size(); ++h) {
        if (q[h].x == 0 || q[h].y == 0 || q[h].x == w.size.x - 1 || q[h].y == w.size.y - 1) return true;
        for (const IVec2 d : {IVec2{1, 0}, IVec2{-1, 0}, IVec2{0, 1}, IVec2{0, -1}}) {
            const IVec2 n{q[h].x + d.x, q[h].y + d.y};
            if (!w.inBounds(n.x, n.y) || seen[static_cast<usize>(n.y * w.size.x + n.x)] || !sim::isWater(w.at(n.x, n.y).terrain)) continue;
            seen[static_cast<usize>(n.y * w.size.x + n.x)] = 1;
            q.push_back(n);
        }
    }
    return false;
}
} // namespace

TEST_CASE("start: a trading post goes to the open sea, a lake inside the island only counts when there is nothing else (Devlog 091)") {
    const std::vector<sim::BuildingDef> defs = makeTestDefs();
    sim::World w = makeFlatWorld(40, 30, sim::Terrain::Water);
    landBlock(w, {4, 4, 24, 20}, 1);
    w.islands[0].bbox = {4, 4, 24, 20};
    for (i32 y = 12; y <= 15; ++y) // a lake in the middle: the coast next to it is the closest to the centre of the island
        for (i32 x = 14; x <= 17; ++x) {
            w.at(x, y).terrain = sim::Terrain::Water;
            w.at(x, y).island = 0;
        }
    IVec2 origin, pier;
    REQUIRE(sim::kontorSpot(w, defs, 1, 1, origin, pier));
    CHECK((origin.x <= 5 || origin.y <= 5 || origin.x + 3 >= 27 || origin.y + 3 >= 23)); // on the outer coast
    REQUIRE(pier.x >= 0);
    CHECK(atOpenSea(w, pier));

    // Without any coast to the sea (the island fills the map up to the lake) the lake is still better than nothing
    sim::World lake = makeFlatWorld(20, 20);
    for (i32 y = 8; y <= 11; ++y)
        for (i32 x = 4; x <= 7; ++x) {
            lake.at(x, y).terrain = sim::Terrain::Water;
            lake.at(x, y).island = 0;
        }
    REQUIRE(sim::kontorSpot(lake, defs, 1, 1, origin, pier));
    CHECK(pier.x >= 0);
}

TEST_CASE("start: on both maps every party's ship starts on the open sea (Devlog 091)") {
    for (const char* map : {"islands.json", "islands_512.json"}) {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        REQUIRE(defs.loadIslands(std::string(kDefsDir) + "/" + map));
        const sim::BuildingDefs bd = defs.buildingDefs();
        sim::MapGenConfig cfg = defs.mapgen();
        for (u64 k = 0; k < 40; ++k) {
            cfg.seed = defs.mapgen().seed + k * 7919;
            INFO(map << ", seed " << cfg.seed);
            sim::World w;
            sim::generateWorld(w, cfg);
            sim::setupMatch(w, defs.simDefs(), sim::defaultMatch(defs.simDefs(), true, cfg), static_cast<u16>(sim::kontorDefIndex(bd)),
                            static_cast<u16>(sim::pierDefIndex(bd)));
            for (const sim::Ship& s : w.ships) {
                CAPTURE(int(s.owner));
                CHECK(atOpenSea(w, sim::posTile(s.pos)));
            }
        }
    }
}
