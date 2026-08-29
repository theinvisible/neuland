#include "sim/scenario.h"

#include "sim/route.h"

#include <algorithm>
#include <vector>

namespace anno::sim {

namespace {

constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

bool insideFootprint(IVec2 p, IVec2 origin, IVec2 fp) {
    return p.x >= origin.x && p.x < origin.x + fp.x && p.y >= origin.y && p.y < origin.y + fp.y;
}

// Liegt neben p ein lebender *eigener* Hub der Insel?
bool nextToHub(const World& w, BuildingDefs defs, IVec2 p, u8 island, u8 player) {
    for (const IVec2 n : kN4) {
        const Building* b = w.buildingAt(p.x + n.x, p.y + n.y);
        if (b && b->island == island && b->owner == player && b->def < defs.size() && defs[b->def].hub) return true;
    }
    return false;
}

// BFS auf der Scratch-Welt von den Rand-Tiles des Footprints zu einer bestehenden Strasse oder einem Tile
// neben einem Hub. Begehbar: freies Land, auf dem eine Strasse stehen darf, oder bereits Strasse.
// Liefert die Tiles, auf denen noch Strassen fehlen (deterministisch: FIFO, feste Nachbarreihenfolge).
bool findRoadRoute(const World& w, BuildingDefs defs, u16 roadDef, IVec2 origin, IVec2 fp, u8 island, u8 player,
                   std::vector<IVec2>& newRoads) {
    newRoads.clear();
    const usize n = w.tiles.size();
    std::vector<i32> parent(n, -1);
    std::vector<u32> queue;
    auto idx = [&](IVec2 p) { return static_cast<u32>(p.y) * static_cast<u32>(w.size.x) + static_cast<u32>(p.x); };
    auto at = [&](u32 i) { return IVec2{static_cast<i32>(i % static_cast<u32>(w.size.x)), static_cast<i32>(i / static_cast<u32>(w.size.x))}; };
    auto walkable = [&](IVec2 p) {
        if (!w.inBounds(p.x, p.y) || insideFootprint(p, origin, fp)) return false;
        if (isRoadOf(w, defs, p.x, p.y, player)) return true;
        u8 isl = 0;
        return canPlace(w, defs, roadDef, p, player, false, &isl) == PlaceError::None && isl == island;
    };
    auto isGoal = [&](IVec2 p) { return isRoadOf(w, defs, p.x, p.y, player) || nextToHub(w, defs, p, island, player); };

    // Start: Tiles 4-adjazent zum Footprint
    std::vector<IVec2> starts;
    for (i32 dx = 0; dx < fp.x; ++dx) { starts.push_back({origin.x + dx, origin.y - 1}); starts.push_back({origin.x + dx, origin.y + fp.y}); }
    for (i32 dy = 0; dy < fp.y; ++dy) { starts.push_back({origin.x - 1, origin.y + dy}); starts.push_back({origin.x + fp.x, origin.y + dy}); }
    for (const IVec2 s : starts) {
        if (!walkable(s)) continue;
        const u32 i = idx(s);
        if (parent[i] != -1) continue;
        parent[i] = static_cast<i32>(i);
        queue.push_back(i);
    }
    for (usize head = 0; head < queue.size(); ++head) {
        const u32 i = queue[head];
        const IVec2 p = at(i);
        if (isGoal(p)) {
            for (u32 cur = i;; cur = static_cast<u32>(parent[cur])) {
                const IVec2 t = at(cur);
                if (!isRoad(w, defs, t.x, t.y)) newRoads.push_back(t);
                if (static_cast<u32>(parent[cur]) == cur) break;
            }
            std::reverse(newRoads.begin(), newRoads.end());
            return true;
        }
        for (const IVec2 d : kN4) {
            const IVec2 q = p + d;
            if (!walkable(q)) continue;
            const u32 qi = idx(q);
            if (parent[qi] != -1) continue;
            parent[qi] = static_cast<i32>(i);
            queue.push_back(qi);
        }
    }
    return false;
}

} // namespace

std::vector<Command> buildSettlement(const World& w, BuildingDefs defs, const Scenario& sc) {
    std::vector<Command> out;
    if (sc.island == 0 || sc.island > w.islands.size()) return out;
    if (!validPlayer(sc.player)) return out;
    const Building* k = w.building(w.city(sc.island, sc.player).kontor);
    if (!k) return out;
    const IVec2 c = k->origin;
    World scratch = w; // Vorab-Pruefung, damit sich die Gebaeude nicht ueberlappen und Strassen passen

    i32 roadDef = -1;
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].road) { roadDef = static_cast<i32>(i); break; }
    const bool roads = sc.roads && roadDef >= 0;
    std::vector<IVec2> route;

    for (const ScenarioItem& item : sc.items) {
        if (item.def >= defs.size()) continue;
        const IVec2 fp = defs[item.def].footprint;
        const bool field = defs[item.def].field; // Felder/Weiden: kein Abstand, keine Strasse (canPlace bindet sie an den Hof)
        i32 count = item.count;
        for (i32 y = c.y - 8; y <= c.y + 10 && count > 0; ++y)
            for (i32 x = c.x - 10; x <= c.x + 10 && count > 0; ++x) {
                u8 isl = 0;
                if (canPlace(scratch, defs, item.def, {x, y}, sc.player, false, &isl) != PlaceError::None || isl != sc.island) continue;
                // Ein Tile Abstand zu anderen Gebaeuden (Strassen und Felder zaehlen nicht)
                bool spaced = true;
                for (i32 dy = -1; dy <= fp.y && spaced && !field; ++dy)
                    for (i32 dx = -1; dx <= fp.x && spaced; ++dx)
                        if (const Building* b = scratch.buildingAt(x + dx, y + dy); b && !defs[b->def].road && !defs[b->def].field) spaced = false;
                if (!spaced) continue;
                if (roads && !field &&
                    !findRoadRoute(scratch, defs, static_cast<u16>(roadDef), {x, y}, fp, sc.island, sc.player, route))
                    continue;

                placeBuilding(scratch, defs, item.def, {x, y}, isl, sc.player);
                payCost(scratch, defs[item.def], isl, sc.player); // wie der Command spaeter: Material muss fuer alle Folge-Bauten reichen
                out.push_back(PlaceBuilding{item.def, {x, y}});
                if (roads && !field)
                    for (const IVec2 t : route) {
                        placeBuilding(scratch, defs, static_cast<u16>(roadDef), t, sc.island, sc.player);
                        payCost(scratch, defs[static_cast<usize>(roadDef)], sc.island, sc.player);
                        out.push_back(PlaceBuilding{static_cast<u16>(roadDef), t});
                    }
                --count;
            }
    }
    return out;
}

namespace {
// Anleger-Tile einer Insel: besiedelt -> ihr Anleger-Gebaeude (sonst Kontor-Ursprung), unbesiedelt -> prospektiver
// Anleger neben dem besten Kontor-Platz (kontorSpot). (-1,-1) wenn nichts passt.
IVec2 pierTarget(const World& w, BuildingDefs defs, u8 island, u8 player) {
    if (island == 0 || island > w.islands.size() || !validPlayer(player)) return {-1, -1};
    if (const Building* k = w.building(w.city(island, player).kontor)) {
        if (const BuildingHandle pier = islandPier(w, defs, island, player)) return w.buildings[pier].origin;
        return k->origin;
    }
    IVec2 origin, pier;
    if (!kontorSpot(w, defs, island, player, origin, pier)) return {-1, -1};
    return pier.x >= 0 ? pier : origin;
}
} // namespace

void timelineCommands(const World& w, const SimDefs& d, const Scenario& sc, u64 tick, u16 ship, std::vector<Command>& out) {
    for (const TimelineStep& st : sc.timeline) {
        if (st.tick != tick) continue;
        switch (st.kind) {
        case TimelineStep::Kind::Sail: {
            const IVec2 t = st.tile.x >= 0 ? st.tile : pierTarget(w, d.buildings, st.island, sc.player);
            if (t.x >= 0) out.push_back(MoveShip{ship, t});
            break;
        }
        case TimelineStep::Kind::Found: {
            IVec2 origin, pier;
            if (kontorSpot(w, d.buildings, st.island, sc.player, origin, pier)) out.push_back(FoundKontor{ship, origin});
            break;
        }
        case TimelineStep::Kind::Load:
            for (const GoodAmount& g : st.goods) out.push_back(Transfer{ship, g.first, g.second});
            break;
        case TimelineStep::Kind::Unload:
            for (const GoodAmount& g : st.goods) out.push_back(Transfer{ship, g.first, -g.second});
            break;
        case TimelineStep::Kind::Build: {
            Scenario sub;
            sub.player = sc.player;
            sub.island = st.island;
            sub.roads = st.roads;
            sub.items = st.items;
            const std::vector<Command> cmds = buildSettlement(w, d.buildings, sub);
            out.insert(out.end(), cmds.begin(), cmds.end());
            break;
        }
        case TimelineStep::Kind::Route:
            out.push_back(SetRoute{ship, st.route});
            break;
        }
    }
}

} // namespace anno::sim
