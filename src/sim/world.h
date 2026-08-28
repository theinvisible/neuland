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

// Gesetztes Gebaeude. Regeln (Footprint, Terrain ...) stehen in sim::BuildingDef (sim/buildings.h),
// referenziert ueber `def`. Tile::building zeigt per Handle (Index in World::buildings) hierher.
struct Building {
    u16 def = 0;    // Index in den BuildingDefs
    u8 island = 0;  // Island::id (bei Wasser-Gebaeuden die des angrenzenden Landes)
    u8 rot = 0;     // Rotation, in M3 ungenutzt
    IVec2 origin{}; // oben-links des Footprints
    bool alive = false;
    u16 next = 0;   // Free-List-Verkettung (nur wenn !alive)
};

struct World {
    IVec2 size{};
    std::vector<Tile> tiles;
    std::vector<Island> islands;      // Index = id - 1
    std::vector<Building> buildings{1}; // Slot 0 reserviert (Handle 0 = kein Gebaeude)
    u16 freeHead = 0;                 // Kopf der Free-List, 0 = leer
    u64 tick = 0;

    bool inBounds(i32 x, i32 y) const { return x >= 0 && y >= 0 && x < size.x && y < size.y; }
    Tile& at(i32 x, i32 y) { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Tile& at(i32 x, i32 y) const { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Island* islandAt(i32 x, i32 y) const {
        if (!inBounds(x, y)) return nullptr;
        const u8 id = at(x, y).island;
        return id ? &islands[id - 1] : nullptr;
    }
    // Lebendes Gebaeude zu einem Handle, sonst nullptr.
    const Building* building(u16 handle) const {
        if (handle == 0 || handle >= buildings.size() || !buildings[handle].alive) return nullptr;
        return &buildings[handle];
    }
    // Gebaeude auf einem Tile, sonst nullptr.
    const Building* buildingAt(i32 x, i32 y) const { return inBounds(x, y) ? building(at(x, y).building) : nullptr; }
};

// Ein Simulationsschritt ohne Commands (Wrapper; die Vollversion steht in sim/commands.h).
void step(World& w);

// Hash ueber Terrain + Insel-IDs — fuer Determinismus-Tests.
u64 terrainHash(const World& w);

// Hash ueber den kompletten Sim-Zustand (Terrain, Gebaeude, Kontore, Tick) — Command-Replay-Tests.
u64 worldHash(const World& w);

} // namespace anno::sim
