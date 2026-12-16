#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/visited.h"
#include "sim/world.h"

#include <array>
#include <vector>

// Road network: which hubs (trading post/market house) are reachable over road tiles (4-neighbourhood), and the path
// search for carts. Everything is derived from World + defs, there is no state; it is recomputed every tick.
//
// Ownership (M12): the networks of different parties are separate — a foreign road connects nothing. Every road tile has
// exactly one owner (Tile::roadOwner, M19), so the BFS trees of the parties are disjoint: one pass from all trading posts
// is enough, there is no pass per player.
//
// Surfaces (Devlog 071): a road is dirt or stone (Tile::roadType). Both connect alike; the surface only decides how fast
// carts and residents are (roadSpeeds, cartStep) and therefore which way they take.
namespace neuland::sim {

struct RoadScratch {
    std::vector<u32> queue;    // roadReach
    // Path search: one FIFO per surface, see fastestPath in roads.cpp.
    struct Node {
        u32 tile;
        u32 cost;
    };
    std::array<std::vector<Node>, kRoadTypes> fronts;
    std::vector<i32> parent;   // only valid where visited.seen() — see sim/visited.h
    Visited visited;           // saves clearing `parent` for every path search
    std::vector<u8> reach;     // index = tile, value = Island::id of the trading post that reaches this road (0 = none).
                               // The party is not stored here — it is Tile::roadOwner (M19).
    std::vector<u8> hubActive; // index = building handle, 1 = the hub counts (trading post: always; market house: only with its own road to the own trading post)
};

// The one truth about roads (M19): owner of the road at (x, y), 0 = no road or off the map.
// Roads are a byte in the tile (Tile::roadOwner), not buildings — so no query needs BuildingDefs.
u8 roadOwnerAt(const World& w, i32 x, i32 y);
// Road of any party (the mesh connects to foreign roads too, way back in the layout).
bool isRoadAt(const World& w, i32 x, i32 y);
// Road of `player` — the networks of different parties are separate (M12).
bool isRoadOfAt(const World& w, i32 x, i32 y, u8 player);
// Bridge (Devlog 029): road of any party on a river tile (renderer, text model, report).
bool isBridgeAt(const World& w, i32 x, i32 y);
// Lay/remove a road. placeRoad only checks the invariants (on the map, no building, valid party; an existing road must be
// an own one with a lower surface — that is the upgrade from dirt to stone, Devlog 071). Terrain, cost and territory are
// checked before by canPlace with the road def. Forest under the road becomes grass. false = nothing changed.
bool placeRoad(World& w, IVec2 t, u8 owner, u8 type = kRoadDirt);
bool removeRoad(World& w, IVec2 t);

// Speed per surface in percent of cartSpeed (BuildingDef::roadSpeed). A surface without a def counts as 100.
using RoadSpeeds = std::array<i32, kRoadTypes>;
RoadSpeeds roadSpeeds(BuildingDefs defs);

// Hundredths of a tile the cart advances this tick: `cartSpeed` scaled by the surface of the road tile under it. On the
// first and last stretch (inside the buildings) the nearest road tile counts; a road that was demolished under way counts
// as dirt. The view interpolates with the same function (game/units.cpp), otherwise the cart would jitter.
u32 cartStep(const World& w, const RoadSpeeds& speeds, const Cart& c, i32 cartSpeed);

// BFS over road tiles from the trading posts: roads next to a trading post are reachable if they belong to the **same
// owner**; where the search meets a road next to a market house of the same island *and party*, the market house becomes
// *active* and its neighbouring roads become further sources (chain trading post -> market house -> market house). A
// market house without its own road to the own trading post is inactive: no build radius, no connection, no storage.
// Fills s.reach and s.hubActive.
// Native villages (M21, BuildingDef::village) are, like trading posts, sources of their own network (the village roads).
void roadReach(const World& w, BuildingDefs defs, RoadScratch& s);

// Does the footprint have a 4-neighbour that is an **own** road reachable from the own trading post?
bool hasRoadAccess(const World& w, const std::vector<u8>& reach, u8 island, u8 player, IVec2 origin, IVec2 fp);

// Is there an **own road reachable from the own trading post** on `p`? The condition hasRoadAccess checks per neighbour,
// as a single query for the route search (sim/layout.cpp): there "connection" is the goal, and a cut-off own road is none.
bool isConnectedRoadAt(const World& w, const std::vector<u8>& reach, u8 island, u8 player, IVec2 p);

// Fastest way over roads from an own road next to the footprint to a road next to an own hub of the island.
// `path` = road tiles from the building to the hub; `hubOut` = handle of the hub that was reached.
bool roadPathToHub(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u8 player, RoadScratch& s,
                   std::vector<IVec2>& path, BuildingHandle* hubOut = nullptr);

// Fastest way over roads from a road next to `from` to a road next to `to` (cart trips), only over reachable **own**
// roads (s.reach == island, from roadReach) — **not** across hub footprints: if a trading post/market house separates two
// branches, there is no direct connection. `path` = road tiles from `from` to `to`.
// Fastest, not shortest (Devlog 071): a detour over stone wins if it saves time. With a single surface it is the same
// breadth-first search, tile for tile, as before.
// `viaOwner` (M21, trade): the reachable roads of this party can be used as well — the buyer's carts walk over the village
// roads up to the village, village carts over the seller's roads up to the trading post.
bool roadPath(const World& w, BuildingDefs defs, IVec2 fromOrigin, IVec2 fromFp, IVec2 toOrigin, IVec2 toFp, u8 island,
              u8 player, RoadScratch& s, std::vector<IVec2>& path, u8 viaOwner = 0);

} // namespace neuland::sim
