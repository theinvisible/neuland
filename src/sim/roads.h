#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/visited.h"
#include "sim/world.h"

#include <vector>

// Strassennetz: Erreichbarkeit von Hubs (Kontor/Markthaus) ueber Strassen-Tiles (4er-Nachbarschaft) und
// Pfadsuche fuer Karren. Alles abgeleitet aus World + Defs, kein Zustand; wird pro Tick neu berechnet.
//
// Besitz (M12): Strassennetze verschiedener Parteien sind getrennt — eine fremde Strasse verbindet nichts.
// Weil jedes Strassen-Tile genau einen Besitzer hat (Tile::roadOwner, M19), sind die BFS-Baeume der Parteien
// disjunkt: ein einziger Durchlauf ab allen Kontoren genuegt, es braucht keinen Lauf je Spieler.
namespace neuland::sim {

struct RoadScratch {
    std::vector<u32> queue;
    std::vector<i32> parent;   // nur gueltig, wo visited.seen() — siehe sim/visited.h
    Visited visited;           // spart das Loeschen von parent je Pfadsuche
    std::vector<u8> reach;     // Index = Tile, Wert = Island::id, von deren Kontor die Strasse erreichbar ist (0 = nein).
                               // Die Partei steht nicht hier — sie ist Tile::roadOwner (M19).
    std::vector<u8> hubActive; // Index = Building-Handle, 1 = Hub zaehlt (Kontor immer; Markthaus nur mit eigener Strasse zum eigenen Kontor)
};

// Die eine Wahrheit ueber Strassen (M19): Besitzer der Strasse auf (x, y), 0 = keine Strasse oder ausserhalb.
// Strassen sind ein Byte im Tile (Tile::roadOwner), keine Gebaeude — deshalb braucht keine Abfrage BuildingDefs.
u8 roadOwnerAt(const World& w, i32 x, i32 y);
// Strasse irgendeiner Partei (Render-Arme verbinden auch zu fremden Strassen, Pfad-Rueckweg im Layout).
bool isRoadAt(const World& w, i32 x, i32 y);
// Strasse von `player` — Strassennetze verschiedener Parteien sind getrennt (M12).
bool isRoadOfAt(const World& w, i32 x, i32 y, u8 player);
// Bruecke (Devlog 029): Strasse irgendeiner Partei auf einem Fluss-Tile (Renderer, Textmodell, Report).
bool isBridgeAt(const World& w, i32 x, i32 y);
// Strasse setzen/entfernen. placeRoad prueft nur die Invarianten (innerhalb, Tile frei von Gebaeude und Strasse,
// gueltige Partei) — Terrain, Kosten, Territorium prueft vorher canPlace mit der road-Def. Wald unter der Strasse wird
// Gras (Rodung). false = nichts geaendert.
bool placeRoad(World& w, IVec2 t, u8 owner);
bool removeRoad(World& w, IVec2 t);

// BFS ueber Strassen-Tiles ab den Kontoren: Strassen neben einem Kontor sind erreichbar, sofern sie
// **demselben Besitzer** gehoeren; trifft die Suche eine Strasse neben einem Markthaus derselben Insel *und
// derselben Partei*, wird das Markthaus *aktiv* und seine Nachbarstrassen werden weitere Quellen (Kette
// Kontor -> Markthaus -> Markthaus). Ein Markthaus ohne eigene Strassenverbindung zum eigenen Kontor ist
// inaktiv: kein Bauradius, keine Anbindung, keine Lagerkapazitaet. Fuellt s.reach und s.hubActive.
// Eingeborenendoerfer (M21, BuildingDef::village) sind wie Kontore Quellen ihres eigenen Netzes (die Dorfstrassen).
void roadReach(const World& w, BuildingDefs defs, RoadScratch& s);

// Hat der Footprint einen 4er-Nachbarn, der eine vom eigenen Kontor erreichbare **eigene** Strasse ist?
bool hasRoadAccess(const World& w, const std::vector<u8>& reach, u8 island, u8 player, IVec2 origin, IVec2 fp);

// Liegt auf `p` eine **eigene, vom eigenen Kontor erreichbare** Strasse? Dieselbe Bedingung, die
// hasRoadAccess je Nachbartile prueft — als Einzelabfrage fuer die Wegsuche (sim/layout.cpp): dort ist
// "Anschluss" das Ziel, und eine abgehaengte eigene Strasse ist keiner.
bool isConnectedRoadAt(const World& w, const std::vector<u8>& reach, u8 island, u8 player, IVec2 p);

// Kuerzester Strassenweg (BFS) von einer eigenen Strasse neben dem Footprint zu einer Strasse neben einem
// eigenen Hub der Insel. `path` = Strassen-Tiles vom Gebaeude zum Hub; `hubOut` = Handle des erreichten Hubs.
bool roadPathToHub(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u8 player, RoadScratch& s,
                   std::vector<IVec2>& path, BuildingHandle* hubOut = nullptr);

// Kuerzester Strassenweg (BFS) von einer Strasse neben `from` zu einer Strasse neben `to` (Karren-Fahrten), nur
// ueber erreichbare **eigene** Strassen (s.reach == island, aus roadReach) — **nicht** ueber Hub-Footprints:
// trennt ein Kontor/Markthaus zwei Aeste, gibt es keine direkte Verbindung. `path` = Strassen-Tiles von from nach to.
// `viaOwner` (M21, Handel): zusaetzlich begehbar sind die erreichbaren Strassen dieser Partei — Kaeufer-Karren laufen
// ueber die Dorfstrassen bis ans Dorf, Dorf-Karren ueber die Strassen des Verkaeufers bis an sein Kontor.
bool roadPath(const World& w, BuildingDefs defs, IVec2 fromOrigin, IVec2 fromFp, IVec2 toOrigin, IVec2 toFp, u8 island,
              u8 player, RoadScratch& s, std::vector<IVec2>& path, u8 viaOwner = 0);

} // namespace neuland::sim
