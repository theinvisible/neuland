#include "sim/production.h"

#include <algorithm>

namespace anno::sim {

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
        if (defs[b.def].hub) cap += defs[b.def].storage;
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
    return inHubReach(w, defs, b.island, b.owner, b.origin, d.footprint, rs.hubActive);
}

namespace {

bool connectedTo(const ProduceScratch& s, const Building& b, IVec2 fp) {
    for (const ProduceScratch::Hub& h : s.hubs)
        if (h.island == b.island && h.owner == b.owner && footprintDistance(b.origin, fp, h.origin, h.size) <= h.radius) return true;
    return false;
}

} // namespace

void produce(World& w, BuildingDefs defs, ProduceScratch& s) {
    // Strassen-Erreichbarkeit (aktiviert Markthaeuser), dann aktive Hubs + Kapazitaeten — einmal pro Tick
    roadReach(w, defs, s.roads);
    s.hubs.clear();
    s.capacity.assign((w.islands.size() + 1) * kMaxPlayers, 0);
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size() || !defs[b.def].hub || !s.roads.hubActive[i]) continue;
        const BuildingDef& d = defs[b.def];
        s.hubs.push_back({b.island, b.owner, b.origin, d.footprint, d.radius});
        if (validPlayer(b.owner)) {
            const usize ci = static_cast<usize>(b.island) * kMaxPlayers + b.owner - 1;
            if (ci < s.capacity.size()) s.capacity[ci] += d.storage;
        }
    }

    for (usize i = 1; i < w.buildings.size(); ++i) {
        Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size()) continue;
        const BuildingDef& d = defs[b.def];
        if (!d.production.active() || b.island == 0 || b.island > w.islands.size()) {
            // Inaktives Markthaus (keine Strasse zum Kontor) meldet NoRoad -> rotes Icon, Panel-Text
            b.status = d.hub && !s.roads.hubActive[i] ? WorkStatus::NoRoad : WorkStatus::None;
            continue;
        }
        // Effizienz pro Tick: Felder/Weiden kommen und gehen, Wald wird gepflanzt
        if (d.resource.active()) b.efficiency = resourceEfficiency(w, defs, d, b.origin, b.owner);
        if (!d.hub && !connectedTo(s, b, d.footprint)) {
            b.status = WorkStatus::NotConnected;
            continue;
        }
        if (!d.hub && !hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, d.footprint)) {
            b.status = WorkStatus::NoRoad;
            continue;
        }
        if (b.efficiency == 0) {
            b.status = WorkStatus::NoResource;
            continue;
        }
        // Pull-Logistik: Inputs kommen aus dem eigenen Eingangspuffer, Output geht in den eigenen Ausgangspuffer;
        // das Insel-Lager fuellen/leeren nur Karren (sim/logistics.h).
        const u32 goal = static_cast<u32>(d.production.cycleTicks) * kProgressScale;
        const usize nIn = std::min(d.production.inputs.size(), kMaxInputs);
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
        if (b.progress >= goal) {
            if (b.outStock + d.production.outputAmount > d.buffer) {
                b.progress = goal;
                b.status = WorkStatus::StorageFull; // eigener Puffer voll: niemand holt ab
                continue;
            }
            b.outStock += d.production.outputAmount;
            b.progress = 0;
        }
        b.status = WorkStatus::Working;
    }
}

const char* workStatusName(WorkStatus s) {
    switch (s) {
    case WorkStatus::None: return "-";
    case WorkStatus::Working: return "Aktiv";
    case WorkStatus::NotConnected: return "Nicht verbunden";
    case WorkStatus::NoRoad: return "Keine Straße";
    case WorkStatus::NoResource: return "Kein Rohstoff";
    case WorkStatus::MissingInput: return "Rohstoff fehlt";
    case WorkStatus::StorageFull: return "Lager voll";
    }
    return "?";
}

} // namespace anno::sim
