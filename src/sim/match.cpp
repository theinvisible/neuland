#include "sim/match.h"

#include "core/log.h"
#include "sim/ai.h"
#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/ship.h"
#include "sim/trade.h"

#include <algorithm>

namespace neuland::sim {

u8 homeIslandOf(const World& w, u8 player) {
    // Die Insel mit dem **aeltesten** lebenden Kontor (Building::builtTick, dann Handle) — nicht die kleinste Insel-ID:
    // eine Kolonie auf einer niedrigeren Insel darf nicht zur Heimat werden. Migrierte Staende (alles Tick 0)
    // entscheiden ueber das Handle, und das Startkontor hat das kleinste.
    if (!validPlayer(player)) return 0;
    u8 home = 0;
    const Building* best = nullptr;
    BuildingHandle bestH = 0;
    for (const Island& isl : w.islands) {
        const BuildingHandle h = isl.city(player).kontor;
        const Building* k = w.building(h);
        if (!k) continue;
        if (!best || k->builtTick < best->builtTick || (k->builtTick == best->builtTick && h < bestH)) {
            best = k;
            bestH = h;
            home = isl.id;
        }
    }
    return home;
}

void giveStartStock(World& w, u8 island, u8 player, std::span<const GoodAmount> stock) {
    if (island == 0 || island > w.islands.size() || !validPlayer(player)) return;
    IslandCity& c = w.city(island, player);
    for (const GoodAmount& g : stock)
        if (g.first >= 0 && static_cast<usize>(g.first) < kMaxGoods) c.stock[static_cast<usize>(g.first)] = g.second;
}

MatchSetup defaultMatch(const SimDefs& d, bool ai, std::span<const GoodAmount> mapStock) {
    MatchSetup m;
    m.ships = !d.ships.empty();
    m.startStock.assign(mapStock.begin(), mapStock.end());
    if (!ai || !d.ai) return m;
    AiProfile normal{};
    if (const AiDef::Preset* p = d.ai->preset("normal")) normal = p->profile;
    for (const u8 island : d.ai->opponents) m.opponents.push_back(OpponentSetup{island, normal});
    return m;
}

std::vector<VillageSetup> villagesFromMap(const MapGenConfig& map) {
    std::vector<VillageSetup> out;
    for (usize i = 0; i < map.islands.size() && i < 255; ++i)
        if (map.islands[i].villageDef >= 0) out.push_back(VillageSetup{static_cast<u8>(i + 1), static_cast<u16>(map.islands[i].villageDef)});
    return out;
}

MatchSetup defaultMatch(const SimDefs& d, bool ai, const MapGenConfig& map) {
    MatchSetup m = defaultMatch(d, ai, map.startStock);
    m.villages = villagesFromMap(map);
    return m;
}

u8 setupVillage(World& w, const SimDefs& d, u8 island, u16 villageDef) {
    const BuildingDefs defs = d.buildings;
    if (island == 0 || island > w.islands.size() || villageDef >= defs.size() || !defs[villageDef].village.active) return 0;
    if (villageOf(w, defs, island) != 0) return 0; // ein Dorf je Insel
    u8 slot = nativePlayer(w);
    const bool fresh = slot == 0;
    if (fresh)
        for (u8 p = kMaxPlayers; p >= 1 && slot == 0; --p) // von oben: die Gegner belegen von unten
            if (!w.player(p).active()) slot = p;
    if (slot == 0) return 0;
    w.player(slot).kind = PlayerKind::Neutral;
    w.player(slot).money = 0;
    w.player(slot).moneyAcc = 0;
    IVec2 origin{}, pier{};
    if (!hubSpot(w, defs, villageDef, island, slot, origin, pier) || placeBuilding(w, defs, villageDef, origin, island, slot) == 0) {
        if (fresh) w.player(slot) = Player{};
        return 0;
    }
    const BuildingDef& vd = defs[villageDef];
    // Dorfstrassen: vier Arme ab der Footprint-Mitte, feste Reihenfolge N, O, S, W; Abbruch an Wasser/Berg/Gebaeude/
    // fremder Strasse/anderer Insel. Wald unter dem Arm wird Gras (placeRoad).
    const IVec2 mid{origin.x + vd.footprint.x / 2, origin.y + vd.footprint.y / 2};
    const IVec2 starts[4] = {{mid.x, origin.y - 1}, {origin.x + vd.footprint.x, mid.y}, {mid.x, origin.y + vd.footprint.y}, {origin.x - 1, mid.y}};
    const IVec2 dirs[4] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    for (int a = 0; a < 4; ++a)
        for (i32 k = 0; k < vd.village.roads; ++k) {
            const IVec2 t{starts[a].x + dirs[a].x * k, starts[a].y + dirs[a].y * k};
            if (!w.inBounds(t.x, t.y)) break;
            const Tile& tile = w.at(t.x, t.y);
            if (tile.island != island || tile.building != 0 || tile.roadOwner != 0) break;
            if (tile.terrain != Terrain::Grass && tile.terrain != Terrain::Beach && tile.terrain != Terrain::Forest) break;
            if (!placeRoad(w, t, slot)) break;
        }
    IslandCity& c = w.city(island, slot);
    for (const BuildingDef::Village::Good& g : vd.village.goods)
        if (g.sell && g.good >= 0 && static_cast<usize>(g.good) < kMaxGoods) c.stock[static_cast<usize>(g.good)] = g.limit;
    return slot;
}

namespace {
// Eine KI-Partei auf einer Insel: Slot, Geld, Profil, Startpaket, Kontor + Anleger, ggf. Schiff. 0 = nichts geaendert.
u8 setupOpponent(World& w, const SimDefs& d, u8 island, AiProfile profile, std::span<const GoodAmount> stock, u16 kontorDef,
                 u16 pierDef, bool ship, u16 shipDef) {
    if (island == 0 || island > w.islands.size()) return 0;
    if (w.islands[island - 1].settled()) return 0; // dort sitzt schon jemand
    u8 slot = 0;
    for (u8 p = 1; p <= kMaxPlayers && slot == 0; ++p)
        if (!w.player(p).active()) slot = p;
    if (slot == 0) return 0; // alle Plaetze belegt
    w.player(slot).kind = PlayerKind::Ai;
    w.player(slot).money = d.pop().startMoney;
    w.player(slot).moneyAcc = 0;
    if (!placeStartKontor(w, d.buildings, kontorDef, pierDef, island, slot)) {
        w.player(slot) = Player{}; // kein Platz: Partei wieder freigeben
        return 0;
    }
    w.aiState(slot).profile = profile;
    giveStartStock(w, island, slot, stock);
    if (ship && !placeStartShip(w, d.buildings, d.ships, shipDef, island, slot))
        log::warn("setupMatch: kein Startschiff fuer Partei {} auf Insel {}", slot, island);
    return slot;
}
} // namespace

int setupMatch(World& w, const SimDefs& d, const MatchSetup& m, u16 kontorDef, u16 pierDef) {
    if (!validPlayer(m.humanPlayer) || m.humanIsland == 0 || m.humanIsland > w.islands.size()) {
        log::error("setupMatch: Startinsel {} / Partei {} ungueltig", m.humanIsland, m.humanPlayer);
        return -1;
    }
    const std::span<const GoodAmount> stock = m.startStock.empty() ? std::span<const GoodAmount>{d.pop().startStock}
                                                                   : std::span<const GoodAmount>{m.startStock};
    // Doerfer zuerst (M21): Insel aufsteigend, eines je Insel
    std::vector<VillageSetup> villages = m.villages;
    std::stable_sort(villages.begin(), villages.end(), [](const VillageSetup& a, const VillageSetup& b) { return a.island < b.island; });
    for (usize i = 0; i < villages.size(); ++i) {
        if (i > 0 && villages[i - 1].island == villages[i].island) continue;
        if (setupVillage(w, d, villages[i].island, villages[i].def) == 0)
            log::warn("setupMatch: kein Dorf auf Insel {} (ungueltig, schon ein Dorf oder kein Platz)", villages[i].island);
    }
    w.player(m.humanPlayer).kind = PlayerKind::Human;
    if (kontorDef >= d.buildings.size() || !placeStartKontor(w, d.buildings, kontorDef, pierDef, m.humanIsland, m.humanPlayer)) {
        log::error("setupMatch: kein Startkontor auf Insel {}", m.humanIsland);
        return -1;
    }
    giveStartStock(w, m.humanIsland, m.humanPlayer, stock);
    const bool ships = m.ships && !d.ships.empty() && m.shipDef < d.ships.size();
    if (ships && !placeStartShip(w, d.buildings, d.ships, m.shipDef, m.humanIsland, m.humanPlayer))
        log::warn("setupMatch: kein Startschiff (kein Wasser am Kontor?)");

    // Gegner in Insel-Reihenfolge: deterministisch, unabhaengig davon, wie das Menue die Liste gefuellt hat.
    std::vector<OpponentSetup> opps = m.opponents;
    std::stable_sort(opps.begin(), opps.end(), [](const OpponentSetup& a, const OpponentSetup& b) { return a.island < b.island; });
    int n = 0;
    for (usize i = 0; i < opps.size(); ++i) {
        const OpponentSetup& o = opps[i];
        if (i > 0 && opps[i - 1].island == o.island) {
            log::warn("setupMatch: Insel {} doppelt als Gegner — uebersprungen", o.island);
            continue;
        }
        if (setupOpponent(w, d, o.island, o.profile, stock, kontorDef, pierDef, ships && m.aiShips, m.shipDef) == 0) {
            log::warn("setupMatch: kein Gegner auf Insel {} (ungueltig, besiedelt oder kein Platz)", o.island);
            continue;
        }
        ++n;
    }
    return n;
}

int setupOpponents(World& w, const SimDefs& d, u16 kontorDef, u16 pierDef) {
    if (!d.ai) return 0;
    AiProfile normal{};
    if (const AiDef::Preset* p = d.ai->preset("normal")) normal = p->profile;
    int n = 0;
    for (const u8 island : d.ai->opponents) {
        if (island == 0 || island > w.islands.size() || w.islands[island - 1].settled()) continue;
        bool anyFree = false;
        for (u8 p = 1; p <= kMaxPlayers; ++p) anyFree = anyFree || !w.player(p).active();
        if (!anyFree) break; // alle Plaetze belegt (wie M14)
        if (setupOpponent(w, d, island, normal, d.pop().startStock, kontorDef, pierDef, !d.ships.empty(), 0) != 0) ++n;
    }
    return n;
}

} // namespace neuland::sim
