#include "sim/pathfind.h"

#include "sim/stats.h"

#include <algorithm>
#include <functional>

namespace neuland::sim {

namespace {
constexpr i32 kOrtho = 10, kDiag = 14;

i32 heuristic(IVec2 a, IVec2 b) {
    const i32 dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
    const i32 lo = std::min(dx, dy), hi = std::max(dx, dy);
    return kDiag * lo + kOrtho * (hi - lo);
}
} // namespace

u8 dirIndex(i32 dx, i32 dy) {
    const i32 sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
    for (u8 i = 0; i < 8; ++i)
        if (kDir8[i].x == sx && kDir8[i].y == sy) return i;
    return 0;
}

bool isNavigable(const World& w, i32 x, i32 y) { return w.inBounds(x, y) && isWater(w.at(x, y).terrain); }

bool nearLand(const World& w, i32 x, i32 y) {
    for (i32 dy = -1; dy <= 1; ++dy)
        for (i32 dx = -1; dx <= 1; ++dx) {
            if (!dx && !dy) continue;
            if (!isNavigable(w, x + dx, y + dy)) return true; // Land oder Kartenrand
        }
    return false;
}

IVec2 nearestWater(const World& w, IVec2 t, i32 maxRadius) {
    if (isNavigable(w, t.x, t.y)) return t;
    const i32 maxR = std::min(std::max(w.size.x, w.size.y), std::max(0, maxRadius));
    for (i32 r = 1; r <= maxR; ++r) {
        IVec2 best{-1, -1};
        i64 bestD = 0;
        for (i32 y = t.y - r; y <= t.y + r; ++y)
            for (i32 x = t.x - r; x <= t.x + r; ++x) {
                if (std::max(std::abs(x - t.x), std::abs(y - t.y)) != r || !isNavigable(w, x, y)) continue;
                const i64 d = static_cast<i64>(x - t.x) * (x - t.x) + static_cast<i64>(y - t.y) * (y - t.y);
                if (best.x < 0 || d < bestD) { best = {x, y}; bestD = d; } // im Ring das euklidisch naechste, dann Zeilenordnung
            }
        if (best.x >= 0) return best;
    }
    return {-1, -1};
}

bool findWaterPath(const World& w, const NavDef& nav, IVec2 from, IVec2 to, NavScratch& s, std::vector<IVec2>& out) {
    out.clear();
    if (!isNavigable(w, from.x, from.y)) return false;
    to = nearestWater(w, to, nav.waterSearchRadius);
    if (to.x < 0) return false;
    if (from == to) return true;

    const usize n = static_cast<usize>(w.size.x) * w.size.y;
    s.seen.begin(n);
    s.closed.begin(n);
    s.g.resize(n);
    s.parent.resize(n);
    s.open.clear();
    const i32 penalty = std::max(1, nav.coastPenalty);
    auto idx = [&](IVec2 p) { return static_cast<usize>(p.y) * w.size.x + p.x; };
    auto push = [&](i32 f, usize i) {
        s.open.push_back((static_cast<u64>(static_cast<u32>(f)) << 32) | static_cast<u64>(i));
        std::push_heap(s.open.begin(), s.open.end(), std::greater<u64>());
    };

    const usize start = idx(from), goal = idx(to);
    s.seen.set(start);
    s.g[start] = 0;
    s.parent[start] = -1; // Abbruch beim Rueckwaerts-Einsammeln (frueher aus dem assign(-1))
    push(heuristic(from, to), start);
    bool found = false;
    u64 nodes = 0; // geschlossene Knoten dieser Suche (SimStats, Knotengrenze)
    const u64 maxNodes = static_cast<u64>(std::max(1, nav.maxNodes));
    while (!s.open.empty()) {
        std::pop_heap(s.open.begin(), s.open.end(), std::greater<u64>());
        const usize cur = static_cast<usize>(s.open.back() & 0xFFFFFFFFull);
        s.open.pop_back();
        if (s.closed.seen(cur)) continue; // veralteter Heap-Eintrag
        s.closed.set(cur);
        if (++nodes > maxNodes) break; // Knotengrenze (M18.5): Spitze statt Vollsuche -> "kein Weg"
        if (cur == goal) {
            found = true;
            break;
        }
        const IVec2 c{static_cast<i32>(cur % w.size.x), static_cast<i32>(cur / w.size.x)};
        for (const IVec2 d : kDir8) {
            const IVec2 nb{c.x + d.x, c.y + d.y};
            if (!isNavigable(w, nb.x, nb.y)) continue;
            if (d.x && d.y && (!isNavigable(w, c.x + d.x, c.y) || !isNavigable(w, c.x, c.y + d.y))) continue; // kein Eckenschneiden
            const usize ni = idx(nb);
            if (s.closed.seen(ni)) continue;
            i32 step = (d.x && d.y ? kDiag : kOrtho) * (nearLand(w, nb.x, nb.y) ? penalty : 1);
            // Richtungswechsel kosten +1: bevorzugt gerade Linien statt Treppen bei gleichen Kosten (weniger Wegpunkte)
            if (s.parent[cur] >= 0) {
                const i32 par = s.parent[cur];
                const IVec2 pd{c.x - par % w.size.x, c.y - par / w.size.x};
                if (!(pd == d)) step += 1;
            }
            const i32 ng = s.g[cur] + step;
            if (s.seen.seen(ni) && ng >= s.g[ni]) continue;
            s.seen.set(ni);
            s.g[ni] = ng;
            s.parent[ni] = static_cast<i32>(cur);
            push(ng + heuristic(nb, to), ni);
        }
    }
    SimStats& st = simStats();
    ++st.navSearches;
    st.navNodes += nodes;
    st.navMaxNodes = std::max(st.navMaxNodes, nodes);
    if (!found) return false;

    // Rueckwaerts einsammeln, dann zu Wegpunkten an Richtungswechseln verdichten (ohne Start, mit Ziel).
    std::vector<IVec2> raw;
    for (i32 i = static_cast<i32>(goal); i >= 0; i = s.parent[static_cast<usize>(i)])
        raw.push_back({i % w.size.x, i / w.size.x});
    std::reverse(raw.begin(), raw.end()); // raw[0] = from
    for (usize k = 1; k < raw.size(); ++k) {
        const IVec2 din = raw[k] - raw[k - 1];
        const bool last = k + 1 == raw.size();
        if (last || raw[k + 1] - raw[k] != din) out.push_back(raw[k]);
    }
    return true;
}

} // namespace neuland::sim
