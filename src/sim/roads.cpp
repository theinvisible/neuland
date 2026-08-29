#include "sim/roads.h"

#include <algorithm>

namespace anno::sim {

namespace {

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

inline bool isRoadTile(const World& w, BuildingDefs defs, const Tile& t) {
    if (t.building == 0 || t.building >= w.buildings.size()) return false;
    const Building& b = w.buildings[t.building];
    return b.alive && b.def < defs.size() && defs[b.def].road;
}

inline u32 tileIndex(const World& w, IVec2 p) { return static_cast<u32>(p.y) * static_cast<u32>(w.size.x) + static_cast<u32>(p.x); }
inline IVec2 tileAt(const World& w, u32 idx) { return {static_cast<i32>(idx % static_cast<u32>(w.size.x)), static_cast<i32>(idx / static_cast<u32>(w.size.x))}; }

// Handle eines lebenden Hubs derselben Insel, der 4-adjazent zu Tile p liegt (0 = keiner).
u16 adjacentHub(const World& w, BuildingDefs defs, IVec2 p, u8 island) {
    for (const IVec2 n : kN4) {
        const IVec2 q = p + n;
        if (!w.inBounds(q.x, q.y)) continue;
        const u16 h = w.at(q.x, q.y).building;
        if (h == 0 || h >= w.buildings.size()) continue;
        const Building& b = w.buildings[h];
        if (b.alive && b.island == island && b.def < defs.size() && defs[b.def].hub) return h;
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
    s.reach.assign(w.tiles.size(), 0);
    s.hubActive.assign(w.buildings.size(), 0);
    s.queue.clear();
    // Hub aktivieren: seine Nachbarstrassen werden Quellen
    auto activate = [&](u16 h) {
        const Building& b = w.buildings[h];
        s.hubActive[h] = 1;
        forEachAdjacent(w, b.origin, defs[b.def].footprint, [&](IVec2 p) {
            if (!w.inBounds(p.x, p.y)) return;
            const u32 idx = tileIndex(w, p);
            if (s.reach[idx] != 0 || !isRoadTile(w, defs, w.tiles[idx])) return;
            s.reach[idx] = b.island;
            s.queue.push_back(idx);
        });
    };
    // Quellen: Kontore (immer aktiv)
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.def < defs.size() && defs[b.def].hub && defs[b.def].kontor) activate(static_cast<u16>(i));
    }
    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 idx = s.queue[head];
        const IVec2 p = tileAt(w, idx);
        const u8 island = s.reach[idx];
        for (const IVec2 n : kN4) {
            const IVec2 q = p + n;
            if (!w.inBounds(q.x, q.y)) continue;
            const u32 qi = tileIndex(w, q);
            const Tile& t = w.tiles[qi];
            if (isRoadTile(w, defs, t)) {
                if (s.reach[qi] != 0) continue;
                s.reach[qi] = island;
                s.queue.push_back(qi);
            } else if (t.building != 0 && t.building < w.buildings.size() && !s.hubActive[t.building]) {
                // Strasse grenzt an ein noch inaktives Markthaus derselben Insel -> aktivieren, Kette fortsetzen
                const Building& hb = w.buildings[t.building];
                if (hb.alive && hb.island == island && hb.def < defs.size() && defs[hb.def].hub) activate(t.building);
            }
        }
    }
}

bool hasRoadAccess(const World& w, const std::vector<u8>& reach, u8 island, IVec2 origin, IVec2 fp) {
    if (reach.size() != w.tiles.size()) return false;
    bool ok = false;
    forEachAdjacent(w, origin, fp, [&](IVec2 p) {
        if (!ok && w.inBounds(p.x, p.y) && reach[tileIndex(w, p)] == island) ok = true;
    });
    return ok;
}

bool roadPath(const World& w, BuildingDefs defs, IVec2 fromOrigin, IVec2 fromFp, IVec2 toOrigin, IVec2 toFp, u8 island,
              RoadScratch& s, std::vector<IVec2>& path) {
    path.clear();
    const bool useReach = s.reach.size() == w.tiles.size();
    // Begehbar sind nur erreichbare Strassen der Insel — nicht die Footprints von Kontor/Markthaus. Trennt ein Hub
    // zwei Strassenaeste, gibt es keine direkte Verbindung: dann holt der Hub ab, und Verarbeiter bedienen sich
    // ueber den Lager-Fallback (sim/logistics.h).
    auto walkable = [&](u32 idx) { return isRoadTile(w, defs, w.tiles[idx]) && (!useReach || s.reach[idx] == island); };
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
    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 idx = s.queue[head];
        const IVec2 p = tileAt(w, idx);
        if (adjacentToFootprint(p, toOrigin, toFp)) {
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
    return false;
}

bool roadPathToHub(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, RoadScratch& s,
                   std::vector<IVec2>& path, u16* hubOut) {
    path.clear();
    s.visited.begin(w.tiles.size());
    s.parent.resize(w.tiles.size());
    s.queue.clear();
    forEachAdjacent(w, origin, fp, [&](IVec2 p) {
        if (!w.inBounds(p.x, p.y)) return;
        const u32 idx = tileIndex(w, p);
        if (s.visited.seen(idx) || !isRoadTile(w, defs, w.tiles[idx])) return;
        s.visited.set(idx);
        s.parent[idx] = static_cast<i32>(idx); // Wurzel zeigt auf sich selbst
        s.queue.push_back(idx);
    });
    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 idx = s.queue[head];
        const IVec2 p = tileAt(w, idx);
        if (const u16 hub = adjacentHub(w, defs, p, island)) {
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
            if (s.visited.seen(qi) || !isRoadTile(w, defs, w.tiles[qi])) continue;
            s.visited.set(qi);
            s.parent[qi] = static_cast<i32>(idx);
            s.queue.push_back(qi);
        }
    }
    return false;
}

} // namespace anno::sim
