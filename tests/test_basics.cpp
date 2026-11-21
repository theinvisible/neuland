// Sim-Tests: test_basics (aufgeteilt aus sim_tests.cpp, Review 2026-09). Helfer: test_common.h.
#include "test_common.h"

TEST_CASE("world step increments tick") {
    sim::World w;
    CHECK(w.tick == 0);
    for (int i = 0; i < 10; ++i) sim::step(w, sim::BuildingDefs{}, sim::kNoCommands);
    CHECK(w.tick == 10);
}

TEST_CASE("defs: goods und inseln laden") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));
    CHECK(defs.goods().size() >= 8);
    CHECK(defs.goodIndex("wood") >= 0);
    CHECK(defs.goodIndex("gibtsnicht") == -1);
    REQUIRE(defs.mapgen().islands.size() == 3);
    // Insel A: Getreide+Wolle, Insel B: Tabak+Zuckerrohr — Masken disjunkt (C ist die KI-Heimat, wie A)
    const u32 a = defs.mapgen().islands[0].fertilityMask;
    const u32 b = defs.mapgen().islands[1].fertilityMask;
    CHECK(a != 0);
    CHECK(b != 0);
    CHECK((a & b) == 0);
    CHECK(defs.fertilityNames(a).find("Getreide") != std::string::npos);
}

TEST_CASE("mapgen: deterministisch, zwei Inseln, konsistente IDs") {
    data::Defs defs;
    REQUIRE(defs.load(kDefsDir));

    sim::World w1, w2;
    sim::generateWorld(w1, defs.mapgen());
    sim::generateWorld(w2, defs.mapgen());
    CHECK(sim::terrainHash(w1) == sim::terrainHash(w2));

    sim::MapGenConfig other = defs.mapgen();
    other.seed += 1;
    sim::World w3;
    sim::generateWorld(w3, other);
    CHECK(sim::terrainHash(w1) != sim::terrainHash(w3));

    REQUIRE(w1.islands.size() == 3);
    CHECK(w1.islands[0].landTiles > 200);
    CHECK(w1.islands[1].landTiles > 200);
    CHECK(w1.islands[2].landTiles > 200);

    // Jedes Land-Tile gehoert einer Insel, Wasser niemandem
    for (i32 y = 0; y < w1.size.y; ++y) {
        for (i32 x = 0; x < w1.size.x; ++x) {
            const sim::Tile& t = w1.at(x, y);
            if (sim::isLand(t.terrain)) {
                REQUIRE(t.island >= 1);
                REQUIRE(t.island <= w1.islands.size());
            } else {
                REQUIRE(t.island == 0);
            }
        }
    }

    // Inseln beruehren den Kartenrand nicht (Schiffe muessen aussen herum kommen)
    for (const sim::Island& isl : w1.islands) {
        CHECK(isl.bbox.x > 0);
        CHECK(isl.bbox.y > 0);
        CHECK(isl.bbox.right() < w1.size.x);
        CHECK(isl.bbox.bottom() < w1.size.y);
    }
}

