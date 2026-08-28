#pragma once
#include "core/math.h"
#include "core/types.h"

#include <string>
#include <vector>

// Simulation. Darf nichts aus platform/, gfx/, ui/ oder SDL includen — laeuft headless in Tests.
namespace anno::sim {

constexpr f64 kTickSeconds = 0.1; // 10 Hz fixed tick

enum class Terrain : u8 { DeepWater, Water, Beach, Grass, Forest, Mountain };

constexpr bool isLand(Terrain t) { return t >= Terrain::Beach; }
constexpr bool isWater(Terrain t) { return t <= Terrain::Water; }

struct Tile {
    Terrain terrain = Terrain::DeepWater;
    u8 island = 0;    // 0 = kein Land / niemandes Insel, sonst Island::id
    u16 building = 0; // 0 = frei (Building-Handles ab M3)
};

struct Island {
    u8 id = 0; // 1-basiert, 0 ist "keine Insel"
    std::string name;
    IRect bbox{};
    u32 fertilityMask = 0; // Bit = Index in den Goods-Defs
    u16 kontor = 0;        // 0 = unbesiedelt (ab M3)
    u32 landTiles = 0;
};

struct World {
    IVec2 size{};
    std::vector<Tile> tiles;
    std::vector<Island> islands; // Index = id - 1
    u64 tick = 0;

    bool inBounds(i32 x, i32 y) const { return x >= 0 && y >= 0 && x < size.x && y < size.y; }
    Tile& at(i32 x, i32 y) { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Tile& at(i32 x, i32 y) const { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Island* islandAt(i32 x, i32 y) const {
        if (!inBounds(x, y)) return nullptr;
        const u8 id = at(x, y).island;
        return id ? &islands[id - 1] : nullptr;
    }
};

// Ein Simulationsschritt.
void step(World& w);

// Hash ueber Terrain + Insel-IDs — fuer Determinismus-Tests.
u64 terrainHash(const World& w);

} // namespace anno::sim
