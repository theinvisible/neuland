#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/world.h"

#include <string>
#include <utility>
#include <vector>

namespace neuland::sim {

// Plain-Data-Konfiguration; wird von data/Defs aus assets/defs/islands.json befuellt.
struct IslandGenDef {
    std::string name;
    Vec2 center;            // relativ zur Karte, 0..1
    f32 radius = 20.f;      // in Tiles
    u32 fertilityMask = 0;
    std::string village;   // M21: Dorf-Profil (trade.json id) auf dieser Insel, leer = keins
    i32 villageDef = -1;   // aufgeloester Def-Index (data::Defs), -1 = keins
    i32 rivers = 0;        // Fluesse (Devlog 029): Anzahl je Insel. Struct-Default 0 (handgebaute Configs bleiben flusslos);
                           // data::Defs setzt ohne "rivers"-Feld radius >= twoRiversRadius ? 2 : 1
};

struct MapGenConfig {
    std::string name = "unbekannt"; // Anzeigename der Karte (islands.json "name", sonst Dateistamm); nur Meta, nie Sim-Zustand (M18)
    u64 seed = 1;
    IVec2 size{160, 160};
    std::vector<IslandGenDef> islands;
    f32 forestThreshold = 0.58f;   // hoeher = weniger Wald
    f32 mountainThreshold = 0.60f; // hoeher = weniger Berge
    f32 twoRiversRadius = 25.f;    // Fluesse (Devlog 029): ab diesem Inselradius zwei Fluesse statt einem (Loader-Default)
    // Startpaket je Partei auf dieser Karte (M20), leer = das aus population.json. Frueher hing der Startvorrat an
    // der Insel und gehoerte Partei 1 — mit freier Startinsel und Gegnern auf jeder Insel muss er der Partei folgen.
    std::vector<GoodAmount> startStock;
};

void generateWorld(World& w, const MapGenConfig& cfg);

} // namespace neuland::sim
