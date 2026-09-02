#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/world.h"

#include <string>
#include <utility>
#include <vector>

namespace anno::sim {

// Plain-Data-Konfiguration; wird von data/Defs aus assets/defs/islands.json befuellt.
struct IslandGenDef {
    std::string name;
    Vec2 center;            // relativ zur Karte, 0..1
    f32 radius = 20.f;      // in Tiles
    u32 fertilityMask = 0;
    std::vector<std::pair<i32, i32>> startStock; // (Good-Index, Menge) — Startlager, nur sinnvoll mit Kontor
};

struct MapGenConfig {
    std::string name = "unbekannt"; // Anzeigename der Karte (islands.json "name", sonst Dateistamm); nur Meta, nie Sim-Zustand (M18)
    u64 seed = 1;
    IVec2 size{160, 160};
    std::vector<IslandGenDef> islands;
    f32 forestThreshold = 0.58f;   // hoeher = weniger Wald
    f32 mountainThreshold = 0.60f; // hoeher = weniger Berge
};

void generateWorld(World& w, const MapGenConfig& cfg);

} // namespace anno::sim
