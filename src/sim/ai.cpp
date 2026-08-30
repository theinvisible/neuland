#include "sim/ai.h"

#include "sim/economy.h"
#include "sim/layout.h"
#include "sim/population.h"

#include <algorithm>

namespace anno::sim {

namespace {

// Arbeitsspeicher einer Planungsrunde. Thread-gebunden (THREADING.md R7); wird je Aufruf gefuellt, das
// Ergebnis haengt also nur von den Argumenten ab.
struct AiScratch {
    World sandbox;               // Kopie, auf der Folgebauten geprueft werden (Muster aus buildSettlement)
    LayoutScratch layout;
    std::vector<i32> count;      // lebende eigene Gebaeude je Def auf der eigenen Insel
    std::vector<IVec2> route;
};
AiScratch& scratch() {
    static thread_local AiScratch s;
    return s;
}

// Insel, auf der `player` sein Kontor hat (M14: genau eine). 0 = keine.
u8 homeIsland(const World& w, u8 player) {
    for (const Island& isl : w.islands)
        if (isl.city(player).kontor != 0) return isl.id;
    return 0;
}

// Feld-Def, die zu diesem Hof gehoert (BuildingDef::fieldFor), -1 wenn keine.
i32 fieldDefFor(BuildingDefs defs, u16 farmDef) {
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].field && defs[i].fieldFor == static_cast<i32>(farmDef)) return static_cast<i32>(i);
    return -1;
}

// Kann sich die Partei das leisten? Geld nach Abzug der Reserve, Material im Insel-Lager.
bool affordable(const World& w, const BuildingDef& d, u8 island, u8 player, i64 reserve) {
    return w.player(player).money - d.cost.money >= reserve && hasMaterials(w, d, island, player);
}

} // namespace

AiState aiCommands(const World& w, const SimDefs& d, u8 player, AiState st, std::vector<Command>& out) {
    if (!d.ai || !validPlayer(player) || w.player(player).kind != PlayerKind::Ai) return st;
    if (w.tick < st.nextThink) return st;
    const AiDef& ai = *d.ai;
    st.nextThink = w.tick + std::max(1u, ai.thinkTicks);

    const BuildingDefs defs = d.buildings;
    const u8 island = homeIsland(w, player);
    if (island == 0) return st;
    const Building* kontor = w.building(w.city(island, player).kontor);
    if (!kontor) return st;

    AiScratch& s = scratch();
    s.sandbox = w; // Folgebauten duerfen sich innerhalb einer Runde nicht ueberlappen
    const i32 roadDef = roadDefIndex(defs);
    const u16 road = roadDef >= 0 ? static_cast<u16>(roadDef) : u16{0xFFFF};
    const i32 range = std::max(1, ai.buildRange);
    const IRect window{kontor->origin.x - range, kontor->origin.y - range, 2 * range + 1, 2 * range + 1};
    u32 emitted = 0;

    // Ein Gebaeude setzen: im Sandkasten pruefen und buchen, damit die naechste Entscheidung derselben
    // Runde den Platz und die Kosten schon sieht. Nach aussen geht nur der Command.
    // Gebaeude und Strassenweg sind ein *Paket*: passt der Weg nicht mehr ins Command-Budget, wird gar nicht
    // gebaut. Sonst stuende der Betrieb da und der halbe Weg dazu — Status NoRoad, und die naechste Runde
    // faengt von vorn an.
    auto place = [&](u16 def, IRect win, bool withRoads) {
        if (emitted >= ai.maxCommands || def >= defs.size()) return false;
        if (!affordable(s.sandbox, defs[def], island, player, ai.reserveMoney)) return false;
        const auto winCells = static_cast<u32>(win.w) * static_cast<u32>(win.h);
        if (winCells == 0) return false;
        const u32 offset = static_cast<u32>(st.rng.next() % winCells); // sonst waechst jede Siedlung von links oben
        IVec2 origin{};
        if (!findBuildSpot(s.sandbox, defs, def, island, player, win, offset, ai.maxPlaceTries, withRoads, road,
                           s.layout, origin, s.route))
            return false;
        const usize needed = 1 + (withRoads ? s.route.size() : 0);
        if (emitted + needed > ai.maxCommands) return false;
        placeBuilding(s.sandbox, defs, def, origin, island, player);
        payCost(s.sandbox, defs[def], island, player);
        out.push_back(PlaceBuilding{def, origin});
        ++emitted;
        if (withRoads)
            for (const IVec2 t : s.route) {
                placeBuilding(s.sandbox, defs, road, t, island, player);
                payCost(s.sandbox, defs[static_cast<usize>(road)], island, player);
                out.push_back(PlaceBuilding{road, t});
                ++emitted;
            }
        return true;
    };

    // --- 1. Anbindung: eigene Betriebe ohne Strasse ans Netz holen ------------------------------------
    if (roadDef >= 0)
        for (usize i = 1; i < w.buildings.size() && emitted < ai.maxCommands; ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.island != island || b.status != WorkStatus::NoRoad) continue;
            if (b.def >= defs.size()) continue;
            if (!findRoadRoute(s.sandbox, defs, road, b.origin, defs[b.def].footprint, island, player, s.layout, s.route))
                continue;
            if (emitted + s.route.size() > ai.maxCommands) continue; // ganzer Weg oder keiner
            bool paid = true;
            for (const IVec2 t : s.route) {
                if (!affordable(s.sandbox, defs[static_cast<usize>(road)], island, player, ai.reserveMoney)) { paid = false; break; }
                placeBuilding(s.sandbox, defs, road, t, island, player);
                payCost(s.sandbox, defs[static_cast<usize>(road)], island, player);
                out.push_back(PlaceBuilding{road, t});
                ++emitted;
            }
            if (paid) st.goal = AiGoal::Connect;
        }

    // --- 2. Effizienz: Felder nachlegen, Wald pflanzen ------------------------------------------------
    for (usize i = 1; i < w.buildings.size() && emitted < ai.maxCommands; ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
        const BuildingDef& bd = defs[b.def];
        if (!bd.resource.active() || b.efficiency >= 100) continue;
        const IRect area = reachRect(b.origin, bd.footprint, bd.resource.radius);
        if (!bd.resource.buildingDefs.empty()) {
            if (const i32 fd = fieldDefFor(defs, b.def); fd >= 0 && place(static_cast<u16>(fd), area, false)) st.goal = AiGoal::Efficiency;
        } else if (bd.resource.terrainMask & terrainBit(Terrain::Forest)) {
            // Wald pflanzen: erstes freies Gras-Tile im Radius. Kein Bauplatz, deshalb ohne findBuildSpot.
            for (i32 y = area.y; y < area.bottom() && emitted < ai.maxCommands; ++y)
                for (i32 x = area.x; x < area.right() && emitted < ai.maxCommands; ++x)
                    if (canPlantForest(s.sandbox, defs, {x, y}, player) == PlaceError::None) {
                        s.sandbox.at(x, y).terrain = Terrain::Forest; // im Sandkasten, damit das naechste Tile weiterrueckt
                        out.push_back(PlantForest{{x, y}});
                        ++emitted;
                        st.goal = AiGoal::Efficiency;
                    }
        }
    }

    // --- 3. Versorgung und Wachstum: erste Regel, deren Zielzahl ueber der Ist-Zahl liegt --------------
    s.count.assign(defs.size(), 0);
    i32 houses = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
        ++s.count[b.def];
        if (defs[b.def].residence) ++houses;
    }
    if (emitted < ai.maxCommands) {
        for (const AiRule& r : ai.rules) {
            if (r.def >= defs.size()) continue;
            i32 target = r.atLeast + (r.perHouses > 0 ? houses / r.perHouses : 0);
            if (r.atMost > 0) target = std::min(target, r.atMost);
            if (s.count[r.def] >= target) continue; // Ziel erfuellt, naechste Regel

            if (place(r.def, window, true)) { // gebaut: Ziel erreicht, Runde vorbei
                st.goal = defs[r.def].residence ? AiGoal::Housing : AiGoal::Supply;
                st.goalDef = r.def;
                st.fails = 0;
                break;
            }
            // Fehlversuch — kein Geld, kein Material oder kein Platz. Kein Rueckkanal (THREADING.md §6):
            // die KI merkt sich nur, wie oft dasselbe Ziel scheiterte, und prueft naechste Runde am
            // Weltzustand nach, statt blind zu wiederholen.
            st.fails = (st.goalDef == r.def && st.goal != AiGoal::None) ? static_cast<u16>(st.fails + 1) : u16{1};
            st.goal = defs[r.def].residence ? AiGoal::Housing : AiGoal::Supply;
            st.goalDef = r.def;
            if (st.fails < ai.failsBeforeGiveUp) break; // erstmal dabei bleiben (fehlt nur noch Geld)
            st.goal = AiGoal::None;                     // aufgegeben: in dieser Runde die naechste Regel
            st.goalDef = 0;
            st.fails = 0;
        }
    }

    // --- 4. Steuern: wachsen lassen, solange Platz ist; sonst kassieren --------------------------------
    if (d.population) {
        const PopulationDef& pop = d.pop();
        std::array<TierStats, kMaxTiers> tiers{};
        tierStats(w, d, tiers, island, player);
        for (usize t = 0; t < pop.tiers.size() && t < kMaxTiers; ++t) {
            if (tiers[t].houses == 0) continue;
            // Achtung: ueber growthMaxTax waechst nicht nur niemand mehr zu, es steigt auch niemand mehr auf
            // (population.cpp). Kassiert wird deshalb erst, wenn eine Stufe voll *und* die letzte ist.
            const bool room = tiers[t].residents < tiers[t].houses * pop.tiers[t].maxResidents;
            const bool canAdvance = t + 1 < pop.tiers.size();
            const u8 want = static_cast<u8>(std::clamp(room || canAdvance ? pop.growthMaxTax : pop.stayMaxTax, 0, 200));
            if (w.taxRateOf(island, player, static_cast<u8>(t)) == want) continue;
            if (emitted >= ai.maxCommands) break;
            out.push_back(SetTax{island, static_cast<u8>(t), want});
            ++emitted;
            st.goal = AiGoal::Taxes;
        }
    }

    return st;
}

int setupOpponents(World& w, const SimDefs& d, u16 kontorDef, u16 pierDef) {
    if (!d.ai) return 0;
    int n = 0;
    for (const u8 island : d.ai->opponents) {
        if (island == 0 || island > w.islands.size()) continue;
        if (w.islands[island - 1].settled()) continue; // dort sitzt schon jemand
        u8 slot = 0;
        for (u8 p = 1; p <= kMaxPlayers && slot == 0; ++p)
            if (!w.player(p).active()) slot = p;
        if (slot == 0) break; // alle Plaetze belegt
        w.player(slot).kind = PlayerKind::Ai;
        w.player(slot).money = d.pop().startMoney;
        w.player(slot).moneyAcc = 0;
        IslandCity& from = w.city(island, 1); // Startlager der Insel geht an den, der dort anfaengt
        IslandCity& to = w.city(island, slot);
        to.stock = from.stock;
        from.stock = {};
        if (!placeStartKontor(w, d.buildings, kontorDef, pierDef, island, slot)) {
            w.player(slot) = Player{}; // kein Platz: Partei wieder freigeben, Lager zurueck
            from.stock = to.stock;
            to.stock = {};
            continue;
        }
        ++n;
    }
    return n;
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

} // namespace anno::sim
