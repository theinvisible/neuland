// Fields and pastures that lie side by side look like one (Devlog 105): which neighbours count (game/fields3d.h), and whether the
// pieces of the models fit together (data::ModelPartUse).
#include "data/defs.h"
#include "game/anim.h"
#include "game/fields3d.h"
#include "gfx/model_mesh.h"
#include "test_common.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

using namespace neuland;
using namespace neuland::data;

namespace {

const char* const kFieldIds[] = {"field_grain", "field_tobacco", "field_sugar", "field_safflower", "pasture", "alpaca_pasture"};

data::Defs& fieldDefs() {
    static data::Defs defs = [] {
        data::Defs d;
        REQUIRE(d.load(kDefsDir));
        return d;
    }();
    return defs;
}

// A meadow with fields where the picture has a '#', their farm (2x2, upper left corner) at 'F', an 'o' = the same field of another
// party, an 'x' = another kind of field.
sim::World meadow(const std::vector<std::string>& rows, const char* field = "field_grain", const char* other = "field_tobacco", u8 rot = 0) {
    const data::Defs& defs = fieldDefs();
    sim::World w;
    w.size = {static_cast<i32>(rows[0].size()), static_cast<i32>(rows.size())};
    w.tiles.assign(static_cast<usize>(w.size.x) * static_cast<usize>(w.size.y), {});
    for (sim::Tile& t : w.tiles) t.terrain = sim::Terrain::Grass, t.island = 1;
    w.islands.resize(1);
    w.buildings.resize(1);
    const i32 def = defs.buildingIndex(field);
    for (i32 y = 0; y < w.size.y; ++y)
        for (i32 x = 0; x < w.size.x; ++x) {
            const char c = rows[static_cast<usize>(y)][static_cast<usize>(x)];
            if (c == '.') continue;
            sim::Building b;
            b.def = static_cast<u16>(c == 'F' ? defs.buildingDefs()[static_cast<usize>(def)].fieldFor : c == 'x' ? defs.buildingIndex(other) : def);
            b.owner = c == 'o' ? u8{2} : u8{1};
            b.origin = {x, y};
            b.rot = rot;
            b.alive = true;
            const i32 n = c == 'F' ? 2 : 1;
            for (i32 j = 0; j < n; ++j)
                for (i32 i = 0; i < n; ++i) w.at(x + i, y + j).building = static_cast<sim::BuildingHandle>(w.buildings.size());
            w.buildings.push_back(b);
        }
    return w;
}

FieldLook lookAt(const sim::World& w, i32 x, i32 y, std::span<const IVec2> planned = {}) {
    const sim::Building* b = w.buildingAt(x, y);
    return fieldLook(w, fieldDefs().buildingDefs(), b ? b->def : static_cast<u16>(fieldDefs().buildingIndex("field_grain")), 1, {x, y}, planned);
}
u8 shapeAt(const sim::World& w, i32 x, i32 y) { return joinShape(lookAt(w, x, y).mask); }

std::vector<u8> allShapes() {
    std::vector<u8> out;
    for (u32 m = 0; m < 256; ++m)
        if (joinShape(static_cast<u8>(m)) == m) out.push_back(static_cast<u8>(m));
    return out;
}

using Tri = std::array<gfx::Vec3, 3>;
std::vector<Tri> trisOf(const gfx::ModelSet& set, u32 part) {
    std::vector<Tri> out;
    if (part == gfx::kNoPart) return out;
    const gfx::ModelRange r = set.parts[part];
    // usize like gfx::rayRange, not u32: MSVC 19.52 (/O2) loads both fields of the range into one register and used it as the index
    // without clearing the upper half, a crash in the release build only.
    const usize first = r.firstIndex, end = first + r.indexCount;
    for (usize i = first; i < end; i += 3) {
        Tri t;
        for (usize k = 0; k < 3; ++k) {
            const gfx::MeshVertex& v = set.mesh.verts[set.mesh.indices[i + k]];
            t[k] = {v.x, v.y, v.z};
        }
        out.push_back(t);
    }
    return out;
}
// Is there ground right under this point of the tile?
bool groundAt(const std::vector<Tri>& tris, f32 x, f32 z) {
    return std::any_of(tris.begin(), tris.end(), [&](const Tri& t) {
        f32 at = 0.f;
        return std::abs(t[0].y - 0.03f) < 1e-3f && std::abs(t[1].y - 0.03f) < 1e-3f && std::abs(t[2].y - 0.03f) < 1e-3f &&
               gfx::rayTriangle({x, 1.f, z}, {0.f, -1.f, 0.f}, t[0], t[1], t[2], at);
    });
}
// Does the upper rail pass this point? Hit from above at its height; posts are higher, so they count as fence too.
bool fenceAt(const std::vector<Tri>& tris, f32 x, f32 z) {
    return std::any_of(tris.begin(), tris.end(), [&](const Tri& t) {
        f32 at = 0.f;
        return std::min({t[0].y, t[1].y, t[2].y}) > 0.12f && gfx::rayTriangle({x, 1.f, z}, {0.f, -1.f, 0.f}, t[0], t[1], t[2], at);
    });
}

} // namespace

TEST_CASE("fields: neighbours of one kind and owner join, diagonals only around a corner (Devlog 105)") {
    CHECK(allShapes().size() == 47);
    CHECK(joinShape(kJoinNE) == 0);
    CHECK(joinShape(kJoinN | kJoinNE) == kJoinN);
    CHECK(joinShape(kJoinN | kJoinE | kJoinNE | kJoinSW) == (kJoinN | kJoinE | kJoinNE));

    const sim::World row = meadow({".....", ".###.", "....."});
    CHECK(shapeAt(row, 1, 1) == kJoinE);
    CHECK(shapeAt(row, 2, 1) == (kJoinE | kJoinW));
    CHECK(shapeAt(row, 3, 1) == kJoinW);

    const sim::World corner = meadow({"....", ".##.", ".#..", "...."});
    CHECK(shapeAt(corner, 1, 1) == (kJoinE | kJoinS)); // no south-east: the fence comes in around the corner
    CHECK(shapeAt(corner, 2, 1) == kJoinW);
    CHECK(shapeAt(corner, 1, 2) == kJoinN);

    const sim::World ring = meadow({"###", "#.#", "###"}); // also at the edge of the map
    CHECK(shapeAt(ring, 0, 0) == (kJoinE | kJoinS));
    CHECK(shapeAt(ring, 1, 0) == (kJoinE | kJoinW));
    CHECK(shapeAt(meadow({"###", "###", "###"}), 1, 1) == 255);
    CHECK(shapeAt(meadow({"#.", ".#"}), 0, 0) == 0); // touching at a corner is not side by side

    const sim::World mixed = meadow({"#o#", "x..", "#.."});
    CHECK(lookAt(mixed, 0, 0).mask == 0); // another party to the east, another kind of field to the south
    CHECK(lookAt(mixed, 2, 0).mask == 0);
    CHECK(lookAt(mixed, 0, 2).mask == 0);
}

TEST_CASE("fields: they open towards their own farm, and no other (Devlog 105)") {
    sim::World one = meadow({"#...", "#F..", "#...", "...#"});
    CHECK(lookAt(one, 0, 1).yard == kJoinE);
    CHECK(lookAt(one, 0, 2).yard == kJoinE); // the farm is two tiles deep
    CHECK(lookAt(one, 0, 0).yard == 0);
    CHECK(shapeAt(one, 0, 0) == kJoinS);     // the farm is only diagonal, the fence on the east side stays
    CHECK(shapeAt(one, 0, 1) == (kJoinN | kJoinE | kJoinS | kJoinSE));
    CHECK(lookAt(one, 3, 3).yard == 0);
    for (sim::Building& b : one.buildings)
        if (b.def == static_cast<u16>(fieldDefs().buildingIndex("farm_grain"))) b.owner = 2;
    CHECK(lookAt(one, 0, 1).yard == 0);
    CHECK(shapeAt(one, 0, 1) == (kJoinN | kJoinS));
    // A sheep farm next to grain is a building like any other
    sim::World sheep = meadow({"#F..", "...."});
    for (sim::Building& b : sheep.buildings)
        if (b.def == static_cast<u16>(fieldDefs().buildingIndex("farm_grain"))) b.def = static_cast<u16>(fieldDefs().buildingIndex("farm_sheep"));
    CHECK(lookAt(sheep, 0, 0).mask == 0);
}

TEST_CASE("fields: every field has a scarecrow, a large one only a few, and the rotation of a building does not matter (Devlog 105)") {
    // All shapes of 4x4 tiles: every connected field shows the rare parts at least once
    for (u32 bits = 1; bits < 0x10000u; bits += 7) { // a prime step: some 9000 different pictures
        std::vector<std::string> rows(4, "....");
        for (u32 k = 0; k < 16; ++k)
            if (bits >> k & 1) rows[k / 4][k % 4] = '#';
        const sim::World w = meadow(rows);
        std::vector<char> seen(16, 0);
        for (i32 start = 0; start < 16; ++start) {
            if (seen[static_cast<usize>(start)] || rows[static_cast<usize>(start / 4)][static_cast<usize>(start % 4)] != '#') continue;
            bool rare = false;
            std::vector<IVec2> open{{start % 4, start / 4}};
            seen[static_cast<usize>(start)] = 1;
            while (!open.empty()) {
                const IVec2 t = open.back();
                open.pop_back();
                rare |= lookAt(w, t.x, t.y).rare;
                for (int k = 0; k < 4; ++k) {
                    const IVec2 n = t + kJoinDir[k];
                    if (!w.inBounds(n.x, n.y) || !w.at(n.x, n.y).building || seen[static_cast<usize>(n.y * 4 + n.x)]) continue;
                    seen[static_cast<usize>(n.y * 4 + n.x)] = 1;
                    open.push_back(n);
                }
            }
            if (!rare) CHECK_MESSAGE(rare, "a field without: " << rows[0] << "/" << rows[1] << "/" << rows[2] << "/" << rows[3]);
        }
    }
    const std::vector<std::string> large(20, std::string(20, '#'));
    const sim::World w = meadow(large), turned = meadow(large, "field_grain", "field_tobacco", 3);
    int rare = 0;
    std::set<u8> turns;
    for (i32 y = 0; y < 20; ++y)
        for (i32 x = 0; x < 20; ++x) {
            const FieldLook a = lookAt(w, x, y), b = lookAt(turned, x, y);
            CHECK((a.mask == b.mask && a.yard == b.yard && a.rare == b.rare && a.turn == b.turn));
            rare += a.rare;
            turns.insert(a.turn);
        }
    CHECK(rare > 400 / 8);
    CHECK(rare < 400 / 6);
    CHECK(turns.size() == 4);
}

TEST_CASE("fields: tiles being laid out join each other and what is there (Devlog 105)") {
    const sim::World w = meadow({"#...", "...."});
    std::vector<IVec2> planned{{2, 0}, {1, 1}, {1, 0}};
    std::sort(planned.begin(), planned.end(), plannedBefore);
    CHECK(joinShape(lookAt(w, 1, 0, planned).mask) == (kJoinE | kJoinS | kJoinW));
    CHECK(joinShape(lookAt(w, 2, 0, planned).mask) == kJoinW);
    CHECK(joinShape(lookAt(w, 1, 1, planned).mask) == kJoinN);
}

TEST_CASE("fields: the ground closes and the fence runs around, in every shape of every field (Devlog 105)") {
    const data::ModelDefs& md = fieldDefs().models();
    for (const char* id : kFieldIds) {
        CAPTURE(id);
        const ModelDef* def = md.find(id);
        REQUIRE(def != nullptr);
        gfx::ModelSet set;
        const gfx::CompiledModel cm = set.models[set.add(*def)];
        REQUIRE(cm.joined.size() == 256);
        const bool pen = std::string(id).ends_with("pasture");
        CHECK(cm.turn == pen); // animals may stand anywhere, rows may not
        for (const u32 y : cm.yard) { // closes the gap to the plate of the farm, which begins 0.05 tiles inside and lies lower
            REQUIRE(y != gfx::kNoPart);
            f32 reach = 0.f, rim = 1.f;
            for (const Tri& t : trisOf(set, y))
                for (const gfx::Vec3& p : t) {
                    const f32 out = std::max({-p.x, -p.z, p.x - 1.f, p.z - 1.f});
                    reach = std::max(reach, out);
                    if (out > 0.049f && p.y > 0.f) rim = std::min(rim, p.y);
                }
            CHECK(reach == doctest::Approx(0.05f).epsilon(0.01));
            CHECK(rim == doctest::Approx(0.02f).epsilon(0.01));
        }
        usize common = trisOf(set, cm.body).size() + trisOf(set, cm.rare).size();
        for (const gfx::CompiledClipPart& p : cm.clipParts) common += trisOf(set, p.part).size();
        for (u32 mask = 0; mask < 256; ++mask) REQUIRE(cm.joined[mask] == cm.joined[joinShape(static_cast<u8>(mask))]);

        for (const u8 shape : allShapes()) {
            CAPTURE(static_cast<int>(shape));
            const std::vector<Tri> tris = trisOf(set, cm.joined[shape]);
            CHECK(tris.size() + common <= 450);
            for (const Tri& t : tris)
                for (const gfx::Vec3& p : t) CHECK((p.x > -1e-4f && p.x < 1.0001f && p.z > -1e-4f && p.z < 1.0001f));
            // Points along the edge of the tile, 5 cm inside: ground up to it only where the field goes on
            for (int side = 0; side < 4; ++side) {
                auto edge = [&](f32 t, f32 in) { // t along the side, `in` from the edge
                    return side == 0 ? Vec2{t, in} : side == 1 ? Vec2{1.f - in, t} : side == 2 ? Vec2{t, 1.f - in} : Vec2{in, t};
                };
                const bool on = shape >> side & 1;
                for (const f32 t : {0.1f, 0.37f, 0.61f, 0.9f}) {
                    const Vec2 rim = edge(t, 0.011f), fence = edge(t, 0.06f);
                    CHECK(groundAt(tris, rim.x, rim.y) == on);
                    if (pen) CHECK(fenceAt(tris, fence.x, fence.y) == !on);
                }
                // At both ends of a side that stays closed the fence goes on up to the edge if the next tile is part of the pen
                if (pen && !on) {
                    const int prev = side == 0 || side == 2 ? 3 : 0, next = side == 0 || side == 2 ? 1 : 2; // the side at t = 0 / t = 1
                    const Vec2 a = edge(0.003f, 0.06f), b = edge(0.997f, 0.06f);
                    CHECK(fenceAt(tris, a.x, a.y) == ((shape >> prev & 1) != 0));
                    CHECK(fenceAt(tris, b.x, b.y) == ((shape >> next & 1) != 0));
                }
            }
            // The four corners: ground only where both sides are joined; a fence there only if the diagonal tile is missing
            for (int k = 4; k < 8; ++k) {
                const bool east = k == 4 || k == 5, south = k == 5 || k == 6;
                const bool both = (shape & (south ? kJoinS : kJoinN)) && (shape & (east ? kJoinE : kJoinW));
                CHECK(groundAt(tris, east ? 0.989f : 0.011f, south ? 0.991f : 0.009f) == both);
                if (pen && both) {
                    CHECK(fenceAt(tris, east ? 0.997f : 0.003f, south ? 0.94f : 0.06f) == !(shape >> k & 1));
                    CHECK(fenceAt(tris, east ? 0.94f : 0.06f, south ? 0.997f : 0.003f) == !(shape >> k & 1));
                }
            }
        }
    }
}

TEST_CASE("fields: nodes that say when they are there, and a warning if they do not say it right (Devlog 105)") {
    ModelMeshPart p;
    p.need = kJoinN;
    p.forbid = kJoinE;
    CHECK(p.there(kJoinN));
    CHECK_FALSE(p.there(kJoinN | kJoinE));
    CHECK_FALSE(p.there(0));
    // A small file out of a real one: the name of a node is all that changes
    const auto load = meshLoaderFromDir(kDefsDir + "/../models");
    auto warnings = [&](const std::string& from, const std::string& to) {
        REQUIRE(from.size() == to.size());
        ModelDefs md;
        std::vector<std::string> warn;
        const bool ok = parseModels(R"({"models": {"t": {"mesh": "pasture.glb", "scale": 0.2, "clip": {"name": "spiel", "drive": "time", "period": 6, "sweep": [0.1, 0.2]}}}})", md, warn,
                                    [&](const std::string& file, std::vector<u8>& bytes) {
                                        if (!load(file, bytes)) return false;
                                        const auto at = std::search(bytes.begin(), bytes.end(), from.begin(), from.end());
                                        REQUIRE(at != bytes.end());
                                        std::copy(to.begin(), to.end(), at);
                                        return true;
                                    });
        REQUIRE(ok);
        REQUIRE(md.find("t") != nullptr);
        CHECK(md.find("t")->clips.at(0).sweep[1] == doctest::Approx(0.2f));
        return warn.size();
    };
    CHECK(warnings("\"join:-n\"", "\"join:-n\"") == 0);
    CHECK(warnings("\"join:-n\"", "\"join:-q\"") == 1);
    CHECK(warnings("\"join:-n\"", "\"join:nn\"") == 1);
    CHECK(warnings("\"join:-n\"", "\"join:n-\"") == 1);
    CHECK(warnings("\"yard:n\"", "\"yard:x\"") == 1);
}

TEST_CASE("fields: a gust runs on from one field to the next (Devlog 105)") {
    const ModelDef* sugar = fieldDefs().models().find("field_sugar");
    REQUIRE(sugar != nullptr);
    const f32 sweep[2] = {sugar->clips.at(0).sweep[0], sugar->clips.at(0).sweep[1]};
    CHECK(sweep[1] == doctest::Approx(4 * 0.07f)); // build_field.py: 0.07 of a turn per row, four rows to the tile
    CHECK(sweepPhase(0.0, 6.f, {0, 0}, sweep) == doctest::Approx(0.f));
    CHECK(sweepPhase(0.0, 6.f, {0, 1}, sweep) == doctest::Approx(sweep[1]));
    CHECK(sweepPhase(3.0, 6.f, {0, 0}, sweep) == doctest::Approx(0.5f));
    CHECK(sweepPhase(1.0, 0.f, {4, 4}, sweep) == 0.f);
}
