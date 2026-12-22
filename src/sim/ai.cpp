#include "sim/ai.h"

#include "sim/deposits.h"
#include "sim/economy.h"
#include "sim/layout.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/route.h"
#include "sim/ship.h"
#include "sim/trade.h"
#include "sim/stats.h"

#include <algorithm>
#include <bit>

namespace neuland::sim {

namespace {

// The river sites of one planning round (Devlog 097): the free sites by a river in the building area of the party, best first.
// freeRiverSites looks at the ground only. Whether a road gets there and a hub serves the site shows when the mill is built;
// that is why there are several, tried in this order. Asking for a road here cost a flood over the island in every round.
// Several rules ask for the same list. Filled from the world as it was when the round began, so every rule of the round
// sees the same sites.
struct SiteCache {
    static constexpr usize kMaxSites = 8; // the first one that does not crowd a mine out is kept free
    struct Entry {
        u8 island;
        u16 def;
        std::vector<IVec2> at;
    };
    std::vector<Entry> entries;
    // Fertilities of the islands a party that sails could still settle (0 = it does not sail, or has all the colonies it may
    // have). AiRule::forGood counts them in: the kite chain is built when it is unlocked, while there is land and there are
    // tools for it, and not only once the colony stands, when the island is full of houses.
    u32 moreFertility = 0;
    const std::vector<IVec2>& rivers(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player) {
        for (const Entry& e : entries)
            if (e.island == island && e.def == def) return e.at;
        Entry e{island, def, {}};
        freeRiverSites(w, defs, def, island, player, e.at);
        if (e.at.size() > kMaxSites) e.at.resize(kMaxSites);
        entries.push_back(std::move(e));
        return entries.back().at;
    }
    IVec2 river(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player) {
        const std::vector<IVec2>& at = rivers(w, defs, def, island, player);
        return at.empty() ? IVec2{-1, -1} : at.front();
    }
};

// Arbeitsspeicher einer Planungsrunde. Thread-gebunden (THREADING.md R7); wird je Aufruf gefuellt, das
// Ergebnis haengt also nur von den Argumenten ab.
struct AiScratch {
    World sandbox;               // Kopie, auf der Folgebauten geprueft werden (Muster aus buildSettlement)
    LayoutScratch layout;
    std::vector<i32> count;      // lebende eigene Gebaeude je Def auf der gerade geplanten Insel
    std::vector<IVec2> route;
    std::vector<IVec2> bestRoute;
    std::vector<u8> islands;     // eigene Inseln dieser Runde, in Planungsreihenfolge
    std::vector<i32> goods;      // goods the home lacks: what a colony is founded for
    std::vector<i32> imports;    // goods the colony sends home on the route (Devlog 097)
    std::vector<i32> basics;     // ... those of them no extra needs (Devlog 108)
    std::vector<IRect> wantSites; // phaseExpand: sites for mine and mill the building area does not reach yet (Devlog 097)
    std::vector<IVec2> wantList;  // ... as the site searches give them
    std::vector<IVec2> hubRoute;  // routeToHub: the way to one hub
    struct HubRouteMemo {         // routeToHub: what it found for a site, for as long as one search lasts (placeInTerritory)
        u16 def = 0;
        IVec2 cand{};
        bool found = false;
        std::vector<IVec2> route;
    };
    std::vector<HubRouteMemo> hubMemo;
    usize hubMemoCount = 0; // entries in use; the routes behind them keep their memory
    bool hubMemoOn = false;
    std::vector<IVec2> siteList;  // riverWindow: the sites of a mill a road can reach
    struct ChainSite {
        u16 def;
        IVec2 origin;
        u8 island = 0;
    };
    // The hubs of one island, for the question whose ground a tile is (Devlog 097). Asked for every free tile of an island;
    // territoryCheck walks all buildings for each.
    struct HubRef {
        IVec2 origin, fp;
        i32 radius;
        u32 builtTick;
        bool own;
    };
    std::vector<HubRef> hubRefs;
    u8 hubRefsIsland = 0;
    std::vector<ChainSite> chainSites; // ground kept for the first buildings of the chains at home (Devlog 097)
    std::vector<ChainSite> millSites;  // ... and the site by the river that is kept for a mill, per island
    std::vector<i32> ownCount;   // living own buildings per def on all islands (Devlog 097: AiRule::perOwn)
    std::vector<i32> islandCount; // ... and on one island, for chainGoods
    SiteCache sites;             // river sites of this round (Devlog 097)
    // Suchfenster dieser Insel: je aktivem eigenem Hub sein Baugebiet (reachRect), sortiert nach dem
    // Alter des Hubs. Ersetzt das eine feste Fenster um das Kontor — erst damit ist ein Markthaus
    // fuer die KI etwas wert.
    struct HubWin {
        u32 builtTick = 0;
        IRect rect{};
    };
    std::vector<HubWin> hubWins;
    // Produktionsketten (Devlog 037): Fenster um den Kettenpartner der laufenden Platzsuche (je Radius aus
    // eco.chainRadii, geschnitten mit den Hub-Fenstern), und der Strassenweg, den findSpot je Kandidat misst.
    std::vector<IRect> chainWins;
    std::vector<IVec2> tmpPath;
    std::vector<IVec2> fieldSpots; // Kandidaten fuer die Felder *eines* Hofs, ringweise von innen nach aussen
    std::vector<u32> traffic;                  // phasePave: tile index per cart and road tile on its way
    std::vector<std::pair<u32, u32>> busy;     // ... counted: (carts, tile index)
};
AiScratch& scratch() {
    static thread_local AiScratch s;
    return s;
}

// Feld-Def, die zu diesem Hof gehoert (BuildingDef::fieldFor), -1 wenn keine.
i32 fieldDefFor(BuildingDefs defs, u16 farmDef) {
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].field && defs[i].fieldFor == static_cast<i32>(farmDef)) return static_cast<i32>(i);
    return -1;
}

// Kandidaten fuer die Felder eines Hofs (Devlog 041): alle Tiles im Arbeitsradius, **ringweise** von innen nach
// aussen (Chebyshev-Abstand zum Footprint), darin zeilenweise. Ring 1 um einen 2x2-Hof sind genau zwoelf Tiles —
// also exakt das, was `resource.tiles` fuer den Vollausstoss verlangt. Die KI legt damit denselben geschlossenen
// Feldkranz an, den ein Mensch von Hand zieht, statt die Felder ueber den Radius zu streuen. Deterministisch und
// ohne RNG; `limit` deckelt die Liste auf die Arbeitsgrenze der Stufe (R5, §7).
void fieldCandidates(IVec2 origin, IVec2 fp, i32 radius, u32 limit, std::vector<IVec2>& out) {
    out.clear();
    const IRect area = reachRect(origin, fp, radius);
    // Die acht Tiles, die den Footprint **4-adjazent** beruehren, kommen zuletzt: sie sind der Strassenkragen des
    // Hofs. Ein geschlossener Ring mauert ihn sonst ein — die Muehle findet dann keinen Karrenweg mehr zu ihm,
    // und jede Strasse, die am Hof vorbei will, muss aussen herum.
    for (int pass = 0; pass < 2; ++pass)
        for (i32 ring = 1; ring <= radius && out.size() < static_cast<usize>(limit); ++ring)
            for (i32 y = area.y; y < area.bottom() && out.size() < static_cast<usize>(limit); ++y)
                for (i32 x = area.x; x < area.right() && out.size() < static_cast<usize>(limit); ++x) {
                    if (footprintDistance({x, y}, {1, 1}, origin, fp) != ring) continue;
                    const bool collar = ring == 1 && (x >= origin.x && x < origin.x + fp.x) != (y >= origin.y && y < origin.y + fp.y);
                    if (collar == (pass == 0)) continue;
                    out.push_back({x, y});
                }
}

// Wie viele Tiles im Arbeitsradius eines **kuenftigen** Hofs koennten dessen Felder aufnehmen (Devlog 041)?
// Gezaehlt wird gegen die echte Bauprobe: `None` heisst "geht schon jetzt" (ein Nachbarhof derselben Def deckt
// das Tile), `NoResourceOwner` heisst "geht, sobald dieser Hof steht" — beides ist Platz. Alles andere (belegt,
// falsches Terrain, fremdes Gebiet, ausserhalb des eigenen Hub-Radius) ist keiner. Der Footprint des Hofs selbst
// zaehlt nie mit, er wird ja gleich bebaut. `need` bricht ab, sobald genug Platz gefunden ist.
i32 freeFieldTiles(const World& w, BuildingDefs defs, u16 fieldDef, IVec2 origin, IVec2 fp, i32 radius, u8 island,
                   u8 player, std::span<const u8> hubActive, i32 need) {
    const IRect area = reachRect(origin, fp, radius);
    i32 free = 0;
    for (i32 y = area.y; y < area.bottom() && free < need; ++y)
        for (i32 x = area.x; x < area.right() && free < need; ++x) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) continue;
            if (!w.inBounds(x, y) || w.at(x, y).island != island) continue; // canPlace setzt islandOut nur bei None
            ++simStats().layoutTiles;
            const PlaceError e = canPlace(w, defs, fieldDef, {x, y}, player, hubActive, false, nullptr);
            if (e == PlaceError::None || e == PlaceError::NoResourceOwner) ++free;
        }
    return free;
}

// How many trees could a workshop that lives on the forest have here (Devlog 085)? The ones nobody has claimed yet plus free
// grass around it that can be planted. Grass another workshop of the party covers does not count, its trees would go there.
i32 forestPotential(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 player) {
    const BuildingDef& d = defs[def];
    i32 n = claimableResourceTiles(w, defs, def, origin, player, 0);
    const IRect area = reachRect(origin, d.footprint, d.resource.radius);
    for (i32 y = area.y; y < area.bottom() && n < d.resource.tiles; ++y)
        for (i32 x = area.x; x < area.right() && n < d.resource.tiles; ++x) {
            if (!w.inBounds(x, y) || (x >= origin.x && x < origin.x + d.footprint.x && y >= origin.y && y < origin.y + d.footprint.y)) continue;
            const Tile& t = w.at(x, y);
            if (t.island != island || t.terrain != Terrain::Grass || t.building != 0 || t.roadOwner != 0) continue;
            if (!coveredByResourceOwner(w, defs, {x, y}, island, player, -1, terrainBit(Terrain::Forest))) ++n;
        }
    return n;
}

// Kann sich die Partei das leisten? Geld nach Abzug der Reserve, Material im Insel-Lager.
bool affordable(const World& w, const BuildingDef& d, u8 island, u8 player, i64 reserve, IVec2 origin = {-1, -1}) {
    const BuildingDef::Cost& cost = costAt(w, d, origin); // Bruecke (Devlog 029): auf dem Fluss-Tile gilt bridgeCost
    return w.player(player).money - cost.money >= reserve && hasMaterials(w, d, island, player, origin);
}

// Laesst sich `good` mit den Fruchtbarkeiten `mask` (Vereinigung ueber Inseln) ueberhaupt herstellen? Rohstoff:
// irgendeine Def mit passender (oder keiner) Fruchtbarkeit; Verarbeiter: alle Inputs herstellbar (Tiefe begrenzt).
// Dorf auf der Insel (M21), das `good` verkauft? nullptr, wenn kein Dorf oder die Ware nicht im Angebot.
const BuildingDef* villageSelling(const World& w, BuildingDefs defs, u8 island, i32 good) {
    const BuildingHandle vh = villageOf(w, defs, island);
    if (vh == 0) return nullptr;
    const BuildingDef& vd = defs[w.buildings[vh].def];
    return vd.village.find(good, true) ? &vd : nullptr;
}

bool producibleWith(BuildingDefs defs, u32 mask, i32 good, int depth = 0) {
    if (good < 0 || depth > 4) return false;
    for (const BuildingDef& d : defs) {
        if (!d.production.active() || d.production.outputGood != good) continue;
        if (d.fertilityGood >= 0 && d.fertilityGood < static_cast<i32>(kMaxGoods) && !(mask & (1u << static_cast<u32>(d.fertilityGood)))) continue;
        bool inputsOk = true;
        for (const GoodAmount& in : d.production.inputs)
            if (!producibleWith(defs, mask, in.first, depth + 1)) { inputsOk = false; break; }
        if (inputsOk) return true;
    }
    return false;
}

// Fertilities of all islands the party has a trading post on.
u32 ownFertility(const World& w, u8 player) {
    u32 mask = 0;
    for (const Island& isl : w.islands)
        if (isl.city(player).kontor != 0) mask |= isl.fertilityMask;
    return mask;
}

bool fertile(const BuildingDef& d, u32 mask) {
    return d.fertilityGood < 0 || d.fertilityGood >= static_cast<i32>(kMaxGoods) || (mask & (1u << static_cast<u32>(d.fertilityGood))) != 0;
}

// Can the party make `good` (Devlog 097, AiRule::forGood)? producibleWith, and every workshop by a river in the chain needs a
// place: `riverOk(def)` says whether it has one. Without a river in the chain this is producibleWith.
template <class F> bool makeable(BuildingDefs defs, u32 mask, i32 good, F&& riverOk, int depth = 0) {
    if (good < 0 || depth > 4) return false;
    for (usize i = 0; i < defs.size(); ++i) {
        const BuildingDef& d = defs[i];
        if (!d.production.active() || d.production.outputGood != good || !fertile(d, mask)) continue;
        if (d.river && !riverOk(static_cast<u16>(i))) continue;
        bool inputsOk = true;
        for (const GoodAmount& in : d.production.inputs)
            if (!makeable(defs, mask, in.first, riverOk, depth + 1)) { inputsOk = false; break; }
        if (inputsOk) return true;
    }
    return false;
}

bool canMake(const World& w, BuildingDefs defs, i32 good, u8 player, u8 home, SiteCache& sites) {
    return makeable(defs, ownFertility(w, player) | sites.moreFertility, good, [&](u16 def) {
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& b = w.buildings[i];
            if (b.alive && b.owner == player && b.island == home && b.def == def) return true;
        }
        return sites.river(w, defs, def, home, player).x >= 0;
    });
}

// Do the rules build a workshop for `good` there, at home or on a colony with the fertilities `mask`, and one for each of
// its inputs (Devlog 097)? Not what stands: what the list would build. That is why the cigar maker's place decides where the
// tobacco goes, and no paper mill is expected overseas.
bool rulesMake(const AiDef& ai, BuildingDefs defs, u32 mask, bool colony, i32 good, int depth = 0) {
    if (good < 0 || depth > 4) return false;
    for (const AiRule& r : ai.rules) {
        if (r.def >= defs.size() || r.expand || r.where == (colony ? AiRule::Where::Home : AiRule::Where::Colony)) continue;
        const BuildingDef& d = defs[r.def];
        if (!d.production.active() || d.production.outputGood != good || !fertile(d, mask)) continue;
        bool inputsOk = true;
        for (const GoodAmount& in : d.production.inputs)
            if (!rulesMake(ai, defs, mask, colony, in.first, depth + 1)) { inputsOk = false; break; }
        if (inputsOk) return true;
    }
    return false;
}

struct ImportQuery {
    const World& w;
    const AiDef& ai;
    BuildingDefs defs;
    u32 homeMask, colonyMask;
    u8 colony;
    bool trade;
    std::vector<i32>& out;
    void add(i32 good) {
        if (std::find(out.begin(), out.end(), good) == out.end()) out.push_back(good);
    }
    void walk(i32 good, int depth = 0) {
        if (good < 0 || good >= static_cast<i32>(kMaxGoods) || depth > 4 || rulesMake(ai, defs, homeMask, false, good)) return;
        if (rulesMake(ai, defs, colonyMask, true, good)) {
            add(good);
            return;
        }
        if (trade && villageSelling(w, defs, colony, good)) add(good);
        for (const AiRule& r : ai.rules) { // the workshop the home builds for it: what it takes comes next
            if (r.def >= defs.size() || r.expand || r.where == AiRule::Where::Colony || defs[r.def].production.outputGood != good) continue;
            for (const GoodAmount& in : defs[r.def].production.inputs) walk(in.first, depth + 1);
        }
    }
};

i64 bboxDist2(const IRect& a, const IRect& b) {
    const i64 dx = (2 * a.x + a.w) - (2 * b.x + b.w), dy = (2 * a.y + a.h) - (2 * b.y + b.h);
    return dx * dx + dy * dy;
}

// Kettenpartner (Devlog 037) fuer Def `def` auf der Insel: ein eigener lebender Betrieb, der einen Input von `def`
// erzeugt oder den Output von `def` verbraucht. `fetchOut` ist der fetchRadius des Verarbeiters in diesem Paar — nur
// bis dahin holt sein Karren direkt beim Produzenten (sim/logistics.h), also ist das der Abstand, der zaehlt.
// Gewaehlt wird der Partner mit den **wenigsten** Gebaeuden der Def `def` in diesem Radius (die zweite Muehle geht
// zum Hof ohne Muehle, der dritte Hof zur Muehle mit den wenigsten Hoefen), Tiebreak aeltester (builtTick), dann
// kleinster Handle — dieselbe Rangfolge wie territoryCheck. 0 = kein Partner (Fischer, Holzfaeller, Haus, der erste
// Hof): dann gilt die Platzwahl von M20 unveraendert. Gelesen wird der Sandkasten, damit ein in dieser Runde
// gesetztes Gebaeude schon zaehlt. Aufwand O(Partner x Gebaeude der Def) — beides kleine Teilmengen.
BuildingHandle chainPartner(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, i32& fetchOut) {
    if (def >= defs.size() || !defs[def].production.active()) return 0;
    const BuildingDef::Production& mine = defs[def].production;
    BuildingHandle best = 0;
    i32 bestCount = 0;
    u32 bestTick = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& p = w.buildings[i];
        if (!p.alive || p.owner != player || p.island != island || p.def >= defs.size()) continue;
        const BuildingDef& pd = defs[p.def];
        if (!pd.production.active()) continue;
        i32 fetch = -1;
        for (const GoodAmount& in : mine.inputs)
            if (in.first == pd.production.outputGood) fetch = std::max(fetch, defs[def].fetchRadius); // p liefert mir
        for (const GoodAmount& in : pd.production.inputs)
            if (in.first == mine.outputGood) fetch = std::max(fetch, pd.fetchRadius); // p verbraucht, was ich mache
        if (fetch < 0) continue;
        const IVec2 pfp = footprintOf(defs, p);
        i32 count = 0;
        for (usize j = 1; j < w.buildings.size(); ++j) {
            const Building& c = w.buildings[j];
            if (!c.alive || c.owner != player || c.island != island || c.def != def) continue;
            if (footprintDistance(c.origin, footprintOf(defs, c), p.origin, pfp) <= fetch) ++count;
        }
        if (best == 0 || count < bestCount || (count == bestCount && p.builtTick < bestTick)) {
            best = static_cast<BuildingHandle>(i);
            bestCount = count;
            bestTick = p.builtTick;
            fetchOut = fetch;
        }
    }
    return best;
}

} // namespace

const char* aiGoalName(AiGoal g) {
    switch (g) {
    case AiGoal::None: return "none";
    case AiGoal::Connect: return "connect";
    case AiGoal::Efficiency: return "efficiency";
    case AiGoal::Supply: return "supply";
    case AiGoal::Housing: return "housing";
    case AiGoal::Taxes: return "taxes";
    case AiGoal::Demolish: return "demolish";
    case AiGoal::Sea: return "sea";
    case AiGoal::Trade: return "trade";
    case AiGoal::Expand: return "expand";
    }
    return "?";
}

const char* aiSeaPhaseName(AiSeaPhase p) {
    switch (p) {
    case AiSeaPhase::Idle: return "idle";
    case AiSeaPhase::Loading: return "loading";
    case AiSeaPhase::Sailing: return "sailing";
    case AiSeaPhase::Founding: return "founding";
    case AiSeaPhase::Unloading: return "unloading";
    case AiSeaPhase::Colonizing: return "colonizing";
    case AiSeaPhase::Trading: return "trading";
    case AiSeaPhase::Failed: return "failed";
    }
    return "?";
}

const AiDef::Preset* AiDef::presetFor(AiProfile p) const {
    for (const Preset& pr : presets)
        if (pr.profile == p) return &pr;
    return nullptr;
}

const AiDef::Preset* AiDef::preset(std::string_view id) const {
    for (const Preset& pr : presets)
        if (pr.id == id) return &pr;
    return nullptr;
}

namespace {
// Is there a free site for the mine d on the island that a road of the party can reach (Devlog 086)? depositInReach only
// measures the distance to a hub; behind a mountain that is not enough, and the AI kept the bricks for a chain it could
// never finish. The scratch is per thread like the planner (THREADING.md), its contents never leave this call.
bool mineInReach(const World& w, BuildingDefs defs, const BuildingDef& d, u8 island, u8 player) {
    thread_local std::vector<IVec2> sites;
    thread_local LayoutScratch scratch;
    sites.clear();
    for (const Deposit& o : w.deposits)
        if (w.inBounds(o.tile.x, o.tile.y) && w.at(o.tile.x, o.tile.y).island == island) freeMineSites(w, defs, d, o, player, sites);
    return anySiteReachable(w, defs, sites, d.footprint, island, player, scratch);
}
} // namespace

namespace {
bool ruleAppliesWith(const World& w, BuildingDefs defs, const AiRule& r, u8 island, u8 player, bool homeIsland, AiProfile prof, SiteCache& sites) {
    if (r.def >= defs.size() || island == 0 || island > w.islands.size() || !validPlayer(player)) return false;
    if (static_cast<u8>(AiDef::level(prof.economy) + 1) < r.minEconomy) return false;
    if (r.where == AiRule::Where::Home && !homeIsland) return false;
    if (r.where == AiRule::Where::Colony && homeIsland) return false;
    const BuildingDef& d = defs[r.def];
    if (!unlocked(w, d, player)) return false; // not yet (Devlog 081): no failed attempt, the next rule gets its turn
    // Bread (Devlog 086): the chain waits for the first settlers. The peak stays, so it is not torn down when they decline.
    if (r.fromTier >= 0 && (r.fromTier >= static_cast<i32>(kMaxTiers) || w.player(player).peakResidents[static_cast<usize>(r.fromTier)] <= 0))
        return false;
    // Fruchtbarkeit: eine Regel fuer einen Hof (oder sein Feld) gilt nur, wo die Insel sie hat — sonst wuerde
    // place() nur NoFertility kassieren und die Regel als "gescheitert" zaehlen.
    i32 fertility = d.fertilityGood;
    if (fertility < 0 && d.field && d.fieldFor >= 0 && static_cast<usize>(d.fieldFor) < defs.size())
        fertility = defs[static_cast<usize>(d.fieldFor)].fertilityGood;
    if (fertility >= 0 && fertility < static_cast<i32>(kMaxGoods) &&
        !(w.islands[island - 1].fertilityMask & (1u << static_cast<u32>(fertility))))
        return false;
    if (r.belowGood >= 0 && r.belowGood < static_cast<i32>(kMaxGoods) &&
        w.city(island, player).stock[static_cast<usize>(r.belowGood)] >= r.belowAmount)
        return false;
    if (r.aboveGood >= 0 && r.aboveGood < static_cast<i32>(kMaxGoods) &&
        w.city(island, player).stock[static_cast<usize>(r.aboveGood)] < r.aboveAmount)
        return false;
    if (r.with >= 0) {
        bool found = false;
        for (usize i = 1; i < w.buildings.size() && !found; ++i) {
            const Building& b = w.buildings[i];
            found = b.alive && b.owner == player && b.island == island && b.def == static_cast<u16>(r.with) && b.status != WorkStatus::Exhausted;
        }
        if (!found) return false;
    }
    if (r.forMine >= 0 && !mineInReach(w, defs, defs[static_cast<usize>(r.forMine)], island, player)) return false;
    if (d.depositGood >= 0 && !mineInReach(w, defs, d, island, player)) return false;
    // Devlog 065: Betrieb mit Terrain-Ressource (Steinmetz: Berg) nur, wenn das Terrain in Reichweite des eigenen Gebiets
    // liegt — Baugebiet eines eigenen Hubs plus Ressourcenradius. Liegt der Berg weiter weg, koennte kein Bauplatz ihn
    // erreichen; die Platzsuche scheiterte jede Runde und hielte die Wachstumsphase fest (fails/failsBeforeGiveUp).
    if (r.needsResourceOnIsland && d.resource.terrainMask != 0) {
        bool found = false;
        for (usize i = 1; i < w.buildings.size() && !found; ++i) {
            const Building& h = w.buildings[i];
            if (!h.alive || h.owner != player || h.island != island || h.def >= defs.size() || !defs[h.def].hub) continue;
            const IRect area = reachRect(h.origin, footprintOf(defs, h), defs[h.def].radius + d.resource.radius);
            for (i32 y = std::max(0, area.y); y < std::min(w.size.y, area.bottom()) && !found; ++y)
                for (i32 x = std::max(0, area.x); x < std::min(w.size.x, area.right()) && !found; ++x)
                    if (w.at(x, y).island == island && (d.resource.terrainMask & terrainBit(w.at(x, y).terrain))) found = true;
        }
        if (!found) return false;
    }
    if (r.needsInputOnIsland && d.production.processor()) {
        bool found = false;
        for (usize i = 1; i < w.buildings.size() && !found; ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
            const BuildingDef::Production& p = defs[b.def].production;
            if (!p.active()) continue;
            for (const GoodAmount& in : d.production.inputs)
                if (in.first == p.outputGood) { found = true; break; }
        }
        if (!found) return false;
    }
    // Chains across the sea (Devlog 097), last because they cost the most to ask. A workshop by a river needs a site a road
    // reaches: without one the search would fail every round and hold the list, as with a stonemason without a mountain.
    if (r.forGood >= 0 && !canMake(w, defs, r.forGood, player, homeIsland ? island : homeIslandOf(w, player), sites)) return false;
    if (d.river && sites.river(w, defs, r.def, island, player).x < 0) return false;
    return true;
}

// Living own buildings per def, on one island or (island 0) on all of them.
void countOwn(const World& w, BuildingDefs defs, u8 player, u8 island, std::vector<i32>& out) {
    out.assign(defs.size(), 0);
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.owner == player && b.def < defs.size() && (island == 0 || b.island == island)) ++out[b.def];
    }
}

i32 housesOn(const World& w, BuildingDefs defs, u8 player, u8 island) {
    i32 n = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (b.alive && b.owner == player && b.island == island && b.def < defs.size() && defs[b.def].residence) ++n;
    }
    return n;
}

// How many buildings a rule wants on an island with so many houses. `ownCount`: own buildings per def on all islands.
i32 ruleTarget(const AiRule& r, i32 houses, std::span<const i32> ownCount) {
    i32 target = r.atLeast + (r.perHouses > 0 ? houses / r.perHouses : 0);
    if (r.atMost > 0) target = std::min(target, r.atMost);
    if (r.perOwnDef >= 0 && static_cast<usize>(r.perOwnDef) < ownCount.size()) target += ownCount[static_cast<usize>(r.perOwnDef)] / std::max(1, r.perOwn);
    return target;
}

// Does the party make this good on the island right now: a workshop for it that works or has some of it lying? One that only
// stands does not count (Devlog 097): a toolsmith without a smelter made no tools, and the last ones went to a second bakery.
bool madeOn(const World& w, BuildingDefs defs, u8 player, u8 island, i32 good) {
    return std::any_of(w.buildings.begin(), w.buildings.end(), [&](const Building& b) {
        return b.alive && b.owner == player && b.island == island && b.def < defs.size() && defs[b.def].production.outputGood == good &&
               (b.status == WorkStatus::Working || b.outStock > 0);
    });
}

// Is this good an extra on every tier that wants it (cigars, alcohol)? Nothing is kept back for those.
bool extraGood(const SimDefs& d, i32 good) {
    if (!d.population) return false;
    bool wanted = false;
    for (const PopulationDef::Need& n : d.pop().needs)
        for (const i32 g : n.goods)
            if (g == good) {
                if (!n.optional) return false;
                wanted = true;
            }
    return wanted;
}

// Materials a house costs, bit = good. A rule that only lacks one of these is worth waiting for (Devlog 097).
u64 houseGoods(BuildingDefs defs) {
    u64 mask = 0;
    for (const BuildingDef& d : defs)
        if (d.residence)
            for (const GoodAmount& m : d.cost.materials)
                if (m.first >= 0 && m.first < 64) mask |= u64{1} << m.first;
    return mask;
}

// The route between home and colony the party wants right now, see aiRoute in ai.h. `homeHouses` and `ownCount` as for
// ruleTarget; the colony has no houses of its own, so the home's count there. `rank` (Devlog 108): how many ships already serve
// this colony. The first one takes the material out; any other only brings the imports home, or everything would be delivered
// twice. `promised`: material the routes to other colonies take from home in this round.
// `wanted` (bit = good): what the shipyard or the next voyage waits for. Of an import one hold more, if one is free; anything else
// comes along if the colony has plenty.
TradeRoute wantedRoute(const World& w, const SimDefs& d, u8 player, u8 home, u8 colony, const Ship& ship, AiProfile prof, i32 homeHouses,
                       std::span<const i32> ownCount, SiteCache& sites, std::vector<i32>& imports, usize rank = 0,
                       std::array<i32, kMaxGoods>* promised = nullptr, u64 wanted = 0) {
    const AiDef& ai = *d.ai;
    const BuildingDefs defs = d.buildings;
    const AiExpansionDef& exp = ai.exp(prof);
    TradeRoute route;
    route.active = true;
    route.stops[0].island = home;
    route.stops[1].island = colony;
    imports.clear();
    if (d.population) {
        // What grows on another colony does not count as made at home (Devlog 108): of two alike neither would send anything
        ImportQuery q{w, ai, defs, w.islands[home - 1].fertilityMask, w.islands[colony - 1].fertilityMask, colony, exp.trade, imports};
        for (const PopulationDef::Need& need : d.pop().needs)
            for (const i32 g : need.goods) q.walk(g);
    }
    // A ship has four holds. With more imports than that, each further ship starts at another one of them.
    if (rank > 0 && !imports.empty()) std::rotate(imports.begin(), imports.begin() + static_cast<std::ptrdiff_t>(rank % imports.size()), imports.end());
    const i32 slot = ship.def < d.ships.size() ? d.ships[ship.def].slotCapacity : 0;
    i32 free = ship.def < d.ships.size() ? d.ships[ship.def].holdSlots - static_cast<i32>(imports.size()) : 0;
    std::array<bool, kMaxGoods> listed{};
    for (const i32 g : imports) {
        // The town takes fifty bales of cloth as they come, and the ship on the slip never got its eight
        const bool more = free > 0 && g < 64 && ((wanted >> g) & 1u);
        if (more) --free;
        const i32 amount = exp.routeAmount + (more ? slot : 0);
        route.stops[0].goods.push_back({g, -amount});
        route.stops[1].goods.push_back({g, amount});
        listed[static_cast<usize>(g)] = true;
    }
    // Whatever else is in the hold belongs to no list any more (a building is no longer due): it goes ashore at home, or it
    // would block a hold for good.
    auto leftovers = [&] {
        for (const HoldSlot& hs : ship.hold)
            if (hs.good >= 0 && static_cast<usize>(hs.good) < kMaxGoods && hs.amount > 0 && !listed[static_cast<usize>(hs.good)]) {
                route.stops[0].goods.push_back({hs.good, -std::max(slot, hs.amount)});
                listed[static_cast<usize>(hs.good)] = true;
            }
    };
    for (i32 g = 0; g < static_cast<i32>(kMaxGoods) && g < 64; ++g)
        if (((wanted >> g) & 1u) && !listed[static_cast<usize>(g)] && w.city(colony, player).stock[static_cast<usize>(g)] + holdTotal(ship, g) >= exp.routeAmount / 2) {
            route.stops[0].goods.push_back({g, -exp.routeAmount});
            route.stops[1].goods.push_back({g, exp.routeAmount});
            listed[static_cast<usize>(g)] = true;
        }
    if (rank > 0) {
        leftovers();
        return route;
    }
    // Out: what the buildings due on the colony cost, one of each rule, less what lies there. Wood too, even with a woodcutter
    // there: one of them does not keep up with a colony that builds a dozen farms, and at home the wood lies about by then.
    std::array<i32, kMaxGoods> need{};
    static thread_local std::vector<i32> count;
    countOwn(w, defs, player, colony, count);
    for (const AiRule& r : ai.rules) {
        if (r.expand || !ruleAppliesWith(w, defs, r, colony, player, false, prof, sites) || count[r.def] >= ruleTarget(r, homeHouses, ownCount)) continue;
        for (const GoodAmount& m : defs[r.def].cost.materials)
            if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods) need[static_cast<usize>(m.first)] += m.second;
        ++count[r.def]; // what is ordered counts as standing: two rules for one farm order one farm
    }
    // ... and what the next level of a hub there costs whose carts no longer keep up (Devlog 097). A colony that bakes and
    // weaves for a town of five hundred has a dozen workshops on a trading post with two carts, and bricks only come by ship.
    if (ai.upgrade.on && ai.upgrade.maxHubLoad > 0)
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& h = w.buildings[i];
            if (!h.alive || h.owner != player || h.island != colony || h.def >= defs.size() || !defs[h.def].hub) continue;
            const BuildingDef::Upgrade* next = nextUpgrade(defs[h.def], h.level);
            if (!next || next->carts <= cartsAt(defs[h.def], h.level) || hubCartLoad(h) < cartLoadFromPercent(ai.upgrade.maxHubLoad)) continue;
            const UpgradeError e = canUpgrade(w, defs, static_cast<BuildingHandle>(i), player);
            if (e != UpgradeError::None && e != UpgradeError::NoMaterials) continue;
            for (const GoodAmount& m : next->cost.materials)
                if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods) need[static_cast<usize>(m.first)] += m.second;
            break; // one at a time, as phaseUpgrade does it
        }
    // The home comes first: what the next building of its own chains costs (the first rule with forGood that is due) stays
    // there. A distillery overseas took the last two tools, and the paper mill at home was never built.
    std::array<i32, kMaxGoods> spare = w.city(home, player).stock;
    countOwn(w, defs, player, home, count);
    // Of a good the home makes, the next building only: all of them together held every brick at home, and the safflower farm
    // overseas got none. Of one it does not make (tools before the toolsmith works), the first building of every chain that is
    // missing, unlocked or not: bakeries and weavers of a colony took them all before the kite chain could be built at home.
    const u32 homeFertility = w.islands[home - 1].fertilityMask;
    bool first = true;
    for (const AiRule& r : ai.rules) {
        if (r.expand || r.forGood < 0 || r.where == AiRule::Where::Colony || r.def >= defs.size() || !fertile(defs[r.def], homeFertility)) continue;
        const bool missing = count[r.def] == 0 && !extraGood(d, r.forGood);
        const bool next = first && count[r.def] < ruleTarget(r, homeHouses, ownCount) && ruleAppliesWith(w, defs, r, home, player, true, prof, sites);
        if (!missing && !next) continue;
        for (const GoodAmount& m : defs[r.def].cost.materials)
            if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods && (next || !madeOn(w, defs, player, home, m.first))) spare[static_cast<usize>(m.first)] -= m.second;
        if (next) first = false;
        count[r.def] += 1 << 20; // two rules for one building keep one building
    }
    for (usize g = 0; g < kMaxGoods; ++g) {
        // What is on board already counts as spare: it was taken from home for this
        const i32 onBoard = holdTotal(ship, static_cast<i32>(g));
        const i32 missing = std::min({slot, need[g] - w.city(colony, player).stock[g], spare[g] - (promised ? (*promised)[g] : 0) + onBoard});
        if (missing <= 0 || listed[g]) continue;
        if (promised) (*promised)[g] += std::max(0, missing - onBoard);
        route.stops[0].goods.push_back({static_cast<i32>(g), missing});
        route.stops[1].goods.push_back({static_cast<i32>(g), -slot});
        listed[g] = true;
    }
    leftovers();
    return route;
}

bool sameRoute(const TradeRoute& a, const TradeRoute& b) {
    if (a.active != b.active || a.stops.size() != b.stops.size()) return false;
    for (usize k = 0; k < a.stops.size(); ++k)
        if (a.stops[k].island != b.stops[k].island || a.stops[k].goods != b.stops[k].goods || a.stops[k].waitGood != b.stops[k].waitGood ||
            a.stops[k].waitAmount != b.stops[k].waitAmount)
            return false;
    return true;
}
} // namespace

bool blockedIsland(u64 failedMask, u8 island) { return island <= 63 && (failedMask & (u64{1} << island)) != 0; }

// Fertilities a sailing party could still add with a colony, see SiteCache::moreFertility.
// An island in `failedMask` does not count while the block lasts (Devlog 102): without a colony no safflower, and a party that
// stays at home kept ground, bricks and tools for a kite chain it could not build.
u32 fertilityOverseas(const World& w, const AiExpansionDef& exp, u8 player, u64 failedMask, bool sails) {
    u32 mask = 0;
    usize own = 0;
    for (const Island& isl : w.islands) {
        if (isl.city(player).kontor != 0) ++own;
        else if (!blockedIsland(failedMask, isl.id)) mask |= isl.fertilityMask;
    }
    // Only until the first colony stands (Devlog 108): nobody plans chains for a second one, which may never come
    return sails && own == 1 && exp.maxColonies > 0 ? mask : 0;
}

bool ruleApplies(const World& w, BuildingDefs defs, const AiRule& r, u8 island, u8 player, bool homeIsland, AiProfile prof, u32 moreFertility) {
    SiteCache sites;
    sites.moreFertility = moreFertility;
    return ruleAppliesWith(w, defs, r, island, player, homeIsland, prof, sites);
}

void aiImports(const World& w, const SimDefs& d, u8 player, u8 home, u8 colony, bool trade, std::vector<i32>& out) {
    out.clear();
    if (!d.ai || !d.population || !validPlayer(player) || home == 0 || colony == 0 || colony > w.islands.size()) return;
    ImportQuery q{w, *d.ai, d.buildings, w.islands[home - 1].fertilityMask, w.islands[colony - 1].fertilityMask, colony, trade, out};
    for (const PopulationDef::Need& need : d.pop().needs)
        for (const i32 g : need.goods) q.walk(g);
}

TradeRoute aiRoute(const World& w, const SimDefs& d, u8 player, u8 home, u8 colony, u16 ship) {
    if (!d.ai || !validPlayer(player) || home == 0 || colony == 0 || colony > w.islands.size() || ship == 0 || ship > w.ships.size()) return {};
    SiteCache sites;
    const AiExpansionDef& exp = d.ai->exp(w.aiState(player).profile);
    sites.moreFertility = fertilityOverseas(w, exp, player, w.aiState(player).sea.failedMask, exp.sea);
    std::vector<i32> ownCount, imports;
    countOwn(w, d.buildings, player, 0, ownCount);
    return wantedRoute(w, d, player, home, colony, w.ships[ship - 1], w.aiState(player).profile, housesOn(w, d.buildings, player, home), ownCount, sites,
                       imports);
}

namespace {

// Eine Denkrunde einer KI-Partei. Bis zum Review 2026-09 war das *eine* Funktion (aiCommands) mit rund 900 Zeilen:
// ein Dutzend Lambdas, die sich ueber [&] zwanzig lokale Variablen teilten, und acht Phasen hintereinander. Jetzt
// sind die geteilten Werte Member, die Lambdas Methoden und die Phasen je eine Methode — gleiche Namen, gleicher
// Rechenweg, gleiche Reihenfolge (run()). Das ist bewusst ein mechanischer Umbau: jede Phase laesst sich so fuer
// sich lesen und testen, und die Golden-Hashes muessen dabei bitgleich bleiben.
struct AiRound {
    // --- Eingaben der Runde ----------------------------------------------------------------------------------
    const World& w;
    const SimDefs& d;
    const u8 player;
    AiState& st; // die Kopie in aiCommands; die Runde schreibt RNG, Ziel und See-Automat hinein
    std::vector<Command>& out;
    const AiDef& ai;
    const AiProfile prof;
    const AiEconomyDef& eco;
    const AiExpansionDef& exp;
    const BuildingDefs defs;
    AiScratch& s;
    const u8 home;
    AiPartyStats& ps;
    const i32 roadDef;
    const u16 road;
    static constexpr u16 kNoDef = 0xFFFF; // "kein Gebaeude" fuer packageAffordable (Phase 1/1b binden nur an)
    static constexpr i32 kWantFromHouses = 8; // wantedTiles: the opening is short of wood, no market house for the ore before that

    // --- Zustand der Runde, geteilt zwischen den Phasen ------------------------------------------------------
    u32 emitted = 0; // Commands dieser Runde, gegen eco.maxCommands
    // Kettenpartner der laufenden Platzsuche (Devlog 037). Setzt placeInTerritory, wenn `eco.chainRadii` nicht leer
    // ist und chainPartner einen findet; solange `on` gilt, bewertet findSpot den Transportweg zu diesem Gebaeude
    // statt der Kontornaehe. `spotDirect` merkt sich, ob der Sieger den Partner direkt per Strasse erreicht (Statistik).
    struct Chain {
        bool on = false;
        IVec2 origin{}, fp{1, 1};
        i32 fetch = 0;
    } chain;
    // Abholnot der laufenden Hub-Platzsuche (Devlog 044). Phase 2c setzt `weight` und `cap` aus der Regel,
    // bevor sie findSpot ruft; solange `weight > 0` ist, zaehlt fuer einen Hub neben dem Landgewinn auch,
    // wie viele gestaute eigene Betriebe er aus dem Transportstau holt. `cap` ist die Lagerkapazitaet je
    // Ware (einmal je Phase statt je Kandidat).
    // `minLoad` > 0 (Devlog 059): auf der Insel ist ein eigener Hub ueberlastet — dann wiegt bei der Platzwahl auch
    // jeder Betrieb, den der neue Hub ihm abnimmt (hubLoadRelief), mit demselben Gewicht.
    struct Relief {
        i32 weight = 0;
        i32 cap = 0;
        HubLoadRule load; // minLoad 0 = aus
    } relief;
    bool holdGrowth = false; // diese Runde: Phase 2c spart auf einen Entlastungs-Hub, die Wachstumsphase setzt aus (Devlog 059)
    u64 savingForHub = 0;     // bit = island: a market house is due there and only lacks material, so no more houses (Devlog 085)
    bool savingForYard = false;   // the shipyard, or the ship on its slip, lacks wood: only first buildings of a kind at home (Devlog 108)
    bool savingForColony = false; // a colony is due and only its cargo is missing: no houses and no market houses at home (Devlog 085)
    u64 upgradedForLoad = 0; // Bit = Insel-ID: dort hat Phase 2b' in dieser Runde einen ueberlasteten Hub ausgebaut (Devlog 065)
    bool spotDirect = false;
    IVec2 lastPlaced{-1, -1}; // Ursprung des zuletzt von place() gesetzten Gebaeudes (Devlog 041)
    bool crossFields = false; // this search may lead the road across own fields, see placeInTerritory (Devlog 085)
    bool mustWait = false;    // place(): there is a spot, only money, material or the budget of this round is missing
    u32 fieldsLeft = 0;       // Feldbudget der Runde: gesetzt in Phase 2, auch Phase 3 zehrt davon (Devlog 041)
    bool sails = false;       // the party goes to sea, and keeps ground and tools for it (AiExpansionDef::seaHouses)
    i32 homeHouses = 0;       // houses on the home island: a colony has none, its rules count these (Devlog 097)
    std::array<i32, kMaxGoods> reserve{}, cargoReserve{}; // what the home island keeps for the colony and the chains, see keptForLater
    bool reserveKnown = false;
    i32 spotMinEff = 0;       // findSpot: no site where the workshop gets less than this of its terrain (AiRule::minEfficiency)
    i32 wantBase = 0;         // how far the nearest of s.wantSites lies outside the reach of the nearest own hub, see wantedSites
    IRect wantNearest{};      // ... and which one that is
    u64 houseCost = 0;        // bit = good a house costs, see houseGoods
    // --- Fleet (Devlog 108) ---
    // Which ship serves which colony is written in its route and nowhere else. AiState::sea is the voyage that founds a colony,
    // made by the voyager: the first own ship without a route.
    u16 voyager = 0;              // number of the ship, 0 = none is free
    bool voyagerOrdered = false;  // it got its route in this round, the snapshot does not show it yet
    bool wantsColony = false;     // there is a reason to found one (s.goods: what for)
    bool voyagePossible = false;  // ... and an island to go to
    bool shipForColony = false;   // ... with a site, and only a ship is missing
    u32 targetMask = 0;           // fertilities a new colony adds to; 0 = it has to grow the goods all by itself
    u64 fetch = 0;                // goods the ships bring home for the shipyard and the next voyage, see wantedRoute
    bool shipFree = false, shipNeeded = false; // ships and their need this round, see shipNeed
    i32 yardAt = 0;               // handle of the shipyard, 0 = none
    std::array<i32, kMaxGoods> promised{}; // material the routes set out with this round, see wantedRoute

    // --- Werkzeuge der Phasen -------------------------------------------------------------------------------

    bool applies(const AiRule& r, u8 island) { return ruleAppliesWith(w, defs, r, island, player, island == home, prof, s.sites); }
    // How many buildings the rule wants on this island, which has `houses` of them
    i32 targetOf(const AiRule& r, u8 island, i32 houses) const { return ruleTarget(r, island == home ? houses : homeHouses, s.ownCount); }


    // Suchfenster: **je aktivem eigenem Hub sein Baugebiet**, nicht mehr ein festes Quadrat um das Kontor.
    // Bis hierher war das Fenster `kontor->origin ± eco.buildRange` (10/11) und damit sogar kleiner als der
    // Kontorradius (12) — ein Markthaus konnte die KI also gar nicht bezahlt machen, weil sie die Flaeche,
    // die es oeffnet, nie durchsucht hat. Jetzt *ist* das Fenster das Baugebiet: Kontor 12, Markthaus 10.
    //
    // Reihenfolge **aeltester Hub zuerst** (builtTick, Tiebreak Handle — dieselbe Rangfolge wie
    // territoryCheck und resolveResourceClaims): das Kontor ist immer der aelteste, die Siedlung waechst
    // also weiter von innen nach aussen, und das Markthausgebiet kommt erst dran, wenn innen nichts mehr
    // geht. `newestFirst` dreht das um — fuer die Erweiterungsphase, deren Kandidaten an der Grenze liegen.
    //
    // Damit haengt die Baugebietsgroesse an der Insel und nicht mehr an der Schwierigkeitsstufe;
    // `eco.buildRange` ist ersatzlos entfallen.
    // Bewusst **ohne** `hubActive`: ob ein Markthaus per Strasse am Kontor haengt, kostet einen kartenweiten
    // BFS (roadReach) — auf 512x512 sind das 262 144 Tiles je Denkrunde und Partei, und die Antwort waere nur
    // eine Optimierung. Im Gebiet eines abgehaengten Hubs lehnt `canPlace` ohnehin jedes Tile ab; es geht also
    // hoechstens ein Fensterbudget verloren, und Phase 1 haengt den Hub in der naechsten Runde wieder an.
    void hubWindows(u8 island, bool newestFirst) {
        s.hubWins.clear();
        const IRect isl = w.islands[island - 1].bbox;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& h = w.buildings[i];
            if (!h.alive || h.island != island || h.owner != player || h.def >= defs.size() || !defs[h.def].hub) continue;
            const IRect r = reachRect(h.origin, footprintOf(defs, h), defs[h.def].radius);
            const i32 x0 = std::max(r.x, isl.x), y0 = std::max(r.y, isl.y);
            const i32 x1 = std::min(r.right(), isl.right()), y1 = std::min(r.bottom(), isl.bottom());
            if (x1 > x0 && y1 > y0) s.hubWins.push_back({h.builtTick, {x0, y0, x1 - x0, y1 - y0}});
        }
        // Die Schleife laeuft in Handle-Reihenfolge; stable_sort nach builtTick macht daraus genau die
        // Rangfolge (builtTick, Handle) von territoryCheck. Handles werden wiederverwendet, das Alter
        // steht also nicht schon in der Reihenfolge.
        std::stable_sort(s.hubWins.begin(), s.hubWins.end(),
                         [](const AiScratch::HubWin& a, const AiScratch::HubWin& b) { return a.builtTick < b.builtTick; });
        if (newestFirst) std::reverse(s.hubWins.begin(), s.hubWins.end());
    }


    // Kettenfenster: je Radius aus eco.chainRadii das reachRect um den Partner (jeder Ursprung darin hat
    // footprintDistance <= r zum Partner), geschnitten mit jedem Hub-Fenster — ausserhalb des Baugebiets lehnt
    // canPlace ohnehin ab, die Tries waeren verschenkt. Reihenfolge: engster Radius zuerst, darin aeltester Hub
    // zuerst; leere Schnitte und Duplikate (kleiner Radius ganz in einem Hub) fallen weg.
    void chainWindows() {
        s.chainWins.clear();
        for (const i32 r : eco.chainRadii) {
            const IRect cr = reachRect(chain.origin, chain.fp, r);
            for (const AiScratch::HubWin& hw : s.hubWins) {
                const i32 x0 = std::max(cr.x, hw.rect.x), y0 = std::max(cr.y, hw.rect.y);
                const i32 x1 = std::min(cr.right(), hw.rect.right()), y1 = std::min(cr.bottom(), hw.rect.bottom());
                if (x1 <= x0 || y1 <= y0) continue;
                const IRect win{x0, y0, x1 - x0, y1 - y0};
                bool dup = false;
                for (const IRect& o : s.chainWins) dup = dup || (o.x == win.x && o.y == win.y && o.w == win.w && o.h == win.h);
                if (!dup) s.chainWins.push_back(win);
            }
        }
    }


    // Would a cart of an own hub get to this building over the road in `s.route` (Devlog 085)? Connected is not enough: the road
    // may end at a market house too far away to serve it, and carts do not drive through the houses of other hubs. Such a
    // workshop filled its buffer and stood still for good; in a chain one of them was enough to stop all the others.
    bool servedByHub(u16 def, IVec2 cand, u8 island) {
        const IVec2 fp = defs[def].footprint;
        const IVec2 from = s.route.empty() ? cand : s.route.back(), fromFp = s.route.empty() ? fp : IVec2{1, 1};
        for (usize i = 1; i < s.sandbox.buildings.size(); ++i) {
            const Building& h = s.sandbox.buildings[i];
            if (!h.alive || h.owner != player || h.island != island || h.def >= defs.size() || !defs[h.def].hub) continue;
            if (i >= s.layout.roads.hubActive.size() || !s.layout.roads.hubActive[i]) continue;
            const IVec2 hfp = footprintOf(defs, h);
            if (footprintDistance(cand, fp, h.origin, hfp) > defs[h.def].radius) continue;
            if (!s.route.empty() && footprintDistance(from, {1, 1}, h.origin, hfp) == 1 &&
                (from.x >= h.origin.x && from.x < h.origin.x + hfp.x) != (from.y >= h.origin.y && from.y < h.origin.y + hfp.y))
                return true; // the new road ends right at its door
            if (roadPath(s.sandbox, defs, from, fromFp, h.origin, hfp, island, player, s.layout.roads, s.tmpPath)) return true;
        }
        return false;
    }

    // A mine or a mill has no other place to go (Devlog 097). If the nearest road is one the carts of the hubs around cannot
    // drive to (servedByHub), it gets a road to the door of the nearest of those hubs instead, into s.route.
    bool routeToHub(u16 def, IVec2 cand, u8 island) {
        // Asked before in this search: the pass that lets roads cross fields comes to the same sites again, and the way to
        // the hub never crosses fields. Every answer is a search over the island for each hub around; five sites of a mill
        // whose road would be longer than a round may build cost 10 ms that way, in every round.
        if (s.hubMemoOn)
            for (usize i = 0; i < s.hubMemoCount; ++i) {
                const AiScratch::HubRouteMemo& m = s.hubMemo[i];
                if (m.def != def || m.cand != cand) continue;
                if (m.found) s.route = m.route;
                return m.found;
            }
        const IVec2 fp = defs[def].footprint;
        bool found = false;
        for (usize i = 1; i < s.sandbox.buildings.size(); ++i) {
            const Building& h = s.sandbox.buildings[i];
            if (!h.alive || h.owner != player || h.island != island || h.def >= defs.size() || !defs[h.def].hub) continue;
            if (i >= s.layout.roads.hubActive.size() || !s.layout.roads.hubActive[i]) continue;
            const IVec2 hfp = footprintOf(defs, h);
            if (footprintDistance(cand, fp, h.origin, hfp) > defs[h.def].radius) continue;
            if (!findRoadRouteToHub(s.sandbox, defs, road, cand, fp, {h.origin.x, h.origin.y, hfp.x, hfp.y}, island, player, s.layout, s.hubRoute)) continue;
            if (found && s.hubRoute.size() >= s.route.size()) continue;
            s.route = s.hubRoute;
            found = true;
        }
        if (s.hubMemoOn) {
            if (s.hubMemoCount == s.hubMemo.size()) s.hubMemo.emplace_back();
            AiScratch::HubRouteMemo& m = s.hubMemo[s.hubMemoCount++];
            m.def = def;
            m.cand = cand;
            m.found = found;
            m.route.clear();
            if (found) m.route = s.route;
        }
        return found;
    }

    // A mine only goes beside a deposit: look there instead of throwing dice over the whole island (Devlog 085).
    void depositWindows(u16 def, u8 island) {
        s.chainWins.clear();
        const BuildingDef& bd = defs[def];
        for (const Deposit& o : s.sandbox.deposits) {
            if (o.good != bd.depositGood || o.amount <= 0 || s.sandbox.at(o.tile.x, o.tile.y).island != island) continue;
            const IRect r = reachRect(o.tile, {1, 1}, std::max(bd.footprint.x, bd.footprint.y));
            const i32 x0 = std::max(r.x, 0), y0 = std::max(r.y, 0);
            const i32 x1 = std::min(r.right(), w.size.x), y1 = std::min(r.bottom(), w.size.y);
            if (x1 > x0 && y1 > y0) s.chainWins.push_back({x0, y0, x1 - x0, y1 - y0});
        }
    }

    // A workshop by a river goes on the site that is kept free for it and nowhere else (Devlog 097), a shipyard on the coast.
    void sitedWindows(u16 def, u8 island) {
        s.chainWins.clear();
        // The site that is kept first, then the others, best first. Only those a road can reach at all: one flood here, where
        // a search that finds no way would flood the island once for every site. A site may still fail: in reach of a hub
        // whose carts cannot get there by road (servedByHub).
        s.siteList.clear();
        for (const AiScratch::ChainSite& c : s.millSites)
            if (c.def == def && c.island == island) s.siteList.push_back(c.origin);
        if (defs[def].river)
            for (const IVec2 at : s.sites.rivers(w, defs, def, island, player))
                if (std::find(s.siteList.begin(), s.siteList.end(), at) == s.siteList.end()) s.siteList.push_back(at);
        if (defs[def].production.ship >= 0) { // a shipyard: the coast near the trading post (Devlog 108)
            const Building* kontor = w.building(w.city(island, player).kontor);
            freeSeaSites(w, defs, def, island, player, kontor ? kontor->origin : IVec2{0, 0}, 4 * SiteCache::kMaxSites, s.siteList);
        }
        keepReachableSites(s.sandbox, defs, s.siteList, defs[def].footprint, island, player, s.layout);
        if (s.siteList.size() > SiteCache::kMaxSites) s.siteList.resize(SiteCache::kMaxSites);
        for (const IVec2 at : s.siteList) s.chainWins.push_back({at.x, at.y, 1, 1});
    }

    // Bauplatz suchen — mit Qualitaet (M20): `spotSamples` gueltige Kandidaten ab zufaelligem Offset einsammeln
    // (jeder weitere ab dem Tile hinter dem letzten Treffer, wie buildSettlement) und den mit dem kuerzesten
    // Strassenweg nehmen, Tiebreak Chebyshev-Abstand zum Kontor der Insel. `spotSamples 1` ist der erste
    // Treffer, bitgleich zu M14. `resourceCheck` verwirft Plaetze, an denen der Betrieb weniger als `minEfficiency` der Regel
    // haette. Without it (the easy AI) a site still needs some of its terrain (Devlog 099): in rene3 the easy AI had put its
    // stonemason by its market houses, far from any mountain, and it never tears anything down. That was the case in 337 of
    // 420 stonemasons of the easy AI over the measured runs. It still takes poor sites, just no empty ones.
    //
    // Hoefe (Devlog 041): fuer eine Def mit Feldern (`resource.buildingDefs`) greift `resourceCheck` bewusst nicht —
    // ein Hof hat ohne seine Felder immer 0. Stattdessen entscheidet mit `fieldRoom` die **freie Feldflaeche** vor
    // jedem anderen Kriterium. Kein hartes Verbot: hat kein Kandidat Platz, gewinnt der beste unter ihnen — sonst
    // friert eine zugebaute Insel die Partei ein (Lehre aus keepForest). Die *Zahl* der Kandidaten bleibt
    // `spotSamples`; damit wirkt der Knopf erst ab "normal", und die Ketten-Platzwahl bleibt unverschoben.
    bool findSpot(u16 def, u8 island, IRect win, bool withRoads, IVec2& origin, u32 tries) {
        const auto winCells = static_cast<u32>(win.w) * static_cast<u32>(win.h);
        if (winCells == 0) return false;
        u32 offset = static_cast<u32>(st.rng.next() % winCells); // sonst waechst jede Siedlung von links oben
        const bool farmSpot = eco.fieldRoom && withRoads && !defs[def].resource.buildingDefs.empty();
        const i32 farmField = farmSpot ? fieldDefFor(defs, def) : -1;
        const i32 farmNeed = farmField >= 0 ? (defs[def].resource.tiles * eco.fieldTarget + 99) / 100 : 0;
        const u8 samples = withRoads ? std::max<u8>(1, eco.spotSamples) : u8{1};
        const Building* kontor = w.building(w.city(island, player).kontor);
        const IVec2 kOrigin = kontor ? kontor->origin : IVec2{win.x, win.y};
        const IVec2 kFp = kontor && kontor->def < defs.size() ? footprintOf(defs, *kontor) : IVec2{1, 1};
        bool found = false, bestDirect = false;
        IVec2 first{-1, -1};
        i64 bestScore = 0;
        const bool forestSpot = withRoads && (defs[def].resource.terrainMask & terrainBit(Terrain::Forest)) != 0;
        const u32 maxCalls = static_cast<u32>(samples) * 2 + (forestSpot ? 4 : 0); // resourceCheck-Verwerfungen begrenzen die Arbeit
        for (u32 calls = 0, taken = 0; calls < maxCalls && taken < samples; ++calls) {
            IVec2 cand{};
            // Rodung (Devlog 027): findBuildSpot nimmt Wald nur, wenn es ohne ihn keinen Platz gibt; mit keepForest bleibt
            // Wald stehen, der einen eigenen Holzfaeller speist — die leichte KI rodet ihn zu und pflanzt spaeter nach.
            // `keepForest` gilt **nicht** fuer Hubs: ein Markthaus, dessen ganzer Zweck die Grenzverschiebung ist,
            // darf den Wald eines eigenen Holzfaellers roden. Sonst friert eine zugebaute Insel die Partei ein —
            // rene22, Insel 3: alle 9 verbliebenen Bauplaetze lagen auf eigenem Holzfaellerwald, die normale KI
            // verwarf sie ausnahmslos und baute gar nichts mehr. Die Kaskade in findBuildSpot probiert ohnehin erst
            // jeden waldfreien Platz; gerodet wird nur, wenn es keinen anderen gibt. Nor does it hold for a mine, which has
            // no other place than the one beside its ore, or for a mill on its site by the river.
            if (!findBuildSpot(s.sandbox, defs, def, island, player, win, offset, tries, withRoads, road,
                               s.layout, cand, s.route, eco.keepForest && !defs[def].hub && defs[def].depositGood < 0 && !defs[def].river, crossFields))
                break;
            // Once round: from here on the search gives the same candidates again. Counted from the first one it gave, taken
            // or not (Devlog 097): a window with a single site that is turned down below was searched `maxCalls` times, each
            // time with its road, and a mill that found no place on five sites cost 10 ms a round.
            if (cand == first) break;
            if (first.x < 0) first = cand;
            offset = static_cast<u32>((cand.y - win.y) * win.w + (cand.x - win.x)) + 1;
            // Nur Terrain-Ressourcen (Wald, Wasser): ein Hof hat ohne seine Felder immer 0 und bekommt sie erst danach.
            // Without resourceCheck a forest workshop is left to forestPotential below: it may stand on a meadow it plants up.
            if (defs[def].resource.terrainMask != 0 && (eco.resourceCheck || (defs[def].resource.terrainMask & terrainBit(Terrain::Forest)) == 0) &&
                resourceEfficiency(s.sandbox, defs, def, cand, player) <= static_cast<u8>(eco.resourceCheck ? std::clamp(spotMinEff - 1, 0, 100) : 0))
                continue;
            // A woodcutter that can never get half its trees is no woodcutter (Devlog 085): some of the easy AI's stood on a
            // beach, delivered nothing, and with the first wood spent the whole settlement stood still.
            const i32 trees = forestSpot ? forestPotential(s.sandbox, defs, def, cand, island, player) : 0;
            if (forestSpot && trees * 2 < defs[def].resource.tiles) continue;
            if (withRoads && !defs[def].hub && !servedByHub(def, cand, island) &&
                !((defs[def].depositGood >= 0 || defs[def].river) && routeToHub(def, cand, island)))
                continue;
            ++taken;
            ++ps.spotSamples;
            // Bewertung: kurzer Weg zuerst. Der zweite Summand entscheidet unter gleich langen Wegen und
            // bleibt immer unter 1000, damit er den ersten nie ueberstimmt.
            //  - normal: Chebyshev-Abstand zum Kontor, klein ist gut (kompakte Siedlung).
            //  - Hub (Markthaus): **Landgewinn**, gross ist gut. Ein Gebaeude, dessen Zweck die
            //    Grenzverschiebung ist, gehoert an den Rand — die Kontornaehe waere hier genau falsch.
            //    hubGain zaehlt hoechstens (2*radius + fp)^2 Tiles, bei Radius 10 also 484 < 1000.
            i64 score = 0;
            bool direct = false;
            if (defs[def].hub) {
                // Hub (Markthaus, Devlog 037): Landgewinn und Strassenlaenge in **einer** Waehrung — ein neues
                // Strassentile wiegt 20 Tiles Bauland. Bis dahin stand der Weg mit Faktor 1000 vorn, und ein einziges
                // gespartes Strassentile schlug 100 Tiles Land: die normale KI setzte ihr erstes Markthaus fuer
                // Gewinn 57 statt 166, die Insel war mit 11 Haeusern "ausgereizt", und die Wachstumsphase stand.
                i64 worth = hubGain(s.sandbox, defs, def, cand, island, s.layout.roads.hubActive);
                // Abholnot in derselben Waehrung (Devlog 044): ein aus dem Stau geholter Betrieb wiegt
                // `reliefWeight` Tiles Bauland. Nur in Phase 2c gesetzt, sonst 0 und damit wirkungslos.
                if (relief.weight > 0)
                    worth += static_cast<i64>(relief.weight) *
                             hubRelief(s.sandbox, defs, def, cand, island, player, s.layout.roads.reach, relief.cap);
                if (relief.weight > 0 && relief.load.minLoad > 0)
                    worth += static_cast<i64>(relief.weight) * hubLoadRelief(s.sandbox, defs, def, cand, island, player, s.layout.roads.reach,
                                                                              s.layout.roads.hubActive, relief.load);
                // Devlog 097: every tile nearer to the ore or the river the area does not reach yet weighs like a jammed workshop
                if (!s.wantSites.empty()) worth += static_cast<i64>(std::max(20, relief.weight)) * std::max(0, wantBase - wantDistance(cand, def));
                score = static_cast<i64>(s.route.size()) * 20 - worth;
            } else {
            i64 primary = static_cast<i64>(s.route.size());
            i64 tie = footprintDistance(cand, defs[def].footprint, kOrigin, kFp);
            if (chain.on) {
                // Produktionskette (Devlog 037): erstes Kriterium ist der **Transportweg** zum Partner, so wie ihn der
                // Karren faehrt — die neue Strasse plus der bestehende Strassenweg von ihrem Ende zum Partner. Den
                // misst roadPath ab dem letzten Routen-Tile (Pseudo-Footprint 1x1; Route leer: ab dem Kandidaten selbst),
                // nur ueber erreichbare eigene Strassen und nicht durch Hub-Footprints — exakt die Karrenlogik. Kein Weg
                // oder Partner ausserhalb des fetchRadius heisst "geht ueber das Lager": Strafe 200 plus Luftlinie, damit
                // unter solchen Plaetzen wenigstens der naechste gewinnt. Kontornaehe und neue Strassen werden zum Tiebreak.
                const IVec2 fp = defs[def].footprint;
                const i32 cheb = footprintDistance(cand, fp, chain.origin, chain.fp);
                const IVec2 fromO = s.route.empty() ? cand : s.route.back();
                const IVec2 fromFp = s.route.empty() ? fp : IVec2{1, 1};
                if (cheb <= chain.fetch &&
                    roadPath(s.sandbox, defs, fromO, fromFp, chain.origin, chain.fp, island, player, s.layout.roads, s.tmpPath)) {
                    primary += static_cast<i64>(s.tmpPath.size());
                    direct = true;
                } else {
                    primary += 200 + cheb;
                }
                tie = std::min<i64>(999, static_cast<i64>(s.route.size()) * 20 + tie);
            }
            score = primary * 1000 + tie;
            // Hof (Devlog 041): fehlende Feldflaeche schlaegt alles andere. `primary * 1000 + tie` bleibt unter
            // einer Million, ein Kandidat mit Platz gewinnt also immer gegen jeden ohne — aber nur unter denen,
            // die die Suche ohnehin gefunden hat.
            if (farmField >= 0) {
                const i32 free = freeFieldTiles(s.sandbox, defs, static_cast<u16>(farmField), cand, defs[def].footprint,
                                                defs[def].resource.radius, island, player, s.layout.roads.hubActive, farmNeed);
                score += static_cast<i64>(std::max(0, farmNeed - free)) * 1'000'000;
            }
            if (forestSpot) score += static_cast<i64>(std::max(0, defs[def].resource.tiles - trees)) * 1'000'000;
            }
            if (!found || score < bestScore) {
                found = true;
                bestScore = score;
                bestDirect = direct;
                origin = cand;
                s.bestRoute = s.route;
            }
        }
        if (found) {
            s.route = s.bestRoute;
            spotDirect = bestDirect;
        }
        return found;
    }


    // Kostet das **Paket** aus Gebaeude und Strassenweg mehr, als Partei und Insel hergeben? Eine Bruecke
    // kostet Holz (Devlog 029, bridgeCost), eine Strasse nur Geld. `payCost` klemmt das Insel-Lager bei 0, der
    // Sandkasten merkt einen Fehlbetrag also nicht — in der echten Welt lehnt canPlace das Bruecken-Tile mangels
    // Material ab, und uebrig bleibt ein Gebaeude mit einer Strasse, die am Ufer endet (rene22, Insel 5).
    // Deshalb wird das ganze Paket **vorher** gerechnet: entweder alles oder gar nichts. Gerechnet wird gegen den
    // Sandkasten, damit frueher Gebautes derselben Runde mitzaehlt.
    // `def >= defs.size()` (kNoDef) heisst "nur der Weg" — Phase 1 und 1b binden an, ohne etwas zu bauen.
    bool packageAffordable(u16 def, IVec2 origin, u8 island, bool withRoads) {
        std::array<i32, kMaxGoods> need{};
        auto add = [&](const BuildingDef::Cost& c, i64& money) {
            money += c.money;
            for (const GoodAmount& m : c.materials)
                if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods) need[static_cast<usize>(m.first)] += m.second;
        };
        i64 money = 0;
        if (def < defs.size()) add(costAt(s.sandbox, defs[def], origin), money);
        if (withRoads && road < defs.size())
            for (const IVec2 t : s.route) add(costAt(s.sandbox, defs[road], t), money);
        if (s.sandbox.player(player).money - money < eco.reserveMoney) return false;
        const IslandCity& city = s.sandbox.city(island, player);
        for (usize g = 0; g < kMaxGoods; ++g)
            if (need[g] > city.stock[g]) return false;
        return true;
    }


    // May this round still give `needed` commands that belong together? A building whose road alone is longer than the
    // budget gets a round to itself (Devlog 085): the easy AI gives 8 commands a round and never built a second house
    // when the nearest spot was 14 tiles away.
    bool fitsRound(usize needed) const { return emitted + needed <= eco.maxCommands || (emitted == 0 && lastResort() && needed <= eco.maxPackage); }
    bool lastResort() const { return st.goal != AiGoal::Expand && st.fails >= eco.lastResortAfter; }

    // Commands for the road in `s.route`: a tile with a field takes two, the field has to go first.
    usize routeCommands() const {
        usize n = s.route.size();
        for (const IVec2 t : s.route) n += ownFieldAt(s.sandbox, defs, t, player) ? 1 : 0;
        return n;
    }

    // Is the material of this island meant for something bigger than the next house?
    bool savesMaterial(u8 island) const { return (savingForColony && island == home) || (island < 64 && ((savingForHub >> island) & 1u)); }

    // Is there an island left that would give the party something it does not have, a fertility or a village that sells?
    bool colonyWorthwhile() const {
        if ((s.sites.moreFertility & ~ownFertility(w, player)) != 0) return true;
        if (!exp.trade) return false;
        for (const Island& isl : w.islands) {
            if (isl.city(player).kontor != 0 || blockedIsland(st.sea.failedMask, isl.id)) continue;
            for (i32 g = 0; g < static_cast<i32>(kMaxGoods); ++g)
                if (villageSelling(w, defs, isl.id, g)) return true;
        }
        return false;
    }

    // An island as the place for a colony, and what counts for it in this order (Devlog 103): how many of the missing goods
    // (s.goods) it brings, how few other parties live there, new fertilities and a village that sells, the way from home.
    struct ColonyTarget {
        u8 island = 0; // 0 = none
        i32 covered = 0, parties = 0;
        int score = 0;
        i64 dist = 0;
        bool operator>(const ColonyTarget& o) const {
            if (covered != o.covered) return covered > o.covered;
            if (parties != o.parties) return parties < o.parties;
            if (score != o.score) return score > o.score;
            return dist < o.dist;
        }
    };
    ColonyTarget colonyTarget(const Island& isl, u32 ownMask) const {
        ColonyTarget t;
        bool sells = false;
        for (const i32 g : s.goods) {
            const bool village = exp.trade && villageSelling(w, defs, isl.id, g); // M21: buying instead of growing
            sells = sells || village;
            t.covered += village || producibleWith(defs, ownMask | isl.fertilityMask, g) ? 1 : 0;
        }
        // Trading posts anybody can see, nobody's plans: World::ai of the others stays unread. The person counts like an AI.
        for (u8 p = 1; p <= kMaxPlayers; ++p)
            t.parties += p != player && w.player(p).economic() && isl.city(p).kontor != 0 ? 1 : 0;
        t.score = std::popcount(isl.fertilityMask & ~ownMask) + (sells ? 100 : 0);
        t.dist = bboxDist2(isl.bbox, w.islands[home - 1].bbox);
        if (t.covered > 0) t.island = isl.id;
        return t;
    }
    // The best island without an own trading post that is not blocked, the smallest id among equals. Until Devlog 102 nobody
    // asked who lived there: two AIs took the same island with a third one empty, in 49 of 60 games on the large map.
    ColonyTarget pickColony(u32 ownMask) const {
        ColonyTarget best;
        for (const Island& isl : w.islands) {
            if (isl.id == 0 || isl.city(player).kontor != 0 || blockedIsland(st.sea.failedMask, isl.id)) continue;
            if (const ColonyTarget t = colonyTarget(isl, ownMask); t.island != 0 && (best.island == 0 || t > best)) best = t;
        }
        return best;
    }

    // What the ship that founds the next colony has on board of a good, with what this round loads
    i32 loaded(i32 good) const { return voyager != 0 ? holdTotal(s.sandbox.ships[voyager - 1], good) : 0; }

    // Would this cost cut into what the home island keeps for later, in a good nobody on the island makes? Wood grows back, but
    // without the last tools there is no trading post overseas, so a second workshop has to go without them (Devlog 085).
    // Since Devlog 097 the same holds for the chains across the sea: one building of every rule with forGood that does not
    // stand yet, from the start and long before the colony makes it possible. With 20 tools to begin with, three bakeries and
    // two weavers left two for a kite chain that takes six, and the mine that makes new ones may be an hour away.
    bool keptForLater(const BuildingDef::Cost& cost, u8 island, bool forChain) {
        if (!sails || island != home) return false;
        if (!reserveKnown) {
            reserveKnown = true;
            cargoReserve.fill(0);
            // Only while there is somewhere to go, and less what is on board already (Devlog 102)
            // For a second one only while there is a reason (Devlog 108)
            if (s.islands.size() <= exp.maxColonies && (s.islands.size() == 1 ? colonyWorthwhile() : wantsColony && voyagePossible))
                for (const GoodAmount& c : exp.cargo)
                    if (c.first >= 0 && static_cast<usize>(c.first) < kMaxGoods)
                        cargoReserve[static_cast<usize>(c.first)] += std::max(0, c.second - loaded(c.first));
            reserve = cargoReserve;
            countOwn(w, defs, player, home, s.islandCount);
            for (const AiRule& r : ai.rules) {
                if (r.forGood < 0 || r.expand || r.where == AiRule::Where::Colony || s.islandCount[r.def] > 0 || extraGood(r.forGood)) continue;
                // By fertility alone, not canMake: that wants a site by the river, which a market house may only open later
                if (!producibleWith(defs, ownFertility(w, player) | s.sites.moreFertility, r.forGood)) continue;
                for (const GoodAmount& m : defs[r.def].cost.materials)
                    if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods) reserve[static_cast<usize>(m.first)] += m.second;
                s.islandCount[r.def] = 1; // two rules for one building keep one building
            }
        }
        // A building of the chains itself leaves the cargo alone and nothing else: without the colony the chain is worth nothing
        const std::array<i32, kMaxGoods>& keep = forChain ? cargoReserve : reserve;
        for (const GoodAmount& m : cost.materials) {
            if (m.first < 0 || static_cast<usize>(m.first) >= kMaxGoods) continue;
            if (s.sandbox.city(island, player).stock[static_cast<usize>(m.first)] - m.second >= keep[static_cast<usize>(m.first)]) continue;
            if (!madeOn(w, defs, player, island, m.first)) return true;
        }
        return false;
    }

    bool extraGood(i32 good) const { return sim::extraGood(d, good); }

    // What the home island has and the building area does not reach (Devlog 097): a site for a mine that does not stand, a site
    // by the river for a mill. Market houses are set down for land, and on one map in five the land they opened never got as
    // far as the deposit: no tools, and with them no kite chain and no second weaver. While something is wanted, a hub may
    // come that brings it into reach, whatever the houses say (phaseExpand). Measured to the *site*, not to the ore: on the
    // default map the deposit lay inside the radius of a market house and the only place for the mine two tiles outside it.
    void wantedSites(u8 island) {
        s.wantSites.clear();
        wantBase = 0;
        if (island != home) return;
        countOwn(w, defs, player, island, s.islandCount);
        for (const AiRule& r : ai.rules) {
            if (r.expand || r.where == AiRule::Where::Colony || r.def >= defs.size() || s.islandCount[r.def] > 0) continue;
            const BuildingDef& bd = defs[r.def];
            // Before it is unlocked too, once the town has a few houses: by then the way there may be built over
            if ((bd.depositGood < 0 && !bd.river) || static_cast<u8>(AiDef::level(prof.economy) + 1) < r.minEconomy ||
                (!unlocked(w, bd, player) && homeHouses < kWantFromHouses))
                continue;
            s.islandCount[r.def] = 1; // once per building, whatever the number of its rules
            s.wantList.clear();
            if (bd.depositGood >= 0) {
                if (mineInReach(w, defs, bd, island, player)) continue;
                for (const Deposit& o : w.deposits)
                    if (o.good == bd.depositGood && o.amount > 0 && w.inBounds(o.tile.x, o.tile.y) && w.at(o.tile.x, o.tile.y).island == island)
                        freeMineSites(w, defs, bd, o, 0, s.wantList);
            } else if (sails && s.sites.rivers(w, defs, r.def, island, player).empty()) {
                freeRiverSites(w, defs, r.def, island, 0, s.wantList); // best first, wherever on the island
                if (s.wantList.size() > SiteCache::kMaxSites) s.wantList.resize(SiteCache::kMaxSites);
            }
            for (const IVec2 at : s.wantList) s.wantSites.push_back({at.x, at.y, bd.footprint.x, bd.footprint.y});
        }
        if (s.wantSites.empty()) return;
        wantBase = 1 << 20;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& h = w.buildings[i];
            if (!h.alive || h.owner != player || h.island != island || h.def >= defs.size() || !defs[h.def].hub) continue;
            for (const IRect& site : s.wantSites) {
                const i32 dist = std::max(0, footprintDistance({site.x, site.y}, {site.w, site.h}, h.origin, footprintOf(defs, h)) - defs[h.def].radius);
                if (dist >= wantBase) continue;
                wantBase = dist;
                wantNearest = site;
            }
        }
        if (wantBase <= 0 || wantBase == 1 << 20) s.wantSites.clear(); // in reach as the crow flies: more land does not help
    }

    // How far the nearest wanted site lies outside the building area a hub of this def would have at `origin`, 0 = inside.
    i32 wantDistance(IVec2 origin, u16 def) const {
        i32 best = 1 << 20;
        for (const IRect& site : s.wantSites)
            best = std::min(best, std::max(0, footprintDistance({site.x, site.y}, {site.w, site.h}, origin, defs[def].footprint) - defs[def].radius));
        return best;
    }

    // Is this ground the party's to build on: is the oldest hub that covers it one of its own (territoryCheck)? Hubs as they
    // stood when the round began, with or without a road: for counting land and keeping sites that is near enough.
    bool ownGround(u8 island, IVec2 origin, IVec2 fp) {
        if (s.hubRefsIsland != island) {
            s.hubRefsIsland = island;
            s.hubRefs.clear();
            for (usize i = 1; i < w.buildings.size(); ++i) {
                const Building& h = w.buildings[i];
                if (h.alive && h.island == island && h.def < defs.size() && defs[h.def].hub)
                    s.hubRefs.push_back({h.origin, footprintOf(defs, h), defs[h.def].radius, h.builtTick, h.owner == player});
            }
        }
        const AiScratch::HubRef* oldest = nullptr; // the list is in handle order, so the first of equal age wins as in territoryCheck
        for (const AiScratch::HubRef& h : s.hubRefs)
            if (footprintDistance(origin, fp, h.origin, h.fp) <= h.radius && (!oldest || h.builtTick < oldest->builtTick)) oldest = &h;
        return oldest && oldest->own;
    }

    // Free grass in the building area of the party on this island, counted up to `enough` (Devlog 097): the land that is left
    // for houses and workshops. Forest does not count, a normal AI does not build on that of its own woodcutters.
    i32 freeGrass(u8 island, i32 enough) {
        const IRect box = w.islands[island - 1].bbox;
        i32 n = 0;
        for (i32 y = box.y; y < box.bottom() && n < enough; ++y)
            for (i32 x = box.x; x < box.right() && n < enough; ++x) {
                if (!s.sandbox.inBounds(x, y)) continue;
                const Tile& t = s.sandbox.at(x, y);
                if (t.island != island || t.terrain != Terrain::Grass || t.building != 0 || t.roadOwner != 0) continue;
                if (ownGround(island, {x, y}, {1, 1})) ++n;
            }
        return n;
    }

    // Does the list still want a building on this island?
    bool anythingDue(u8 island) {
        countOwn(w, defs, player, island, s.islandCount);
        const i32 houses = island == home ? homeHouses : 0;
        for (const AiRule& r : ai.rules)
            if (!r.expand && s.islandCount[r.def] < targetOf(r, island, houses) && applies(r, island)) return true;
        return false;
    }

    // Lay the road in `s.route`, in the sandbox and as commands.
    void layRoute(u8 island) {
        for (const IVec2 t : s.route) {
            if (ownFieldAt(s.sandbox, defs, t, player)) {
                demolish(s.sandbox, defs, s.sandbox.at(t.x, t.y).building);
                out.push_back(Demolish{t});
                ++emitted;
            }
            placeRoad(s.sandbox, t, player);
            payCost(s.sandbox, defs[static_cast<usize>(road)], island, player, t);
            out.push_back(PlaceBuilding{road, t});
            ++emitted;
        }
    }

    // Ein Gebaeude setzen: im Sandkasten pruefen und buchen, damit die naechste Entscheidung derselben
    // Runde den Platz und die Kosten schon sieht. Nach aussen geht nur der Command.
    // Gebaeude und Strassenweg sind ein *Paket*: passt der Weg nicht mehr ins Command-Budget, wird gar nicht
    // gebaut. Sonst stuende der Betrieb da und der halbe Weg dazu — Status NoRoad, und die naechste Runde
    // faengt von vorn an.
    bool place(u16 def, u8 island, IRect win, bool withRoads, u32 tries) {
        if (emitted >= eco.maxCommands || def >= defs.size()) return false;
        if (!affordable(s.sandbox, defs[def], island, player, eco.reserveMoney)) return false;
        IVec2 origin{};
        if (!findSpot(def, island, win, withRoads, origin, tries)) return false;
        const usize needed = 1 + (withRoads ? routeCommands() : 0);
        if (!fitsRound(needed)) {
            mustWait = mustWait || needed <= std::max(eco.maxCommands, eco.maxPackage);
            return false;
        }
        if (!packageAffordable(def, origin, island, withRoads)) { // ganzer Weg bezahlt oder gar nicht
            mustWait = true;
            return false;
        }
        placeAny(s.sandbox, defs, def, origin, island, player);
        payCost(s.sandbox, defs[def], island, player, origin);
        out.push_back(PlaceBuilding{def, origin});
        lastPlaced = origin; // Devlog 041: die Wachstumsphase haengt dem neuen Hof gleich seine Felder an
        ++emitted;
        if (withRoads) layRoute(island);
        return true;
    }


    // Ein Feld setzen (Devlog 041): der naechste Kandidat aus `s.fieldSpots` ab `cursor`, den `canPlace` nimmt.
    // Bewusst **ohne** findSpot/findBuildSpot — das ruft je Feld einen kartenweiten roadReach-BFS und sucht ab
    // zufaelligem Offset. Felder brauchen aber weder Strasse noch Abstand (sim/layout.cpp), und gestreute Felder
    // sind kein Ziel: die Liste steht ringweise um den Hof. Der Cursor macht das Fuellen eines Hofs zu **einem**
    // Durchlauf durch die Liste statt zu einem je Feld. Kein Strassenpaket, also auch kein packageAffordable.
    //
    // Rodung (Devlog 027) gilt hier genauso wie in findBuildSpot: `allowForest` false ist der erste Durchgang,
    // der Wald stehen laesst; nur wenn er nichts findet, kommt der zweite. `keepForest` schont dabei den Wald
    // eines eigenen Holzfaellers — sonst brennt jeder Hof den Radius seines Nachbarn nieder.
    bool placeField(u16 def, u8 island, usize& cursor, bool allowForest) {
        if (def >= defs.size() || !affordable(s.sandbox, defs[def], island, player, eco.reserveMoney)) return false;
        for (; cursor < s.fieldSpots.size(); ++cursor) {
            const IVec2 t = s.fieldSpots[cursor];
            if (s.layout.keptFree(t, {1, 1}, 0, def, defs[def].fieldFor)) continue;
            ++simStats().layoutTiles; // Arbeitseinheiten wie findBuildSpot (R5, §7)
            if (footprintHasTerrain(s.sandbox, t, {1, 1}, Terrain::Forest)) {
                if (!allowForest) continue;
                if (eco.keepForest && footprintOnOwnForest(s.sandbox, defs, t, {1, 1}, island, player)) {
                    ++simStats().forestSpared;
                    continue;
                }
            }
            u8 isl = 0;
            if (canPlace(s.sandbox, defs, def, t, player, s.layout.roads.hubActive, false, &isl) != PlaceError::None ||
                isl != island)
                continue;
            if (!placeAny(s.sandbox, defs, def, t, island, player)) continue; // Handle-Raum voll
            payCost(s.sandbox, defs[def], island, player, t);
            out.push_back(PlaceBuilding{def, t});
            ++cursor;
            return true;
        }
        return false;
    }


    // Einen Hof mit Feldern auffuellen, bis `eco.fieldTarget` erreicht oder das Feldbudget der Runde leer ist
    // (Devlog 041). Zwei Durchgaenge wegen der Rodung: erst ohne Wald, und nur was dann noch fehlt, notfalls mit.
    // Wird aus Phase 2 (bestehende Hoefe) **und** aus Phase 3 (der Hof, der gerade entstanden ist) aufgerufen —
    // ein frisch gesetzter Hof soll seine Felder gleich mitbringen und nicht eine Runde lang bei 0 % stehen.
    void topUpFields(BuildingHandle h, u32& budget) {
        const Building* b = s.sandbox.building(h);
        if (!b || budget == 0 || b->def >= defs.size()) return;
        const BuildingDef& bd = defs[b->def];
        if (bd.resource.buildingDefs.empty()) return;
        const i32 fd = fieldDefFor(defs, b->def);
        if (fd < 0) return;
        const IVec2 fp = footprintOf(defs, *b);
        const u8 island = b->island;
        fieldCandidates(b->origin, fp, bd.resource.radius, eco.maxPlaceTries, s.fieldSpots);
        u8 eff = resourceEfficiencyOf(s.sandbox, defs, h);
        for (int pass = 0; pass < 2 && eff < eco.fieldTarget && budget > 0; ++pass) {
            usize cursor = 0;
            while (eff < eco.fieldTarget && budget > 0 && placeField(static_cast<u16>(fd), island, cursor, pass == 1)) {
                --budget;
                st.goal = AiGoal::Efficiency;
                // Nachrechnen statt hochzaehlen: das frische Feld kann an einen **aelteren** Hof derselben Def gehen
                // (resolveResourceClaims, sim/buildings.cpp). Steigt die eigene Effizienz nicht, waere jedes weitere
                // Feld hier verschenktes Geld — dann ist dieser Hof fuer diese Runde fertig.
                const u8 next = resourceEfficiencyOf(s.sandbox, defs, h);
                if (next <= eff) return;
                eff = next;
            }
        }
    }


    // `eco.maxPlaceTries` ist die Arbeitseinheit **einer Platzsuche**, nicht die je Fenster (R5, §7). Mit
    // mehreren Hubs wird das Budget deshalb aufgeteilt, sonst waechst die Denkzeit einer Runde mit jedem
    // Markthaus. Ein Mindestbudget je Fenster bleibt, damit ein kleines Stueck Gebiet nicht ungeprueft
    // bleibt; ueber die Runden wandert der Startoffset ohnehin zufaellig durch das Fenster.
    // Das Mindestbudget darf den eingestellten Wert nie *ueberschreiten* — sonst waere `maxPlaceTries` als
    // Arbeitsgrenze wirkungslos, sobald jemand sie klein setzt (Test "abgebrochen wird nach Arbeitseinheiten").
    u32 windowTries() {
        const auto n = static_cast<u32>(std::max<usize>(1, s.hubWins.size() + s.chainWins.size()));
        return std::min(eco.maxPlaceTries, std::max(64u, eco.maxPlaceTries / n));
    }


    // Bauen im ganzen eigenen Baugebiet der Insel: Fenster fuer Fenster, in der Reihenfolge, die
    // `hubWindows` gesetzt hat. Das erste Fenster, das einen Platz hergibt, gewinnt — beim Aufbau ist das
    // das Kontorgebiet, und erst wenn das voll ist, wird im Markthausgebiet gebaut.
    //
    // Produktionsketten (Devlog 037): hat das Gebaeude einen Kettenpartner auf der Insel und ist die Stufe
    // kettenbewusst (eco.chainRadii nicht leer), kommen **zuerst** die Fenster um den Partner dran — engster Radius
    // zuerst —, und findSpot bewertet nach Transportweg. Erst wenn dort nichts geht, das ganze Baugebiet wie
    // bisher (weiter mit Partner-Bewertung: auch dann soll der naechste Platz gewinnen). Nur fuer Gebaeude mit
    // Strasse; Felder (withRoads false) haengen ohnehin an ihrem Hof.
    bool placeInTerritory(u16 def, u8 island, bool withRoads) {
        s.chainWins.clear();
        chain.on = false;
        mustWait = true;
        if (emitted >= eco.maxCommands || def >= defs.size() || !affordable(s.sandbox, defs[def], island, player, eco.reserveMoney))
            return false; // dieselbe Vorpruefung wie place(); spart die Partnersuche, wenn ohnehin kein Geld da ist
        if (withRoads && !eco.chainRadii.empty()) {
            i32 bring = 0;
            if (const BuildingHandle ph = chainPartner(s.sandbox, defs, def, island, player, bring)) {
                const Building& p = s.sandbox.buildings[ph];
                chain = {true, p.origin, footprintOf(defs, p), bring};
                chainWindows();
                ++ps.chainSearches;
            }
        }
        if (withRoads && defs[def].depositGood >= 0) depositWindows(def, island);
        const bool sited = withRoads && (defs[def].river || defs[def].production.ship >= 0); // only on its site by the water (Devlog 097, 108)
        if (sited) sitedWindows(def, island);
        // The sandbox does not change until a spot is taken: the flood over the island holds for all windows (Devlog 097)
        s.layout.forgetOpen();
        s.layout.keepOpen = true;
        s.hubMemoCount = 0; // ... and so does every way to a hub (routeToHub)
        s.hubMemoOn = true;
        if (withRoads && island == home) // the ground that is kept for it comes first (keepChainSites)
            for (const AiScratch::ChainSite& c : s.chainSites)
                if (c.def == def) s.chainWins.insert(s.chainWins.begin(), {c.origin.x, c.origin.y, 1, 1});
        const u32 tries = windowTries();
        bool ok = false;
        mustWait = false;
        s.layout.hitField = false;
        for (const IRect& r : s.chainWins)
            if (place(def, island, r, withRoads, tries)) { ok = true; ++ps.chainHits; break; }
        if (!ok && !sited)
            for (const AiScratch::HubWin& hw : s.hubWins)
                if (place(def, island, hw.rect, withRoads, tries)) { ok = true; break; }
        // Last resort (Devlog 085): own fields have walled the road network in. There is land, but no way to it, and without
        // this the AI stood still for good. The road then goes straight across a field; the farm gets a new one elsewhere.
        if (!ok && !mustWait && withRoads && lastResort() && s.layout.hitField) {
            crossFields = true;
            if (sited) {
                for (const IRect& r : s.chainWins)
                    if (place(def, island, r, withRoads, tries)) { ok = true; ++ps.fieldCrossings; break; }
            } else {
                for (const AiScratch::HubWin& hw : s.hubWins)
                    if (place(def, island, hw.rect, withRoads, tries)) { ok = true; ++ps.fieldCrossings; break; }
            }
            crossFields = false;
        }
        if (ok && chain.on && spotDirect) ++ps.chainDirect;
        chain.on = false;
        s.chainWins.clear();
        s.layout.keepOpen = false;
        s.hubMemoOn = false;
        return ok;
    }

    // --- Phasen, in der Reihenfolge von run() -----------------------------------------------------------------

    // Has this building lost its purpose because the one it goes `with` is gone (Devlog 085)? The smelter once the mine is empty
    // and torn down, then the toolsmith, the charcoal burner when nobody on the island takes its coal any more. Not while ore or
    // bars are still in stock or in the building, and not while another deposit is waiting.
    bool chainDead(const Building& b) const {
        const AiRule* rule = nullptr;
        // The rule of its island (Devlog 095): the charcoal burner at home goes with the mine, the one of a colony with the distillery
        for (const AiRule& r : ai.rules) {
            if ((r.with < 0 && r.forMine < 0) || r.def != b.def) continue;
            if ((r.where == AiRule::Where::Home && b.island != home) || (r.where == AiRule::Where::Colony && b.island == home)) continue;
            rule = &r;
        }
        if (!rule || b.status == WorkStatus::NoRoad) return false;
        const i32 partnerDef = rule->with >= 0 ? rule->with : rule->forMine;
        const BuildingDef& partner = defs[static_cast<usize>(partnerDef)];
        const BuildingDef::Production& own = defs[b.def].production;
        std::array<bool, kMaxGoods> made{}, used{};
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& o = w.buildings[i];
            if (!o.alive || o.owner != player || o.island != b.island || o.def >= defs.size()) continue;
            if (o.def == static_cast<u16>(partnerDef)) return false;
            const BuildingDef::Production& p = defs[o.def].production;
            if (p.outputGood >= 0) made[static_cast<usize>(p.outputGood)] = true;
            for (const GoodAmount& in : p.inputs) used[static_cast<usize>(in.first)] = true;
        }
        if (partner.depositGood >= 0 && mineInReach(w, defs, partner, b.island, player)) return false;
        if (!own.processor()) return own.outputGood >= 0 && !used[static_cast<usize>(own.outputGood)];
        if (b.status == WorkStatus::Working || b.outStock > 0) return false;
        const IslandCity& city = w.city(b.island, player);
        for (usize k = 0; k < own.inputs.size(); ++k) {
            const auto g = static_cast<usize>(own.inputs[k].first);
            if (!made[g] && city.stock[g] < own.inputs[k].second && b.inStock[k] < own.inputs[k].second) return true;
        }
        return false;
    }

    // --- 0. Umplanen: nutzlose Betriebe abreissen (M20, nur mit eco.demolish) -----------------------------------
    // Kandidat ist ein eigener Betrieb, der seit der Karenz (ab Bauzeit, Building::builtTick) ohne Ressource steht
    // — ein Holzfaeller ohne Wald, ein Hof ohne Felder — sowie Felder, deren Hof weg ist. Kein Rueckkanal, keine
    // Zaehler je Gebaeude: die Karenz ersetzt "seit N Ticks". Nur NoResource, nicht NotConnected — Letzteres ist
    // meist eine unterbrochene Strasse, die Phase 1 repariert. Der Sandkasten bucht den Abriss mit, damit die
    // Bauphase derselben Runde den Platz sieht; erstattet wird nichts (wie der Command).
    void phaseDemolish() {
        if (eco.demolish) {
            u32 demolished = 0;
            for (usize i = 1; i < w.buildings.size() && emitted < eco.maxCommands && demolished < eco.demolishPerRound; ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.def >= defs.size()) continue;
                if (!w.building(w.city(b.island, player).kontor)) continue;
                const BuildingDef& bd = defs[b.def];
                bool useless = false;
                const bool spent = b.status == WorkStatus::Exhausted || chainDead(b);
                if (spent) useless = true;
                else if (bd.production.active() && !bd.hub && !bd.field && !bd.residence && bd.resource.active() &&
                    b.status == WorkStatus::NoResource && w.tick - b.builtTick >= eco.demolishAfterTicks)
                    useless = true;
                else if (bd.field && bd.fieldFor >= 0 && static_cast<usize>(bd.fieldFor) < defs.size()) {
                    const BuildingDef& farm = defs[static_cast<usize>(bd.fieldFor)];
                    bool hasFarm = false;
                    for (usize k = 1; k < w.buildings.size() && !hasFarm; ++k) {
                        const Building& f = w.buildings[k];
                        if (!f.alive || f.owner != player || f.island != b.island || f.def != static_cast<u16>(bd.fieldFor)) continue;
                        if (footprintDistance(b.origin, footprintOf(defs, b), f.origin, footprintOf(defs, f)) <= farm.resource.radius) hasFarm = true;
                    }
                    useless = !hasFarm;
                }
                if (!useless) continue;
                demolish(s.sandbox, defs, static_cast<BuildingHandle>(i));
                out.push_back(Demolish{b.origin});
                ++emitted;
                ++demolished;
                ++ps.demolishes;
                st.goal = AiGoal::Demolish;
                // Keeps the AI from building the same mistake again at once. An empty mine was none, and the next deposit may wait.
                // Nor is a field whose farm is gone (Devlog 102): no rule builds fields, and it wiped out the lock of the workshop
                // that went before it.
                if (spent || bd.field) continue;
                st.lastDemolishTick = static_cast<u32>(w.tick);
                st.lastDemolishDef = b.def;
            }
        }
    }

    // --- 1. Anbindung: eigene Betriebe ohne Strasse ans Netz holen (alle Inseln) -------------------------
    void phaseConnect() {
        if (roadDef >= 0)
            for (usize i = 1; i < w.buildings.size() && emitted < eco.maxCommands; ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.status != WorkStatus::NoRoad) continue;
                if (b.def >= defs.size() || !w.building(w.city(b.island, player).kontor)) continue;
                if (!s.sandbox.building(static_cast<BuildingHandle>(i))) continue; // in dieser Runde abgerissen
                const IVec2 fp = footprintOf(defs, b);
                s.layout.hitField = false;
                if (!findRoadRoute(s.sandbox, defs, road, b.origin, fp, b.island, player, s.layout, s.route) &&
                    !(s.layout.hitField && findRoadRoute(s.sandbox, defs, road, b.origin, fp, b.island, player, s.layout, s.route, 0, true)))
                    continue;
                // Leere Route heisst "nichts zu tun" — das darf hier nicht vorkommen: das Gebaeude steht auf NoRoad,
                // also hat es keinen Anschluss (findRoadRoute zielt seit dem Fix auf ein *erreichbares* Netz). Der Guard
                // haelt fest, dass eine leere Route nie als Anbindung durchgeht (Muster wie in 1b).
                if (s.route.empty() || !fitsRound(routeCommands())) continue; // ganzer Weg oder keiner
                // ... und "ganzer Weg oder keiner" gilt auch fuers Geld. Vorher lief die Schleife tileweise mit
                // `affordable` und brach beim ersten unbezahlbaren Tile ab — bei einer Bruecke (40 Gold + Holz) endete
                // die neue Strasse dann genau am Ufer, und der Betrieb blieb ohne Anschluss.
                if (!packageAffordable(kNoDef, {}, b.island, true)) continue;
                layRoute(b.island);
                st.goal = AiGoal::Connect;
            }
    }

    // --- 1b. Dorfanschluss und Kaufauftraege (M21, nur mit exp.trade): je eigene Insel mit Dorf erst die Strasse
    // vom Dorfarm zum eigenen Netz (ganzer Weg oder keiner), dann je Aufstiegsware, die das Dorf verkauft und die
    // eigene Inselwelt nicht herstellen kann, ein Kaufauftrag. Alles ueber Commands — dieselben wie beim Menschen.
    void phaseVillageTrade() {
        if (exp.trade && roadDef >= 0 && d.trade && d.population) {
            u32 ownMask = 0;
            for (const Island& isl : w.islands)
                if (isl.city(player).kontor != 0) ownMask |= isl.fertilityMask;
            for (const u8 isl : s.islands) {
                if (emitted >= eco.maxCommands) break;
                const BuildingHandle vh = villageOf(w, defs, isl);
                if (vh == 0 || !w.building(w.city(isl, player).kontor)) continue;
                const Building& village = w.buildings[vh];
                const BuildingDef& vd = defs[village.def];
                if (!villageLinked(s.sandbox, defs, village, player)) {
                    if (!findRoadRoute(s.sandbox, defs, road, village.origin, footprintOf(defs, village), isl, player, s.layout, s.route, village.owner)) continue;
                    if (s.route.empty() || emitted + s.route.size() > eco.maxCommands) continue;
                    if (!packageAffordable(kNoDef, {}, isl, true)) continue; // ganzer Weg oder keiner, auch beim Geld
                    layRoute(isl);
                    st.goal = AiGoal::Trade;
                    continue; // Auftraege erst, wenn die Strasse steht
                }
                if (w.player(player).money < eco.reserveMoney) continue;
                const IslandCity& city = w.city(isl, player);
                for (const BuildingDef::Village::Good& g : vd.village.goods) {
                    if (emitted >= eco.maxCommands) break;
                    if (!g.sell || g.good < 0 || g.good >= static_cast<i32>(kMaxGoods) || city.trade[static_cast<usize>(g.good)] != 0) continue;
                    if (tradePrice(d, g.good) <= 0 || producibleWith(defs, ownMask, g.good)) continue;
                    bool needed = false;
                    for (const PopulationDef::Need& need : d.pop().needs)
                        for (const i32 ng : need.goods) needed = needed || ng == g.good;
                    if (!needed) continue;
                    out.push_back(SetTrade{isl, g.good, exp.tradeTarget});
                    ++emitted;
                    st.goal = AiGoal::Trade;
                }
            }
        }
    }

    // --- 2. Effizienz: Felder nachlegen, Wald pflanzen (alle Inseln) ----------------------------------------
    // Felder haben ein **eigenes** Rundenbudget (Devlog 041): `fieldsLeft` zaehlt getrennt von `emitted`, ein frisch
    // gesetzter Hof bekommt seinen Feldkranz also, ohne dass dafuer Haeuser oder Markthaeuser ausfallen — und
    // umgekehrt. Vorher stand hier ein Feld je Hof und Runde: bei zwoelf Tiles fuer den Vollausstoss zwoelf Runden,
    // in denen der Hof mit 8 % produziert und in Phase 0 schon als "nutzlos" (NoResource) zum Abriss ansteht.
    void phaseEfficiency() {
        fieldsLeft = eco.fieldsPerRound;
        // canPlace je Feld braucht die Hub-Erreichbarkeit. Einmal je Runde und **nach** Phase 1 (die legt Strassen im
        // Sandkasten); der Scratch ist thread_local und kann sonst noch von der vorigen Runde stammen.
        if (fieldsLeft > 0) roadReach(s.sandbox, defs, s.layout.roads);
        for (usize i = 1; i < w.buildings.size() && (emitted < eco.maxCommands || fieldsLeft > 0); ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.def >= defs.size()) continue;
            if (!w.building(w.city(b.island, player).kontor) || !s.sandbox.building(static_cast<BuildingHandle>(i))) continue;
            const BuildingDef& bd = defs[b.def];
            if (!bd.resource.active() || b.efficiency >= eco.fieldTarget) continue;
            const IRect area = reachRect(b.origin, footprintOf(defs, b), bd.resource.radius);
            if (!bd.resource.buildingDefs.empty()) {
                if (fieldsLeft > 0) topUpFields(static_cast<BuildingHandle>(i), fieldsLeft);
            } else if (bd.resource.terrainMask & terrainBit(Terrain::Forest)) {
                // Wald pflanzen: erstes freies Gras-Tile im Radius. Kein Bauplatz, deshalb ohne findBuildSpot.
                for (i32 y = area.y; y < area.bottom() && emitted < eco.maxCommands; ++y)
                    for (i32 x = area.x; x < area.right() && emitted < eco.maxCommands; ++x)
                        // Not on ground kept free (Devlog 102): with a tree on it, keepForest closes the site to the building it waits for
                        if (!s.layout.keptFree({x, y}, {1, 1}, 0) && canPlantForest(s.sandbox, defs, {x, y}, player) == PlaceError::None) {
                            s.sandbox.at(x, y).terrain = Terrain::Forest; // im Sandkasten, damit das naechste Tile weiterrueckt
                            out.push_back(PlantForest{{x, y}});
                            ++emitted;
                            st.goal = AiGoal::Efficiency;
                        }
            }
        }
    }

    // --- 2b. Zur See (M20, nur mit sails): Zustandsautomat in AiState::sea -----------------------------------
    // Laeuft vor der Versorgung, damit er am Command-Budget nicht verhungert (je Runde hoechstens eine Handvoll
    // Befehle). Uebergaenge werden am Weltzustand der naechsten Runde geprueft, es gibt keinen Rueckkanal.
    // Auslöser: ein Aufstiegsbedarf der hoechsten bewohnten Stufe ist auf keiner eigenen Insel herstellbar und nicht
    // vorraetig — auf der Getreideinsel fehlt Alkohol/Tabak, auf der Tabakinsel fehlt Stoff.
    void phaseSea() {
        if (!sails || d.ships.empty() || !d.population) return;
        colonyReasons();
        voyage();
        shipNeed();
        fleet();
    }

    // Is there a reason to found a colony, and for which goods (s.goods)?
    void colonyReasons() {
        const PopulationDef& pop = d.pop();
        const u32 ownMask = ownFertility(w, player);
        // Goods of the highest tier lived in at home that the own islands cannot make (Devlog 089: every good it wants, not only
        // the advance good — on a warm island a house with fish alone stays at 5 of 8 for want of cloth)
        std::array<TierStats, kMaxTiers> tiers{};
        tierStats(w, d, tiers, home, player);
        int topTier = -1;
        for (usize t = 0; t < pop.tiers.size() && t < kMaxTiers; ++t)
            if (tiers[t].houses > 0) topTier = static_cast<int>(t);
        s.goods.clear(); // Waren, die eine Kolonie liefern muesste
        i32 fullHouses = 0;
        if (topTier >= 0) {
            for (usize k = 0; k < pop.slots(); ++k) {
                // Basic goods and the advance good only (Devlog 097): nobody founds a colony for an extra
                const NeedRole role = pop.role(k, static_cast<usize>(topTier));
                if (role == NeedRole::None || role == NeedRole::Extra) continue;
                const PopulationDef::Need& need = pop.needs[k];
                bool ok = false;
                for (const i32 g : need.goods) {
                    if (producibleWith(defs, ownMask, g) || (g >= 0 && g < static_cast<i32>(kMaxGoods) && w.city(home, player).stock[static_cast<usize>(g)] > 0)) ok = true;
                    if (exp.trade) // M21: ein Dorf auf einer eigenen Insel verkauft die Ware -> kaufen statt segeln
                        for (const u8 isl : s.islands) ok = ok || villageSelling(w, defs, isl, g) != nullptr;
                }
                if (!ok)
                    for (const i32 g : need.goods) s.goods.push_back(g);
            }
            for (usize i = 1; i < w.buildings.size(); ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.island != home || b.def >= defs.size() || !defs[b.def].residence) continue;
                // Full = at the limit its goods allow (Devlog 089): it grows no further without new goods
                if (b.tier == static_cast<u8>(topTier) && b.residents > 0 && b.residents >= residentCap(pop, b)) ++fullHouses;
            }
        }
        targetMask = ownMask;
        const usize colonies = s.islands.size() - 1;
        wantsColony = colonies < exp.maxColonies && !s.goods.empty() && fullHouses >= exp.triggerHouses;
        // Devlog 108: a second one also if the first does not grow enough
        if (!wantsColony && colonies >= 1 && colonies < exp.maxColonies && exp.shipBacklog > 0 && importsShort()) {
            targetMask = 0;
            wantsColony = true;
        }
    }

    // The imports of a colony that a basic need or the advance good depends on, without the extras (as for founding one)
    void basicImports(u8 colony, std::vector<i32>& goods) const {
        goods.clear();
        ImportQuery q{w, ai, defs, w.islands[home - 1].fertilityMask, w.islands[colony - 1].fertilityMask, colony, exp.trade, goods};
        for (const PopulationDef::Need& need : d.pop().needs)
            if (!need.optional)
                for (const i32 g : need.goods) q.walk(g);
    }

    // The colony a ship serves, 0 = none: the stop of its route that is not at home
    u8 servedBy(const Ship& ship) const {
        if (!ship.route.active) return 0;
        for (const RouteStop& stop : ship.route.stops)
            if (stop.island != home && stop.island != 0 && stop.island <= w.islands.size() && w.city(stop.island, player).kontor != 0) return stop.island;
        return 0;
    }
    static u8 nextStop(const Ship& ship) { return ship.route.active && ship.route.next < ship.route.stops.size() ? ship.route.stops[ship.route.next].island : u8{0}; }

    // How much of a good the home has, with what is on its way there
    i32 homeHas(i32 good) const {
        i32 n = w.city(home, player).stock[static_cast<usize>(good)];
        for (const Ship& ship : w.ships)
            if (ship.owner == player && nextStop(ship) == home) n += holdTotal(ship, good);
        return n;
    }
    // How much of a good waits in the colony beyond what the ships on their way there (or loading) will take
    i32 backlog(u8 colony, i32 good) const {
        i32 n = w.city(colony, player).stock[static_cast<usize>(good)];
        for (const Ship& ship : w.ships)
            if (ship.owner == player && ship.def < d.ships.size() && nextStop(ship) == colony)
                n -= std::max(0, std::min(exp.routeAmount - holdTotal(ship, good), holdFree(ship, d.ships[ship.def], good)));
        return n;
    }
    // Goods pile up in the colony that the home is short of: the route needs another ship
    bool jammed(u8 colony) {
        if (exp.shipBacklog <= 0) return false;
        basicImports(colony, s.basics);
        return std::any_of(s.basics.begin(), s.basics.end(), [&](i32 g) { return backlog(colony, g) >= exp.shipBacklog && homeHas(g) < exp.shipShort; });
    }

    // Thousandths of a unit per minute the home would use of a good, and what all own islands make of it. Compared as rates: the
    // stock alone goes up and down with every call of the ship.
    i64 useRate(i32 good) const {
        i64 n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.island != home || b.def >= defs.size()) continue;
            const BuildingDef::Production& p = defs[b.def].production;
            if (p.cycleTicks > 0 && p.ship < 0)
                for (const GoodAmount& in : p.inputs)
                    if (in.first == good) n += static_cast<i64>(in.second) * 1000 * static_cast<i64>(kTicksPerMinute) / p.cycleTicks;
            if (!defs[b.def].residence) continue;
            for (usize k = 0; k < d.pop().slots(); ++k)
                if (const auto& goods = d.pop().needs[k].goods; d.pop().role(k, b.tier) != NeedRole::None && std::find(goods.begin(), goods.end(), good) != goods.end())
                    n += static_cast<i64>(b.residents) * d.pop().needs[k].rateM;
        }
        return n;
    }
    i64 makeRate(i32 good) const {
        i64 n = 0;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.def >= defs.size()) continue;
            const BuildingDef::Production& p = defs[b.def].production;
            if (p.outputGood != good || p.cycleTicks <= 0 || b.status == WorkStatus::MissingInput || b.status == WorkStatus::NoRoad) continue;
            n += static_cast<i64>(p.outputAmount) * 1000 * static_cast<i64>(kTicksPerMinute) / p.cycleTicks * b.efficiency / 100;
        }
        return n;
    }

    // Has something been built in the colony lately, or does a building that is due wait for material the ship has to bring? A
    // colony that has neither is full: what is due there finds no place.
    bool stillGrows(u8 colony) {
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& b = w.buildings[i];
            if (b.alive && b.owner == player && b.island == colony && b.def < defs.size() && !defs[b.def].field && w.tick - b.builtTick < exp.phaseTimeoutTicks) return true;
        }
        countOwn(w, defs, player, colony, s.islandCount);
        return std::any_of(ai.rules.begin(), ai.rules.end(), [&](const AiRule& r) {
            return !r.expand && s.islandCount[r.def] < targetOf(r, colony, 0) && applies(r, colony) && !hasMaterials(w, defs[r.def], colony, player);
        });
    }

    // Is the home short of an import although the ships keep up, and have the colonies done what they can? Then s.goods is what
    // another colony would have to grow.
    bool importsShort() {
        s.goods.clear();
        for (const u8 colony : s.islands) {
            if (colony == home) continue;
            basicImports(colony, s.basics);
            for (const i32 g : s.basics) {
                if (std::find(s.goods.begin(), s.goods.end(), g) != s.goods.end() || homeHas(g) >= exp.shipShort) continue;
                if (std::any_of(s.islands.begin(), s.islands.end(), [&](u8 c) { return c != home && backlog(c, g) >= exp.shipBacklog; })) continue;
                if (makeRate(g) < useRate(g)) s.goods.push_back(g);
            }
        }
        if (s.goods.empty()) return false;
        for (const u8 colony : s.islands)
            if (colony != home && stillGrows(colony)) {
                s.goods.clear();
                return false;
            }
        return true;
    }

    void emitSea(Command c) {
        out.push_back(std::move(c));
        ++emitted;
        ++ps.seaCommands;
        st.goal = AiGoal::Sea;
    }
    void failIsland(u8 island) {
        if (island >= 1 && island <= 63) st.sea.failedMask |= (u64{1} << island);
        st.sea.since = w.tick; // the block lapses phaseTimeoutTicks from now
        s.sites.moreFertility = fertilityOverseas(w, exp, player, st.sea.failedMask, sails); // the rest of this round knows as well
    }
    // Back to the own pier after a failed voyage (Devlog 101). Idle only plans with the ship at home, and nobody
    // sent it there: it lay off the foreign coast for the rest of the game, with the cargo on board.
    void sendHome(u16 shipNo, bool retry) {
        const Ship& ship = w.ships[shipNo - 1];
        if (ship.state == ShipState::Moving || dockedIsland(w, defs, ship) == home || (ship.noPath && !retry)) return;
        if (const BuildingHandle pier = islandPier(w, defs, home, player)) emitSea(MoveShip{shipNo, w.buildings[pier].origin});
    }

    // Start a voyage if there is a reason, an island and a ship at home with what it takes. Without a free ship it only finds out
    // whether one would be worth building (shipForColony).
    void planVoyage() {
        AiSea& sea = st.sea;
        if (!wantsColony) return;
        const u8 best = pickColony(targetMask).island;
        if (best == 0) return;
        voyagePossible = true;
        const i32 kontorDef = kontorDefIndex(defs);
        const Ship* ship = voyager != 0 ? &w.ships[voyager - 1] : nullptr;
        if (kontorDef < 0 || (ship ? ship->state != ShipState::Docked || dockedIsland(w, defs, *ship) != home : exp.shipBacklog <= 0)) return;
        if (w.player(player).money < defs[static_cast<usize>(kontorDef)].cost.money + eco.reserveMoney) return;
        bool cargoOk = ship != nullptr;
        for (const GoodAmount& g : exp.cargo)
            if (g.first < 0 || g.first >= static_cast<i32>(kMaxGoods) ||
                w.city(home, player).stock[static_cast<usize>(g.first)] + (ship ? holdTotal(*ship, g.first) : 0) < g.second)
                cargoOk = false;
        // Is there a site at all? Asked before the cargo is saved up (Devlog 102), the next island gets its turn next round.
        // While it is saved up only in every eighth round: the search looks at the whole island, and asking every time
        // doubled what the AI needs to think on a large map.
        const bool ask = cargoOk || (w.tick / std::max<u64>(1, eco.thinkTicks)) % 8 == 0;
        if (IVec2 origin, pier; ask && !kontorSpot(w, defs, best, player, origin, pier, exp.minColonyLand)) {
            failIsland(best);
            voyagePossible = false;
            return;
        }
        if (!ship) {
            shipForColony = ask;
            return;
        }
        // Only now: a party without anywhere to go saved for the voyage all the same, and its town stood still
        if (!cargoOk) {
            savingForColony = exp.saveHouses > 0 && homeHouses >= exp.saveHouses;
            for (const GoodAmount& g : exp.cargo)
                if (g.first >= 0 && g.first < 64 && w.city(home, player).stock[static_cast<usize>(g.first)] + holdTotal(*ship, g.first) < g.second) fetch |= (u64{1} << g.first) & houseCost;
            return;
        }
        sea.island = best;
        sea.origin = {-1, -1};
        sea.tries = 0;
        sea.since = w.tick;
        sea.phase = AiSeaPhase::Loading;
        st.goal = AiGoal::Sea;
    }

    // Is the voyager on a voyage, from loading to its first route?
    bool underWay() const { return st.sea.phase >= AiSeaPhase::Loading && st.sea.phase <= AiSeaPhase::Colonizing; }

    void voyage() {
        AiSea& sea = st.sea;
        const bool timedOut = w.tick - sea.since > exp.phaseTimeoutTicks;
        switch (sea.phase) {
        case AiSeaPhase::Idle:
            // A block lapses here as it does in Failed (Devlog 101): loading and sailing give up straight to Idle, and
            // an island without a site or a way at that moment was struck off for good.
            if (timedOut) sea.failedMask = 0;
            if (voyager != 0) sendHome(voyager, timedOut);
            planVoyage();
            return;
        case AiSeaPhase::Trading:
            if (w.city(sea.island, player).kontor == 0) { sea.phase = AiSeaPhase::Idle; return; }
            if (s.islands.size() > exp.maxColonies) return;
            if (timedOut) sea.failedMask = 0;
            planVoyage();
            return;
        case AiSeaPhase::Failed:
            if (voyager != 0) sendHome(voyager, false);
            if (timedOut) { sea.phase = AiSeaPhase::Idle; sea.failedMask = 0; }
            return;
        default: break;
        }
        if (voyager == 0) { sea.phase = AiSeaPhase::Idle; return; } // no ship any more that could go on with it
        const u16 shipNo = voyager;
        const Ship& ship = w.ships[shipNo - 1];
        const i32 kontorDef = kontorDefIndex(defs);
        const IVec2 kontorFp = kontorDef >= 0 ? defs[static_cast<usize>(kontorDef)].footprint : IVec2{3, 3};
        // The sandbox moves the goods as the command will (Devlog 102): the phases after this one spent the wood that was
        // going on board a second time, and the house they had planned with it was refused.
        auto emitTransfer = [&](i32 good, i32 amount) {
            emitSea(Transfer{shipNo, good, amount});
            if (const u8 at = dockedIsland(w, defs, ship)) transferAtDock(s.sandbox, defs, d.ships[ship.def], s.sandbox.ships[shipNo - 1], at, good, amount);
        };
        // Somebody else was faster (Devlog 103): with the cargo on board, on to an island that is as good and has fewer
        // parties. Really fewer, or two ships would chase each other round the map. Two that set out for the same
        // island at the same time part here, the one that founds first keeps it.
        auto turnAside = [&](IVec2& origin, IVec2& pier) {
            const ColonyTarget now = colonyTarget(w.islands[sea.island - 1], targetMask);
            if (now.parties == 0) return false;
            const ColonyTarget other = pickColony(targetMask);
            if (other.island == 0 || other.island == sea.island || other.covered < now.covered || other.parties >= now.parties) return false;
            if (!kontorSpot(w, defs, other.island, player, origin, pier, exp.minColonyLand)) {
                failIsland(other.island); // no room there: blocked, and the old target stands
                return false;
            }
            sea.island = other.island;
            sea.tries = 0;
            return true;
        };
        auto sailTo = [&](IVec2 origin, IVec2 pier) {
            sea.origin = origin;
            sea.since = w.tick;
            sea.phase = AiSeaPhase::Sailing;
            emitSea(MoveShip{shipNo, pier.x >= 0 ? pier : origin});
        };
        switch (sea.phase) {
        case AiSeaPhase::Loading: {
            if (ship.state != ShipState::Docked || dockedIsland(w, defs, ship) != home || timedOut) { sea.phase = AiSeaPhase::Idle; break; }
            if (holdHas(ship, exp.cargo)) {
                IVec2 origin, pier;
                if (!turnAside(origin, pier) && !kontorSpot(w, defs, sea.island, player, origin, pier, exp.minColonyLand)) {
                    failIsland(sea.island);
                    sea.phase = AiSeaPhase::Idle; // Ladung bleibt an Bord und zaehlt beim naechsten Versuch
                    break;
                }
                sailTo(origin, pier);
                break;
            }
            for (const GoodAmount& g : exp.cargo) {
                if (emitted >= eco.maxCommands) break;
                const i32 missing = g.second - holdTotal(ship, g.first);
                if (missing > 0) emitTransfer(g.first, missing);
            }
            break;
        }
        case AiSeaPhase::Sailing: {
            if (ship.noPath || timedOut) { failIsland(sea.island); sea.phase = AiSeaPhase::Idle; break; }
            if (IVec2 origin, pier; turnAside(origin, pier)) { sailTo(origin, pier); break; }
            if (ship.state == ShipState::Moving) break;
            if (footprintDistance(posTile(ship.pos), {1, 1}, sea.origin, kontorFp) <= d.navDef().foundRadius) {
                sea.since = w.tick;
                sea.phase = AiSeaPhase::Founding;
                emitSea(FoundKontor{shipNo, sea.origin});
            } else if (++sea.tries > exp.maxTries) {
                failIsland(sea.island);
                sea.phase = AiSeaPhase::Failed;
                sea.since = w.tick;
            } else {
                emitSea(MoveShip{shipNo, sea.origin}); // angehalten, aber zu weit: noch einmal
            }
            break;
        }
        case AiSeaPhase::Founding: {
            if (w.city(sea.island, player).kontor != 0) {
                sea.since = w.tick;
                sea.phase = AiSeaPhase::Unloading;
                break;
            }
            if (++sea.tries > exp.maxTries || timedOut) { failIsland(sea.island); sea.phase = AiSeaPhase::Failed; sea.since = w.tick; break; }
            IVec2 origin, pier;
            if (turnAside(origin, pier)) { sailTo(origin, pier); break; }
            if (!kontorSpot(w, defs, sea.island, player, origin, pier, exp.minColonyLand)) { failIsland(sea.island); sea.phase = AiSeaPhase::Failed; sea.since = w.tick; break; }
            sea.origin = origin;
            if (footprintDistance(posTile(ship.pos), {1, 1}, origin, kontorFp) <= d.navDef().foundRadius) emitSea(FoundKontor{shipNo, origin});
            else { sea.phase = AiSeaPhase::Sailing; emitSea(MoveShip{shipNo, pier.x >= 0 ? pier : origin}); }
            break;
        }
        case AiSeaPhase::Unloading: {
            bool empty = true;
            for (const HoldSlot& hs : ship.hold)
                if (hs.good >= 0 && hs.amount > 0) {
                    empty = false;
                    if (emitted < eco.maxCommands && dockedIsland(w, defs, ship) == sea.island) emitTransfer(hs.good, -hs.amount);
                }
            if (empty) { sea.since = w.tick; sea.phase = AiSeaPhase::Colonizing; }
            else if (ship.state != ShipState::Docked || dockedIsland(w, defs, ship) != sea.island) {
                if (const BuildingHandle pier = islandPier(w, defs, sea.island, player)) emitSea(MoveShip{shipNo, w.buildings[pier].origin});
            }
            break;
        }
        case AiSeaPhase::Colonizing:
            if (w.city(sea.island, player).kontor == 0) { sea.phase = AiSeaPhase::Idle; break; }
            if (setRoute(shipNo, sea.island, 0)) {
                voyagerOrdered = true;
                sea.since = w.tick;
                sea.phase = AiSeaPhase::Trading;
            }
            break;
        default: break;
        }
    }

    // A living route (Devlog 097): what it should carry is worked out from the world every round, and it is set
    // again whenever that differs from what the ship has. Home is stop 0, and SetRoute sends a ship under way
    // to stop 0: so the route only changes while the ship lies at a stop or sails home. It never turns round
    // at sea, and what the colony lacks is on board at the next call at home. Until Devlog 096 the route was
    // set once, with the goods of the needs, and the colony had to live on the cargo it was founded with.
    bool setRoute(u16 shipNo, u8 colony, usize rank) {
        const Ship& ship = w.ships[shipNo - 1];
        const TradeRoute route = wantedRoute(w, d, player, home, colony, ship, prof, homeHouses, s.ownCount, s.sites, s.imports, rank, &promised, fetch);
        if (route.stops[0].goods.empty() || sameRoute(route, ship.route)) return false;
        const u8 at = ship.state == ShipState::Docked ? dockedIsland(w, defs, ship) : u8{0};
        if (ship.route.active && at != home && at != colony && nextStop(ship) != home) return false;
        if (!validateRoute(w, d, shipNo, route)) return false;
        emitSea(SetRoute{shipNo, route});
        return true;
    }

    // The routes of all ships (Devlog 108). A ship without one serves the colony that has none, then one with a jam; a ship
    // nobody needs lies at the own pier.
    void fleet() {
        std::array<usize, 256> ships{}; // per colony: how many serve it
        for (const Ship& ship : w.ships)
            if (ship.owner == player) ++ships[servedBy(ship)];
        std::array<usize, 256> rank{};
        for (usize i = 0; i < w.ships.size(); ++i) {
            const Ship& ship = w.ships[i];
            const u16 no = static_cast<u16>(i + 1);
            if (ship.owner != player || ship.def >= d.ships.size() || (no == voyager && (underWay() || voyagerOrdered))) continue;
            u8 colony = servedBy(ship);
            if (colony == 0) {
                if (no != voyager || !voyagePossible) {
                    for (const u8 c : s.islands)
                        if (colony == 0 && c != home && ships[c] == 0 && !(voyagerOrdered && c == st.sea.island)) colony = c;
                    for (const u8 c : s.islands)
                        if (colony == 0 && c != home && jammed(c)) colony = c;
                }
                if (colony == 0) {
                    if (no != voyager || st.sea.phase == AiSeaPhase::Trading) sendHome(no, false);
                    continue;
                }
                setRoute(no, colony, ships[colony]++);
                continue;
            }
            setRoute(no, colony, rank[colony]++);
        }
    }

    // --- 2b. Shipyard (Devlog 108): a party builds one when it needs a ship, and orders one ship at a time ---------------
    // Needed: it has none at all, a colony is worth founding and every ship has its route, or goods pile up in a colony that the
    // home is short of. No fixed limit: every ship on a route counts as room in `backlog`, and a ship without work ends it.
    void shipNeed() {
        const i32 yard = yardDef();
        if (exp.shipBacklog <= 0 || yard < 0) return;
        usize own = 0;
        for (usize i = 0; i < w.ships.size(); ++i) {
            const Ship& ship = w.ships[i];
            if (ship.owner != player) continue;
            ++own;
            shipFree = shipFree || (!ship.route.active && !(i + 1 == voyager && underWay()));
        }
        shipNeeded = shipForColony || (own == 0 && s.islands.size() > 1);
        for (const u8 c : s.islands) shipNeeded = shipNeeded || (c != home && jammed(c));
        for (usize i = 1; i < w.buildings.size() && yardAt == 0; ++i)
            if (w.buildings[i].alive && w.buildings[i].owner == player && w.buildings[i].def == static_cast<u16>(yard)) yardAt = static_cast<i32>(i);
        const BuildingDef& yd = defs[static_cast<usize>(yard)];
        // Whatever is built takes the wood as it comes, and so do the paper mills: a ship lay on the slip for half an hour with
        // four of its twelve, and the colony had a store full of it.
        auto lacks = [&](i32 good, bool missing) {
            if (!missing || good < 0 || good >= 64) return;
            fetch |= u64{1} << good;
            savingForYard = savingForYard || ((houseCost >> good) & 1u);
        };
        if (yardAt != 0) {
            const Building& b = w.buildings[static_cast<usize>(yardAt)];
            // The need comes and goes with every call of the ship. A yard is only built for one, so the first ship is ordered anyway.
            shipNeeded = shipNeeded || own <= 1;
            if (b.residents > 0 && b.status != WorkStatus::Working)
                for (usize k = 0; k < yd.production.inputs.size(); ++k) lacks(yd.production.inputs[k].first, b.inStock[k] < yd.production.inputs[k].second);
        } else if (shipNeeded && !shipFree) {
            for (const GoodAmount& m : yd.cost.materials) lacks(m.first, m.first >= 0 && w.city(home, player).stock[static_cast<usize>(m.first)] < m.second);
        }
    }

    void phaseShipyard() {
        if (!sails || d.ships.empty() || !d.population || !shipNeeded || shipFree || emitted >= eco.maxCommands) return;
        const i32 yard = yardDef();
        const BuildingDef& yd = defs[static_cast<usize>(yard)];
        if (yardAt != 0) {
            const Building& b = w.buildings[static_cast<usize>(yardAt)];
            if (b.residents > 0 || b.status == WorkStatus::NoRoad) return; // an order is open, or phaseConnect has to go first
            const i64 price = d.ships[static_cast<usize>(yd.production.ship)].costMoney;
            if (s.sandbox.player(player).money - price < eco.reserveMoney) return;
            // The carts fetch the material as it comes in, but somebody has to make it
            for (const GoodAmount& in : yd.production.inputs)
                if (w.city(b.island, player).stock[static_cast<usize>(in.first)] < in.second &&
                    std::none_of(s.islands.begin(), s.islands.end(), [&](u8 isl) { return madeOn(w, defs, player, isl, in.first); }))
                    return;
            emitSea(BuildShip{b.origin});
            s.sandbox.player(player).money -= price;
            return;
        }
        // None yet. The search floods the island, so not in every round.
        if (savingForYard || (w.tick / std::max<u64>(1, eco.thinkTicks)) % 4 != 0 || keptForLater(yd.cost, home, false)) return;
        hubWindows(home, false);
        if (placeInTerritory(static_cast<u16>(yard), home, true)) st.goal = AiGoal::Sea;
    }

    // Gaebe es fuer einen Hub der Regel `r` einen Platz, der einem ueberlasteten Hub genug Betriebe abnimmt — wenn
    // er bezahlbar waere? Die Platzsuche lehnt mangels Material jeden Kandidaten ab (canPlace prueft die Kosten),
    // deshalb bekommt der Sandkasten fuer die Dauer der Suche geliehen, was fehlt, und danach genau das wieder
    // abgezogen. Der Sandkasten ist die private Kopie dieser Planungsrunde; nach aussen geht davon nichts.
    bool reliefSpotExists(const AiRule& r, u8 island, const HubLoadRule& load) {
        IslandCity& city = s.sandbox.city(island, player);
        Player& pl = s.sandbox.player(player);
        const BuildingDef::Cost& cost = defs[r.def].cost;
        const std::array<i32, kMaxGoods> stockBefore = city.stock;
        const i64 moneyBefore = pl.money;
        for (const GoodAmount& m : cost.materials)
            if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods) city.stock[static_cast<usize>(m.first)] += m.second;
        pl.money += cost.money + eco.reserveMoney;
        hubWindows(island, true);
        relief.weight = r.reliefWeight;
        relief.load = load;
        relief.cap = load.islandCap;
        const u32 tries = std::max(32u, windowTries() / 4);
        bool found = false;
        IVec2 origin{};
        for (const AiScratch::HubWin& hw : s.hubWins) {
            if (!findSpot(r.def, island, hw.rect, true, origin, tries)) continue;
            if (hubLoadRelief(s.sandbox, defs, r.def, origin, island, player, s.layout.roads.reach, s.layout.roads.hubActive, load) < r.minLoadRelief) continue;
            found = true;
            break;
        }
        relief.weight = 0;
        relief.load = {};
        city.stock = stockBefore;
        pl.money = moneyBefore;
        return found;
    }

    // The goods production chains still have to be built from (Devlog 085), bit = good. A chain starts with a rule that asks for
    // a stock of a good (aboveStock) and goes on with those that stand `with` another; as long as one of them is due, upgrades
    // leave that good alone. On the default map they took every brick, and the AI ran out of tools without ever starting its mine.
    // Since Devlog 097 a rule with `forGood` that is due keeps what its building costs and a house does not (tools, bricks):
    // that goes into `keep` as an amount, and an upgrade may take what lies above it. Another paper mill is due most of the
    // time; kept whole, the bricks would never go to a market house again.
    u64 chainGoods(u8 island, std::array<i32, kMaxGoods>& keep) {
        i32 good = -1;
        bool due = false;
        keep.fill(0);
        countOwn(w, defs, player, island, s.islandCount);
        const i32 houses = island == home ? homeHouses : 0;
        for (const AiRule& r : ai.rules) {
            if (r.forGood >= 0 && !r.expand && s.islandCount[r.def] < targetOf(r, island, houses) && applies(r, island))
                for (const GoodAmount& m : defs[r.def].cost.materials)
                    if (m.first >= 0 && m.first < 64 && static_cast<usize>(m.first) < kMaxGoods && !((houseCost >> m.first) & 1u)) keep[static_cast<usize>(m.first)] += m.second;
            if (r.with < 0 && r.forMine < 0) continue;
            if (r.aboveGood >= 0) good = r.aboveGood;
            AiRule q = r;
            q.aboveGood = -1;
            due = due || (s.islandCount[r.def] == 0 && applies(q, island));
        }
        return due && good >= 0 && good < 64 ? u64{1} << good : 0;
    }

    // --- 2b'. Ausbau von Kontor und Markthaus (Devlog 065) -------------------------------------------------------
    // Je Insel hoechstens ein Ausbau pro Runde, aeltester Hub (kleinster Handle) zuerst. Ausgebaut wird, wenn die naechste
    // Stufe etwas bringt, das gerade fehlt (ai.h: AiUpgradeDef) — mehr Karren fuer einen ueberlasteten Hub, mehr Lager fuer
    // eine Ware am Anschlag. Bezahlbar heisst wie beim Bauen: Material im Lager, Geld ueber reserveMoney. Der Ausbau
    // laeuft im Sandkasten mit, damit Phase 2c und 3 das ausgegebene Geld und Material schon nicht mehr sehen.
    // Hat er einen ueberlasteten Hub entlastet, setzt Phase 2c auf dieser Insel in dieser Runde kein Entlastungs-
    // Markthaus — die gleitende Auslastung braucht eine knappe Minute, bis sie die neuen Karren zeigt.
    void phaseUpgrade() {
        const AiUpgradeDef& up = ai.upgrade;
        if (!up.on) return;
        for (const u8 island : s.islands) {
            if (emitted >= eco.maxCommands) break;
            if (!w.building(w.city(island, player).kontor)) continue;
            const i32 cap = islandCapacity(s.sandbox, defs, island, player, s.layout.roads.hubActive);
            bool full = false;
            if (up.fillPercent > 0 && cap > 0) {
                const IslandCity& c = s.sandbox.city(island, player);
                for (usize g = 0; g < kMaxGoods && !full; ++g) full = static_cast<i64>(c.stock[g]) * 100 >= static_cast<i64>(cap) * up.fillPercent;
            }
            u64 saved = 0; // chainGoods, asked for once and only if there is something to upgrade
            std::array<i32, kMaxGoods> keep{};
            bool asked = false;
            for (usize i = 1; i < w.buildings.size(); ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
                const BuildingDef& bd = defs[b.def];
                const BuildingDef::Upgrade* next = nextUpgrade(bd, b.level);
                if (!next || !s.sandbox.building(static_cast<BuildingHandle>(i))) continue;
                const bool moreStorage = full && next->storage > storageAt(bd, b.level);
                bool moreCarts = false;
                if (up.maxHubLoad > 0 && next->carts > cartsAt(bd, b.level) && b.status != WorkStatus::NoRoad &&
                    hubCartLoad(b) >= cartLoadFromPercent(up.maxHubLoad))
                    moreCarts = up.minHubJam <= 0 || hubJam(s.sandbox, defs, b, s.layout.roads.reach, cap) >= up.minHubJam;
                if (!moreStorage && !moreCarts) continue;
                if (!asked) saved = chainGoods(island, keep);
                asked = true;
                if (std::any_of(next->cost.materials.begin(), next->cost.materials.end(), [&](const GoodAmount& m) {
                        return m.first >= 0 && m.first < 64 && static_cast<usize>(m.first) < kMaxGoods &&
                               (((saved >> m.first) & 1u) || s.sandbox.city(island, player).stock[static_cast<usize>(m.first)] - m.second < keep[static_cast<usize>(m.first)]);
                    }))
                    continue;
                const BuildingHandle h = static_cast<BuildingHandle>(i);
                if (canUpgrade(s.sandbox, defs, h, player) != UpgradeError::None) continue;
                if (s.sandbox.player(player).money - next->cost.money < eco.reserveMoney) continue;
                out.push_back(UpgradeBuilding{b.origin});
                ++emitted;
                payCost(s.sandbox, next->cost, island, player);
                applyUpgrade(s.sandbox, defs, h);
                if (moreCarts && island < 64) upgradedForLoad |= u64{1} << island;
                break; // eine Stufe je Insel und Runde
            }
        }
    }

    // --- 2c. Baugebiet erweitern (Devlog 033): Markthaeuser --------------------------------------------------
    // Vor der Wachstumsphase, damit der Platz da ist, bevor er gebraucht wird. Regeln mit `expand` laufen
    // *nur* hier. Die Zielzahl kommt wie ueberall aus atLeast/perHouses (ein Markthaus je N Haeusern), die
    // **Obergrenze aber aus der Insel**: gesetzt wird nur, wo ein neuer Hub mindestens `r.minGain`
    // Bautiles neu erschliesst. Ist die Insel ausgereizt, findet die Phase nichts mehr und hoert von selbst
    // auf — dafuer braucht es kein `atMost` und keine Zahl, die an der Schwierigkeitsstufe haengt.
    //
    // Wichtig: ein erfolgloser Versuch zaehlt **nicht** als `st.fails`. In Phase 3 wuerde er das Ziel drei
    // Runden lang festhalten und die Wachstumsphase blockieren — hier ist "es lohnt sich gerade nicht" aber
    // der Normalfall und kein Fehlschlag. Genau deshalb ist das eine eigene Phase und keine normale Regel.
    //
    // Genau deshalb sucht sie mit einem **Viertel** des Budgets: ohne Fehlerzaehler wuerde sie auf einer
    // ausgereizten Insel sonst in jeder Runde das ganze Gebiet vergeblich absuchen und die Denkzeit
    // verdoppeln. Der Startoffset wandert ohnehin je Runde zufaellig durch das Fenster — ueber ein paar
    // Runden ist dieselbe Flaeche gesehen, nur verteilt.
    void phaseExpand() {
        for (const u8 island : s.islands) {
            if (emitted >= eco.maxCommands) break;
            if (!w.building(w.city(island, player).kontor)) continue;
            if ((savingForColony || savingForYard) && island == home) continue;
            bool built = false;
            for (const AiRule& r : ai.rules) {
                if (built) break;
                if (!r.expand) continue;
                if (!applies(r, island)) continue;
                i32 have = 0, houses = 0, standing = 0; // standing: houses and workshops, without hubs and fields
                for (usize i = 1; i < w.buildings.size(); ++i) {
                    const Building& b = w.buildings[i];
                    if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
                    if (!s.sandbox.building(static_cast<BuildingHandle>(i))) continue; // in dieser Runde abgerissen
                    if (!defs[b.def].hub && !defs[b.def].field && !defs[b.def].pier) ++standing;
                    // Nur **aktive** Hubs zaehlen. Ein Markthaus ohne Strasse zum Kontor hat keinen Bauradius, es
                    // erweitert also nichts; zaehlte es mit, haelt sich die KI mit toten Hubs fuer fertig und hoert
                    // dauerhaft auf zu erweitern (rene22, Insel 5: 4 Markthaeuser, 2 davon abgehaengt).
                    // Building::status traegt genau das — production.cpp setzt fuer hub && !hubActive NoRoad.
                    if (b.def == r.def && !(defs[b.def].hub && b.status == WorkStatus::NoRoad)) ++have;
                    if (defs[b.def].residence) ++houses;
                }
                i32 target = r.atLeast + (r.perHouses > 0 ? houses / r.perHouses : 0);
                if (r.atMost > 0) target = std::min(target, r.atMost);
                // Ueberlasteter Hub (Devlog 059): die Zielzahl zaehlt Wohnhaeuser, die Karren fahren aber fuer Betriebe.
                // Kommt ein eigener Hub mit dem Abholen nicht nach, darf ein weiterer entstehen, auch wenn die Haeuser
                // noch keinen rechtfertigen — angenommen wird er unten nur, wenn er dem Hub wirklich Betriebe abnimmt.
                HubLoadRule load;
                if (r.maxHubLoad > 0 && r.minLoadRelief > 0) {
                    load.minLoad = cartLoadFromPercent(r.maxHubLoad);
                    load.minJam = r.minHubJam;
                    load.islandCap = islandCapacity(s.sandbox, defs, island, player, s.layout.roads.hubActive);
                }
                const bool upgraded = island < 64 && (upgradedForLoad >> island) & 1u; // Phase 2b' hat gerade Karren nachgelegt
                const bool loaded = !upgraded && load.minLoad > 0 &&
                                    hubOverloaded(s.sandbox, defs, island, player, s.layout.roads.reach, s.layout.roads.hubActive, load);
                // Cramped (Devlog 097): a building that can be paid for has found no place for several rounds. The target
                // counts houses, so an island whose area is full before that number is reached never got another market
                // house, and never another house either; one hub set down on a poor spot was enough. Then a hub may come
                // that still opens enough land (minGain), so it is still the island that says when it ends. Read from the
                // memory of the growth phase: the goal it hung on last, and for how many rounds.
                // The same before it comes to that (minFree): less free grass than that in the own area, and the list still
                // wants a building here. Once the area is full there is no place left for the market house either. On a
                // colony too: one that grows bread and cloth for the town needs more land than a trading post opens. Not
                // before a few buildings stand: a trading post in the woods has little grass from the start, and two market
                // houses took the wood of the first woodcutter.
                const bool cramped = (r.atMost <= 0 || have < r.atMost) &&
                                     ((island == home && st.goalDef < defs.size() && !defs[st.goalDef].hub && st.fails >= eco.failsBeforeGiveUp &&
                                       affordable(s.sandbox, defs[st.goalDef], island, player, eco.reserveMoney)) ||
                                      (r.minFree > 0 && have >= target && standing >= std::max(1, r.perHouses) && freeGrass(island, r.minFree) < r.minFree &&
                                       anythingDue(island)));
                wantedSites(island);
                // One step only: a hub that brings it into reach. A march of market houses across a large island took the wood
                // of twenty houses and got there too late anyway.
                const bool wants = !s.wantSites.empty() && wantBase < defs[r.def].radius && (r.atMost <= 0 || have < r.atMost);
                if (!wants) s.wantSites.clear();
                if (have >= target && !cramped && !wants && !(loaded && (r.atMost <= 0 || have < r.atMost))) continue;
                // Sparen (Devlog 059): ein Hub ist ueberlastet, und fuer die Entlastung fehlt nur Geld oder Holz. Dann
                // baut die Wachstumsphase nichts — sie wuerde genau das Holz verbauen, auf das hier gewartet wird, und
                // dem Hub noch mehr Betriebe aufladen. Der Zustand "es wird gespart" steht in den Feldern, in denen
                // die Wachstumsphase ihre Ziele fuehrt (goal/goalDef/fails): einmal festgestellt, dass es einen Platz
                // gaebe, bleibt es dabei, bis gebaut ist — die Platzsuche wuerfelt ihren Startpunkt, und wer jede Runde
                // neu fragt, spart mal und verbaut mal.
                // **Begrenzt**, und zwar ohne eigenes Gedaechtnis: gespart wird nur in den ersten `holdRounds` Runden
                // jedes Zyklus von `holdCycle` Runden (abgelesen am Tick). Kommt das Holz nie oder findet sich doch
                // kein Platz, steht das Wachstum also hoechstens diesen Anteil der Zeit — ohne die Grenze setzte eine
                // dauerhaft ueberlastete Insel fast jede Runde aus (gemessen: die normale KI erreichte in 90 Minuten
                // keine Buerger mehr).
                const u64 round = w.tick / std::max<u64>(1, eco.thinkTicks);
                const u64 cycle = static_cast<u64>(std::max(r.holdCycle, r.holdRounds));
                const bool mayHold = loaded && r.holdRounds > 0 && cycle > 0 && round % cycle < static_cast<u64>(r.holdRounds);
                const bool saving = mayHold && st.goal == AiGoal::Expand && st.goalDef == r.def && st.fails >= 1;
                auto keepSaving = [&] {
                    st.fails = saving ? static_cast<u16>(std::min<u32>(st.fails + 1u, 0xFFFFu)) : u16{1};
                    st.goal = AiGoal::Expand;
                    st.goalDef = r.def;
                    holdGrowth = true;
                };
                const bool mayWait = have < target && r.saveHouses >= 0 && houses >= r.saveHouses && island < 64;
                if (!affordable(s.sandbox, defs[r.def], island, player, eco.reserveMoney)) {
                    if (saving || (mayHold && reliefSpotExists(r, island, load))) keepSaving();
                    // A house takes 3 wood, a market house 10: without this the houses snatched the wood round after round,
                    // and by the time there was enough, the land around the trading post was full.
                    if (mayWait && !hasMaterials(s.sandbox, defs[r.def], island, player)) savingForHub |= u64{1} << island;
                    continue;
                }
                // Neueste Hubs zuerst: dort liegt die Grenze, und dort findet hubGain die groessten Zugewinne.
                hubWindows(island, true);
                const u32 tries = windowTries(); // per area, as if all of them were searched
                // Something is wanted (Devlog 097): first the places from which a hub would reach it. Two samples out of a
                // whole building area hardly ever fall on the one edge that leads there.
                // Beyond the target (land is short, or something is wanted) there is no counter of failed attempts: on an island
                // that has no more to give the search would walk every building area in every round for nothing. So one area
                // a round, in turn; within a dozen rounds each of them has had its look.
                if (have >= target && !loaded && s.hubWins.size() > 1) {
                    const AiScratch::HubWin one = s.hubWins[static_cast<usize>((w.tick / std::max<u64>(1, eco.thinkTicks)) % s.hubWins.size())];
                    s.hubWins.assign(1, one);
                }
                if (wants) {
                    const IRect near = reachRect({wantNearest.x, wantNearest.y}, {wantNearest.w, wantNearest.h}, defs[r.def].radius), isl = w.islands[island - 1].bbox;
                    const i32 x0 = std::max(near.x, isl.x), y0 = std::max(near.y, isl.y), x1 = std::min(near.right(), isl.right()), y1 = std::min(near.bottom(), isl.bottom());
                    if (x1 > x0 && y1 > y0) s.hubWins.insert(s.hubWins.begin(), {0, {x0, y0, x1 - x0, y1 - y0}});
                }
                // Gewicht und Lagerkapazitaet fuer die Platzbewertung in findSpot bereitstellen (Muster wie `chain`).
                // Ausserhalb dieser Phase bleibt relief.weight 0, und die Platzwahl ist bitgleich zu Devlog 043.
                relief.weight = r.reliefWeight;
                relief.load = loaded ? load : HubLoadRule{};
                relief.cap = (r.minRelief > 0 || r.reliefWeight > 0)
                                 ? islandCapacity(s.sandbox, defs, island, player, s.layout.roads.hubActive)
                                 : 0;
                IVec2 origin{};
                // First without touching anything, then across own fields if one was in the way (Devlog 085, see placeInTerritory).
                s.layout.hitField = false;
                s.layout.forgetOpen(); // as in placeInTerritory: one flood for all windows of this hub
                s.layout.keepOpen = true;
                for (int pass = 0; pass < 2 && !built && (pass == 0 || s.layout.hitField); ++pass) {
                    crossFields = pass == 1;
                    for (const AiScratch::HubWin& hw : s.hubWins) {
                        if (!findSpot(r.def, island, hw.rect, true, origin, tries)) continue;
                        // Zwei Baugruende (Devlog 044): **Landgewinn** oder **Abholnot**. Bis hierher galt allein der
                        // Landgewinn — und der ist innerhalb des eigenen Kontorradius 0, weshalb ein Markthaus, das nur
                        // die Abholung verbessert haette, strukturell nie entstand (rene22, Suedast der Insel 3: sieben
                        // Betriebe haengen allein am Kontor, 9 von 26 mit vollem Puffer trotz Platz im Lager).
                        const i32 gain = hubGain(s.sandbox, defs, r.def, origin, island, s.layout.roads.hubActive);
                        const i32 rel = r.minRelief > 0
                                            ? hubRelief(s.sandbox, defs, r.def, origin, island, player, s.layout.roads.reach, relief.cap)
                                            : 0;
                        // Die Zielzahl aus den Haeusern gilt fuer Landgewinn und Stau; ueber sie hinaus traegt nur die Entlastung.
                        const bool byGain = (have < target || cramped) && gain >= r.minGain;
                        const bool byWant = wants && wantDistance(origin, r.def) < wantBase;
                        const bool byRelief = have < target && r.minRelief > 0 && rel >= r.minRelief;
                        const bool byLoad = loaded && hubLoadRelief(s.sandbox, defs, r.def, origin, island, player, s.layout.roads.reach,
                                                                     s.layout.roads.hubActive, load) >= r.minLoadRelief;
                        if (!byGain && !byRelief && !byLoad && !byWant) continue;
                        // Too long a way ends the search for this round. Going on to the next area was tried (Devlog 102): it brought
                        // nothing on any map and cost the easy AI residents on the cold island.
                        if (!fitsRound(1 + routeCommands())) break;
                        if (!packageAffordable(r.def, origin, island, true)) { // a bridge on the way costs wood as well
                            if (mayWait) savingForHub |= u64{1} << island;
                            continue;
                        }
                        placeAny(s.sandbox, defs, r.def, origin, island, player);
                        payCost(s.sandbox, defs[r.def], island, player, origin);
                        out.push_back(PlaceBuilding{r.def, origin});
                        ++emitted;
                        layRoute(island);
                        st.goal = AiGoal::Expand;
                        st.goalDef = r.def;
                        st.fails = 0;
                        built = true;
                        if (crossFields) ++ps.fieldCrossings;
                        break;
                    }
                }
                crossFields = false;
                s.layout.keepOpen = false;
                relief.weight = 0; // nur fuer die Platzsuche dieser Regel
                relief.load = {};
                s.wantSites.clear();
                // Bezahlbar, aber in dieser Runde kein passender Platz unter den gewuerfelten Kandidaten: weiter sparen,
                // die naechste Runde sucht woanders.
                if (!built && saving) keepSaving();
            }
            if (built) break;
        }
    }

    // --- 3. Versorgung und Wachstum: je Insel die erste Regel, deren Zielzahl ueber der Ist-Zahl liegt ------
    // Die erste Insel, die baut oder an einer Regel haengen bleibt, beendet die Phase (wie M14 mit einer Insel);
    // eine Insel, deren Regeln alle erfuellt oder aufgegeben sind, gibt an die naechste weiter.
    void phaseGrowth() {
        if (holdGrowth) return; // gespart wird auf ein Markthaus, das einen ueberlasteten Hub entlastet (Phase 2c)
        for (const u8 island : s.islands) {
            if (emitted >= eco.maxCommands) break;
            const Building* kontor = w.building(w.city(island, player).kontor);
            if (!kontor) continue;
            hubWindows(island, false); // aeltester Hub zuerst: die Siedlung waechst von innen nach aussen
            s.count.assign(defs.size(), 0);
            i32 houses = 0;
            for (usize i = 1; i < w.buildings.size(); ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
                if (!s.sandbox.building(static_cast<BuildingHandle>(i))) continue; // in dieser Runde abgerissen
                ++s.count[b.def];
                if (defs[b.def].residence) ++houses;
            }
            bool done = false; // gebaut oder haengen geblieben
            // How long to wait for a rule that fails (Devlog 085). `st.fails` counts the rounds in a row without a building, and
            // that patience is spent rule by rule, in order: `failsBeforeGiveUp` rounds each, `essentialPatience` for the first
            // building of its kind — a house in between takes the land the weaver still needs. So every rule gets its turn in
            // the end. Before, only one goal was remembered: two rules without a spot took turns in it, neither ever gave up,
            // and the houses behind them never came. Rules without a spot stay passed over after a building (`blocked`), they are
            // tried every round anyway; one that only waits for material is waited for again.
            u32 patience = st.goal == AiGoal::Expand ? 1u : st.fails + 1u, blocked = 0;
            // Waiting without holding the list (Devlog 097). A colony makes neither tools nor bricks, its material comes by ship:
            // a rule there that cannot be paid for is no failed attempt, the list goes on and so does the next island. Before,
            // a colony short of four bricks stopped the home island every other round. At home the same holds for a rule with
            // `forGood` that lacks something a house does not cost: the houses behind a paper mill without bricks go on. What
            // such a rule waits for is held back, rules behind it only build if enough is left for it. A rule at home that
            // lacks nothing but wood is waited for as before, it is built a few rounds later.
            std::array<i32, kMaxGoods> held{};
            bool holding = false;
            const bool colony = island != home;
            for (const AiRule& r : ai.rules) {
                if (r.expand) continue; // Erweiterungsregel, siehe Phase 2c
                if (!applies(r, island)) continue;
                // Schleifenschutz (M20): was gerade abgerissen wurde, wird eine Weile nicht wieder gebaut
                if (st.lastDemolishTick != 0 && r.def == st.lastDemolishDef && w.tick < static_cast<u64>(st.lastDemolishTick) + eco.demolishCooldown) continue;
                if (s.count[r.def] >= targetOf(r, island, houses)) continue; // Ziel erfuellt, naechste Regel
                if (defs[r.def].residence && s.count[r.def] >= r.atLeast && savesMaterial(island)) continue;
                // The wood goes to the shipyard first (shipNeed); a woodcutter brings more of it
                if (savingForYard && island == home && s.count[r.def] >= r.atLeast && !(defs[r.def].resource.terrainMask & terrainBit(Terrain::Forest))) continue;
                if (r.forGood < 0 && s.count[r.def] >= r.atLeast && keptForLater(defs[r.def].cost, island, false)) continue;
                if (r.forGood >= 0 && keptForLater(defs[r.def].cost, island, true)) continue;
                const BuildingDef::Cost& cost = defs[r.def].cost;
                const IslandCity& city = s.sandbox.city(island, player);
                auto stockOf = [&](const GoodAmount& m) { return m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods ? city.stock[static_cast<usize>(m.first)] : 0; };
                if (holding && std::any_of(cost.materials.begin(), cost.materials.end(), [&](const GoodAmount& m) {
                        return m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods && held[static_cast<usize>(m.first)] > 0 &&
                               stockOf(m) - m.second < held[static_cast<usize>(m.first)];
                    }))
                    continue;
                if ((colony || r.forGood >= 0) && !affordable(s.sandbox, defs[r.def], island, player, eco.reserveMoney)) {
                    auto keeps = [&](const GoodAmount& m) { return m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods && (colony || m.first >= 64 || !((houseCost >> m.first) & 1u)); };
                    if (colony || std::any_of(cost.materials.begin(), cost.materials.end(), [&](const GoodAmount& m) { return keeps(m) && stockOf(m) < m.second; })) {
                        for (const GoodAmount& m : cost.materials)
                            if (keeps(m)) held[static_cast<usize>(m.first)] += m.second;
                        holding = true;
                        continue;
                    }
                }

                // How long this rule is waited for, see below. One the list has given up on for now (it found no spot for that
                // many rounds) is still looked at, but only every fourth round, each rule in a round of its own (Devlog 097).
                // A search that finds nothing walks every building area; with the longer chains half a dozen rules are due on
                // a full island, and all of them searched in every round.
                const u32 need = std::max<u32>(1, s.count[r.def] < r.atLeast ? eco.essentialPatience : eco.failsBeforeGiveUp);
                if (patience > need && ((w.tick / std::max<u64>(1, eco.thinkTicks) + static_cast<u64>(&r - ai.rules.data())) & 3u) != 0 &&
                    affordable(s.sandbox, defs[r.def], island, player, eco.reserveMoney)) {
                    patience -= need;
                    blocked += need;
                    continue;
                }
                spotMinEff = r.minEfficiency;
                const bool placed = placeInTerritory(r.def, island, true);
                spotMinEff = 0;
                // A mill has its sites and nowhere else to go: waiting does not bring another one (Devlog 097)
                if (!placed && !mustWait && defs[r.def].river) continue;
                if (placed) { // gebaut: Ziel erreicht, Runde vorbei
                    st.goal = defs[r.def].residence ? AiGoal::Housing : AiGoal::Supply;
                    st.goalDef = r.def;
                    st.fails = static_cast<u16>(std::min<u32>(blocked, 0xFFFFu));
                    // Ein Hof bringt seine Felder gleich mit (Devlog 041). Sonst sieht ihn Phase 2 erst in der naechsten
                    // Runde — er stuende 6-12 s bei 0 % und damit schon in der Naehe des Abriss-Kriteriums NoResource.
                    // Die Reihenfolge in `out` stimmt: erst der Hof, dann seine Felder, und applyCommands arbeitet die
                    // Liste in dieser Reihenfolge ab — canPlace sieht den Hof also, wenn das Feld an die Reihe kommt.
                    if (fieldsLeft > 0 && !defs[r.def].resource.buildingDefs.empty() && lastPlaced.x >= 0)
                        topUpFields(s.sandbox.at(lastPlaced.x, lastPlaced.y).building, fieldsLeft);
                    done = true;
                    break;
                }
                // No feedback channel (THREADING.md §6): the AI only remembers for how many rounds it has been waiting, and
                // looks at the state of the world again in the next one.
                if (patience > need) {
                    patience -= need;
                    if (!mustWait) blocked += need;
                    continue;
                }
                st.fails = static_cast<u16>(std::min<u32>(st.goal == AiGoal::Expand ? 1u : st.fails + 1u, 0xFFFFu));
                st.goal = defs[r.def].residence ? AiGoal::Housing : AiGoal::Supply;
                st.goalDef = r.def;
                done = true;
                break;
            }
            if (done) return;
        }
        st.fails = 0; // nothing to wait for on any island
    }

    // --- 4. Steuern je Insel: wachsen lassen, solange Platz ist; sonst kassieren ----------------------------
    void phaseTaxes() {
        if (d.population) {
            const PopulationDef& pop = d.pop();
            for (const u8 island : s.islands) {
                std::array<TierStats, kMaxTiers> tiers{};
                tierStats(w, d, tiers, island, player);
                for (usize t = 0; t < pop.tiers.size() && t < kMaxTiers; ++t) {
                    if (tiers[t].houses == 0) continue;
                    // Careful: above growthMaxTax nobody moves in, and nobody advances either (population.cpp). So the AI only
                    // collects once a tier is full *and* the last one. Full means at the limit the goods in stock allow (Devlog 089),
                    // not houses times maxResidents: with a good missing that would never be reached.
                    const bool room = tiers[t].residents < tiers[t].capacity;
                    const bool canAdvance = t + 1 < pop.tiers.size();
                    const u8 want = static_cast<u8>(std::clamp(room || canAdvance ? pop.growthMaxTax : pop.stayMaxTax, 0, 200));
                    if (w.taxRateOf(island, player, static_cast<u8>(t)) == want) continue;
                    if (emitted >= eco.maxCommands) break;
                    out.push_back(SetTax{island, static_cast<u8>(t), want});
                    ++emitted;
                    st.goal = AiGoal::Taxes;
                }
            }
        }
    }

    // --- 5. Pave busy roads (Devlog 071) ------------------------------------------------------------------------
    // Where the carts are right now says where a faster road pays off: near hubs many ways overlap, so paving starts there
    // and grows outwards. Counted from the snapshot, no memory — the same world always gives the same tiles.
    void phasePave() {
        const AiPaveDef& pave = ai.pave;
        const i32 stone = roadDefIndex(defs, kRoadStone);
        if (!pave.on || eco.pavePerRound == 0 || stone < 0 || emitted >= eco.maxCommands) return;
        const BuildingDef& sd = defs[static_cast<usize>(stone)];
        s.traffic.clear();
        for (const Cart& c : w.carts) {
            if (c.state == CartState::Idle || c.home >= w.buildings.size() || w.buildings[c.home].owner != player) continue;
            for (const IVec2 t : c.path)
                if (isRoadOfAt(s.sandbox, t.x, t.y, player) && s.sandbox.at(t.x, t.y).roadType < sd.roadLevel)
                    s.traffic.push_back(static_cast<u32>(t.y) * static_cast<u32>(w.size.x) + static_cast<u32>(t.x));
        }
        if (s.traffic.empty()) return;
        // Count equal tiles, then the busiest first; ties: the smaller tile index.
        std::sort(s.traffic.begin(), s.traffic.end());
        s.busy.clear();
        for (usize i = 0; i < s.traffic.size();) {
            usize j = i;
            while (j < s.traffic.size() && s.traffic[j] == s.traffic[i]) ++j;
            if (static_cast<i32>(j - i) >= pave.minTraffic) s.busy.push_back({static_cast<u32>(j - i), s.traffic[i]});
            i = j;
        }
        if (s.busy.empty()) return;
        std::sort(s.busy.begin(), s.busy.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        roadReach(s.sandbox, defs, s.layout.roads); // the round has built in between
        u32 paved = 0;
        for (const auto& [count, idx] : s.busy) {
            if (paved >= eco.pavePerRound || emitted >= eco.maxCommands) break;
            const IVec2 t{static_cast<i32>(idx % static_cast<u32>(w.size.x)), static_cast<i32>(idx / static_cast<u32>(w.size.x))};
            const BuildingDef::Cost& cost = costAt(s.sandbox, sd, t);
            if (s.sandbox.player(player).money - cost.money < std::max(eco.reserveMoney, pave.reserveMoney)) continue;
            u8 island = 0;
            if (canPlace(s.sandbox, defs, static_cast<u16>(stone), t, player, s.layout.roads.hubActive, false, &island) != PlaceError::None) continue;
            const IslandCity& city = s.sandbox.city(island, player);
            bool spare = true;
            for (const GoodAmount& m : cost.materials)
                spare = spare && (m.first < 0 || city.stock[static_cast<usize>(m.first)] - m.second >= pave.reserveMaterial);
            if (!spare) continue;
            placeRoad(s.sandbox, t, player, sd.roadLevel);
            payCost(s.sandbox, cost, island, player);
            out.push_back(PlaceBuilding{static_cast<u16>(stone), t});
            ++emitted;
            ++paved;
        }
    }

    // A site for a mine beside every deposit that still holds something, so that the settlement does not build over it long
    // before the mine is unlocked (Devlog 085). Only for an AI whose rules know mines.
    // Since Devlog 097 also the best site by the river for a paper mill, on every island the rule may build it. The mill is
    // unlocked late, and by then houses and fields stood on the few good sites. Only for a party that sails: without a colony
    // it never has the safflower, and the mill is never built.
    void keepSites() {
        s.layout.keepFree.clear();
        s.layout.keepFor.clear();
        auto keep = [&](IVec2 at, IVec2 fp, u16 forDef) {
            s.layout.keepFree.push_back({at.x, at.y, fp.x, fp.y});
            s.layout.keepFor.push_back(forDef);
        };
        for (const AiRule& r : ai.rules) {
            const BuildingDef& bd = defs[r.def];
            if (bd.depositGood < 0) continue;
            for (const Deposit& o : w.deposits)
                if (const IVec2 at = freeMineSite(w, defs, bd, o, 0); at.x >= 0) keep(at, bd.footprint, LayoutScratch::kKeepForNobody);
        }

        // The mill's site after those of the mines: the best one that does not crowd a mine out. A mill right beside the only
        // place for the mine cost one party its tools for the whole game.
        s.millSites.clear();
        for (const AiRule& r : ai.rules) {
            const BuildingDef& bd = defs[r.def];
            if (!bd.river || !sails || r.expand) continue;
            for (const u8 island : s.islands) {
                if (r.where == (island == home ? AiRule::Where::Colony : AiRule::Where::Home)) continue;
                if (std::any_of(s.millSites.begin(), s.millSites.end(), [&](const AiScratch::ChainSite& c) { return c.def == r.def && c.island == island; })) continue;
                for (const IVec2 at : s.sites.rivers(w, defs, r.def, island, player)) {
                    if (s.layout.keptFree(at, bd.footprint, 1)) continue;
                    keep(at, bd.footprint, r.def);
                    s.millSites.push_back({r.def, at, island});
                    break;
                }
            }
        }
        keepChainSites();
        keepYardSite();
    }

    // The def of the shipyard, -1 without one
    i32 yardDef() const {
        for (usize i = 0; i < defs.size(); ++i)
            if (defs[i].production.ship >= 0 && static_cast<usize>(defs[i].production.ship) < d.ships.size()) return static_cast<i32>(i);
        return -1;
    }

    // A place on the coast for the shipyard (Devlog 108), once there is a colony a second ship could serve: by the time one was
    // needed, houses and fishers often stood along the whole coast. After all other kept ground, away from
    // the trading post, and not before the home makes what the yard costs: with a little less room for houses a party had no mine
    // yet when its tools ran out, and stopped growing for good.
    void keepYardSite() {
        const i32 yard = yardDef();
        const Building* kontor = w.building(w.city(home, player).kontor);
        if (!sails || exp.shipBacklog <= 0 || yard < 0 || s.islands.size() < 2 || !kontor) return;
        for (usize i = 1; i < w.buildings.size(); ++i)
            if (w.buildings[i].alive && w.buildings[i].owner == player && w.buildings[i].def == static_cast<u16>(yard)) return; // it stands
        for (const GoodAmount& m : defs[static_cast<usize>(yard)].cost.materials)
            if (!madeOn(w, defs, player, home, m.first)) return;
        constexpr i32 kAway = 8; // two houses and the roads around them
        freeSeaSites(w, defs, static_cast<u16>(yard), home, player, kontor->origin, 8 * SiteCache::kMaxSites, s.siteList);
        const IVec2 fp = defs[static_cast<usize>(yard)].footprint;
        for (const IVec2 at : s.siteList) {
            if (footprintDistance(at, fp, kontor->origin, footprintOf(defs, *kontor)) < kAway || s.layout.keptFree(at, fp, 1)) continue;
            s.layout.keepFree.push_back({at.x, at.y, fp.x, fp.y});
            s.layout.keepFor.push_back(static_cast<u16>(yard));
            break;
        }
    }

    // Ground for the first building of each kind of the chains at home (Devlog 097): a 2x2 site for a workshop, 4x4 for a farm,
    // which stands in its corner with its twelve fields around two sides and the road on the other two. The kite chain is
    // unlocked late and waits for bricks and tools, smelter and toolsmith wait for the mine; by then the houses had taken
    // every spot, and free grass that is scattered between them is no place for a farm. Near the mill or the mine, so that
    // the ways are short. Worked out anew every round: as long as the ground stays free it is the same site, and once the
    // building stands it is gone.
    void keepChainSites() {
        s.chainSites.clear();
        if (!w.building(w.city(home, player).kontor)) return;
        countOwn(w, defs, player, home, s.islandCount);
        const u32 homeMask = w.islands[home - 1].fertilityMask;
        // Where the chain will stand: by the site of the mill or the mine once the building area reaches it, or by the one
        // that stands. Never around the trading post: with no river in reach yet the kept ground lay in a ring around it,
        // and on one map the party could not lay a single road out of it.
        IVec2 byMill{-1, -1}, byMine{-1, -1};
        for (const AiScratch::ChainSite& c : s.millSites)
            if (c.island == home) byMill = c.origin;
        for (usize i = 0; i < s.layout.keepFree.size() && byMine.x < 0; ++i) { // the mine sites come first in the list
            const IRect& r = s.layout.keepFree[i];
            if (s.layout.keepFor[i] == LayoutScratch::kKeepForNobody && w.inBounds(r.x, r.y) && w.at(r.x, r.y).island == home && ownGround(home, {r.x, r.y}, {r.w, r.h})) byMine = {r.x, r.y};
        }
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.island != home || b.def >= defs.size()) continue;
            if (byMill.x < 0 && defs[b.def].river) byMill = b.origin;
            if (byMine.x < 0 && defs[b.def].depositGood >= 0) byMine = b.origin;
        }
        for (const AiRule& r : ai.rules) {
            if ((r.forGood < 0 && r.with < 0) || r.expand || r.where == AiRule::Where::Colony || r.def >= defs.size()) continue;
            const BuildingDef& bd = defs[r.def];
            if (bd.river || bd.depositGood >= 0 || bd.resource.terrainMask != 0 || static_cast<u8>(AiDef::level(prof.economy) + 1) < r.minEconomy || !fertile(bd, homeMask)) continue;
            if (r.forGood >= 0 && !sails) continue;
            if (std::any_of(s.chainSites.begin(), s.chainSites.end(), [&](const AiScratch::ChainSite& c) { return c.def == r.def; })) continue; // one at a time
            // The first of its kind from the start, long before it is unlocked; a further one (the second kite chain) once
            // its rule asks for it
            if (s.islandCount[r.def] > 0 && (r.forGood < 0 || s.islandCount[r.def] >= targetOf(r, home, homeHouses) || !applies(r, home))) continue;
            if (s.islandCount[r.def] == 0 && r.forGood >= 0 && !canMake(w, defs, r.forGood, player, home, s.sites)) continue;
            const bool farm = !bd.resource.buildingDefs.empty();
            const IVec2 size = farm ? IVec2{bd.footprint.x + 2, bd.footprint.y + 2} : bd.footprint;
            auto usable = [&](IVec2 o) {
                for (i32 y = o.y - 1; y <= o.y + size.y; ++y)
                    for (i32 x = o.x - 1; x <= o.x + size.x; ++x) {
                        if (!w.inBounds(x, y)) return false;
                        const bool inside = x >= o.x && x < o.x + size.x && y >= o.y && y < o.y + size.y;
                        const Tile& t = w.at(x, y);
                        if (const Building* b = w.buildingAt(x, y); b && (inside || (b->def < defs.size() && !defs[b->def].field))) return false;
                        if (!inside) continue;
                        if (t.island != home || t.roadOwner != 0 || !(bd.terrainMask & terrainBit(t.terrain == Terrain::Forest ? Terrain::Grass : t.terrain))) return false;
                    }
                if (s.layout.keptFree(o, size, 1) || !ownGround(home, o, size)) return false;
                // The building search spares the wood of an own woodcutter (keepForest): ground there was kept for nobody (Devlog 102)
                return !eco.keepForest || !footprintOnOwnForest(w, defs, o, size, home, player);
            };
            constexpr i32 kRings = 14; // as far as a market house reaches, and a bit
            const IVec2 anchor = r.forGood >= 0 ? byMill : byMine;
            if (anchor.x < 0) continue;
            IVec2 best{-1, -1};
            for (i32 ring = 0; ring <= kRings && best.x < 0; ++ring)
                for (i32 dy = -ring; dy <= ring && best.x < 0; ++dy)
                    for (i32 dx = -ring; dx <= ring && best.x < 0; ++dx)
                        if (std::max(std::abs(dx), std::abs(dy)) == ring && usable({anchor.x + dx, anchor.y + dy})) best = {anchor.x + dx, anchor.y + dy};
            if (best.x < 0) continue;
            s.layout.keepFree.push_back({best.x, best.y, size.x, size.y});
            s.layout.keepFor.push_back(r.def);
            s.chainSites.push_back({r.def, best, home});
        }
    }

    void prepare() {
        s.sites.entries.clear();
        s.hubRefsIsland = 0;
        homeHouses = housesOn(w, defs, player, home);
        sails = exp.sea && (homeHouses >= exp.seaHouses || s.islands.size() > 1 || underWay());
        s.sites.moreFertility = fertilityOverseas(w, exp, player, st.sea.failedMask, sails);
        countOwn(w, defs, player, 0, s.ownCount);
        houseCost = houseGoods(defs);
        for (usize i = 0; i < w.ships.size() && voyager == 0; ++i)
            if (w.ships[i].owner == player && !w.ships[i].route.active) voyager = static_cast<u16>(i + 1);
        keepSites();
    }

    void run() {
        prepare();
        phaseDemolish();
        phaseConnect();
        phaseVillageTrade();
        phaseEfficiency();
        phaseSea();
        phaseShipyard();
        phaseUpgrade();
        phaseExpand();
        phaseGrowth();
        phaseTaxes();
        phasePave();
    }
};

} // namespace

AiState aiCommands(const World& w, const SimDefs& d, u8 player, AiState st, std::vector<Command>& out) {
    if (!d.ai || !validPlayer(player) || w.player(player).kind != PlayerKind::Ai) return st;
    if (w.tick < st.nextThink) return st;
    const AiDef& ai = *d.ai;
    const AiProfile prof = st.profile;
    const AiEconomyDef& eco = ai.eco(prof);
    const AiExpansionDef& exp = ai.exp(prof);
    const u32 thinkTicks = std::max(1u, eco.thinkTicks);
    st.nextThink = w.tick + thinkTicks;

    const BuildingDefs defs = d.buildings;
    AiScratch& s = scratch();
    // Eigene Inseln (M20: mehrere). Die Heimat ist die mit dem aeltesten Kontor (homeIslandOf) — nicht die kleinste
    // ID, sonst wuerde eine Kolonie auf einer niedrigeren Insel zur Heimat. Sie plant zuerst; damit eine Kolonie nicht
    // verhungert, kommt sie in jeder zweiten Runde zuerst dran — deterministisch aus dem Tick, kein RNG.
    const u8 home = homeIslandOf(w, player);
    if (home == 0) return st;
    s.islands.clear();
    s.islands.push_back(home);
    for (const Island& isl : w.islands)
        if (isl.id != home && w.building(isl.city(player).kontor)) s.islands.push_back(isl.id);
    if (s.islands.size() > 1 && ((w.tick / thinkTicks) % 2) == 1) std::rotate(s.islands.begin(), s.islands.begin() + 1, s.islands.end());

    AiPartyStats& ps = simStats().ai[player - 1];
    ++ps.rounds;
    const usize outBefore = out.size();
    const u64 triesBefore = simStats().layoutTiles;
    const u64 sparedBefore = simStats().forestSpared;

    s.sandbox = w; // Folgebauten duerfen sich innerhalb einer Runde nicht ueberlappen
    const i32 roadDef = roadDefIndex(defs);
    const u16 road = roadDef >= 0 ? static_cast<u16>(roadDef) : u16{0xFFFF};

    AiRound round{w, d, player, st, out, ai, prof, eco, exp, defs, s, home, ps, roadDef, road};
    round.run();

    ps.commands += out.size() - outBefore;
    ps.placeTries += simStats().layoutTiles - triesBefore;
    ps.forestSpared += simStats().forestSpared - sparedBefore;
    return st;
}

void aiKeptGround(const World& w, const SimDefs& d, u8 player, std::vector<AiKept>& out) {
    out.clear();
    const u8 home = validPlayer(player) ? homeIslandOf(w, player) : u8{0};
    if (!d.ai || home == 0) return;
    AiScratch& s = scratch();
    s.islands.assign(1, home);
    for (const Island& isl : w.islands)
        if (isl.id != home && w.building(isl.city(player).kontor)) s.islands.push_back(isl.id);
    s.sandbox = w;
    AiState st = w.aiState(player);
    std::vector<Command> none;
    const AiProfile prof = st.profile;
    const i32 roadDef = roadDefIndex(d.buildings);
    AiRound round{w,  d,    player, st,      none, *d.ai, prof, d.ai->eco(prof), d.ai->exp(prof), d.buildings, s,
                  home, simStats().ai[player - 1], roadDef, roadDef >= 0 ? static_cast<u16>(roadDef) : u16{0xFFFF}};
    round.prepare();
    for (usize i = 0; i < s.layout.keepFree.size(); ++i) out.push_back({s.layout.keepFree[i], s.layout.keepFor[i]});
}

void aiSlots(const World& w, const SimDefs& d, std::vector<u8>& out) {
    out.clear();
    if (!d.ai) return;
    for (u8 p = 1; p <= kMaxPlayers; ++p) { // aufsteigende Slot-Reihenfolge (R4)
        if (w.player(p).kind != PlayerKind::Ai) continue;
        if (w.tick < w.aiState(p).nextThink) continue; // wuerde nur den unveraenderten Zustand liefern
        out.push_back(p);
    }
}

void aiPlanFor(const World& w, const SimDefs& d, u8 player, AiPlan& out) {
    out.player = player;
    out.cmds.clear();
    out.state = validPlayer(player) ? aiCommands(w, d, player, w.aiState(player), out.cmds) : AiState{};
}

void aiApply(World& w, std::span<const AiPlan> plans, std::vector<PlayerCommand>& out) {
    for (const AiPlan& p : plans) {
        if (!validPlayer(p.player)) continue;
        w.aiState(p.player) = p.state;
        u32 seq = 0;
        for (const Command& c : p.cmds) out.push_back(PlayerCommand{p.player, c, seq++});
    }
}

// Erst alle planen, dann alle uebernehmen. Vor M16 wurde der Folgezustand jeder Partei sofort in die Welt
// geschrieben, die naechste plante also gegen eine Welt mit dem schon aktualisierten `ai`-Eintrag der
// vorigen. Das ist gleichwertig, weil `aiCommands` fremde `ai`-Eintraege gar nicht liest (ihr eigener
// kommt als Parameter) — und genau diese Eigenschaft haelt ein Test fest. Ohne sie duerften die Parteien
// nicht alle auf **demselben** Snapshot planen, und M16 waere nicht bitgleich zu M15.
void aiThink(World& w, const SimDefs& d, std::vector<PlayerCommand>& out) {
    static thread_local std::vector<u8> slots;   // Scratch, R7
    static thread_local std::vector<AiPlan> plans;
    aiSlots(w, d, slots);
    if (slots.size() > plans.size()) plans.resize(slots.size());
    for (usize i = 0; i < slots.size(); ++i) aiPlanFor(w, d, slots[i], plans[i]);
    aiApply(w, std::span<const AiPlan>{plans.data(), slots.size()}, out);
}

} // namespace neuland::sim
