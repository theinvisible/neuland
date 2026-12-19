#include "sim/scenario.h"

#include "core/log.h"
#include "sim/layout.h"
#include "sim/route.h"

#include <span>
#include <vector>

namespace neuland::sim {

std::vector<Command> buildSettlement(const World& w, BuildingDefs defs, const Scenario& sc) {
    std::vector<Command> out;
    if (sc.island == 0 || sc.island > w.islands.size()) return out;
    if (!validPlayer(sc.player)) return out;
    const Building* k = w.building(w.city(sc.island, sc.player).kontor);
    if (!k) return out;
    const IVec2 c = k->origin;
    World scratch = w; // Vorab-Pruefung, damit sich die Gebaeude nicht ueberlappen und Strassen passen

    const i32 roadDef = roadDefIndex(defs);
    const bool roads = sc.roads && roadDef >= 0;
    const u16 road = roadDef >= 0 ? static_cast<u16>(roadDef) : u16{0xFFFF};
    // Suchfenster um das Kontor, Zeilenreihenfolge. Jedes weitere Stueck derselben Def setzt die Suche hinter
    // dem letzten Treffer fort (maxTries schneidet das Umlaufen ab) — so wandert die Siedlung nach aussen,
    // statt bei jedem Stueck wieder von vorn zu suchen.
    const IRect window{c.x + sc.window.x, c.y + sc.window.y, sc.window.w, sc.window.h};
    const auto cells = static_cast<u32>(window.w) * static_cast<u32>(window.h);

    static thread_local LayoutScratch ls; // Arbeitsspeicher, thread-gebunden (THREADING.md R7)
    std::vector<IVec2> route;

    for (const ScenarioItem& item : sc.items) {
        if (item.def >= defs.size()) continue;
        const bool field = defs[item.def].field;
        u32 from = 0;
        i32 count = item.count;
        // Betriebe mit Terrain-Ressource (Holzfaeller, Fischer, Steinmetz) nicht dorthin, wo sie kaum etwas finden
        // (Devlog 065): seit dem Start mit 20 Holz haengt die ganze Demo daran, dass die ersten Holzfaeller wirklich
        // Holz schlagen. Gesucht wird erst ein Platz mit >= 50 % Effizienz, dann > 0 %, zuletzt jeder — eine Siedlung,
        // die gar keinen passenden Platz hat, baut wie bisher.
        const bool terrainRes = defs[item.def].resource.terrainMask != 0 && defs[item.def].resource.active();
        for (; count > 0; --count) {
            IVec2 origin{};
            bool found = false;
            // Feste Arrays statt `cond ? initializer_list{..} : initializer_list{..}`: das Feld hinter einer
            // initializer_list lebt im Bedingungsoperator nicht ueber den Ausdruck hinaus (lesender Zugriff auf
            // freigegebenen Speicher — der worldHash hing davon ab, was vorher auf dem Stack lag).
            static constexpr u8 kResSteps[] = {50, 1, 0};
            static constexpr u8 kAnySpot[] = {0};
            const std::span<const u8> steps = terrainRes ? std::span<const u8>{kResSteps} : std::span<const u8>{kAnySpot};
            for (const u8 minEff : steps) {
                for (u32 at = from; at < cells;) {
                    if (!findBuildSpot(scratch, defs, item.def, sc.island, sc.player, window, at, cells - at, roads, road, ls,
                                       origin, route))
                        break;
                    if (minEff == 0 || resourceEfficiency(scratch, defs, item.def, origin, sc.player) >= minEff) {
                        found = true;
                        break;
                    }
                    at = static_cast<u32>((origin.y - window.y) * window.w + (origin.x - window.x)) + 1;
                }
                if (found) break;
            }
            if (!found) break;
            placeAny(scratch, defs, item.def, origin, sc.island, sc.player);
            payCost(scratch, defs[item.def], sc.island, sc.player, origin); // wie der Command spaeter: Material muss fuer alle Folge-Bauten reichen
            out.push_back(PlaceBuilding{item.def, origin});
            if (roads && !field)
                for (const IVec2 t : route) {
                    placeRoad(scratch, t, sc.player);
                    payCost(scratch, defs[road], sc.island, sc.player, t); // Bruecke kostet bridgeCost (Devlog 029)
                    out.push_back(PlaceBuilding{road, t});
                }
            from = static_cast<u32>((origin.y - window.y) * window.w + (origin.x - window.x)) + 1;
        }
        // Nie still ausfallen (Devlog 017, M18): ein Szenario, das nur halb steht, misst eine halbe Welt.
        if (count > 0 && !sc.quiet)
            log::warn("szenario: '{}' nur {}/{} gesetzt (Insel {}, Fenster {}x{} ab {}/{}, Holz {} Geld {})", defs[item.def].id,
                      item.count - count, item.count, sc.island, window.w, window.h, window.x, window.y,
                      scratch.city(sc.island, sc.player).stock[0], scratch.player(sc.player).money);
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
        if (st.ensure ? tick < st.tick || (tick - st.tick) % kEnsureEvery != 0 : st.tick != tick) continue;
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
            sub.window = st.window.w > 0 ? st.window : sc.window;
            sub.items = st.items;
            sub.quiet = st.ensure;
            if (st.ensure) {
                // Totals: only what is missing, and only what is open by now (canPlace would refuse the rest anyway)
                sub.items.clear();
                for (const ScenarioItem& it : st.items) {
                    if (it.def >= d.buildings.size() || !unlocked(w, d.buildings[it.def], sc.player)) continue;
                    i32 have = 0;
                    for (const Building& b : w.buildings)
                        if (b.alive && b.def == it.def && b.island == st.island && b.owner == sc.player) ++have;
                    if (have < it.count) sub.items.push_back({it.def, it.count - have});
                }
                if (sub.items.empty()) break;
            }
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

} // namespace neuland::sim
