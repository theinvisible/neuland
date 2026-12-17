#include "sim/production.h"

#include "sim/deposits.h"
#include "sim/trade.h"

#include <algorithm>

namespace neuland::sim {

namespace {

RoadScratch& localRoads(const World& w, BuildingDefs defs) {
    static thread_local RoadScratch rs; // Arbeitsspeicher fuer die Einzelabfragen, pro Aufruf neu gefuellt
    roadReach(w, defs, rs);
    return rs;
}

} // namespace

i32 islandCapacity(const World& w, BuildingDefs defs, u8 island, u8 player, std::span<const u8> hubActive) {
    i32 cap = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.island != island || b.owner != player || b.def >= defs.size()) continue;
        if (i >= hubActive.size() || !hubActive[i]) continue;
        if (defs[b.def].hub) cap += storageAt(defs[b.def], b.level); // Ausbaustufe (Devlog 065)
    }
    return cap;
}

i32 islandCapacity(const World& w, BuildingDefs defs, u8 island, u8 player) {
    return islandCapacity(w, defs, island, player, localRoads(w, defs).hubActive);
}

bool isConnected(const World& w, BuildingDefs defs, const Building& b) {
    if (b.def >= defs.size()) return false;
    const BuildingDef& d = defs[b.def];
    const RoadScratch& rs = localRoads(w, defs);
    if (d.hub) {
        const usize h = static_cast<usize>(&b - w.buildings.data()); // Handle aus der Adresse (b liegt in w.buildings)
        return h < rs.hubActive.size() && rs.hubActive[h] != 0;
    }
    return inHubReach(w, defs, b.island, b.owner, b.origin, footprintOf(defs, b), rs.hubActive);
}

bool hubConnected(const ProduceScratch& s, u8 island, u8 owner, IVec2 origin, IVec2 fp) {
    bool ok = false;
    s.forEachHub(island, owner, [&](const ProduceScratch::Hub& h) {
        if (!ok && footprintDistance(origin, fp, h.origin, h.size) <= h.radius) ok = true;
    });
    return ok;
}

void buildIndex(const World& w, BuildingDefs defs, ProduceScratch& s) {
    // Def-Parameter je Aufbau (O(D), nicht gecacht — Tests wechseln Defs auf demselben Thread)
    s.maxFootprint = 1;
    s.maxFetchRadius = 0;
    for (const BuildingDef& d : defs) {
        s.maxFootprint = std::max({s.maxFootprint, d.footprint.x, d.footprint.y});
        if (d.production.processor() && d.carts > 0) s.maxFetchRadius = std::max(s.maxFetchRadius, d.fetchRadius);
    }
    // Hub-Listen: Schluesselraum (islands+1) x (kMaxPlayers+1); Gitter: Zellen ueber die Karte
    s.hubIslands = w.islands.size();
    const usize hubKeys = (s.hubIslands + 1) * (kMaxPlayers + 1);
    s.hubStart.assign(hubKeys + 1, 0);
    s.hubsOther.clear();
    s.capacity.assign((w.islands.size() + 1) * kMaxPlayers, 0);
    s.villages.assign(w.islands.size() + 1, 0);
    s.villageLink.assign((w.islands.size() + 1) * kMaxPlayers, 0);
    ProduceScratch::Grid& g = s.grid;
    g.worldSize = w.size;
    g.cellsX = (w.size.x + ProduceScratch::Grid::kCell - 1) / ProduceScratch::Grid::kCell;
    g.cellsY = (w.size.y + ProduceScratch::Grid::kCell - 1) / ProduceScratch::Grid::kCell;
    const usize cells = static_cast<usize>(std::max(0, g.cellsX)) * static_cast<usize>(std::max(0, g.cellsY));
    g.cellStart.assign(cells + 1, 0);
    g.buildingsAtBuild = w.buildings.size();
    auto hubKey = [&](const Building& b) -> usize {
        if (b.island > s.hubIslands || b.owner > kMaxPlayers) return hubKeys; // ausserhalb: hubsOther
        return static_cast<usize>(b.island) * (kMaxPlayers + 1) + b.owner;
    };
    auto cellOf = [&](const Building& b) -> usize {
        const i32 cx = std::clamp(b.origin.x, 0, w.size.x - 1) / ProduceScratch::Grid::kCell;
        const i32 cy = std::clamp(b.origin.y, 0, w.size.y - 1) / ProduceScratch::Grid::kCell;
        return static_cast<usize>(cy) * static_cast<usize>(g.cellsX) + static_cast<usize>(cx);
    };
    auto isActiveHub = [&](usize i, const BuildingDef& d) { return d.hub && i < s.roads.hubActive.size() && s.roads.hubActive[i]; };
    // Zaehlpass
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size()) continue;
        const BuildingDef& d = defs[b.def];
        if (isActiveHub(i, d)) {
            if (const usize k = hubKey(b); k < hubKeys) ++s.hubStart[k + 1];
            if (validPlayer(b.owner)) {
                const usize ci = static_cast<usize>(b.island) * kMaxPlayers + b.owner - 1;
                if (ci < s.capacity.size()) s.capacity[ci] += storageAt(d, b.level);
            }
        }
        if (d.production.active() && cells) ++g.cellStart[cellOf(b) + 1];
    }
    for (usize k = 1; k <= hubKeys; ++k) s.hubStart[k] += s.hubStart[k - 1];
    for (usize c = 1; c <= cells; ++c) g.cellStart[c] += g.cellStart[c - 1];
    s.hubs.resize(s.hubStart[hubKeys]);
    g.items.resize(g.cellStart[cells]);
    s.hubFill.assign(s.hubStart.begin(), s.hubStart.end() - 1);
    g.fill.assign(g.cellStart.begin(), g.cellStart.end() - 1);
    // Fuellpass in aufsteigender Handle-Reihenfolge => je Schluessel/Zelle sortiert
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size()) continue;
        const BuildingDef& d = defs[b.def];
        if (isActiveHub(i, d)) {
            const ProduceScratch::Hub hub{static_cast<BuildingHandle>(i), b.island, b.owner, b.origin, footprintOf(defs, b), d.radius};
            if (const usize k = hubKey(b); k < hubKeys) s.hubs[s.hubFill[k]++] = hub;
            else s.hubsOther.push_back(hub);
        }
        if (d.production.active() && cells) g.items[g.fill[cellOf(b)]++] = static_cast<BuildingHandle>(i);
        if (d.village.active && b.island < s.villages.size() && s.villages[b.island] == 0) s.villages[b.island] = static_cast<BuildingHandle>(i);
    }
    // Dorfanschluss je (Insel, Partei): nur Parteien mit Kontor auf der Dorfinsel koennen angeschlossen sein
    for (usize isl = 1; isl < s.villages.size(); ++isl) {
        if (s.villages[isl] == 0 || isl > w.islands.size()) continue;
        const Building& v = w.buildings[s.villages[isl]];
        for (u8 p = 1; p <= kMaxPlayers; ++p) {
            if (!w.player(p).economic() || w.city(static_cast<u8>(isl), p).kontor == 0) continue;
            if (villageLinked(w, defs, s.roads, v, p)) s.villageLink[isl * kMaxPlayers + p - 1] = 1;
        }
    }
}

void produce(World& w, BuildingDefs defs, ProduceScratch& s) {
    // Strassen-Erreichbarkeit (aktiviert Markthaeuser), dann Index: aktive Hubs, Kapazitaeten, Gitter — einmal pro Tick
    roadReach(w, defs, s.roads);
    buildIndex(w, defs, s);
    // Ansprueche auf Ressourcen-Tiles: unteilbarer Arbeitsradius, wer zuerst gebaut hat nimmt zuerst
    // (sim/buildings.h). Einmal fuer alle Betriebe — Felder kommen und gehen, Wald wird gepflanzt und gerodet,
    // und ein Abriss gibt die Tiles des Aelteren hier von selbst wieder frei.
    resolveResourceClaims(w, defs);

    for (usize i = 1; i < w.buildings.size(); ++i) {
        Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size()) continue;
        const BuildingDef& d = defs[b.def];
        if (!d.production.active() || b.island == 0 || b.island > w.islands.size()) {
            // Inaktives Markthaus (keine Strasse zum Kontor) meldet NoRoad -> rotes Icon, Panel-Text. Strassen kommen
            // hier seit M19 nicht mehr vorbei: sie sind Tile-Bytes, keine Gebaeude.
            b.status = d.hub && !s.roads.hubActive[i] ? WorkStatus::NoRoad : WorkStatus::None;
            continue;
        }
        // Effizienz kommt aus resolveResourceClaims oben — einmal fuer alle, weil sich die Betriebe
        // gegenseitig Tiles wegnehmen und das kein Gebaeude fuer sich allein entscheiden kann.
        const IVec2 fp = footprintOf(defs, b);
        if (!d.hub && !hubConnected(s, b.island, b.owner, b.origin, fp)) {
            b.status = WorkStatus::NotConnected;
            continue;
        }
        if (!d.hub && !hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, fp)) {
            b.status = WorkStatus::NoRoad;
            continue;
        }
        if (b.efficiency == 0) {
            b.status = WorkStatus::NoResource;
            continue;
        }
        Deposit* ore = nullptr; // a mine uses up its source (Devlog 082)
        if (d.depositGood >= 0) {
            const i32 k = depositOf(w, defs, static_cast<BuildingHandle>(i));
            if (k < 0 || w.deposits[static_cast<usize>(k)].amount <= 0) {
                b.status = k < 0 ? WorkStatus::NoResource : WorkStatus::Exhausted;
                b.progress = 0;
                continue;
            }
            ore = &w.deposits[static_cast<usize>(k)];
        }
        // Pull-Logistik: Inputs kommen aus dem eigenen Eingangspuffer, Output geht in den eigenen Ausgangspuffer;
        // das Insel-Lager fuellen/leeren nur Karren (sim/logistics.h).
        const u32 goal = static_cast<u32>(d.production.cycleTicks) * kProgressScale;
        const usize nIn = std::min(d.production.inputs.size(), kMaxInputs);
        if (d.production.ship >= 0 && b.residents == 0) { // Werft (M21): ohne Auftrag wird nichts angefangen
            b.status = WorkStatus::NoOrder;
            continue;
        }
        if (b.progress == 0) {
            bool have = true;
            for (usize k = 0; k < nIn; ++k)
                if (b.inStock[k] < d.production.inputs[k].second) { have = false; break; }
            if (!have) {
                b.status = WorkStatus::MissingInput;
                continue;
            }
            for (usize k = 0; k < nIn; ++k) b.inStock[k] -= d.production.inputs[k].second;
        }
        b.progress += b.efficiency;
        if (b.progress >= goal && d.production.ship >= 0) { // Werft: fertig, den Stapellauf macht updateTrade (kennt die ShipDefs)
            b.progress = goal;
            b.status = WorkStatus::Working;
            continue;
        }
        if (b.progress >= goal) {
            if (b.outStock + d.production.outputAmount > d.buffer) {
                b.progress = goal;
                b.status = WorkStatus::StorageFull; // eigener Puffer voll: niemand holt ab
                continue;
            }
            const i32 amount = ore ? std::min(d.production.outputAmount, ore->amount) : d.production.outputAmount; // the last rest of a deposit
            if (ore) ore->amount -= amount;
            b.outStock += amount;
            b.progress = 0;
        }
        b.status = WorkStatus::Working;
    }
}

const char* workStatusName(WorkStatus s) {
    switch (s) {
    case WorkStatus::None: return "-";
    case WorkStatus::Working: return "Working";
    case WorkStatus::NotConnected: return "Not connected";
    case WorkStatus::NoRoad: return "No road";
    case WorkStatus::NoResource: return "No resource";
    case WorkStatus::MissingInput: return "Input missing";
    case WorkStatus::StorageFull: return "Storage full";
    case WorkStatus::NoOrder: return "No order";
    case WorkStatus::Exhausted: return "Exhausted";
    }
    return "?";
}

} // namespace neuland::sim
