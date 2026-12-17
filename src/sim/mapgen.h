#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/deposits.h"
#include "sim/world.h"

#include <string>
#include <utility>
#include <vector>

namespace neuland::sim {

// Plain data; data/Defs fills it from assets/defs/islands.json.
struct IslandGenDef {
    std::string name;
    Vec2 center;            // relative to the map, 0..1
    f32 radius = 20.f;      // in Tiles
    u32 fertilityMask = 0;
    std::string village;   // M21: village profile (trade.json id) on this island, empty = none
    i32 villageDef = -1;   // resolved def index (data::Defs), -1 = none
    i32 rivers = 0;        // rivers of this island (Devlog 029). Default 0 (hand-made configs have none);
                           // without a "rivers" field data::Defs sets radius >= twoRiversRadius ? 2 : 1
};

struct MapGenConfig {
    std::string name = "unbekannt"; // display name of the map (islands.json "name", else the file stem); meta only, never sim state (M18)
    u64 seed = 1;
    IVec2 size{160, 160};
    std::vector<IslandGenDef> islands;
    f32 forestThreshold = 0.58f;   // higher = less forest
    // Mountain range of every island (Devlog 076), as shares of its radius. Length or width 0 = no mountains.
    f32 rangeLength = 1.2f;  // length of the ridge
    f32 rangeWidth = 0.12f;  // mean half width
    f32 rangeAside = 0.42f;  // distance of the ridge from the middle of the island
    f32 twoRiversRadius = 25.f;    // from this island radius on two rivers instead of one (Devlog 029, default of the loader)
    std::vector<DepositRule> deposits; // ore at the foot of the mountains (Devlog 080), empty = none
    // Starting stock per party on this map (M20), empty = the one from population.json. It belongs to the party, not to an
    // island: the starting island is free to choose, and opponents may live on any.
    std::vector<GoodAmount> startStock;
};

void generateWorld(World& w, const MapGenConfig& cfg);

} // namespace neuland::sim
