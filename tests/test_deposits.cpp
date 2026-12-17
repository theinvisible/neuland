// Ore deposits in the mountains (Devlog 080, sim/deposits.h). Helpers: test_common.h.
#include "test_common.h"

#include "game/terrain3d.h"
#include "sim/deposits.h"

#include <cstdlib>

namespace {
constexpr IVec2 kMineSites[8] = {{1, -1}, {1, 0}, {-2, -1}, {-2, 0}, {-1, 1}, {0, 1}, {-1, -2}, {0, -2}}; // 2x2, sharing an edge with (0, 0)

bool sameDeposits(const sim::World& a, const sim::World& b) {
    return std::equal(a.deposits.begin(), a.deposits.end(), b.deposits.begin(), b.deposits.end(), [](const sim::Deposit& p, const sim::Deposit& q) {
        return p.tile.x == q.tile.x && p.tile.y == q.tile.y && p.good == q.good && p.amount == q.amount && p.initial == q.initial;
    });
}

// Could party 1 put a 2x2 building there, as far as ground, what stands on it and the villages are concerned?
bool mineFits(const sim::World& w, sim::BuildingDefs defs, IVec2 tile) {
    return std::any_of(std::begin(kMineSites), std::end(kMineSites), [&](IVec2 s) {
        const IVec2 at = tile + s;
        for (int k = 0; k < 4; ++k) {
            const IVec2 p{at.x + (k & 1), at.y + (k >> 1)};
            if (!w.inBounds(p.x, p.y)) return false;
            const sim::Tile& t = w.at(p.x, p.y);
            if (t.island != w.at(tile.x, tile.y).island || t.building != 0 || t.roadOwner != 0) return false;
            if (t.terrain != sim::Terrain::Grass && t.terrain != sim::Terrain::Forest && t.terrain != sim::Terrain::Beach) return false;
        }
        for (const sim::Building& b : w.buildings)
            if (b.alive && defs[b.def].village.active && sim::footprintDistance(b.origin, sim::footprintOf(defs, b), at, {2, 2}) <= defs[b.def].radius) return false;
        return true;
    });
}
} // namespace

TEST_CASE("deposits: every island of every map has ore at its mountain, and a mine fits beside it once the villages stand (Devlog 080)") {
    for (const char* map : {"islands.json", "islands_512.json"}) {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        REQUIRE(defs.loadIslands(std::string(kDefsDir) + "/" + map));
        const sim::BuildingDefs bd = defs.buildingDefs();
        sim::MapGenConfig cfg = defs.mapgen();
        REQUIRE(cfg.deposits.size() == 1);
        const sim::DepositRule rule = cfg.deposits[0];
        CHECK(rule.good == defs.goodIndex("iron_ore"));
        for (u64 k = 0; k < 60; ++k) {
            cfg.seed = defs.mapgen().seed + k * 7919;
            INFO(map << ", seed " << cfg.seed);
            sim::World w;
            sim::generateWorld(w, cfg);
            // The ore changes nothing about the land.
            sim::MapGenConfig bare = cfg;
            bare.deposits.clear();
            sim::World without;
            sim::generateWorld(without, bare);
            CHECK(without.deposits.empty());
            CHECK(sim::terrainHash(w) == sim::terrainHash(without));
            for (const sim::Island& isl : w.islands) {
                std::vector<IVec2> mine;
                for (const sim::Deposit& o : w.deposits)
                    if (w.at(o.tile.x, o.tile.y).island == isl.id) mine.push_back(o.tile);
                CHECK(mine.size() == static_cast<usize>(isl.landTiles >= rule.largeFrom ? rule.countLarge : rule.count));
                if (mine.size() == 2) CHECK(std::max(std::abs(mine[0].x - mine[1].x), std::abs(mine[0].y - mine[1].y)) >= sim::kDepositDistance);
            }
            const std::vector<sim::Deposit> before = w.deposits;
            sim::setupMatch(w, defs.simDefs(), sim::defaultMatch(defs.simDefs(), true, cfg), static_cast<u16>(sim::kontorDefIndex(bd)), static_cast<u16>(sim::pierDefIndex(bd)));
            CHECK(w.deposits.size() == before.size());
            for (const sim::Deposit& o : w.deposits) {
                CHECK(w.at(o.tile.x, o.tile.y).terrain == sim::Terrain::Mountain);
                CHECK(o.amount == rule.amount);
                CHECK(o.initial == rule.amount);
                CHECK(mineFits(w, bd, o.tile));
            }
        }
    }
}

TEST_CASE("deposits: placing avoids what is built, keeps existing ore and copes with odd islands (Devlog 080)") {
    const sim::DepositRule iron{10, 100, 1, 1, 0};
    auto oneIsland = [](i32 width, i32 height) {
        sim::World f = makeFlatWorld(width, height);
        for (sim::Tile& t : f.tiles) t.island = 1;
        f.islands.pop_back();
        f.islands[0].bbox = {0, 0, width, height};
        return f;
    };
    // A wall of mountain across the island: level ground on both sides
    sim::World w = oneIsland(30, 20);
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 14; x < 17; ++x) w.at(x, y).terrain = sim::Terrain::Mountain;
    const u64 bare = sim::worldHash(w);
    sim::World empty = w;
    sim::placeDeposits(empty, {});
    CHECK(empty.deposits.empty());
    CHECK(sim::worldHash(empty) == bare); // a world without ore hashes as it always did
    sim::World a = w;
    sim::placeDeposits(a, {&iron, 1});
    REQUIRE(a.deposits.size() == 1);
    CHECK(sim::depositHasSite(a, a.deposits[0].tile));
    CHECK(sim::depositAt(a, a.deposits[0].tile.x, a.deposits[0].tile.y) == 0);
    CHECK(sim::depositAt(a, 1, 1) == -1);
    CHECK(sim::worldHash(a) != bare);
    // The amount is state.
    sim::World b = a;
    --b.deposits[0].amount;
    CHECK(sim::worldHash(b) != sim::worldHash(a));
    // A second call adds nothing.
    sim::placeDeposits(a, {&iron, 1});
    CHECK(a.deposits.size() == 1);
    // Roads all along the larger side, and along the other one but for a gap at the bottom: the ore goes where the gap is.
    sim::World r = w;
    for (i32 y = 0; y < 20; ++y) {
        r.at(17, y).roadOwner = 1;
        if (y < 14) r.at(13, y).roadOwner = 1;
    }
    sim::placeDeposits(r, {&iron, 1});
    REQUIRE(r.deposits.size() == 1);
    CHECK(sim::depositHasSite(r, r.deposits[0].tile));
    CHECK(r.deposits[0].tile.x == 14);
    CHECK(r.deposits[0].tile.y >= 13);
    // No free site at all: still ore, somebody has to clear the road first.
    for (i32 y = 0; y < 20; ++y) r.at(13, y).roadOwner = 1;
    r.deposits.clear();
    sim::placeDeposits(r, {&iron, 1});
    REQUIRE(r.deposits.size() == 1);
    CHECK_FALSE(sim::depositHasSite(r, r.deposits[0].tile));
    // No mountain, no ore. A single mountain tile holds one deposit, not two on top of each other.
    sim::World flat = oneIsland(12, 12);
    sim::placeDeposits(flat, {&iron, 1});
    CHECK(flat.deposits.empty());
    flat.at(5, 5).terrain = sim::Terrain::Mountain;
    const sim::DepositRule two{10, 50, 2, 2, 0};
    sim::placeDeposits(flat, {&two, 1});
    REQUIRE(flat.deposits.size() == 1);
    CHECK(flat.deposits[0].amount == 50);
}

TEST_CASE("deposits: survive saving and loading, and worlds from before v12 get theirs (Devlog 080)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const data::SaveDefs sd = defs.saveDefs();
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    REQUIRE_FALSE(w.deposits.empty());
    const std::vector<sim::Deposit> fresh = w.deposits;

    // v11 and untouched: exactly what a new world has
    nlohmann::json old = data::worldToJson(w, sd, {});
    old["version"] = 11;
    old["world"].erase("deposits");
    sim::World loaded;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(old, sd, loaded, meta) == data::LoadError::None);
    CHECK(sameDeposits(loaded, w));
    CHECK(sim::worldHash(loaded) == sim::worldHash(w));

    // v11 with villages and a settlement: the ore is out of their way
    const sim::BuildingDefs bd = defs.buildingDefs();
    sim::setupMatch(w, defs.simDefs(), sim::defaultMatch(defs.simDefs(), true, defs.mapgen()), static_cast<u16>(sim::kontorDefIndex(bd)), static_cast<u16>(sim::pierDefIndex(bd)));
    old = data::worldToJson(w, sd, {});
    old["version"] = 11;
    old["world"].erase("deposits");
    REQUIRE(data::worldFromJson(old, sd, loaded, meta) == data::LoadError::None);
    CHECK(loaded.deposits.size() == fresh.size());
    for (const sim::Deposit& o : loaded.deposits) CHECK(mineFits(loaded, bd, o.tile));

    // Real savegames from before: old terrain, grown towns, villages
    for (const char* file : {"v5_demo.sav", "v6_demo.sav", "v7_demo.sav", "v8_demo.sav"}) {
        INFO(file);
        REQUIRE(data::loadGame(std::string(NEULAND_SOURCE_DIR) + "/tests/fixtures/" + file, sd, loaded, meta) == data::LoadError::None);
        std::vector<int> per(loaded.islands.size() + 1, 0);
        for (const sim::Deposit& o : loaded.deposits) {
            ++per[loaded.at(o.tile.x, o.tile.y).island];
            CHECK(mineFits(loaded, bd, o.tile));
        }
        for (usize i = 1; i < per.size(); ++i) CHECK(per[i] >= 1);
    }

    // v12: what is dug out stays dug out, and an empty one is not filled again
    w.deposits[0].amount = 37;
    w.deposits[1].amount = 0;
    const nlohmann::json good = data::worldToJson(w, sd, {});
    CHECK(good["world"]["deposits"][0]["good"] == "iron_ore");
    REQUIRE(data::worldFromJson(good, sd, loaded, meta) == data::LoadError::None);
    CHECK(sameDeposits(loaded, w));
    CHECK(sim::worldHash(loaded) == sim::worldHash(w));

    // Broken ones are refused.
    auto refused = [&](auto&& damage) {
        nlohmann::json j = good;
        damage(j["world"]["deposits"]);
        sim::World x;
        CHECK(data::worldFromJson(j, sd, x, meta) == data::LoadError::Corrupt);
    };
    refused([](nlohmann::json& d) { d = 5; });
    refused([](nlohmann::json& d) { d[0] = 5; });
    refused([](nlohmann::json& d) { d[0]["amount"] = -1; });
    refused([](nlohmann::json& d) { d[0]["amount"] = 101; });
    refused([](nlohmann::json& d) { d[0]["tile"] = {-1, 4}; });
    refused([](nlohmann::json& d) { d[0]["tile"] = {0, 0}; }); // open sea
    refused([](nlohmann::json& d) { d[0]["good"] = nullptr; });
    refused([](nlohmann::json& d) { d[1]["tile"] = d[0]["tile"]; });
    nlohmann::json missing = good;
    missing["world"].erase("deposits");
    CHECK(data::worldFromJson(missing, sd, loaded, meta) == data::LoadError::Corrupt);
}

TEST_CASE("deposits: the tile info names the ore and what is left of it (Devlog 080)") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    sim::World w;
    sim::generateWorld(w, defs.mapgen());
    const IVec2 at = w.deposits[0].tile;
    auto has = [&](IVec2 tile, const std::string& text) {
        sim::Snapshot snap;
        sim::RoadScratch scratch;
        sim::publish(w, defs.simDefs(), kP1, scratch, snap);
        const ui::InfoLines lines = ui::islandInfoLines(defs, snap, tile, kP1);
        return std::any_of(lines.begin(), lines.end(), [&](const ui::InfoLine& l) { return l.text.find(text) != std::string::npos; });
    };
    CHECK(has(at, "Iron ore 100/100"));
    CHECK_FALSE(has({at.x + 1, at.y}, "Iron ore"));
    w.deposits[0].amount = 12;
    CHECK(has(at, "Iron ore 12/100"));
    w.deposits[0].amount = 0;
    CHECK(has(at, "exhausted"));
}

TEST_CASE("deposits: the terrain shows lumps of ore, fewer the more is dug out, and rebuilds only then (Devlog 080)") {
    sim::World w = makeFlatWorld(64, 64);
    for (i32 y = 10; y < 22; ++y)
        for (i32 x = 8; x < 20; ++x) w.at(x, y).terrain = sim::Terrain::Mountain;
    const u64 none = terrain3d::chunkHash(w, 0, 0);
    gfx::MeshBuilder lump;
    for (u32 k = 0; k < 3; ++k) lump.v({0.1f * static_cast<f32>(k), 0.f, 0.05f * static_cast<f32>(k * k)}, gfx::rgb3(10, 20, 30));
    lump.tri(0, 1, 2);
    terrain3d::ChunkLook look;
    look.ore = {&lump, 1};
    auto triangles = [&] {
        gfx::MeshBuilder m;
        terrain3d::buildChunk(w, 0, 0, m, {}, look);
        return m.indices.size() / 3;
    };
    auto colors = [&] { // the rusty patch, without the lumps
        gfx::MeshBuilder m;
        terrain3d::buildChunk(w, 0, 0, m);
        std::vector<u32> c;
        for (const gfx::MeshVertex& v : m.verts) c.push_back(v.color);
        return c;
    };
    w.deposits.push_back({{8, 15}, 10, 100, 100});
    const u64 full = terrain3d::chunkHash(w, 0, 0);
    CHECK(full != none);
    const usize many = triangles();
    const auto rusty = colors();
    w.deposits[0].amount = 99; // one unit less is nothing to see
    CHECK(terrain3d::chunkHash(w, 0, 0) == full);
    CHECK(triangles() == many);
    w.deposits[0].amount = 30;
    CHECK(terrain3d::chunkHash(w, 0, 0) != full);
    const usize few = triangles();
    CHECK(few < many);
    w.deposits[0].amount = 1;
    const u64 last = terrain3d::chunkHash(w, 0, 0);
    const usize one = triangles();
    CHECK(one < few);
    w.deposits[0].amount = 0;
    CHECK(terrain3d::chunkHash(w, 0, 0) != last);
    CHECK(triangles() + 1 == one);
    CHECK(colors() != rusty);
    // The chunks next door know about it only where the patch reaches them.
    CHECK(terrain3d::chunkHash(w, 1, 1) == [&] { sim::World bare = w; bare.deposits.clear(); return terrain3d::chunkHash(bare, 1, 1); }());
}
