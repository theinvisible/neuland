#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/mesh_builder.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <array>
#include <span>

// Terrain mesh of the 3D scene (devlog 052, coast since 058, roads since 071): the tile grid of the sim becomes a height
// field. The sim knows no heights — everything here is presentation only, derived from terrain type and neighbourhood, and
// therefore a function of the world alone (no state, no randomness except a hash of the tile coordinate).
// Free of SDL and tested in sim_tests.
//
// The shore line does not follow the tile edges. "Land or water" is read as a field: 1 or 0 in the middle of every tile,
// bilinear in between — the shore line is where this field is 0.5.
//   * On a straight coast it lies exactly on the tile edge; outer corners are cut off round, inner corners filled in, and a
//     staircase becomes a slope.
//   * The middle of a land tile is always dry, that of a water tile always wet. A river stays one tile wide.
// Height = profile(share of land) + relief: level at 0 from a share of kPlateau on (plus the mountains), below that
// the beach falls to the water line at 0.5, then the sea floor to the depth of the water tiles — which is interpolated
// between the middles of the tiles in the same way, so shallow and deep blend softly.
//
// Mesh: tiles whose 3x3 neighbourhood is not uniform (land / shallow / deep / river mixed) or holds a mountain get a grid of
// kFine x kFine cells; all others are level, a fan of four triangles around their middle. Every point of
// both meshes is a node of a world-wide grid with kFine nodes per tile and depends on this node alone — neighbouring tiles
// therefore join bit for bit.
// Above everything lies a single translucent water plane (kWaterY).
//
// Roads lie on top as their own thin mesh: cut out of a distance field with round turns and a narrow rim into the
// ground, and reaching up to the buildings they serve (RoadShape in terrain3d.cpp).
namespace neuland::terrain3d {

constexpr i32 kChunk = 32;            // tiles per chunk edge
constexpr i32 kFine = 4;              // cells per edge of a tile with the fine mesh (even: the middle is a node)
constexpr f32 kWaterY = -0.12f;       // height of the water plane — and of the shore line
constexpr f32 kPlateau = 0.8f;        // share of land from which on the land is level (0.5 = shore line)
constexpr f32 kShallowY = -0.42f;     // ground in shallow water
constexpr f32 kRiverY = -0.34f;       // river bed
constexpr f32 kDeepY = -0.90f;        // ground in deep water
constexpr f32 kSeaFloorY = -0.93f;    // large ground plane below everything (replaces the meshes of pure deep sea)
constexpr f32 kMaxY = 6.5f;           // upper bound for everything in a chunk (culling box)
constexpr f32 kRoadLift = 0.03f;      // a road lies this far above the ground
constexpr f32 kBridgeY = 0.05f;       // deck of a bridge
// The sea floor is the same light sand everywhere; only the water above makes it dark (mesh.frag absorbs light with
// depth). A dark colour of its own for the deep sea would draw a second edge through the transition.
constexpr u32 kSeaFloorColor = gfx::rgb3(204, 194, 148);

// Lawns in the yards of buildings on a warm island (Devlog 104): the mean colour of the parched grass around them.
constexpr u32 kDryLawn = gfx::rgb3(194, 174, 98);

// The surface of a tile as it is drawn — the one source for the mesh (buildChunk), the driving height (groundHeight) and the
// mouse ray (rayHit).
struct TileSurface {
    bool fine = false;
    f32 corner[4] = {0, 0, 0, 0}; // corners (0,0), (1,0), (1,1), (0,1) (local x, z)
    f32 center = 0.f;             // !fine: middle of the fan
    f32 grid[(kFine + 1) * (kFine + 1)] = {}; // fine: nodes, grid[j * (kFine + 1) + i] at local (i / kFine, j / kFine)
};
TileSurface tileSurface(const sim::World& w, i32 tx, i32 ty);
// Height at the local position (lx, lz) in [0, 1]^2 — on the triangles of the mesh, not on the smooth field behind it.
f32 heightAt(const TileSurface& s, f32 lx, f32 lz);
// Which diagonal splits a cell of the fine grid: true = (0,0)-(1,1). The one with the smaller difference in height, so that
// shore line and beach are as little jagged as possible. Mesh, heightAt and rayHit all ask here.
constexpr bool splitsMainDiagonal(f32 h00, f32 h10, f32 h11, f32 h01) {
    const f32 a = h00 > h11 ? h00 - h11 : h11 - h00, b = h10 > h01 ? h10 - h01 : h01 - h10;
    return a <= b;
}
// Terrain height at a continuous world tile position. Off the map: sea floor.
f32 groundHeight(const sim::World& w, Vec2 tile);
// Height at which carts and walkers move there: on the road (which never sinks below zero) or the deck of a bridge,
// otherwise just above the ground.
f32 walkHeight(const sim::World& w, Vec2 tile);

// Where a ray (origin `o`, direction `d`, not normalised, must point down) first hits the world: the terrain or — where the
// ground lies below it — the water surface. Returns the continuous world tile position; it can be off the map (open sea).
// false only if the ray does not fall. This is the ground hit of the mouse (devlog 055): against the flat plane y = 0 it
// would be visibly off at mountains and above water.
bool rayHit(const sim::World& w, gfx::Vec3 o, gfx::Vec3 d, Vec2& out);

// Chunk (cx, cy) covers the tiles [cx*kChunk, (cx+1)*kChunk) x [cy*kChunk, (cy+1)*kChunk).
// Checksum over everything its mesh depends on (terrain, roads and what is built, with a rim of two tiles, five for mountains: the shape of a tile depends on its
// neighbours, and whether those have the fine mesh on theirs) — if it changes, the mesh must be rebuilt (planting/clearing
// forest, building roads).
// Deposits count with a coarse step of what is left in them (Devlog 080): not every unit dug out rebuilds a chunk.
// `defs` tells which neighbouring buildings a road leads to (Devlog 071); empty = every building of the same owner.
u64 chunkHash(const sim::World& w, i32 cx, i32 cy, sim::BuildingDefs defs = {});
// Appends the mesh of the chunk to `out`: ground, trees, mountains, roads and bridges. It leaves out deep sea without a coast
// nearby (covered by the ground plane) — a chunk in the middle of the sea gives an empty mesh.
// `trees`: tree variants (meshes around the origin, foot at y = 0, from models.json) that are baked in per forest tile,
// rotated, scaled and slightly recoloured. Empty = a plain cone per tree.
// Textures (devlog 056): the ground carries the weights of the four terrain layers per corner (gfx::matSplat) — averaged from
// the same four tiles as its colour, so the textures blend along with the colour. Roads and bridges get the layers from
// `tex` (0 = none).
// What stands along the roads (devlog 072) and in the landscape (073, 074) is baked in like the trees: variants around the origin, foot at y = 0. Empty = nothing.
struct ChunkLook {
    std::array<u8, sim::kRoadTypes> road{}; // index = Tile::roadType
    u8 bridge = 0;                          // wooden deck; a stone bridge has the texture of its road
    std::span<const gfx::MeshBuilder> leafTrees{}, rareTrees{}; // broadleaf trees and rare ones; `trees` of buildChunk are the conifers (devlog 075)
    std::span<const gfx::MeshBuilder> tufts{}, stones{}, kerbs{}; // grass and field stones (dirt road, meadow), kerb stones along x (stone road)
    std::span<const gfx::MeshBuilder> flowers{}, bushes{}, mushrooms{}; // on meadows and in the forest (devlog 073)
    std::span<const gfx::MeshBuilder> ferns{}, logs{}, shells{}, driftwood{}, duneGrass{}, crags{}; // forest, beach, mountains (074)
    // In the shallow water along the coast (devlog 077); weed, seagrass: they sway in the current
    std::span<const gfx::MeshBuilder> corals{}, weed{}, seagrass{}, clams{}, urchins{}, reefRocks{};
    std::span<const gfx::MeshBuilder> ore{}; // at a deposit (devlog 080): fewer the more is dug out, none once it is empty
    // Warm islands (devlog 104): those with a fertility out of `warmGoods` (data::Defs::warmGoods). Their ground is parched, there is no
    // snow, and they take everything else from the set `warm` points at: its leafTrees are the trees inland, `palms` stand towards
    // the sea, `beachPalms` lean over the beach along +x. nullptr = all islands look alike.
    u32 warmGoods = 0;
    const ChunkLook* warm = nullptr;
    std::span<const gfx::MeshBuilder> palms{}, beachPalms{};
};
void buildChunk(const sim::World& w, i32 cx, i32 cy, gfx::MeshBuilder& out, std::span<const gfx::MeshBuilder> trees = {}, ChunkLook tex = {},
                sim::BuildingDefs defs = {});

} // namespace neuland::terrain3d
