#include "sim/layout.h"

#include "sim/stats.h"

#include <algorithm>

namespace neuland::sim {

namespace {

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

bool insideFootprint(IVec2 p, IVec2 origin, IVec2 fp) {
    return p.x >= origin.x && p.x < origin.x + fp.x && p.y >= origin.y && p.y < origin.y + fp.y;
}

// Liegt neben p ein lebender *eigener* und **aktiver** Hub der Insel? Aktiv heisst: am eigenen Kontor
// (roadReach -> hubActive). Ein Markthaus ohne Strasse zum Kontor ist selbst nicht angeschlossen und taugt
// deshalb auch nicht als Anschlusspunkt fuer den naechsten Bau — sonst wuerde die Wegsuche einen abgehaengten
// Siedlungsteil in sich selbst "anschliessen". Der Handle kommt aus dem Tile (Muster: adjacentHub in roads.cpp).
bool nextToActiveHub(const World& w, BuildingDefs defs, IVec2 p, u8 island, u8 player, std::span<const u8> hubActive) {
    for (const IVec2 n : kN4) {
        const IVec2 q = p + n;
        if (!w.inBounds(q.x, q.y)) continue;
        const BuildingHandle h = w.at(q.x, q.y).building;
        if (h == 0 || h >= w.buildings.size() || h >= hubActive.size() || !hubActive[h]) continue;
        const Building& b = w.buildings[h];
        if (b.alive && b.island == island && b.owner == player && b.def < defs.size() && defs[b.def].hub) return true;
    }
    return false;
}

// May a road of `player` lead over p? Existing own roads (and those of `viaOwner`) count. Expects s.roads for `w`.
bool roadWalkable(const World& w, BuildingDefs defs, u16 roadDef, IVec2 p, u8 island, u8 player, LayoutScratch& s, bool allowForest,
                  bool allowBridge, bool throughFields, u8 viaOwner) {
    if (!w.inBounds(p.x, p.y)) return false;
    if (isRoadOfAt(w, p.x, p.y, player) || (viaOwner != 0 && isRoadOfAt(w, p.x, p.y, viaOwner))) return true;
    if (s.keptFree(p, {1, 1}, 0)) return false;
    if (!allowForest && w.at(p.x, p.y).terrain == Terrain::Forest) return false;
    if (isRiver(w.at(p.x, p.y).terrain)) { // Bruecke (Devlog 029) erst im Brueckendurchgang
        s.hitRiver = true;
        if (!allowBridge) return false;
    }
    if (ownFieldAt(w, defs, p, player) && w.at(p.x, p.y).island == island) { // Devlog 085
        s.hitField = true;
        return throughFields;
    }
    u8 isl = 0;
    return canPlace(w, defs, roadDef, p, player, s.roads.hubActive, false, &isl) == PlaceError::None && isl == island;
}

// Ziel ist **Anschluss**, nicht "irgendein eigenes Strassen-Byte": eine eigene, aber vom Kontor abgehaengte
// Strasse zaehlt nicht (isConnectedRoadAt, dieselbe Bedingung wie hasRoadAccess). Sonst meldet findRoadRoute
// fuer ein Gebaeude, das an seinem eigenen toten Stummel klebt, einen **leeren** Weg — die KI baut nichts,
// das Gebaeude bleibt fuer immer NoRoad, und die fehlende Bruecke ueber den Fluss entsteht nie (rene22, Insel 5).
bool roadGoal(const World& w, BuildingDefs defs, IVec2 p, u8 island, u8 player, const LayoutScratch& s) {
    return isConnectedRoadAt(w, s.roads.reach, island, player, p) || nextToActiveHub(w, defs, p, island, player, s.roads.hubActive);
}

// Every tile a new road could reach from the network, into s.open (Devlog 085). A spot that touches none of them has no way
// to the network, which saves roadRouteImpl from flooding all the open land once for every such spot (37 ms in one tick).
void floodFromNetwork(const World& w, BuildingDefs defs, u16 roadDef, u8 island, u8 player, LayoutScratch& s, bool allowForest,
                      bool allowBridge, bool throughFields) {
    s.open.begin(w.tiles.size());
    s.queue.clear();
    if (island == 0 || island > w.islands.size()) return;
    const auto width = static_cast<u32>(w.size.x);
    auto push = [&](IVec2 p) {
        if (!w.inBounds(p.x, p.y)) return;
        const u32 i = static_cast<u32>(p.y) * width + static_cast<u32>(p.x);
        if (s.open.seen(i) || !roadWalkable(w, defs, roadDef, p, island, player, s, allowForest, allowBridge, throughFields, 0)) return;
        s.open.set(i);
        s.queue.push_back(i);
    };
    const IRect box = w.islands[island - 1].bbox;
    for (i32 y = box.y; y < box.bottom(); ++y)
        for (i32 x = box.x; x < box.right(); ++x)
            if (roadGoal(w, defs, {x, y}, island, player, s)) push({x, y});
    for (usize head = 0; head < s.queue.size(); ++head) {
        const IVec2 p{static_cast<i32>(s.queue[head] % width), static_cast<i32>(s.queue[head] / width)};
        for (const IVec2 d : kN4) push(p + d);
    }
}

// `kept` >= 0: read the flood that was kept for this kind of search (LayoutScratch::openBits) instead of the last one.
bool touchesOpen(const World& w, const LayoutScratch& s, IVec2 origin, IVec2 fp, int kept = -1) {
    auto open = [&](i32 x, i32 y) {
        if (!w.inBounds(x, y)) return false;
        const auto i = static_cast<usize>(y) * static_cast<usize>(w.size.x) + static_cast<usize>(x);
        return kept < 0 ? s.open.seen(i) : ((s.openBits[static_cast<usize>(kept)][i >> 6] >> (i & 63)) & 1u) != 0;
    };
    for (i32 dx = 0; dx < fp.x; ++dx)
        if (open(origin.x + dx, origin.y - 1) || open(origin.x + dx, origin.y + fp.y)) return true;
    for (i32 dy = 0; dy < fp.y; ++dy)
        if (open(origin.x - 1, origin.y + dy) || open(origin.x + fp.x, origin.y + dy)) return true;
    return false;
}

// Erwartet s.roads passend zu `w`. Die Welt aendert sich waehrend einer Suche nicht, deshalb wird die
// Strassen-Erreichbarkeit einmal am Einstieg berechnet statt einmal je geprueftem Tile: canPlace ohne
// Spanne faehrt intern einen kartenweiten roadReach, und `walkable` fragt es fuer jeden Nachbarn.
// `allowForest` false: Wald-Tiles sind nicht begehbar (erster Durchgang der Suche — Strassen roden nur, wenn es ohne
// Rodung keinen Weg gibt, siehe findBuildSpot/findRoadRoute).
bool roadRouteImpl(const World& w, BuildingDefs defs, u16 roadDef, IVec2 origin, IVec2 fp, u8 island, u8 player,
                   LayoutScratch& s, std::vector<IVec2>& newRoads, bool allowForest, bool allowBridge, bool throughFields, u8 viaOwner = 0,
                   const IRect* toHub = nullptr) {
    newRoads.clear();
    const usize n = w.tiles.size();
    if (n == 0) return false;
    s.parent.resize(n);
    s.visited.begin(n);
    s.queue.clear();

    const auto width = static_cast<u32>(w.size.x);
    auto idx = [&](IVec2 p) { return static_cast<u32>(p.y) * width + static_cast<u32>(p.x); };
    auto at = [&](u32 i) { return IVec2{static_cast<i32>(i % width), static_cast<i32>(i / width)}; };
    auto walkable = [&](IVec2 p) {
        return !insideFootprint(p, origin, fp) && roadWalkable(w, defs, roadDef, p, island, player, s, allowForest, allowBridge, throughFields, viaOwner);
    };
    // With `toHub` the way leads to the door of that one hub (Devlog 097), over own roads where there are some
    auto isGoal = [&](IVec2 p) {
        if (!toHub) return roadGoal(w, defs, p, island, player, s);
        const bool inX = p.x >= toHub->x && p.x < toHub->right(), inY = p.y >= toHub->y && p.y < toHub->bottom();
        return (inX && (p.y == toHub->y - 1 || p.y == toHub->bottom())) || (inY && (p.x == toHub->x - 1 || p.x == toHub->right()));
    };
    auto push = [&](IVec2 p, u32 from) {
        if (!walkable(p)) return;
        const u32 i = idx(p);
        if (s.visited.seen(i)) return;
        s.visited.set(i);
        s.parent[i] = static_cast<i32>(from);
        s.queue.push_back(i);
    };

    // Start: Tiles 4-adjazent zum Footprint (Wurzel zeigt auf sich selbst) — Reihenfolge fest, sonst wackelt der Pfad
    for (i32 dx = 0; dx < fp.x; ++dx)
        for (const i32 y : {origin.y - 1, origin.y + fp.y}) {
            const IVec2 p{origin.x + dx, y};
            if (w.inBounds(p.x, p.y)) push(p, idx(p));
        }
    for (i32 dy = 0; dy < fp.y; ++dy)
        for (const i32 x : {origin.x - 1, origin.x + fp.x}) {
            const IVec2 p{x, origin.y + dy};
            if (w.inBounds(p.x, p.y)) push(p, idx(p));
        }

    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 i = s.queue[head];
        const IVec2 p = at(i);
        if (isGoal(p)) {
            for (u32 cur = i;; cur = static_cast<u32>(s.parent[cur])) {
                const IVec2 t = at(cur);
                if (!isRoadAt(w, t.x, t.y)) newRoads.push_back(t);
                if (static_cast<u32>(s.parent[cur]) == cur) break;
            }
            std::reverse(newRoads.begin(), newRoads.end());
            return true;
        }
        for (const IVec2 d : kN4) push(p + d, i);
    }
    return false;
}

} // namespace

void keepReachableSites(const World& w, BuildingDefs defs, std::vector<IVec2>& origins, IVec2 fp, u8 island, u8 player, LayoutScratch& s) {
    if (origins.empty()) return;
    const i32 roadDef = roadDefIndex(defs);
    if (roadDef < 0) return; // no roads in these defs: nothing to reach
    roadReach(w, defs, s.roads);
    floodFromNetwork(w, defs, static_cast<u16>(roadDef), island, player, s, true, true, true);
    std::erase_if(origins, [&](IVec2 o) { return !touchesOpen(w, s, o, fp); });
}

bool anySiteReachable(const World& w, BuildingDefs defs, const std::vector<IVec2>& origins, IVec2 fp, u8 island, u8 player, LayoutScratch& s) {
    if (origins.empty()) return false;
    const i32 roadDef = roadDefIndex(defs);
    if (roadDef < 0) return true; // no roads in these defs: nothing to reach
    roadReach(w, defs, s.roads);
    floodFromNetwork(w, defs, static_cast<u16>(roadDef), island, player, s, true, true, true);
    return std::any_of(origins.begin(), origins.end(), [&](IVec2 o) { return touchesOpen(w, s, o, fp); });
}

bool ownFieldAt(const World& w, BuildingDefs defs, IVec2 p, u8 player) {
    const Building* b = w.buildingAt(p.x, p.y);
    return b && b->owner == player && b->def < defs.size() && defs[b->def].field;
}

i32 roadDefIndex(BuildingDefs defs) {
    return roadDefIndex(defs, kRoadDirt);
}

i32 roadDefIndex(BuildingDefs defs, u8 level) {
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].road && defs[i].roadLevel == level) return static_cast<i32>(i);
    return -1;
}

bool findRoadRoute(const World& w, BuildingDefs defs, u16 roadDef, IVec2 origin, IVec2 fp, u8 island, u8 player,
                   LayoutScratch& s, std::vector<IVec2>& newRoads, u8 viaOwner, bool throughFields) {
    if (w.tiles.empty()) {
        newRoads.clear();
        return false;
    }
    roadReach(w, defs, s.roads);
    // Erst ohne Rodung; nur wenn es ohne Wald keinen Weg gibt, darf die Strasse durch den Wald (Rodung, Devlog 027).
    // Bruecken (Devlog 029) zuletzt, und nur wenn ein Fluss im Weg stand.
    s.hitRiver = false;
    if (roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, false, false, throughFields, viaOwner)) return true;
    if (roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, true, false, throughFields, viaOwner)) return true;
    if (!s.hitRiver) return false;
    if (roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, false, true, throughFields, viaOwner)) return true;
    return roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, true, true, throughFields, viaOwner);
}

bool findRoadRouteToHub(const World& w, BuildingDefs defs, u16 roadDef, IVec2 origin, IVec2 fp, IRect hub, u8 island, u8 player,
                        LayoutScratch& s, std::vector<IVec2>& newRoads) {
    if (w.tiles.empty()) {
        newRoads.clear();
        return false;
    }
    s.hitRiver = false;
    if (roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, false, false, false, 0, &hub)) return true;
    if (roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, true, false, false, 0, &hub)) return true;
    if (!s.hitRiver) return false;
    if (roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, false, true, false, 0, &hub)) return true;
    return roadRouteImpl(w, defs, roadDef, origin, fp, island, player, s, newRoads, true, true, false, 0, &hub);
}

bool findBuildSpot(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, IRect window, u32 startOffset,
                   u32 maxTries, bool roads, u16 roadDef, LayoutScratch& s, IVec2& outOrigin,
                   std::vector<IVec2>& outRoads, bool keepForest, bool throughFields) {
    outRoads.clear();
    if (def >= defs.size() || window.w <= 0 || window.h <= 0 || w.tiles.empty()) return false;
    const BuildingDef& d = defs[def];
    const IVec2 fp = d.footprint;
    // Felder/Weiden: kein Abstand, keine Strasse — canPlace bindet sie ohnehin an ihren Hof.
    const bool field = d.field;
    const bool wantRoads = roads && !field && roadDef < defs.size();

    roadReach(w, defs, s.roads); // einmal fuer den ganzen Suchlauf, siehe roadRouteImpl

    const auto cells = static_cast<u32>(window.w) * static_cast<u32>(window.h);
    const u32 begin = startOffset % cells;
    // Zwei Durchgaenge (Rodung, Devlog 027): der erste meidet Wald unter dem Footprint und im Strassenweg — so bleibt
    // die Siedlung dort, wo sie vor der Rodung stand, und Wald faellt nur, wenn es ohne ihn keinen Platz gibt. Der zweite
    // Durchgang (mit frischem maxTries-Budget) laeuft nur, wenn der erste an Wald gescheitert ist.
    // Bruecken (Devlog 029) analog: Fluss-Tiles im Strassenweg erst, wenn ohne Bruecke kein Platz zu finden war und ein
    // Fluss tatsaechlich im Weg stand (s.hitRiver).
    bool forestBlocked = false, riverBlocked = false;
    s.hitRiver = false;
    auto search = [&](bool allowForest, bool allowBridge) {
    u32 tried = 0;
    bool flooded = false;
    for (u32 k = 0; k < cells; ++k) {
        if (maxTries && tried >= maxTries) return false;
        const u32 c = (begin + k) % cells;
        const i32 x = window.x + static_cast<i32>(c % static_cast<u32>(window.w));
        const i32 y = window.y + static_cast<i32>(c / static_cast<u32>(window.w));
        ++tried;
        ++simStats().layoutTiles;
        u8 isl = 0;
        if (canPlace(w, defs, def, {x, y}, player, s.roads.hubActive, false, &isl) != PlaceError::None || isl != island)
            continue;
        if (d.depositGood < 0 && s.keptFree({x, y}, fp, field ? 0 : 1, def, d.fieldFor)) continue; // a mine finds its own site
        if (!allowForest && footprintHasTerrain(w, {x, y}, fp, Terrain::Forest)) {
            forestBlocked = true;
            continue;
        }
        if (allowForest && keepForest && footprintOnOwnForest(w, defs, {x, y}, fp, island, player)) {
            ++simStats().forestSpared;
            continue;
        }
        // Ein Tile Abstand zu anderen Gebaeuden (Strassen und Felder zaehlen nicht)
        bool spaced = true;
        for (i32 dy = -1; dy <= fp.y && spaced && !field; ++dy)
            for (i32 dx = -1; dx <= fp.x && spaced; ++dx)
                if (const Building* b = w.buildingAt(x + dx, y + dy); b && !defs[b->def].field) // Strassen sind seit M19 keine Gebaeude
                    spaced = false;
        if (!spaced) continue;
        const usize kind = (allowForest ? 1u : 0u) | (allowBridge ? 2u : 0u) | (throughFields ? 4u : 0u);
        if (wantRoads && !flooded) {
            if (!s.keepOpen) {
                floodFromNetwork(w, defs, roadDef, island, player, s, allowForest, allowBridge, throughFields);
            } else {
                if (!s.openKnown[kind]) {
                    const bool hadRiver = s.hitRiver, hadField = s.hitField;
                    s.hitRiver = s.hitField = false;
                    floodFromNetwork(w, defs, roadDef, island, player, s, allowForest, allowBridge, throughFields);
                    s.openBits[kind].assign((w.tiles.size() + 63) / 64, 0);
                    for (const u32 i : s.queue) s.openBits[kind][i >> 6] |= u64{1} << (i & 63); // every flooded tile is in the queue
                    s.openHitRiver[kind] = s.hitRiver;
                    s.openHitField[kind] = s.hitField;
                    s.openKnown[kind] = true;
                    s.hitRiver = hadRiver;
                    s.hitField = hadField;
                }
                // A river or a field in the way of the flood counts for this search as if it had flooded itself
                s.hitRiver = s.hitRiver || s.openHitRiver[kind];
                s.hitField = s.hitField || s.openHitField[kind];
            }
            flooded = true;
        }
        if (wantRoads && (!touchesOpen(w, s, {x, y}, fp, s.keepOpen ? static_cast<int>(kind) : -1) ||
                          !roadRouteImpl(w, defs, roadDef, {x, y}, fp, island, player, s, outRoads, allowForest, allowBridge, throughFields))) {
            if (!allowForest) forestBlocked = true; // vielleicht fuehrt der Weg nur durch Wald
            if (!allowBridge && s.hitRiver) riverBlocked = true; // ... oder nur ueber den Fluss
            continue;
        }
        outOrigin = {x, y};
        return true;
    }
    return false;
    };
    if (search(false, false)) return true;
    if (forestBlocked && search(true, false)) return true;
    if (!riverBlocked) return false;
    if (search(false, true)) return true;
    return forestBlocked && search(true, true);
}

} // namespace neuland::sim
