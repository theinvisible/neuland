// Roads (devlog 071): surfaces and their speed, the fastest way, the save format, the mesh, the cart on a curve, the AI.
#include "test_common.h"

#include "game/build_mode.h"
#include "game/terrain3d.h"
#include "game/units.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <queue>

using namespace neuland;

namespace {

constexpr i32 gBricks = 2;
constexpr u16 kStone = 16; // appended to makeTestDefs

std::vector<sim::BuildingDef> roadDefs() {
    std::vector<sim::BuildingDef> d = makeTestDefs();
    d[kRoad].cost.money = 5;
    d[kRoad].bridge = true;
    d[kRoad].bridgeCost = {40, {{gWood, 3}}};
    d[kRoad].terrainMask |= sim::terrainBit(sim::Terrain::River);
    sim::BuildingDef s = d[kRoad];
    s.id = "road_stone";
    s.roadLevel = sim::kRoadStone;
    s.roadSpeed = 150;
    s.cost = {10, {{gBricks, 1}}};
    s.bridgeCost = {60, {{gBricks, 4}}};
    d.push_back(s);
    return d;
}

// Trading post on the left, woodcutter (with forest) on the right, a straight road x = 4..13 at y = 3 between them.
struct Line {
    std::vector<sim::BuildingDef> defs = roadDefs();
    sim::World w = makeFlatWorld(40, 12);
    sim::BuildingHandle wc = 0;
    explicit Line(i32 stoneFrom = 99, i32 stoneTo = -1) {
        REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
        wc = place1(w, defs, kWoodcutter, {13, 4}, 1);
        w.at(14, 8).terrain = sim::Terrain::Forest;
        for (i32 x = 4; x <= 13; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, kP1, x >= stoneFrom && x <= stoneTo ? sim::kRoadStone : sim::kRoadDirt));
    }
    // Ticks of the first trip of cart 0 to the woodcutter.
    int tripTicks() {
        int guard = 0;
        while (w.carts[0].state == sim::CartState::Idle && guard++ < 500) run(w, defs, 1);
        REQUIRE(w.carts[0].state == sim::CartState::ToSource);
        REQUIRE(w.carts[0].path.size() == 10);
        int n = 0;
        while (w.carts[0].state == sim::CartState::ToSource && n < 2000) {
            run(w, defs, 1);
            ++n;
        }
        int back = 0;
        while (w.carts[0].state == sim::CartState::ToHome && back < 2000) {
            run(w, defs, 1);
            ++back;
        }
        CHECK(std::abs(back - n) <= 1); // the way back takes the same time
        return n;
    }
};

// Cost of a path in the units of the search: 3 per dirt tile, 2 per stone tile (150 %).
i32 timeOf(const sim::World& w, const std::vector<IVec2>& path) {
    i32 t = 0;
    for (const IVec2 p : path) t += w.at(p.x, p.y).roadType == sim::kRoadStone ? 2 : 3;
    return t;
}

gfx::MeshBuilder meshOf(const sim::World& w, sim::BuildingDefs defs) {
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb, {}, {{7, 9}, 8}, defs);
    return mb;
}
bool isRoadVertex(const gfx::MeshVertex& v) { return (v.mat >> 24) == gfx::kMatPlanar; }

// Is there carriageway (or a bridge deck) at the world position? The overgrown strip between the ruts counts: it has the
// material of the ground but lies at the height of the road (only for level ground).
bool pavedAt(const gfx::MeshBuilder& mb, f32 x, f32 z) {
    for (usize i = 0; i + 2 < mb.indices.size(); i += 3) {
        const gfx::MeshVertex &a = mb.verts[mb.indices[i]], &b = mb.verts[mb.indices[i + 1]], &c = mb.verts[mb.indices[i + 2]];
        const bool strip = std::min({a.y, b.y, c.y}) > terrain3d::kRoadLift - 1e-4f && std::max({a.y, b.y, c.y}) < terrain3d::kRoadLift + 0.004f;
        if (!isRoadVertex(a) && !strip) continue;
        auto side = [&](const gfx::MeshVertex& p, const gfx::MeshVertex& q) { return (q.x - p.x) * (z - p.z) - (q.z - p.z) * (x - p.x); };
        const f32 s0 = side(a, b), s1 = side(b, c), s2 = side(c, a);
        if ((s0 >= -1e-6f && s1 >= -1e-6f && s2 >= -1e-6f) || (s0 <= 1e-6f && s1 <= 1e-6f && s2 <= 1e-6f)) return true;
    }
    return false;
}

} // namespace

TEST_CASE("roads: defs — dirt and stone road in buildings.json, stone costs bricks and is faster") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    const sim::BuildingDefs bd = defs.buildingDefs();
    REQUIRE(sim::roadDefIndex(bd) == defs.buildingIndex("road"));
    REQUIRE(sim::roadDefIndex(bd, sim::kRoadStone) == defs.buildingIndex("road_stone"));
    const sim::BuildingDef& stone = bd[static_cast<usize>(defs.buildingIndex("road_stone"))];
    const i32 bricks = defs.goodIndex("bricks");
    CHECK(std::any_of(stone.cost.materials.begin(), stone.cost.materials.end(), [&](const sim::GoodAmount& m) { return m.first == bricks && m.second > 0; }));
    CHECK(stone.bridge);
    const sim::RoadSpeeds sp = sim::roadSpeeds(bd);
    CHECK(sp[sim::kRoadDirt] == 100); // dirt is the speed the game always had
    CHECK(sp[sim::kRoadStone] == 150);
}

TEST_CASE("roads: a stone road may be built over an own dirt road, and only over that") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.player(1).money = 1000;
    auto& stock = w.city(1, 1).stock;
    stock[gBricks] = 6;
    stock[gWood] = 10;
    REQUIRE(sim::placeRoad(w, {5, 3}, 1));
    REQUIRE(sim::placeRoad(w, {6, 3}, 2));
    CHECK(canPlace1(w, defs, kStone, {5, 3}) == sim::PlaceError::None);
    CHECK(canPlace1(w, defs, kRoad, {5, 3}) == sim::PlaceError::Occupied);
    CHECK(canPlace1(w, defs, kStone, {6, 3}) == sim::PlaceError::Occupied); // foreign road

    const sim::Command up[1] = {sim::PlaceBuilding{kStone, {5, 3}}};
    sim::step(w, defs, up);
    CHECK(w.at(5, 3).roadType == sim::kRoadStone);
    CHECK(w.at(5, 3).roadOwner == 1);
    CHECK(stock[gBricks] == 5);
    CHECK(w.player(1).money == 990);
    // Not twice, and not back to dirt
    sim::step(w, defs, up);
    const sim::Command down[1] = {sim::PlaceBuilding{kRoad, {5, 3}}};
    sim::step(w, defs, down);
    CHECK(w.at(5, 3).roadType == sim::kRoadStone);
    CHECK(stock[gBricks] == 5);
    CHECK(w.player(1).money == 990);

    // Bridge: wood first, then stone over it at the price of a stone bridge
    w.at(4, 5).terrain = sim::Terrain::River;
    const sim::Command bridge[2] = {sim::PlaceBuilding{kRoad, {4, 5}}, sim::PlaceBuilding{kStone, {4, 5}}};
    sim::step(w, defs, bridge);
    CHECK(sim::isBridgeAt(w, 4, 5));
    CHECK(w.at(4, 5).roadType == sim::kRoadStone);
    CHECK(stock[gWood] == 7);
    CHECK(stock[gBricks] == 1);
    CHECK(w.player(1).money == 890);

    // Without bricks no stone road; demolishing leaves nothing behind
    stock[gBricks] = 0;
    CHECK(canPlace1(w, defs, kStone, {7, 3}) == sim::PlaceError::NoMaterials);
    const sim::Command gone[1] = {sim::Demolish{{5, 3}}};
    sim::step(w, defs, gone);
    CHECK(w.at(5, 3).roadOwner == 0);
    CHECK(w.at(5, 3).roadType == sim::kRoadDirt);
}

TEST_CASE("roads: carts are faster on stone, in both directions and also on a part of the way") {
    const int dirt = Line().tripTicks();
    CHECK(dirt == 55); // 11 hops, 20 hundredths of a tile per tick
    CHECK(std::abs(Line(4, 13).tripTicks() - 37) <= 1); // all stone: two thirds
    const int half = Line(4, 8).tripTicks();
    CHECK(half > 40);
    CHECK(half < 50);

    // A road demolished under way counts as dirt, and residents use the same step
    Line l(4, 13);
    const sim::RoadSpeeds sp = sim::roadSpeeds(l.defs);
    sim::Cart c;
    c.state = sim::CartState::ToSource;
    c.path = {{4, 3}, {5, 3}};
    CHECK(sim::cartStep(l.w, sp, c, 20) == 30);
    CHECK(sim::cartStep(l.w, sp, c, 10) == 15);
    REQUIRE(sim::removeRoad(l.w, {5, 3}));
    CHECK(sim::cartStep(l.w, sp, c, 20) == 30); // still inside the building: the first tile counts
    c.progress = 200;                           // middle of (5, 3)
    CHECK(sim::cartStep(l.w, sp, c, 20) == 20);
    c.state = sim::CartState::ToHome; // the way back runs through the path from behind
    CHECK(sim::cartStep(l.w, sp, c, 20) == 30);
}

TEST_CASE("roads: carts take the fastest way, not the shortest") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(60, 30);
    REQUIRE(place1(w, defs, kKontor, {1, 10}, 1) == 1);
    REQUIRE(place1(w, defs, kWoodcutter, {16, 10}, 1) != 0);
    for (i32 x = 4; x <= 15; ++x) REQUIRE(sim::placeRoad(w, {x, 11}, kP1)); // straight, 12 tiles of dirt
    // Detour one row further down: 14 tiles of stone between the two ends
    sim::RoadScratch s;
    std::vector<IVec2> path;
    auto search = [&] {
        sim::roadReach(w, defs, s);
        REQUIRE(sim::roadPath(w, defs, {1, 10}, {3, 3}, {16, 10}, {2, 2}, 1, kP1, s, path));
    };
    search();
    CHECK(path.size() == 12);
    REQUIRE(sim::placeRoad(w, {4, 12}, kP1, sim::kRoadStone));
    for (i32 x = 4; x <= 15; ++x) REQUIRE(sim::placeRoad(w, {x, 13}, kP1, sim::kRoadStone));
    REQUIRE(sim::placeRoad(w, {15, 12}, kP1, sim::kRoadStone));
    search();
    CHECK(path.size() > 12);
    CHECK(timeOf(w, path) < 12 * 3);
    for (const IVec2 p : path) CHECK(p.y >= 11);
}

TEST_CASE("roads: random networks — the way is as fast as Dijkstra's, and with one surface as short as before") {
    const auto defs = roadDefs();
    u32 seed = 12345;
    auto rnd = [&](u32 n) { // LCG, only for the test
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 16) % n;
    };
    int found = 0;
    for (int round = 0; round < 60; ++round) {
        sim::World w = makeFlatWorld(48, 24); // island 1 = columns 0..23
        REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
        REQUIRE(place1(w, defs, kWoodcutter, {20, 20}, 1) != 0);
        const bool mixed = round % 2 == 0;
        for (i32 y = 0; y < 24; ++y)
            for (i32 x = 0; x < 24; ++x)
                if (rnd(100) < 72) sim::placeRoad(w, {x, y}, kP1, mixed && rnd(2) ? sim::kRoadStone : sim::kRoadDirt);
        sim::RoadScratch s;
        std::vector<IVec2> path;
        sim::roadReach(w, defs, s);
        const bool ok = sim::roadPath(w, defs, {1, 1}, {3, 3}, {20, 20}, {2, 2}, 1, kP1, s, path);
        // Oracle: Dijkstra with a heap, written down independently
        std::map<std::pair<i32, i32>, i32> dist;
        std::priority_queue<std::pair<i32, std::pair<i32, i32>>> heap;
        auto enter = [&](i32 x, i32 y, i32 d) {
            if (!sim::isRoadOfAt(w, x, y, kP1)) return;
            d += w.at(x, y).roadType == sim::kRoadStone ? 2 : 3;
            const auto it = dist.find({x, y});
            if (it != dist.end() && it->second <= d) return;
            dist[{x, y}] = d;
            heap.push({-d, {x, y}});
        };
        for (i32 k = 1; k <= 3; ++k) { enter(k, 0, 0); enter(k, 4, 0); enter(0, k, 0); enter(4, k, 0); }
        while (!heap.empty()) {
            const auto [nd, p] = heap.top();
            heap.pop();
            if (-nd > dist[p]) continue;
            enter(p.first + 1, p.second, -nd); enter(p.first - 1, p.second, -nd);
            enter(p.first, p.second + 1, -nd); enter(p.first, p.second - 1, -nd);
        }
        i32 best = 1 << 30;
        for (i32 k = 20; k <= 21; ++k)
            for (const std::pair<i32, i32> p : {std::pair{k, 19}, std::pair{k, 22}, std::pair{19, k}, std::pair{22, k}})
                if (const auto it = dist.find(p); it != dist.end()) best = std::min(best, it->second);
        CAPTURE(round);
        CHECK(ok == (best < (1 << 30)));
        if (!ok) continue;
        ++found;
        CHECK(timeOf(w, path) == best);
        for (usize k = 1; k < path.size(); ++k) CHECK(std::abs(path[k].x - path[k - 1].x) + std::abs(path[k].y - path[k - 1].y) == 1);
        // The way to the hub uses the same search
        sim::BuildingHandle hub = 0;
        REQUIRE(sim::roadPathToHub(w, defs, {20, 20}, {2, 2}, 1, kP1, s, path, &hub));
        CHECK(hub == 1);
        CHECK(timeOf(w, path) == best);
    }
    CHECK(found > 30);
}

TEST_CASE("roads: save v10 — surfaces survive the round trip, v9 becomes dirt, broken data is refused") {
    const std::vector<sim::BuildingDef> bdefs = roadDefs();
    const std::vector<sim::ShipDef> sdefs = makeTestShipDefs();
    const sim::PopulationDef pop = makeTestPop();
    const data::SaveDefs sd = makeTestSaveDefs(bdefs, sdefs, &pop);
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, bdefs, kKontor, {1, 1}, 1) == 1);
    for (i32 x = 4; x <= 9; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, 1, x >= 7 ? sim::kRoadStone : sim::kRoadDirt));
    const nlohmann::json doc = data::worldToJson(w, sd, data::SaveMeta{});
    sim::World back;
    data::SaveMeta meta;
    REQUIRE(data::worldFromJson(doc, sd, back, meta) == data::LoadError::None);
    CHECK_FALSE(meta.migrated);
    CHECK(sim::worldHash(back) == sim::worldHash(w));
    CHECK(back.at(6, 3).roadType == sim::kRoadDirt);
    CHECK(back.at(7, 3).roadType == sim::kRoadStone);

    // v9 had no surfaces. Def indices of the AI memory move up where the new def was inserted (here: at the end, 16).
    nlohmann::json v9 = doc;
    v9["version"] = 9;
    buildingsAsV10(v9);
    v9["world"].erase("roadTypes");
    v9["world"]["ai"][1]["goalDef"] = 15;
    std::vector<sim::BuildingDef> inserted = bdefs; // stone right behind the dirt road, as in buildings.json
    inserted.pop_back();
    inserted.insert(inserted.begin() + kRoad + 1, bdefs[kStone]);
    const data::SaveDefs sd2 = makeTestSaveDefs(inserted, sdefs, &pop);
    REQUIRE(data::worldFromJson(v9, sd2, back, meta) == data::LoadError::None);
    CHECK(meta.migrated);
    CHECK(back.at(7, 3).roadOwner == 1);
    CHECK(back.at(7, 3).roadType == sim::kRoadDirt);
    CHECK(back.aiState(2).goalDef == 16);
    CHECK(back.aiState(1).goalDef == 0); // before the insertion: unchanged

    auto refused = [&](auto&& breakIt) {
        nlohmann::json bad = doc;
        breakIt(bad["world"]);
        return data::worldFromJson(bad, sd, back, meta) == data::LoadError::Corrupt;
    };
    CHECK(refused([](nlohmann::json& j) { j.erase("roadTypes"); }));
    CHECK(refused([](nlohmann::json& j) { j["roadTypes"] = nlohmann::json::array({0, 5}); }));            // does not cover the map
    CHECK(refused([](nlohmann::json& j) { j["roadTypes"] = nlohmann::json::array({1, 40 * 12}); }));      // surface without a road
    CHECK(refused([](nlohmann::json& j) { j["roadTypes"] = nlohmann::json::array({7, 1, 0, 479}); }));    // unknown surface
}

TEST_CASE("roads: mesh — a road goes up to the buildings it serves and to no others") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(40, 20);
    // A road x = 3..8 at y = 5 with a house at its end (9, 5) and one along it above (5..6, 3..4)
    for (i32 x = 3; x <= 8; ++x) REQUIRE(sim::placeRoad(w, {x, 5}, kP1));
    {
        const gfx::MeshBuilder before = meshOf(w, defs);
        CHECK(pavedAt(before, 8.5f, 5.5f));
        CHECK_FALSE(pavedAt(before, 8.95f, 5.5f)); // the end is round and stops in its tile
        CHECK_FALSE(pavedAt(before, 6.0f, 5.05f));
    }
    const u64 h0 = terrain3d::chunkHash(w, 0, 0, defs);
    const sim::BuildingHandle end = sim::placeBuilding(w, defs, kHouse, {9, 5}, 1, kP1);
    REQUIRE(end != 0);
    const u64 h1 = terrain3d::chunkHash(w, 0, 0, defs);
    CHECK(h1 != h0);
    REQUIRE(sim::placeBuilding(w, defs, kHouse, {5, 3}, 1, kP1) != 0);
    const gfx::MeshBuilder mb = meshOf(w, defs);
    CHECK(pavedAt(mb, 8.98f, 5.5f));
    CHECK(pavedAt(mb, 9.06f, 5.5f)); // past the edge of the footprint: the yards of the models begin 0.05 inside
    CHECK_FALSE(pavedAt(mb, 8.9f, 5.05f)); // ... but not wider than the road
    for (const f32 x : {5.5f, 5.9f, 6.0f, 6.1f, 6.5f}) { // flush along the wall, without a gap between the two tiles
        CAPTURE(x);
        for (const f32 z : {4.95f, 5.0f, 5.1f, 5.3f}) CHECK(pavedAt(mb, x, z));
    }
    CHECK_FALSE(pavedAt(mb, 4.5f, 5.05f)); // next to the house the road has its own width again
    CHECK_FALSE(pavedAt(mb, 5.5f, 5.95f)); // and nothing on the other side

    // Demolished: the old mesh again
    const u64 h2 = terrain3d::chunkHash(w, 0, 0, defs);
    REQUIRE(sim::demolish(w, defs, end));
    CHECK(terrain3d::chunkHash(w, 0, 0, defs) != h2);
    // Foreign houses and fields do not connect. The chunk is rebuilt all the same: what grew there has to go (devlog 073)
    const u64 h3 = terrain3d::chunkHash(w, 0, 0, defs);
    REQUIRE(sim::placeBuilding(w, defs, kHouse, {9, 5}, 1, 2) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kField, {7, 6}, 1, kP1) != 0);
    REQUIRE(sim::placeBuilding(w, defs, kHouse, {14, 14}, 1, kP1) != 0);
    const u64 h4 = terrain3d::chunkHash(w, 0, 0, defs);
    CHECK(h4 != h3);
    const gfx::MeshBuilder other = meshOf(w, defs);
    CHECK_FALSE(pavedAt(other, 8.98f, 5.5f));
    CHECK_FALSE(pavedAt(other, 7.5f, 5.95f));
    // The surface changes checksum and material
    REQUIRE(sim::placeRoad(w, {4, 5}, kP1, sim::kRoadStone));
    CHECK(terrain3d::chunkHash(w, 0, 0, defs) != h4);
    const gfx::MeshBuilder stone = meshOf(w, defs);
    CHECK(std::any_of(stone.verts.begin(), stone.verts.end(), [](const gfx::MeshVertex& v) { return v.mat == gfx::matLayer(9, gfx::kMatPlanar); }));
    CHECK(std::none_of(other.verts.begin(), other.verts.end(), [](const gfx::MeshVertex& v) { return v.mat == gfx::matLayer(9, gfx::kMatPlanar); }));
}

TEST_CASE("roads: mesh — a turn is a curve, and the outline does not jump between tiles") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(40, 20);
    const auto turn = [&](u8 type) {
        REQUIRE(sim::placeRoad(w, {3, 5}, kP1, type));
        REQUIRE(sim::placeRoad(w, {4, 5}, kP1, type));
        REQUIRE(sim::placeRoad(w, {4, 6}, kP1, type));
    };
    turn(sim::kRoadDirt);
    const gfx::MeshBuilder mb = meshOf(w, defs);
    CHECK(pavedAt(mb, 4.35f, 5.65f));       // on the quarter circle around (4, 6)
    CHECK_FALSE(pavedAt(mb, 4.68f, 5.32f)); // the outer corner is cut off

    // A town full of roads, surfaces and houses: at every shared edge of two road tiles the carriageway must be the same just
    // left and right of it. A jump of the outline would show as points paved on one side only.
    sim::World t = makeFlatWorld(60, 30); // island 1 = columns 0..29
    u32 seed = 7;
    auto rnd = [&](u32 n) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 16) % n;
    };
    for (i32 k = 0; k < 14; ++k) sim::placeBuilding(t, defs, kHouse, {2 + (k % 5) * 5, 3 + (k / 5) * 6}, 1, kP1);
    for (i32 y = 1; y < 24; ++y)
        for (i32 x = 1; x < 28; ++x)
            if (rnd(100) < 45) sim::placeRoad(t, {x, y}, kP1, rnd(3) == 0 ? sim::kRoadStone : sim::kRoadDirt);
    const gfx::MeshBuilder town = meshOf(t, defs);
    int edges = 0, jumps = 0;
    for (i32 y = 1; y < 24; ++y)
        for (i32 x = 1; x < 27; ++x) {
            if (!sim::isRoadAt(t, x, y) || !sim::isRoadAt(t, x + 1, y)) continue;
            ++edges;
            for (i32 k = 0; k <= 50; ++k) {
                const f32 z = static_cast<f32>(y) + static_cast<f32>(k) / 50.f;
                jumps += pavedAt(town, static_cast<f32>(x) + 0.999f, z) != pavedAt(town, static_cast<f32>(x) + 1.001f, z);
            }
        }
    REQUIRE(edges > 60);
    CAPTURE(edges);
    CHECK(jumps <= edges); // of 51 points each: at most the odd one right on the outline
}

TEST_CASE("roads: carts cut the corner of a turn and stay on the road, continuously") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(40, 20);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    const sim::BuildingHandle wc = place1(w, defs, kWoodcutter, {9, 8}, 1);
    sim::Cart c;
    c.home = 1;
    c.source = wc;
    c.sourceOrigin = {9, 8};
    for (i32 x = 4; x <= 8; ++x) c.path.push_back({x, 2});
    for (i32 y = 3; y <= 8; ++y) c.path.push_back({8, y});
    for (const IVec2 t : c.path) REQUIRE(sim::placeRoad(w, t, kP1));
    const gfx::MeshBuilder mb = meshOf(w, defs);
    const sim::RoadSpeeds sp = sim::roadSpeeds(defs);
    for (const sim::CartState st : {sim::CartState::ToSource, sim::CartState::ToHome}) {
        c.state = st;
        Vec2 last{};
        f32 nearest = 10.f;
        for (u32 p = 0; p <= c.total(); p += 2) {
            c.progress = p;
            CartPose pose;
            REQUIRE(cartPose(w, defs, sp, c, 0.f, pose));
            if (p > 0) {
                const Vec2 d = pose.pos - last;
                CHECK(std::hypot(d.x, d.y) < 0.05f); // no jump
            }
            last = pose.pos;
            nearest = std::min(nearest, std::hypot(pose.pos.x - 8.5f, pose.pos.y - 2.5f));
            const i32 tx = static_cast<i32>(pose.pos.x), ty = static_cast<i32>(pose.pos.y);
            if (sim::isRoadAt(w, tx, ty)) CHECK(pavedAt(mb, pose.pos.x, pose.pos.y));
        }
        CHECK(nearest == doctest::Approx(0.177f).epsilon(0.1)); // the middle of the corner tile is passed on the inside
    }
}

TEST_CASE("roads: ghost — a dragged stone road turns red where the bricks run out") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(40, 12);
    REQUIRE(place1(w, defs, kKontor, {1, 1}, 1) == 1);
    w.city(1, 1).stock[gBricks] = 5;
    const sim::PopulationDef pop = makeTestPop();
    const sim::SimDefs sd{defs, &pop};
    sim::RoadScratch scratch;
    sim::Snapshot snap;
    sim::publish(w, sd, 1, scratch, snap);
    BuildMode bm;
    bm.select(kStone);
    bm.leftDown({4, 5}, defs);
    bm.hover({13, 5});
    std::vector<BuildMode::GhostItem> ghost;
    bm.describeGhost(snap, sd, 1, ghost);
    REQUIRE(ghost.size() == 10);
    for (usize i = 0; i < ghost.size(); ++i) CHECK((ghost[i].tone == BuildMode::GhostItem::Tone::Ok) == (i < 5));
    // ... and that is exactly what the sim builds
    std::vector<sim::Command> cmds;
    bm.leftUp({13, 5}, {-1, -1}, snap, defs, cmds);
    sim::step(w, sd, cmds);
    for (i32 x = 4; x <= 13; ++x) CHECK(sim::isRoadAt(w, x, 5) == (x < 9));
    CHECK(w.city(1, 1).stock[gBricks] == 0);
}

TEST_CASE("roads: the AI paves where carts drive, only with bricks to spare, and always the same tiles") {
    const auto defs = roadDefs();
    const sim::PopulationDef pop = makeTestPop();
    auto world = [&](i32 bricks, i64 money) {
        sim::World w = makeFlatWorld(40, 20);
        sim::initEconomy(w, pop);
        w.player(2).kind = sim::PlayerKind::Ai;
        w.player(2).money = money;
        REQUIRE(sim::placeBuilding(w, defs, kKontor, {1, 2}, 1, 2) == 1);
        for (i32 x = 11; x <= 15; ++x) w.at(x, 7).terrain = sim::Terrain::Forest; // otherwise the round goes into planting trees
        const sim::BuildingHandle wc = sim::placeBuilding(w, defs, kWoodcutter, {12, 4}, 1, 2);
        for (i32 x = 4; x <= 12; ++x) REQUIRE(sim::placeRoad(w, {x, 3}, 2));
        REQUIRE(sim::placeRoad(w, {4, 4}, 2)); // nobody drives here
        w.city(1, 2).stock[gBricks] = bricks;
        for (sim::Cart& c : w.carts) { // both carts of the trading post under way
            c.state = sim::CartState::ToSource;
            c.source = wc;
            c.sourceOrigin = {12, 4};
            for (i32 x = 4; x <= 12; ++x) c.path.push_back({x, 3});
        }
        return w;
    };
    sim::AiDef ai;
    ai.pave = {true, 2, 800, 30};
    for (sim::AiEconomyDef& e : ai.economy) e.pavePerRound = 4;
    sim::SimDefs sd{defs, &pop};
    sd.ai = &ai;
    auto plan = [&](const sim::World& w) {
        std::vector<sim::Command> out;
        sim::aiCommands(w, sd, 2, w.aiState(2), out);
        std::vector<IVec2> tiles;
        for (const sim::Command& c : out)
            if (const auto* p = std::get_if<sim::PlaceBuilding>(&c); p && p->def == kStone) tiles.push_back(p->origin);
        return tiles;
    };
    const std::vector<IVec2> tiles = plan(world(50, 5000));
    CHECK(tiles == std::vector<IVec2>{{4, 3}, {5, 3}, {6, 3}, {7, 3}});
    CHECK(plan(world(50, 5000)) == tiles);
    CHECK(plan(world(32, 5000)).size() == 2); // down to the reserve of 30 bricks
    CHECK(plan(world(30, 5000)).empty());
    CHECK(plan(world(50, 805)).empty());      // ... and of 800 gold
    sim::World one = world(50, 5000);
    one.carts[1].state = sim::CartState::Idle;
    CHECK(plan(one).empty()); // a single cart is no traffic
    ai.economy[1].pavePerRound = 0;
    CHECK(plan(world(50, 5000)).empty());

    // The commands pass the same checks as those of a human
    ai.economy[1].pavePerRound = 4;
    sim::World w = world(50, 5000);
    sim::step(w, sd, sim::kNoCommands);
    sim::step(w, sd, sim::kNoCommands);
    CHECK(w.at(4, 3).roadType == sim::kRoadStone);
    CHECK(w.city(1, 2).stock[gBricks] == 46);
}

TEST_CASE("roads: mesh — ruts in the gauge of the cart on dirt, kerb stones without gaps on stone (devlog 072)") {
    const auto defs = roadDefs();
    // A kerb stone, a tuft and a field stone that can be told apart by their colour
    const auto block = [](f32 hx, u32 color) {
        gfx::MeshBuilder m;
        m.box(gfx::Xform{}, -hx, -0.02f, hx, 0.02f, 0.f, 0.03f, color);
        return std::vector<gfx::MeshBuilder>{m};
    };
    const auto kerbs = block(0.066f, gfx::rgb3(0, 0, 200)), tufts = block(0.01f, gfx::rgb3(0, 200, 0)), stones = block(0.01f, gfx::rgb3(200, 0, 0));
    const auto build = [&](const sim::World& w) {
        gfx::MeshBuilder mb;
        terrain3d::ChunkLook look{{7, 9}, 8};
        look.tufts = tufts;
        look.stones = stones;
        look.kerbs = kerbs;
        terrain3d::buildChunk(w, 0, 0, mb, {}, look, defs);
        return mb;
    };
    const auto count = [](const gfx::MeshBuilder& mb, int channel) { // baked blocks of one colour, only along the road: the meadow has its own (devlog 073)
        usize n = 0;
        for (const gfx::MeshVertex& v : mb.verts)
            n += v.x > 3.f && v.x < 13.f && v.z > 5.f && v.z < 6.f && (v.mat >> 24) == gfx::kMatBox && ((v.color >> (8 * channel)) & 0xFF) > 100;
        return n;
    };
    const auto road = [&](u8 type, sim::Terrain ground) {
        sim::World w = makeFlatWorld(40, 20, ground);
        for (i32 x = 3; x <= 12; ++x) REQUIRE(sim::placeRoad(w, {x, 5}, kP1, type));
        return w;
    };
    const gfx::MeshBuilder dirt = build(road(sim::kRoadDirt, sim::Terrain::Grass)), stone = build(road(sim::kRoadStone, sim::Terrain::Grass));

    // Two dents beside the middle of the way; the wheels of unit:cart run 0.69 m from the middle (1 tile = 5 m)
    f32 deepest = 1.f, at = 0.f;
    int left = 0, right = 0;
    for (const gfx::MeshVertex& v : dirt.verts) {
        if (!isRoadVertex(v) || v.x < 5.f || v.x > 10.f) continue;
        if (v.y < deepest) deepest = v.y, at = std::abs(v.z - 5.5f);
        if (v.y < terrain3d::kRoadLift - 0.012f) (v.z < 5.5f ? left : right) += 1;
    }
    CHECK(at == doctest::Approx(0.69f / 5.f).epsilon(0.02));
    CHECK(deepest > 0.f);
    CHECK(left > 10);
    CHECK(right > 10);
    for (const gfx::MeshVertex& v : stone.verts)
        if (isRoadVertex(v)) CHECK(v.y == doctest::Approx(terrain3d::kRoadLift));

    CHECK(count(dirt, 2) == 0);
    CHECK(count(dirt, 1) > 0);
    CHECK(count(stone, 1) + count(stone, 0) == 0);
    // On sand hardly any grass, but more stones
    const gfx::MeshBuilder beach = build(road(sim::kRoadDirt, sim::Terrain::Beach));
    CHECK(count(beach, 1) * 3 < count(dirt, 1));
    CHECK(count(beach, 0) > 0);

    // Kerb stones: both sides of every tile, none on the carriageway, and along one side no gap longer than a joint
    std::vector<f32> north;
    for (usize i = 0; i < stone.verts.size(); ++i) {
        const gfx::MeshVertex& v = stone.verts[i];
        if ((v.mat >> 24) != gfx::kMatBox || v.z < 5.f || v.z > 6.f) continue;
        if (v.x > 4.f && v.x < 12.f) CHECK(std::abs(v.z - 5.5f) > 0.2f);
        if (v.z < 5.5f && v.x > 4.f && v.x < 12.f) north.push_back(v.x);
    }
    std::sort(north.begin(), north.end());
    REQUIRE(north.size() > 100);
    f32 gap = 0.f;
    for (usize i = 1; i < north.size(); ++i) gap = std::max(gap, north[i] - north[i - 1]);
    CHECK(gap < 0.15f); // corners of one stone are 0.13 apart
    // Deterministic
    const gfx::MeshBuilder again = build(road(sim::kRoadStone, sim::Terrain::Grass));
    REQUIRE(again.verts.size() == stone.verts.size());
    CHECK(std::memcmp(again.verts.data(), stone.verts.data(), stone.verts.size() * sizeof(gfx::MeshVertex)) == 0);
}

TEST_CASE("nature: every kind of ground has its own small things, but not where something is built (devlog 073, 074)") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(60, 30);
    for (i32 y = 0; y < 30; ++y)
        for (i32 x = 0; x < 8; ++x) w.at(x, y).terrain = sim::Terrain::Forest;
    for (i32 y = 0; y < 30; ++y)
        for (i32 x = 24; x < 30; ++x) w.at(x, y).terrain = y < 15 ? sim::Terrain::Beach : sim::Terrain::Mountain;
    const auto thing = [](u8 red) { // told apart by the texture layer
        gfx::MeshBuilder m;
        m.setMaterial(gfx::matLayer(red));
        m.box(gfx::Xform{}, -0.01f, -0.01f, 0.01f, 0.01f, 0.f, 0.03f, gfx::rgb3(200, 100, 100));
        return std::vector<gfx::MeshBuilder>{m};
    };
    const auto tufts = thing(21), stones = thing(22), flowers = thing(23), bushes = thing(24), mushrooms = thing(25);
    const auto ferns = thing(26), logs = thing(27), shells = thing(28), driftwood = thing(29), duneGrass = thing(30), crags = thing(31);
    std::vector<gfx::MeshBuilder> noTree(1); // a tree without triangles: only the small things are of interest here
    const auto build = [&] {
        gfx::MeshBuilder mb;
        terrain3d::ChunkLook look{{7, 9}, 8};
        look.tufts = tufts;
        look.stones = stones;
        look.flowers = flowers;
        look.bushes = bushes;
        look.mushrooms = mushrooms;
        look.ferns = ferns;
        look.logs = logs;
        look.shells = shells;
        look.driftwood = driftwood;
        look.duneGrass = duneGrass;
        look.crags = crags;
        terrain3d::buildChunk(w, 0, 0, mb, noTree, look, defs);
        return mb;
    };
    const auto count = [](const gfx::MeshBuilder& mb, u32 layer, f32 x0, f32 x1, f32 z0 = 0.f, f32 z1 = 30.f) {
        return std::count_if(mb.verts.begin(), mb.verts.end(), [&](const gfx::MeshVertex& v) {
            return (v.mat >> 24) == gfx::kMatBox && (v.mat & 0xFF) == layer && v.x > x0 && v.x < x1 && v.z > z0 && v.z < z1;
        });
    };
    const gfx::MeshBuilder wild = build();
    for (const u32 layer : {21u, 22u, 23u, 24u}) {
        CAPTURE(layer);
        CHECK(count(wild, layer, 8.f, 24.f) > 0);
    }
    CHECK(count(wild, 25, 0.f, 8.f) > 0);
    CHECK(count(wild, 25, 8.f, 30.f) == 0); // mushrooms only under trees, flowers only outside
    CHECK(count(wild, 23, 0.f, 8.f) == 0);
    for (const u32 layer : {26u, 27u}) { // ferns and logs: forest only
        CHECK(count(wild, layer, 0.f, 8.f) > 0);
        CHECK(count(wild, layer, 8.f, 30.f) == 0);
    }
    for (const u32 layer : {28u, 29u, 30u}) { // shells, driftwood, dune grass: beach only
        CHECK(count(wild, layer, 24.f, 30.f, 0.f, 15.f) > 0);
        CHECK(count(wild, layer, 0.f, 24.f) + count(wild, layer, 24.f, 30.f, 15.f, 30.f) == 0);
    }
    CHECK(count(wild, 31, 24.f, 30.f, 15.f, 30.f) > 0); // crags: mountains only
    CHECK(count(wild, 31, 0.f, 24.f) + count(wild, 31, 24.f, 30.f, 0.f, 15.f) == 0);
    for (const u32 layer : {21u, 23u, 24u, 25u}) CHECK(count(wild, layer, 24.f, 30.f, 0.f, 15.f) == 0); // no flowers in the sand
    const gfx::MeshBuilder same = build();
    REQUIRE(same.verts.size() == wild.verts.size());
    CHECK(std::memcmp(same.verts.data(), wild.verts.data(), wild.verts.size() * sizeof(gfx::MeshVertex)) == 0);

    // A field and a house clear their tiles, everything else stays as it was; the checksum sees it
    const auto inside = [&](const gfx::MeshBuilder& mb) {
        std::ptrdiff_t n = 0;
        for (const u32 layer : {21u, 22u, 23u, 24u}) n += count(mb, layer, 10.f, 20.f, 10.f, 20.f);
        return n;
    };
    REQUIRE(inside(wild) > 0);
    const u64 h0 = terrain3d::chunkHash(w, 0, 0, defs);
    for (i32 y = 10; y < 20; ++y)
        for (i32 x = 10; x < 20; ++x) REQUIRE(sim::placeBuilding(w, defs, kField, {x, y}, 1, kP1) != 0);
    CHECK(terrain3d::chunkHash(w, 0, 0, defs) != h0);
    const gfx::MeshBuilder built = build();
    CHECK(inside(built) == 0);
    for (const u32 layer : {21u, 22u, 23u, 24u}) CHECK(count(built, layer, 20.f, 24.f) == count(wild, layer, 20.f, 24.f));
}

TEST_CASE("nature: corals, weed and shells live under water, stay below the surface, and only water plants sway (devlog 077)") {
    const auto defs = roadDefs();
    sim::World w = makeFlatWorld(60, 30, sim::Terrain::DeepWater);
    for (i32 y = 0; y < 30; ++y)
        for (i32 x = 0; x < 28; ++x) w.at(x, y).terrain = x < 6 ? sim::Terrain::Beach : sim::Terrain::Water;
    for (i32 y = 0; y < 30; ++y) w.at(2, y).terrain = sim::Terrain::River;
    const auto thing = [](u8 layer, f32 high) {
        gfx::MeshBuilder m;
        m.setMaterial(gfx::matLayer(layer));
        m.box(gfx::Xform{}, -0.01f, -0.01f, 0.01f, 0.01f, 0.f, high, gfx::rgb3(200, 100, 100));
        return std::vector<gfx::MeshBuilder>{m};
    };
    const auto corals = thing(21, 0.2f), weed = thing(22, 0.25f), seagrass = thing(23, 0.15f), clams = thing(24, 0.08f), urchins = thing(25, 0.07f), rocks = thing(26, 0.1f), shells = thing(27, 0.02f);
    terrain3d::ChunkLook look{{7, 9}, 8};
    look.corals = corals;
    look.weed = weed;
    look.seagrass = seagrass;
    look.clams = clams;
    look.urchins = urchins;
    look.reefRocks = rocks;
    look.shells = shells;
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb, {}, look, defs);
    usize sea[32] = {}, river[32] = {};
    bool bent = false;
    for (const gfx::MeshVertex& v : mb.verts) {
        if ((v.mat >> 24) != gfx::kMatBox) continue;
        const u32 layer = v.mat & 0xFF, sway = (v.mat >> 16) & 0xFF;
        REQUIRE(layer < 32);
        if (layer == 27 && v.x < 6.f) continue; // shells lie on the beach too
        CHECK(v.y < terrain3d::kWaterY - 0.03f); // nothing breaks the surface
        (v.x > 2.f && v.x < 3.f ? river : sea)[layer] += 1;
        if (layer == 22 || layer == 23) bent = bent || sway > 0; // the foot stays where it is, the tip moves
        else CHECK(sway == 0);
    }
    for (usize layer = 21; layer <= 27; ++layer) {
        CAPTURE(layer);
        CHECK(sea[layer] > 0);
    }
    CHECK(bent);
    CHECK(river[23] + river[26] > 0); // seagrass and stones, but no reef in fresh water
    CHECK(river[21] + river[22] + river[24] + river[25] == 0);
    // Kelp stands only where the ground falls off to the deep sea (which also begins beyond the upper and lower rim of the map)
    for (const gfx::MeshVertex& v : mb.verts)
        if ((v.mat >> 24) == gfx::kMatBox && (v.mat & 0xFF) == 22 && v.z > 1.5f && v.z < 28.5f) CHECK(v.x > 27.f);
    gfx::MeshBuilder again;
    terrain3d::buildChunk(w, 0, 0, again, {}, look, defs);
    REQUIRE(again.verts.size() == mb.verts.size());
    CHECK(std::memcmp(again.verts.data(), mb.verts.data(), mb.verts.size() * sizeof(gfx::MeshVertex)) == 0);
    CHECK(gfx::matSway(-0.1f) == 0);
    CHECK(gfx::matSway(gfx::kSwayReach * 2.f) == (255u << 16));
}

TEST_CASE("nature: peaks wear a cap of snow with a hard edge, and the cut does not change the shape of the mountain (devlog 074)") {
    sim::World w = makeFlatWorld(60, 30, sim::Terrain::Mountain);
    gfx::MeshBuilder mb;
    terrain3d::buildChunk(w, 0, 0, mb);
    const auto white = [](u32 c) { return std::min({c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF}) > 215; };
    usize snow = 0, rock = 0;
    f32 lowestSnow = 10.f;
    for (usize i = 0; i + 2 < mb.indices.size(); i += 3) {
        // Not at the rim of the map: there the sea begins, and the slope falls to the water
        bool inner = true;
        for (usize k = 0; k < 3; ++k) inner = inner && mb.verts[mb.indices[i + k]].x >= 1.f && mb.verts[mb.indices[i + k]].z >= 1.f && mb.verts[mb.indices[i + k]].z <= 29.f;
        if (!inner) continue;
        int n = 0;
        for (usize k = 0; k < 3; ++k) {
            const gfx::MeshVertex& v = mb.verts[mb.indices[i + k]];
            n += white(v.color);
            if (white(v.color)) lowestSnow = std::min(lowestSnow, v.y);
            // Every point of the mesh lies on the surface that carts, the mouse and the buildings ask for
            if (v.x < 31.9f) CHECK(terrain3d::groundHeight(w, {v.x, v.z}) == doctest::Approx(v.y).epsilon(0.002));
        }
        CHECK((n == 0 || n == 3)); // no triangle fades from rock to snow
        (n == 3 ? snow : rock) += 1;
    }
    CHECK(snow > 100);
    CHECK(rock > 100); // a world of nothing but mountain is mostly above the snow line
    CHECK(lowestSnow > 1.2f);
}
