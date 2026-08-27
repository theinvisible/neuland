#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "sim/world.h"

using namespace anno;

TEST_CASE("world step increments tick") {
    sim::World w;
    CHECK(w.tick == 0);
    for (int i = 0; i < 10; ++i) sim::step(w);
    CHECK(w.tick == 10);
}
