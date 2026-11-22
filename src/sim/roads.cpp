#include "sim/roads.h"

#include "sim/stats.h"

#include <algorithm>

namespace neuland::sim {

namespace {

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

// Strasse von `player` — die einzige Variante, die fuer Erreichbarkeit und Karrenwege zaehlt (M12). Seit M19 ein
// Byte-Vergleich: Tile::roadOwner. Kein Handle, kein Building, keine Def.
inline bool isRoadTile(const Tile& t, u8 player) { return player != 0 && t.roadOwner == player; }

inline u32 tileIndex(const World& w, IVec2 p) { return static_cast<u32>(p.y) * static_cast<u32>(w.size.x) + static_cast<u32>(p.x); }
inline IVec2 tileAt(const World& w, u32 idx) { return {static_cast<i32>(idx % static_cast<u32>(w.size.x)), static_cast<i32>(idx / static_cast<u32>(w.size.x))}; }

// Handle eines lebenden Hubs derselben Insel **und derselben Partei**, der 4-adjazent zu Tile p liegt (0 = keiner).
BuildingHandle adjacentHub(const World& w, BuildingDefs defs, IVec2 p, u8 island, u8 player) {
    for (const IVec2 n : kN4) {
        const IVec2 q = p + n;
        if (!w.inBounds(q.x, q.y)) continue;
        const BuildingHandle h = w.at(q.x, q.y).building;
        if (h == 0 || h >= w.buildings.size()) continue;
        const Building& b = w.buildings[h];
        if (b.alive && b.island == island && b.owner == player && b.def < defs.size() && defs[b.def].hub) return h;
    }
    return 0;
}

// Liegt p 4-adjazent (ohne Ecken) am Footprint?
bool adjacentToFootprint(IVec2 p, IVec2 origin, IVec2 fp) {
    const bool inX = p.x >= origin.x && p.x < origin.x + fp.x;
    const bool inY = p.y >= origin.y && p.y < origin.y + fp.y;
    return (inX && (p.y == origin.y - 1 || p.y == origin.y + fp.y)) || (inY && (p.x == origin.x - 1 || p.x == origin.x + fp.x));
}

// Alle Tiles, die 4-adjazent zum Footprint liegen (ohne Ecken), an f uebergeben.
template <class F>
void forEachAdjacent(const World& w, IVec2 origin, IVec2 fp, F&& f) {
    for (i32 dx = 0; dx < fp.x; ++dx) {
        f(IVec2{origin.x + dx, origin.y - 1});
        f(IVec2{origin.x + dx, origin.y + fp.y});
    }
    for (i32 dy = 0; dy < fp.y; ++dy) {
        f(IVec2{origin.x - 1, origin.y + dy});
        f(IVec2{origin.x + fp.x, origin.y + dy});
    }
    (void)w;
}

} // namespace

void roadReach(const World& w, BuildingDefs defs, RoadScratch& s) {
    ++simStats().roadReachCalls;
    s.reach.assign(w.tiles.size(), 0);
    s.hubActive.assign(w.buildings.size(), 0);
    s.queue.clear();
    // Hub aktivieren: seine Nachbarstrassen werden Quellen — aber nur die *eigenen*.
    auto activate = [&](BuildingHandle h) {
        const Building& b = w.buildings[h];
        s.hubActive[h] = 1;
        forEachAdjacent(w, b.origin, footprintOf(defs, b), [&](IVec2 p) {
            if (!w.inBounds(p.x, p.y)) return;
            const u32 idx = tileIndex(w, p);
            if (s.reach[idx] != 0 || !isRoadTile(w.tiles[idx], b.owner)) return;
            s.reach[idx] = b.island;
            s.queue.push_back(idx);
        });
    };
    // Quellen: Kontore (immer aktiv), je Partei ein eigener Baum
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.def < defs.size() && defs[b.def].hub && (defs[b.def].kontor || defs[b.def].village.active)) activate(static_cast<BuildingHandle>(i));
    }
    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 idx = s.queue[head];
        const IVec2 p = tileAt(w, idx);
        const u8 island = s.reach[idx];
        // Der Besitzer des Astes steht im Strassen-Tile selbst — kein Parallel-Array noetig. Weil eine Strasse
        // genau einen Besitzer hat, koennen sich die Baeume verschiedener Parteien nicht ueberschneiden.
        const u8 owner = w.tiles[idx].roadOwner;
        for (const IVec2 n : kN4) {
            const IVec2 q = p + n;
            if (!w.inBounds(q.x, q.y)) continue;
            const u32 qi = tileIndex(w, q);
            const Tile& t = w.tiles[qi];
            if (isRoadTile(t, owner)) {
                if (s.reach[qi] != 0) continue;
                s.reach[qi] = island;
                s.queue.push_back(qi);
            } else if (t.building != 0 && t.building < w.buildings.size() && !s.hubActive[t.building]) {
                // Strasse grenzt an ein noch inaktives Markthaus derselben Insel *und derselben Partei* -> aktivieren
                const Building& hb = w.buildings[t.building];
                if (hb.alive && hb.island == island && hb.owner == owner && hb.def < defs.size() && defs[hb.def].hub)
                    activate(t.building);
            }
        }
    }
}

bool hasRoadAccess(const World& w, const std::vector<u8>& reach, u8 island, u8 player, IVec2 origin, IVec2 fp) {
    if (reach.size() != w.tiles.size()) return false;
    bool ok = false;
    forEachAdjacent(w, origin, fp, [&](IVec2 p) {
        if (ok || !w.inBounds(p.x, p.y)) return;
        if (reach[tileIndex(w, p)] == island && roadOwnerAt(w, p.x, p.y) == player) ok = true;
    });
    return ok;
}

bool isConnectedRoadAt(const World& w, const std::vector<u8>& reach, u8 island, u8 player, IVec2 p) {
    if (reach.size() != w.tiles.size() || !w.inBounds(p.x, p.y)) return false;
    return reach[tileIndex(w, p)] == island && roadOwnerAt(w, p.x, p.y) == player;
}

bool roadPath(const World& w, BuildingDefs defs, IVec2 fromOrigin, IVec2 fromFp, IVec2 toOrigin, IVec2 toFp, u8 island,
              u8 player, RoadScratch& s, std::vector<IVec2>& path, u8 viaOwner) {
    (void)defs; // seit M19 unbenutzt (Strasse = Tile-Byte); Signatur bleibt fuer die Aufrufer stabil
    path.clear();
    const bool useReach = s.reach.size() == w.tiles.size();
    // Begehbar sind nur erreichbare *eigene* Strassen der Insel — nicht die Footprints von Kontor/Markthaus. Trennt
    // ein Hub zwei Strassenaeste, gibt es keine direkte Verbindung: dann holt der Hub ab, und Verarbeiter bedienen
    // sich ueber den Lager-Fallback (sim/logistics.h).
    auto walkable = [&](u32 idx) {
        const Tile& t = w.tiles[idx];
        const bool road = isRoadTile(t, player) || (viaOwner != 0 && isRoadTile(t, viaOwner));
        return road && (!useReach || s.reach[idx] == island);
    };
    s.visited.begin(w.tiles.size());
    s.parent.resize(w.tiles.size());
    s.queue.clear();
    forEachAdjacent(w, fromOrigin, fromFp, [&](IVec2 p) {
        if (!w.inBounds(p.x, p.y)) return;
        const u32 idx = tileIndex(w, p);
        if (s.visited.seen(idx) || !walkable(idx)) return;
        s.visited.set(idx);
        s.parent[idx] = static_cast<i32>(idx);
        s.queue.push_back(idx);
    });
    SimStats& st = simStats();
    ++st.roadPathCalls;
    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 idx = s.queue[head];
        const IVec2 p = tileAt(w, idx);
        if (adjacentToFootprint(p, toOrigin, toFp)) {
            st.roadPathNodes += head + 1;
            for (u32 cur = idx;; cur = static_cast<u32>(s.parent[cur])) {
                path.push_back(tileAt(w, cur));
                if (static_cast<u32>(s.parent[cur]) == cur) break;
            }
            std::reverse(path.begin(), path.end());
            return true;
        }
        for (const IVec2 n : kN4) {
            const IVec2 q = p + n;
            if (!w.inBounds(q.x, q.y)) continue;
            const u32 qi = tileIndex(w, q);
            if (s.visited.seen(qi) || !walkable(qi)) continue;
            s.visited.set(qi);
            s.parent[qi] = static_cast<i32>(idx);
            s.queue.push_back(qi);
        }
    }
    st.roadPathNodes += s.queue.size(); // erfolglos: die ganze erreichbare Komponente wurde abgesucht
    return false;
}

bool roadPathToHub(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u8 player, RoadScratch& s,
                   std::vector<IVec2>& path, BuildingHandle* hubOut) {
    path.clear();
    s.visited.begin(w.tiles.size());
    s.parent.resize(w.tiles.size());
    s.queue.clear();
    forEachAdjacent(w, origin, fp, [&](IVec2 p) {
        if (!w.inBounds(p.x, p.y)) return;
        const u32 idx = tileIndex(w, p);
        if (s.visited.seen(idx) || !isRoadTile(w.tiles[idx], player)) return;
        s.visited.set(idx);
        s.parent[idx] = static_cast<i32>(idx); // Wurzel zeigt auf sich selbst
        s.queue.push_back(idx);
    });
    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 idx = s.queue[head];
        const IVec2 p = tileAt(w, idx);
        if (const BuildingHandle hub = adjacentHub(w, defs, p, island, player)) {
            // Pfad rueckwaerts einsammeln
            for (u32 cur = idx;; cur = static_cast<u32>(s.parent[cur])) {
                path.push_back(tileAt(w, cur));
                if (static_cast<u32>(s.parent[cur]) == cur) break;
            }
            std::reverse(path.begin(), path.end());
            if (hubOut) *hubOut = hub;
            return true;
        }
        for (const IVec2 n : kN4) {
            const IVec2 q = p + n;
            if (!w.inBounds(q.x, q.y)) continue;
            const u32 qi = tileIndex(w, q);
            if (s.visited.seen(qi) || !isRoadTile(w.tiles[qi], player)) continue;
            s.visited.set(qi);
            s.parent[qi] = static_cast<i32>(idx);
            s.queue.push_back(qi);
        }
    }
    return false;
}

u8 roadOwnerAt(const World& w, i32 x, i32 y) { return w.inBounds(x, y) ? w.at(x, y).roadOwner : u8{0}; }

bool isRoadAt(const World& w, i32 x, i32 y) { return roadOwnerAt(w, x, y) != 0; }

bool isRoadOfAt(const World& w, i32 x, i32 y, u8 player) { return player != 0 && roadOwnerAt(w, x, y) == player; }

bool placeRoad(World& w, IVec2 t, u8 owner) {
    if (!w.inBounds(t.x, t.y) || !validPlayer(owner)) return false;
    Tile& tile = w.at(t.x, t.y);
    if (tile.building != 0 || tile.roadOwner != 0) return false; // Strasse und Gebaeude schliessen sich aus
    tile.roadOwner = owner;
    if (tile.terrain == Terrain::Forest) tile.terrain = Terrain::Grass; // Rodung unter der Strasse
    return true;
}
bool isBridgeAt(const World& w, i32 x, i32 y) { return w.inBounds(x, y) && w.at(x, y).roadOwner != 0 && isRiver(w.at(x, y).terrain); }

bool removeRoad(World& w, IVec2 t) {
    if (!w.inBounds(t.x, t.y) || w.at(t.x, t.y).roadOwner == 0) return false;
    w.at(t.x, t.y).roadOwner = 0;
    return true;
}
} // namespace neuland::sim
