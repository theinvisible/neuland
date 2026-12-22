#pragma once
#include <vector>
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <span>

// Ore in the mountains (Devlog 080). A deposit is one mountain tile at the foot of the range with a limited amount of a good;
// a mine beside it digs it out, and what is dug out never comes back. The map file says how many there are and how rich
// ("deposits" in islands*.json), this is where they are put.
namespace neuland::sim {

struct DepositRule {
    i32 good = -1;
    i32 amount = 100;    // per deposit
    i32 count = 1;       // per island
    i32 countLarge = 2;  // ... with at least `largeFrom` tiles of land
    u32 largeFrom = 0;
};

// How far the two deposits of an island are apart if there is room for it (tiles, Chebyshev).
constexpr i32 kDepositDistance = 10;

// Puts the deposits of every island that has none yet: at the rim of a mountain range, with room for a 2x2 mine on level
// ground beside it that belongs to the main land of the island. Uses the terrain and what is built on it, no random numbers of
// the world: terrainHash stays, and an untouched world from an old savegame gets the same deposits as a new one. Building sites
// in use are avoided as long as there is another place, and so is the area of a native village (only `defs` tell which building
// is one; a new map has none yet, there the village keeps its distance: hubSpot).
void placeDeposits(World& w, std::span<const DepositRule> rules, BuildingDefs defs = {});

// Is there a free, level 2x2 site on the same island that shares an edge with this tile?
bool depositHasSite(const World& w, IVec2 tile);

// --- Mines (Devlog 082) ---------------------------------------------------------------------------------------------------
// A mine (BuildingDef::depositGood) works one deposit that shares an edge with its footprint. A deposit belongs to the mine that
// was there first (builtTick, then handle); another one beside it gets nothing.

// Why a mine with this footprint cannot work here: NoDeposit, DepositTaken, DepositEmpty; None = it can. `index` gets the deposit.
PlaceError mineSite(const World& w, BuildingDefs defs, const BuildingDef& d, IVec2 origin, IVec2 fp, i32* index = nullptr);
// Where the mine `d` could stand beside this deposit right now: on free ground, a tile away from every building and, with a
// `player`, in reach of one of its hubs. {-1, -1} = nowhere. Looks neither at the road nor at the cost (AI, Devlog 085).
IVec2 freeMineSite(const World& w, BuildingDefs defs, const BuildingDef& d, const Deposit& o, u8 player);
// Every such site, in the same order (Devlog 086: the first one may be out of reach of a road).
void freeMineSites(const World& w, BuildingDefs defs, const BuildingDef& d, const Deposit& o, u8 player, std::vector<IVec2>& out);
// Does the island have a deposit with such a site?
bool depositInReach(const World& w, BuildingDefs defs, const BuildingDef& d, u8 island, u8 player);
// The deposit the standing mine `h` works, preferably one that is not empty. -1 = none.
i32 depositOf(const World& w, BuildingDefs defs, BuildingHandle h);
// Rotation a building turns to by itself, whatever the player chose: a mine opens its adit away from the mountain, a paper mill
// (`river`, Devlog 092) faces the river with its water wheel. `rot` for everything else, or without a deposit or river beside it.
u8 siteRot(const World& w, const BuildingDef& d, IVec2 origin, u8 rot);

// --- River sites (Devlog 097) ---------------------------------------------------------------------------------------------
// Where a workshop that needs a river (BuildingDef::river, the paper mill) could stand on this island: on free ground with the
// river beside it, a tile away from every building and, with a `player`, in reach of one of its hubs. Best first: the sites with
// the most river tiles nobody has claimed yet, in map order among equals, and none with less than half of what the workshop
// needs (as for a woodcutter and his trees). Looks neither at the road nor at the cost (the AI keeps the best one free).
void freeRiverSites(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, std::vector<IVec2>& out);

// Free sites for a shipyard of the party on this island (Devlog 108), at most `limit`, nearest to `near` first. The tile the ship is launched on
// (waterNextTo) must lie on the open sea: a ship on a lake goes nowhere. As above, whether a road gets there is up to the caller.
void freeSeaSites(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, IVec2 near, usize limit, std::vector<IVec2>& out);

// Index into World::deposits, -1 = none there.
i32 depositAt(const World& w, i32 x, i32 y);

} // namespace neuland::sim
