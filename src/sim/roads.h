#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/visited.h"
#include "sim/world.h"

#include <vector>

// Strassennetz: Erreichbarkeit von Hubs (Kontor/Markthaus) ueber Strassen-Tiles (4er-Nachbarschaft) und
// Pfadsuche fuer Karren. Alles abgeleitet aus World + Defs, kein Zustand; wird pro Tick neu berechnet.
namespace anno::sim {

struct RoadScratch {
    std::vector<u32> queue;
    std::vector<i32> parent;   // nur gueltig, wo visited.seen() — siehe sim/visited.h
    Visited visited;           // spart das Loeschen von parent je Pfadsuche
    std::vector<u8> reach;     // Index = Tile, Wert = Island::id, von deren Kontor die Strasse erreichbar ist (0 = nein)
    std::vector<u8> hubActive; // Index = Building-Handle, 1 = Hub zaehlt (Kontor immer; Markthaus nur mit Strasse zum Kontor)
};

// BFS ueber Strassen-Tiles ab den Kontoren: Strassen neben einem Kontor sind erreichbar; trifft die Suche eine
// Strasse neben einem Markthaus derselben Insel, wird das Markthaus *aktiv* und seine Nachbarstrassen werden
// weitere Quellen (Kette Kontor -> Markthaus -> Markthaus). Ein Markthaus ohne Strassenverbindung zum Kontor
// ist inaktiv: kein Bauradius, keine Anbindung, keine Lagerkapazitaet. Fuellt s.reach und s.hubActive.
void roadReach(const World& w, BuildingDefs defs, RoadScratch& s);

// Hat der Footprint einen 4er-Nachbarn, der eine vom Kontor derselben Insel erreichbare Strasse ist?
bool hasRoadAccess(const World& w, const std::vector<u8>& reach, u8 island, IVec2 origin, IVec2 fp);

// Kuerzester Strassenweg (BFS) von einer Strasse neben dem Footprint zu einer Strasse neben einem Hub der
// Insel. `path` = Strassen-Tiles vom Gebaeude zum Hub; `hubOut` = Handle des erreichten Hubs.
bool roadPathToHub(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, RoadScratch& s,
                   std::vector<IVec2>& path, u16* hubOut = nullptr);

// Kuerzester Strassenweg (BFS) von einer Strasse neben `from` zu einer Strasse neben `to` (Karren-Fahrten), nur
// ueber erreichbare Strassen (s.reach == island, aus roadReach) — **nicht** ueber Hub-Footprints: trennt ein
// Kontor/Markthaus zwei Aeste, gibt es keine direkte Verbindung. `path` = Strassen-Tiles von from nach to.
bool roadPath(const World& w, BuildingDefs defs, IVec2 fromOrigin, IVec2 fromFp, IVec2 toOrigin, IVec2 toFp, u8 island,
              RoadScratch& s, std::vector<IVec2>& path);

} // namespace anno::sim
