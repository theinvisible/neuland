#include "sim/roads.h"

#include "sim/stats.h"

#include <algorithm>

namespace neuland::sim {

namespace {

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

// Road of `player` — the only variant that counts for reachability and cart paths (M12). Since M19 a byte comparison:
// Tile::roadOwner. No handle, no building, no def.
inline bool isRoadTile(const Tile& t, u8 player) { return player != 0 && t.roadOwner == player; }

inline u32 tileIndex(const World& w, IVec2 p) { return static_cast<u32>(p.y) * static_cast<u32>(w.size.x) + static_cast<u32>(p.x); }
inline IVec2 tileAt(const World& w, u32 idx) { return {static_cast<i32>(idx % static_cast<u32>(w.size.x)), static_cast<i32>(idx / static_cast<u32>(w.size.x))}; }

// Handle of a living hub of the same island **and party** that is 4-adjacent to tile p (0 = none).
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

// Is p 4-adjacent to the footprint (corners do not count)?
bool adjacentToFootprint(IVec2 p, IVec2 origin, IVec2 fp) {
    const bool inX = p.x >= origin.x && p.x < origin.x + fp.x;
    const bool inY = p.y >= origin.y && p.y < origin.y + fp.y;
    return (inX && (p.y == origin.y - 1 || p.y == origin.y + fp.y)) || (inY && (p.x == origin.x - 1 || p.x == origin.x + fp.x));
}

// Calls f with every tile that is 4-adjacent to the footprint (without corners).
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

// Time to cross one tile, in arbitrary integer units: the inverse of the speed.
constexpr i32 kCostScale = 60000;

// The search behind roadPath and roadPathToHub: from the seeds (already pushed) to the first tile for which `goal` holds.
//
// Crossing a tile costs the same from wherever one enters it. So the first neighbour that reaches a tile — the cheapest
// one still waiting — is already the best way into it, and `visited` may be set when pushing, as in a plain BFS. For the
// same reason every front (one FIFO per surface) is sorted by cost all by itself: tiles are expanded in order of cost, and
// each front always adds the same amount. Taking the cheaper of the two heads is therefore a full Dijkstra without a
// heap, and with only one surface in play it is exactly the breadth-first search it replaces. Ties go to the lower
// surface, so the order does not depend on anything but the world (determinism).
class FastestPath {
public:
    FastestPath(const World& world, BuildingDefs defs, RoadScratch& scratch) : w(world), s(scratch) {
        const RoadSpeeds speeds = roadSpeeds(defs);
        for (usize k = 0; k < kRoadTypes; ++k) {
            cost[k] = static_cast<u32>(std::max(1, kCostScale / std::max(1, speeds[k])));
            s.fronts[k].clear();
        }
        s.visited.begin(w.tiles.size());
        s.parent.resize(w.tiles.size());
    }
    void push(u32 idx, u32 from, u32 fromCost) {
        s.visited.set(idx);
        s.parent[idx] = static_cast<i32>(from); // a root points to itself
        const usize k = std::min<usize>(w.tiles[idx].roadType, kRoadTypes - 1);
        s.fronts[k].push_back({idx, fromCost + cost[k]});
    }
    void seed(u32 idx) {
        if (!s.visited.seen(idx)) push(idx, idx, 0);
    }
    // true = found, `path` holds the tiles from the seed to the goal.
    template <class Walkable, class Goal>
    bool run(Walkable&& walkable, Goal&& goal, std::vector<IVec2>& path) {
        std::array<usize, kRoadTypes> head{};
        for (;;) {
            usize best = kRoadTypes;
            for (usize k = 0; k < kRoadTypes; ++k)
                if (head[k] < s.fronts[k].size() && (best == kRoadTypes || s.fronts[k][head[k]].cost < s.fronts[best][head[best]].cost)) best = k;
            if (best == kRoadTypes) return false;
            const RoadScratch::Node node = s.fronts[best][head[best]++];
            ++nodes;
            const IVec2 p = tileAt(w, node.tile);
            if (goal(p)) {
                for (u32 cur = node.tile;; cur = static_cast<u32>(s.parent[cur])) {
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
                push(qi, node.tile, node.cost);
            }
        }
    }
    u64 nodes = 0; // tiles taken from the fronts (SimStats)

private:
    const World& w;
    RoadScratch& s;
    std::array<u32, kRoadTypes> cost{};
};

} // namespace

RoadSpeeds roadSpeeds(BuildingDefs defs) {
    RoadSpeeds out;
    out.fill(100);
    for (const BuildingDef& d : defs)
        if (d.road && d.roadLevel < kRoadTypes) out[d.roadLevel] = std::max(1, d.roadSpeed);
    return out;
}

u32 cartStep(const World& w, const RoadSpeeds& speeds, const Cart& c, i32 cartSpeed) {
    const i32 base = std::max(1, cartSpeed);
    if (c.path.empty()) return static_cast<u32>(base);
    // progress 0 is the middle of the building the trip started at, (k + 1) * 100 the middle of the k-th road tile.
    const usize n = c.path.size(), hop = (static_cast<usize>(c.progress) + 50) / 100;
    usize k = std::min(hop > 0 ? hop - 1 : 0, n - 1);
    if (c.state == CartState::ToHome) k = n - 1 - k;
    const IVec2 t = c.path[k];
    const u8 type = w.inBounds(t.x, t.y) ? w.at(t.x, t.y).roadType : kRoadDirt;
    return static_cast<u32>(std::max(1, base * speeds[std::min<usize>(type, kRoadTypes - 1)] / 100));
}

void roadReach(const World& w, BuildingDefs defs, RoadScratch& s) {
    ++simStats().roadReachCalls;
    s.reach.assign(w.tiles.size(), 0);
    s.hubActive.assign(w.buildings.size(), 0);
    s.queue.clear();
    // Activate a hub: its neighbouring roads become sources — but only the *own* ones.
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
    // Sources: trading posts (always active), one tree per party
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.def < defs.size() && defs[b.def].hub && (defs[b.def].kontor || defs[b.def].village.active)) activate(static_cast<BuildingHandle>(i));
    }
    for (usize head = 0; head < s.queue.size(); ++head) {
        const u32 idx = s.queue[head];
        const IVec2 p = tileAt(w, idx);
        const u8 island = s.reach[idx];
        // The owner of the branch is in the road tile itself — no parallel array needed. A road has exactly one owner,
        // so the trees of different parties cannot overlap.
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
                // Road touches a still inactive market house of the same island *and party* -> activate it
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
    path.clear();
    const bool useReach = s.reach.size() == w.tiles.size();
    // Only reachable *own* roads of the island can be used — not the footprints of trading post/market house. If a hub
    // separates two branches there is no direct connection: then the hub collects, and processors help themselves via the
    // storage fallback (sim/logistics.h).
    auto walkable = [&](u32 idx) {
        const Tile& t = w.tiles[idx];
        const bool road = isRoadTile(t, player) || (viaOwner != 0 && isRoadTile(t, viaOwner));
        return road && (!useReach || s.reach[idx] == island);
    };
    FastestPath search(w, defs, s);
    forEachAdjacent(w, fromOrigin, fromFp, [&](IVec2 p) {
        if (!w.inBounds(p.x, p.y)) return;
        const u32 idx = tileIndex(w, p);
        if (walkable(idx)) search.seed(idx);
    });
    const bool found = search.run(walkable, [&](IVec2 p) { return adjacentToFootprint(p, toOrigin, toFp); }, path);
    SimStats& st = simStats();
    ++st.roadPathCalls;
    st.roadPathNodes += search.nodes; // without success: the whole reachable component was searched
    return found;
}

bool roadPathToHub(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u8 player, RoadScratch& s,
                   std::vector<IVec2>& path, BuildingHandle* hubOut) {
    path.clear();
    auto walkable = [&](u32 idx) { return isRoadTile(w.tiles[idx], player); };
    FastestPath search(w, defs, s);
    forEachAdjacent(w, origin, fp, [&](IVec2 p) {
        if (!w.inBounds(p.x, p.y)) return;
        const u32 idx = tileIndex(w, p);
        if (walkable(idx)) search.seed(idx);
    });
    BuildingHandle hub = 0;
    const bool found = search.run(walkable, [&](IVec2 p) { return (hub = adjacentHub(w, defs, p, island, player)) != 0; }, path);
    if (found && hubOut) *hubOut = hub;
    return found;
}

u8 roadOwnerAt(const World& w, i32 x, i32 y) { return w.inBounds(x, y) ? w.at(x, y).roadOwner : u8{0}; }

bool isRoadAt(const World& w, i32 x, i32 y) { return roadOwnerAt(w, x, y) != 0; }

bool isRoadOfAt(const World& w, i32 x, i32 y, u8 player) { return player != 0 && roadOwnerAt(w, x, y) == player; }

bool placeRoad(World& w, IVec2 t, u8 owner, u8 type) {
    if (!w.inBounds(t.x, t.y) || !validPlayer(owner) || type >= kRoadTypes) return false;
    Tile& tile = w.at(t.x, t.y);
    if (tile.building != 0) return false; // a tile holds either a road or a building
    if (tile.roadOwner != 0 && (tile.roadOwner != owner || tile.roadType >= type)) return false; // only an own, lower road can be upgraded
    tile.roadOwner = owner;
    tile.roadType = type;
    if (tile.terrain == Terrain::Forest) tile.terrain = Terrain::Grass; // cleared under the road
    return true;
}

bool isBridgeAt(const World& w, i32 x, i32 y) { return w.inBounds(x, y) && w.at(x, y).roadOwner != 0 && isRiver(w.at(x, y).terrain); }

bool removeRoad(World& w, IVec2 t) {
    if (!w.inBounds(t.x, t.y) || w.at(t.x, t.y).roadOwner == 0) return false;
    w.at(t.x, t.y).roadOwner = 0;
    w.at(t.x, t.y).roadType = kRoadDirt;
    return true;
}

} // namespace neuland::sim
