#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <vector>

// Strassennetz: Erreichbarkeit von Hubs (Kontor/Markthaus) ueber Strassen-Tiles (4er-Nachbarschaft) und
// Pfadsuche fuer Karren. Alles abgeleitet aus World + Defs, kein Zustand; wird pro Tick neu berechnet.
namespace anno::sim {

struct RoadScratch {
    std::vector<u32> queue;
    std::vector<i32> parent;
    std::vector<u8> reach; // Index = Tile, Wert = Island::id des Hubs, von dem die Strasse erreichbar ist (0 = nein)
};

// Multi-Source-BFS von allen Strassen-Tiles, die an einen lebenden Hub-Footprint angrenzen. Fuellt s.reach.
void roadReach(const World& w, BuildingDefs defs, RoadScratch& s);

// Hat der Footprint einen 4er-Nachbarn, der eine von einem Hub derselben Insel erreichbare Strasse ist?
bool hasRoadAccess(const World& w, const std::vector<u8>& reach, u8 island, IVec2 origin, IVec2 fp);

// Kuerzester Strassenweg (BFS) von einer Strasse neben dem Footprint zu einer Strasse neben einem Hub der
// Insel. `path` = Strassen-Tiles vom Gebaeude zum Hub; `hubOut` = Handle des erreichten Hubs.
bool roadPathToHub(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, RoadScratch& s,
                   std::vector<IVec2>& path, u16* hubOut = nullptr);

} // namespace anno::sim
