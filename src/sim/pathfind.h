#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/visited.h"
#include "sim/world.h"

#include <vector>

// Wasser-Pfadsuche fuer Schiffe (M6): A* 8-verbunden auf dem Tile-Grid, nur Wasser (isWater) passierbar, kein
// Eckenschneiden (Diagonale nur, wenn beide orthogonalen Nachbarn Wasser sind). Wasser neben Land (8er-Nachbarschaft)
// oder am Kartenrand kostet NavDef::coastPenalty-fach — das Schiff haelt sich in offenem Wasser, kann aber enge
// Buchten und den Anleger anfahren. Alles Integer, deterministische Tie-Breaks (Heap-Schluessel = Kosten, Tile-Index).
namespace anno::sim {

struct NavDef {
    i32 coastPenalty = 3; // Kostenfaktor fuer Wasser-Tiles mit Land-Nachbar (>= 1)
    i32 foundRadius = 4;  // Kontor gruenden: max. Chebyshev-Abstand Schiffs-Tile -> Kontor-Footprint (sim/ship.h)
};

struct NavScratch {
    std::vector<i32> g;      // beste bekannte Kosten je Tile, nur gueltig wo seen.seen() — siehe sim/visited.h
    std::vector<i32> parent; // Vorgaenger-Tile (-1 = Start)
    Visited seen;            // g/parent gueltig?  } beide gestempelt: spart 3 Loeschlaeufe ueber die Karte
    Visited closed;          // schon abgearbeitet? }  je A*-Aufruf (bei 1024x1024 rund 9 MB)
    std::vector<u64> open;   // Binary-Heap: (f << 32) | Tile-Index
};

// 8 Richtungen in Tile-Koordinaten; Index = Ship::heading = Sprite-Index (units/ship_<i>).
// 0 = +x, dann im Uhrzeigersinn (Iso-Bild: +x zeigt nach rechts unten, +y nach links unten).
constexpr IVec2 kDir8[8] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
// Richtungsindex zu einem Vorzeichen-Vektor (dx, dy in {-1,0,1}); 0 fuer (0,0).
u8 dirIndex(i32 dx, i32 dy);

// Ist (x, y) Wasser und in der Karte?
bool isNavigable(const World& w, i32 x, i32 y);
// Hat das Wasser-Tile einen Land-8-Nachbarn oder liegt es am Kartenrand? (Kosten-Penalty)
bool nearLand(const World& w, i32 x, i32 y);
// Naechstes Wasser-Tile zu `t` (Ring-Suche nach Chebyshev-Abstand, im Ring euklidisch naechstes, dann Zeilenordnung); (-1,-1) wenn keins.
IVec2 nearestWater(const World& w, IVec2 t);

// Kuerzester Wasserweg von `from` nach `to`. Liegt `to` auf Land, wird das naechste Wasser-Tile angefahren.
// `out` = Wegpunkte (Tile-Koordinaten) nur an Richtungswechseln, ohne `from`, mit dem Ziel als letztem Eintrag;
// leer, wenn Start = Ziel. false, wenn kein Weg existiert (Binnensee) oder `from` kein Wasser ist.
bool findWaterPath(const World& w, const NavDef& nav, IVec2 from, IVec2 to, NavScratch& s, std::vector<IVec2>& out);

} // namespace anno::sim
