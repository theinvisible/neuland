// Paper mill (Devlog 092): wood into paper, only by a river. The first workshop with a terrain resource *and* an input; it turns
// its water wheel towards the river by itself (sim::siteRot). Helpers: test_common.h.
#include "test_common.h"

#include "sim/deposits.h"

namespace {
const data::Defs& realDefs() {
    static data::Defs d = [] {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        return defs;
    }();
    return d;
}

u16 millDef() {
    const int i = realDefs().buildingIndex("paper_mill");
    REQUIRE(i >= 0);
    return static_cast<u16>(i);
}

bool says(const ui::InfoLines& lines, const std::string& text) {
    return std::any_of(lines.begin(), lines.end(), [&](const ui::InfoLine& l) { return l.text.find(text) != std::string::npos; });
}

// A flat island with the real defs: trading post at (1,1), a road below it along y = 4, enough residents and materials for anything
struct MillWorld {
    sim::World w = makeFlatWorld(60, 20);
    MillWorld() {
        const data::Defs& defs = realDefs();
        const sim::BuildingDefs bd = defs.buildingDefs();
        sim::initEconomy(w, defs.population());
        for (i32& p : w.player(1).peakResidents) p = 1000;
        REQUIRE(sim::placeBuilding(w, bd, static_cast<u16>(sim::kontorDefIndex(bd)), {1, 1}, 1, 1) != 0);
        for (i32 x = 1; x <= 24; ++x) sim::placeRoad(w, {x, 4}, 1); // along the bottom of the trading post
        for (const char* g : {"wood", "tools", "bricks"}) w.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex(g))] = 100;
    }
    void river(i32 x0, i32 x1, i32 y0, i32 y1) { riverColumn(w, x0, x1, y0, y1); }
    sim::Snapshot snapshot() const {
        sim::Snapshot snap;
        sim::RoadScratch scratch;
        sim::publish(w, realDefs().simDefs(), 1, scratch, snap);
        return snap;
    }
};

// Production cycles of `h` in `ticks` (progress falls back to 0 at the end of each)
int cycles(sim::World& w, sim::BuildingHandle h, int ticks) {
    int n = 0;
    u32 last = w.buildings[h].progress;
    for (int t = 0; t < ticks; ++t) {
        sim::step(w, realDefs().simDefsNoAi(), sim::kNoCommands);
        if (w.buildings[h].progress < last) ++n;
        last = w.buildings[h].progress;
    }
    return n;
}
} // namespace

TEST_CASE("paper mill: defs — wood into paper in 20 s by a river, tools and bricks, unlocked at 100 settlers (Devlog 092)") {
    const data::Defs& defs = realDefs();
    const int paper = defs.goodIndex("paper");
    REQUIRE(paper >= 0);
    CHECK(paper > defs.goodIndex("safflower")); // new goods go to the end
    CHECK_FALSE(defs.goods()[static_cast<usize>(paper)].fertility);
    const sim::BuildingDef& d = defs.buildings()[millDef()];
    CHECK(d.river);
    CHECK_FALSE(d.coast);
    CHECK(d.resource.terrainMask == sim::terrainBit(sim::Terrain::River));
    CHECK(d.resource.radius == 2);
    CHECK(d.resource.tiles == 4);
    REQUIRE(d.production.inputs.size() == 1);
    CHECK(d.production.inputs[0] == sim::GoodAmount{defs.goodIndex("wood"), 1});
    CHECK(d.production.outputGood == paper);
    CHECK(d.production.outputAmount == 1);
    CHECK(d.production.cycleTicks == 200);
    CHECK(d.carts >= 1); // a processor fetches its wood
    CHECK(d.reqTier == 1);
    CHECK(d.reqResidents == 100);
    // From stage 3 on every new building costs 2 tools, a workshop 8 bricks and a farm 4 (Devlog 085)
    auto amount = [&](const sim::BuildingDef& b, const char* good) {
        for (const sim::GoodAmount& m : b.cost.materials)
            if (m.first == defs.goodIndex(good)) return m.second;
        return 0;
    };
    CHECK(amount(d, "tools") == 2);
    CHECK(amount(d, "bricks") == 8);
    const sim::BuildingDef& farm = defs.buildings()[static_cast<usize>(defs.buildingIndex("farm_safflower"))];
    CHECK(amount(farm, "tools") == 2);
    CHECK(amount(farm, "bricks") == 4);
    // New buildings go to the end; only the villages come after them
    for (usize i = millDef() + 1u; i < defs.buildings().size(); ++i) CHECK(defs.buildings()[i].village.active);
    for (const sim::BuildingDef& b : defs.buildings())
        for (const sim::BuildingDef::Village::Good& g : b.village.goods) CHECK_FALSE((g.good == paper && g.sell));
}

TEST_CASE("paper mill: only beside a river, and it turns its front to the river on every side (Devlog 092)") {
    const sim::BuildingDefs bd = realDefs().buildingDefs();
    const u16 mill = millDef();
    {
        MillWorld m;
        m.river(14, 14, 0, 19);
        CHECK(canPlace1(m.w, bd, mill, {8, 5}) == sim::PlaceError::NoRiver); // x 8..9: the river is 4 tiles away
        CHECK(canPlace1(m.w, bd, mill, {12, 5}) == sim::PlaceError::None);   // x 12..13 touches x 14
        m.w.player(1).peakResidents[1] = 99;
        CHECK(canPlace1(m.w, bd, mill, {12, 5}) == sim::PlaceError::Locked);
    }
    // River beside the footprint (10..11, 6..7) to the south, east, north, west: front looks south at 0, east 1, north 2, west 3
    const struct {
        IRect river;
        u8 rot;
    } sides[] = {{{9, 8, 4, 1}, 0}, {{12, 5, 1, 4}, 1}, {{9, 5, 4, 1}, 2}, {{9, 5, 1, 4}, 3}};
    for (const auto& s : sides) {
        CAPTURE(int(s.rot));
        MillWorld m;
        m.river(s.river.x, s.river.right() - 1, s.river.y, s.river.bottom() - 1);
        for (u8 asked = 0; asked < 4; ++asked) CHECK(sim::siteRot(m.w, bd[mill], {10, 6}, asked) == s.rot);
        REQUIRE(canPlace1(m.w, bd, mill, {10, 6}) == sim::PlaceError::None);
        const sim::BuildingHandle h = place1(m.w, bd, mill, {10, 6}, 1);
        REQUIRE(h != 0);
        CHECK(m.w.buildings[h].rot == s.rot);
    }
    { // The longer side wins over a corner of river
        MillWorld m;
        m.river(12, 12, 5, 8); // east: 2 tiles beside the footprint
        m.river(10, 10, 8, 8); // south: 1
        CHECK(sim::siteRot(m.w, bd[mill], {10, 6}, 0) == 1);
    }
}

TEST_CASE("paper mill: a paper every 20 s with 4 river tiles and wood, half as fast with 2, nothing without wood (Devlog 092)") {
    const data::Defs& defs = realDefs();
    const sim::BuildingDefs bd = defs.buildingDefs();
    const u16 mill = millDef();
    const usize paper = static_cast<usize>(defs.goodIndex("paper"));
    { // Full river: 4000 ticks are 20 cycles, less the first trip of the cart for wood
        MillWorld m;
        m.river(12, 13, 5, 10);
        const sim::BuildingHandle h = place1(m.w, bd, mill, {10, 5}, 1);
        REQUIRE(h != 0);
        run(m.w, defs.simDefsNoAi(), 1);
        CHECK(m.w.buildings[h].efficiency == 100);
        const int n = cycles(m.w, h, 4000);
        CHECK(n >= 18);
        CHECK(n <= 20);
        CHECK(m.w.islands[0].city(1).stock[paper] > 0);
        CHECK(m.w.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] < 100);
    }
    { // 2 river tiles in radius 2: 50 %, a cycle takes twice as long
        MillWorld m;
        m.river(12, 12, 6, 7);
        const sim::BuildingHandle h = place1(m.w, bd, mill, {10, 5}, 1);
        REQUIRE(h != 0);
        run(m.w, defs.simDefsNoAi(), 1);
        CHECK(m.w.buildings[h].efficiency == 50);
        const int n = cycles(m.w, h, 4000);
        CHECK(n >= 9);
        CHECK(n <= 10);
    }
    { // No wood anywhere: the river alone makes no paper
        MillWorld m;
        m.w.islands[0].city(1).stock[static_cast<usize>(defs.goodIndex("wood"))] = 0;
        m.river(12, 13, 5, 10);
        const sim::BuildingHandle h = place1(m.w, bd, mill, {10, 5}, 1);
        REQUIRE(h != 0);
        run(m.w, defs.simDefsNoAi(), 600);
        CHECK(m.w.buildings[h].status == sim::WorkStatus::MissingInput);
        CHECK(m.w.islands[0].city(1).stock[paper] == 0);
    }
}

TEST_CASE("paper mill: datasheet, ghost and panel speak of river tiles and of the river it needs (Devlog 092)") {
    const data::Defs& defs = realDefs();
    const u16 mill = millDef();
    const ui::InfoLines sheet = ui::buildingDatasheetLines(defs, mill);
    CHECK(says(sheet, "needs a river"));
    CHECK(says(sheet, "Efficiency: 4 river tiles within radius 2 = 100 %"));
    MillWorld m;
    m.river(12, 12, 6, 7);
    const ui::GhostEfficiency g = ui::ghostEfficiency(defs, m.snapshot(), mill, {10, 5}, 1);
    CHECK(g.show);
    CHECK(g.efficiency == 50);
    CHECK(g.detail.text == "2/4 river tiles in range");
    CHECK(ui::placeLine(defs, m.snapshot(), mill, {4, 8}, 1).text.find("needs a river") != std::string::npos);

    // The panel names only the tiles an older mill holds, not those this one leaves free because it has enough
    MillWorld two;
    two.river(12, 13, 5, 11);
    const sim::BuildingHandle a = place1(two.w, defs.buildingDefs(), mill, {10, 5}, 1); // 8 river tiles in reach, takes 4
    const sim::BuildingHandle b = place1(two.w, defs.buildingDefs(), mill, {10, 8}, 1); // 10 in reach, 2 of them held by a
    REQUIRE(a != 0);
    REQUIRE(b != 0);
    CHECK(sim::takenResourceTiles(two.w, defs.buildingDefs(), a) == 0);
    CHECK(sim::takenResourceTiles(two.w, defs.buildingDefs(), b) == 2);
    CHECK_FALSE(says(ui::buildingInfoLines(defs, two.snapshot(), two.w.buildings[a], a), "taken by older workshops"));
    CHECK(says(ui::buildingInfoLines(defs, two.snapshot(), two.w.buildings[b], b), "Efficiency: 100 %  (4/4 tiles within radius 2) · 2 taken by older workshops"));
}

TEST_CASE("paper mill: on both maps every island has a place for it at full efficiency (Devlog 092)") {
    const u16 mill = millDef();
    for (const char* map : {"islands.json", "islands_512.json"}) {
        data::Defs defs;
        REQUIRE(defs.load(kDefsDir));
        REQUIRE(defs.loadIslands(std::string(kDefsDir) + "/" + map));
        const sim::BuildingDefs bd = defs.buildingDefs();
        const sim::BuildingDef& d = bd[mill];
        sim::MapGenConfig cfg = defs.mapgen();
        for (u64 k = 0; k < 20; ++k) {
            cfg.seed = defs.mapgen().seed + k * 7919;
            INFO(map << ", seed " << cfg.seed);
            sim::World w;
            sim::generateWorld(w, cfg);
            sim::setupMatch(w, defs.simDefs(), sim::defaultMatch(defs.simDefs(), true, cfg), static_cast<u16>(sim::kontorDefIndex(bd)),
                            static_cast<u16>(sim::pierDefIndex(bd)));
            // Nobody may build in the area of a village
            std::vector<u8> blocked(static_cast<usize>(w.size.x) * static_cast<usize>(w.size.y), 0);
            for (const sim::Building& b : w.buildings) {
                if (!b.alive || b.def >= bd.size() || !bd[b.def].village.active) continue;
                const IVec2 fp = sim::footprintOf(bd, b);
                const i32 r = bd[b.def].radius;
                for (i32 y = std::max(0, b.origin.y - r); y < std::min(w.size.y, b.origin.y + fp.y + r); ++y)
                    for (i32 x = std::max(0, b.origin.x - r); x < std::min(w.size.x, b.origin.x + fp.x + r); ++x)
                        blocked[static_cast<usize>(y * w.size.x + x)] = 1;
            }
            for (const sim::Island& isl : w.islands) {
                int spots = 0;
                for (i32 y = isl.bbox.y; y < isl.bbox.bottom() - 1 && spots == 0; ++y)
                    for (i32 x = isl.bbox.x; x < isl.bbox.right() - 1 && spots == 0; ++x) {
                        bool ground = true, river = false;
                        for (i32 dy = 0; dy < 2 && ground; ++dy)
                            for (i32 dx = 0; dx < 2 && ground; ++dx) {
                                const sim::Tile& t = w.at(x + dx, y + dy);
                                const sim::Terrain eff = t.terrain == sim::Terrain::Forest ? sim::Terrain::Grass : t.terrain;
                                ground = t.island == isl.id && (d.terrainMask & sim::terrainBit(eff)) && t.building == 0 && t.roadOwner == 0 &&
                                         !blocked[static_cast<usize>((y + dy) * w.size.x + x + dx)];
                                for (const IVec2 n : {IVec2{1, 0}, IVec2{-1, 0}, IVec2{0, 1}, IVec2{0, -1}}) {
                                    const IVec2 q{x + dx + n.x, y + dy + n.y};
                                    if (w.inBounds(q.x, q.y) && w.at(q.x, q.y).terrain == sim::Terrain::River) river = true;
                                }
                            }
                        if (ground && river && sim::resourceEfficiency(w, bd, mill, {x, y}, 1) == 100) ++spots;
                    }
                CHECK_MESSAGE(spots > 0, "island " << isl.name);
            }
        }
    }
}
