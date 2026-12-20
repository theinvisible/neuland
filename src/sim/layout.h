#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/visited.h"
#include "sim/world.h"

#include <array>
#include <vector>

// Bauplatz und Strassenanbindung suchen — die eine Frage, die Szenario (sim/scenario.h) und KI (sim/ai.h)
// gleichermassen stellen: "wohin mit diesem Gebaeude, und wie kommt eine Strasse hin?".
//
// Beides laeuft auf einer *Kopie* der Welt (Sandkasten): der Aufrufer setzt das gefundene Gebaeude dort
// tatsaechlich, damit sich Folgebauten nicht ueberlappen und die Kosten stimmen. Ausgegeben werden nur
// Commands — der Sandkasten wird verworfen (THREADING.md §6).
namespace neuland::sim {

// Wiederverwendbarer Arbeitsspeicher. Gehoert dem Aufrufer, nie zwischen Threads geteilt (THREADING.md R7).
struct LayoutScratch {
    bool hitRiver = false; // Devlog 029: die letzte Wegsuche hat ein Fluss-Tile verworfen (nur dann lohnt ein Brueckendurchgang)
    bool hitField = false; // Devlog 085: a search since the caller last cleared this was stopped by a field of the party itself
    std::vector<i32> parent; // nur gueltig, wo visited.seen() — Muster wie RoadScratch
    // Ground that stays free for something bigger (Devlog 085, the AI: a site for a mine beside each deposit). No road leads
    // over it, no building stands on it or right beside it. Empty = nothing; a mine itself ignores it.
    std::vector<IRect> keepFree;
    // Parallel to keepFree as far as it goes (Devlog 097): the def the ground is kept for. That def may build there, and so may
    // the fields that belong to it. kKeepForNobody, or no entry: nobody (a mine finds its own site, see findBuildSpot).
    static constexpr u16 kKeepForNobody = 0xFFFF;
    std::vector<u16> keepFor;
    bool keptFree(IVec2 origin, IVec2 fp, i32 gap, u16 def = kKeepForNobody, i32 fieldFor = -1) const {
        for (usize i = 0; i < keepFree.size(); ++i) {
            const IRect& r = keepFree[i];
            if (i < keepFor.size() && keepFor[i] != kKeepForNobody && (keepFor[i] == def || (fieldFor >= 0 && keepFor[i] == static_cast<u16>(fieldFor)))) continue;
            if (origin.x < r.right() + gap && origin.x + fp.x > r.x - gap && origin.y < r.bottom() + gap && origin.y + fp.y > r.y - gap) return true;
        }
        return false;
    }
    Visited visited;
    Visited open; // findBuildSpot: tiles a road can reach from the network (Devlog 085)
    // The same, kept for the searches that follow (Devlog 097). A caller that asks for many windows in a row without changing
    // the world in between (the AI, for one building) sets keepOpen and calls forgetOpen() before the first: the flood is then
    // worked out once per kind of search (forest, bridge, across fields) instead of once per window and pass. A search that
    // found no spot used to flood the island up to forty times. One bit per tile.
    bool keepOpen = false;
    std::array<std::vector<u64>, 8> openBits;
    std::array<bool, 8> openKnown{};
    std::array<bool, 8> openHitRiver{}, openHitField{}; // what the flood ran into: the search decides on its next pass by that
    void forgetOpen() { openKnown.fill(false); }
    std::vector<u32> queue;
    RoadScratch roads; // fuer die Strassen-Erreichbarkeit, die canPlace sonst je Tile neu berechnen wuerde
};

// Kuerzester Weg (BFS) von den Rand-Tiles des Footprints zu einer bestehenden *eigenen* Strasse oder zu
// einem Tile neben einem eigenen Hub. Begehbar: freies Land, auf dem eine Strasse stehen darf, oder bereits
// eine eigene Strasse. `newRoads` sind die Tiles, auf denen noch Strassen fehlen — in Reihenfolge vom
// Gebaeude weg. Deterministisch: FIFO, feste Nachbarreihenfolge. Wald wird gemieden: erst ein Durchgang ohne
// Wald-Tiles, dann (nur wenn noetig) einer, der durch den Wald fuehrt — die Strasse rodet ihn dann (Devlog 027).
// Bruecken (Devlog 029) ebenso: Fluss-Tiles sind erst begehbar, wenn es ohne Bruecke keinen Weg gibt — Reihenfolge
// (Wald nein/Bruecke nein) -> (ja/nein) -> (nein/ja) -> (ja/ja); die Brueckendurchgaenge laufen nur, wenn ein Fluss-Tile
// im Weg stand (LayoutScratch::hitRiver). Ohne Fluss auf der Karte ist die Suche mit der von M21 identisch.
// `throughFields` (Devlog 085): the way may also cross fields of the party itself. They are part of `newRoads` then, and the
// caller has to tear each of them down before it lays the road (ownFieldAt). Meant as the last resort for a road network that
// its own fields have walled in: LayoutScratch::hitField tells whether that can help at all.
// `viaOwner` (M21): bestehende Strassen dieser Partei sind begehbar (nicht bebaubar) — die KI plant so ihren Anschluss
// vom Dorf-Footprint ueber die Dorfstrassen bis an ihr eigenes Netz.
bool findRoadRoute(const World& w, BuildingDefs defs, u16 roadDef, IVec2 origin, IVec2 fp, u8 island, u8 player,
                   LayoutScratch& s, std::vector<IVec2>& newRoads, u8 viaOwner = 0, bool throughFields = false);

// The same to the door of one hub (Devlog 097): from the footprint over free land and own roads to a tile beside `hub`. The
// nearest road may hang on a branch the carts of the hub in whose radius the building stands cannot reach, because another hub
// lies in between; this way is one they can drive. Expects s.roads for `w`.
bool findRoadRouteToHub(const World& w, BuildingDefs defs, u16 roadDef, IVec2 origin, IVec2 fp, IRect hub, u8 island, u8 player,
                        LayoutScratch& s, std::vector<IVec2>& newRoads);

// Naechster gueltiger Platz fuer `def` im Fenster `window` (Zeilenreihenfolge, ab `startOffset` umlaufend):
// canPlace muss zusagen, die Insel muss stimmen, ein Tile Abstand zu anderen Gebaeuden (Strassen und Felder
// zaehlen nicht, Felder brauchen selbst keinen), und mit `roads` muss ein Strassenweg existieren.
//
// Der Scan laeuft umlaufend (modulo) weiter, bis alle Zellen geprueft sind. `maxTries` begrenzt die Zahl
// geprueften Tiles (0 = kein Limit) und schneidet damit auch das Umlaufen ab: wer `cells - startOffset`
// uebergibt, bekommt genau den Rest des Fensters ohne Wiederholung. Das ist eine **Arbeitseinheit**, keine
// Zeitmessung — eine Uhr im Abbruch waere nicht deterministisch (THREADING.md R5, §7).
//
// Rodung (Devlog 027): seit Wald bebaubar ist, laeuft die Suche in zwei Durchgaengen — erst ohne Wald unter dem
// Footprint und im Strassenweg, dann (nur wenn der erste Durchgang an Wald scheiterte, mit frischem maxTries-Budget)
// mit Wald. Solange es Gras gibt, steht die Siedlung also genau dort, wo sie vor der Rodung stand.
// `keepForest` (KI-Wirtschaftsstufe, ai.json): im Wald-Durchgang keinen Platz nehmen, dessen Footprint Wald im Radius
// eines eigenen Holzfaellers rodet (buildings.h: footprintOnOwnForest) — der Scan laeuft dann einfach weiter, statt
// dem Aufrufer einen unbrauchbaren Kandidaten zu liefern. Zaehler: SimStats::forestSpared.
bool findBuildSpot(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, IRect window, u32 startOffset,
                   u32 maxTries, bool roads, u16 roadDef, LayoutScratch& s, IVec2& outOrigin,
                   std::vector<IVec2>& outRoads, bool keepForest = false, bool throughFields = false);

// Could a road of `player` reach a building at one of these sites, without leaving its own building area? One flood from the
// road network for all of them, through forest, rivers and own fields as findBuildSpot would in its last pass (Devlog 086: a
// mine site behind a mountain is close enough to the hub, but the only way there leads outside the area). Computes s.roads.
bool anySiteReachable(const World& w, BuildingDefs defs, const std::vector<IVec2>& origins, IVec2 fp, u8 island, u8 player, LayoutScratch& s);
// Drops those a road could not reach and keeps the order of the others (Devlog 097: river sites come best first). One flood
// for all of them; a search for each site that has no way would flood the island once per site.
void keepReachableSites(const World& w, BuildingDefs defs, std::vector<IVec2>& origins, IVec2 fp, u8 island, u8 player, LayoutScratch& s);

// Is there a field (or pasture) of `player` on this tile?
bool ownFieldAt(const World& w, BuildingDefs defs, IVec2 p, u8 player);

// Def-Index der (ersten) Strasse in den Defs, -1 wenn keine.
i32 roadDefIndex(BuildingDefs defs);
// The road def that lays a given surface (Devlog 071), -1 if there is none. The variant without a level means the dirt road.
i32 roadDefIndex(BuildingDefs defs, u8 level);

} // namespace neuland::sim
