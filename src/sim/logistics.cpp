#include "sim/logistics.h"

#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/stats.h"

#include <algorithm>

namespace anno::sim {

namespace {

i32 available(const Building& b) { return b.outStock - b.outReserved; }

struct Pick {
    BuildingHandle source = 0;
    bool fromStock = false;
    i32 slot = -1;
    i32 good = -1; // bei fromStock: die Ware, die geholt wird
};

// Gibt es einen Verarbeiter, der die Ware des Produzenten `b` verbraucht und ihn direkt (nur Strassen, im eigenen
// fetchRadius) erreichen kann? Dann laesst der Hub dem Verarbeiter den Vortritt, bis der Puffer voll ist.
bool hasReachableConsumer(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& b, const BuildingDef& d) {
    const i32 good = d.production.outputGood;
    // Kandidaten aus dem Gitter (M18.4): der exakte Filter unten nutzt den fetchRadius des *Verbrauchers*, das
    // Rechteck deshalb das Maximum ueber alle Verarbeiter. Ergebnis ist ein bool — die Zellenreihenfolge ist egal.
    bool found = false;
    u64 scanned = 0;
    s.grid.forEachIn(s.queryRect(reachRect(b.origin, d.footprint, s.maxFetchRadius)), [&](BuildingHandle i) {
        if (found) return;
        ++scanned;
        const Building& p = w.buildings[i];
        if (!p.alive || p.island != b.island || p.owner != b.owner || p.def >= defs.size() || &p == &b) return;
        const BuildingDef& pd = defs[p.def];
        if (!pd.production.processor() || pd.carts <= 0) return;
        bool wants = false;
        for (const GoodAmount& in : pd.production.inputs) wants = wants || in.first == good;
        if (!wants) return;
        if (footprintDistance(p.origin, pd.footprint, b.origin, d.footprint) > pd.fetchRadius) return;
        if (!hasRoadAccess(w, s.roads.reach, p.island, p.owner, p.origin, pd.footprint)) return;
        if (roadPath(w, defs, p.origin, pd.footprint, b.origin, d.footprint, b.island, b.owner, s.roads, s.tmpPath)) found = true;
    });
    simStats().consumerScans += scanned;
    return found;
}

// Memo zu hasReachableConsumer je Produzenten-Handle (M18.3). Innerhalb eines Ticks liest die Frage nur Topologie
// (Insel, Besitzer, Def, Footprint-Abstand, s.roads.reach, Strassen-Tiles) — nichts davon aendert runCarts. Das Memo
// ist deshalb ergebnisgleich per Konstruktion; es spart vor allem die **erfolglosen** roadPath-Suchen, die je Aufruf
// die ganze erreichbare Strassenkomponente durchkaemmen. Ohne den Reset in runCarts (Memo leer/zu klein) faellt es
// auf die direkte Frage zurueck.
bool consumerReachable(const World& w, BuildingDefs defs, ProduceScratch& s, BuildingHandle h, const Building& b, const BuildingDef& d) {
    if (h >= s.consumerMemo.size()) return hasReachableConsumer(w, defs, s, b, d);
    u8& m = s.consumerMemo[h];
    if (m == 0) m = hasReachableConsumer(w, defs, s, b, d) ? 1 : 2;
    return m == 1;
}

// Betrieb mit groesstem verfuegbaren Ausgangspuffer, der `wantGood` (oder alles, -1) liefert, im Radius um `home`.
// forHub: nur wenn das Insel-Lager Platz hat, und nur dann, wenn der Puffer voll ist oder kein Verarbeiter den
// Betrieb direkt per Strasse erreicht (Verarbeiter haben Vorrang beim Abholen).
BuildingHandle pickProducer(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home, const BuildingDef& hd,
                            i32 radius, i32 wantGood, bool forHub) {
    BuildingHandle best = 0;
    i32 bestAvail = 0;
    const IslandCity& city = w.city(home.island, home.owner);
    const i32 cap = s.cap(home.island, home.owner);
    u64 scanned = 0;
    // Kandidaten aus dem Gitter (M18.4), Filter unveraendert. Gleichstand explizit ueber den kleineren Handle: das
    // ist, was der alte handle-aufsteigende Vollscan mit `av > bestAvail` implizit tat — jetzt unabhaengig von der
    // Zellenreihenfolge.
    s.grid.forEachIn(s.queryRect(reachRect(home.origin, hd.footprint, radius)), [&](BuildingHandle i) {
        ++scanned;
        const Building& b = w.buildings[i];
        if (!b.alive || b.island != home.island || b.owner != home.owner || b.def >= defs.size() || &b == &home) return;
        const BuildingDef& d = defs[b.def];
        if (!d.production.active()) return;
        if (wantGood >= 0 && d.production.outputGood != wantGood) return;
        const i32 av = available(b);
        if (av <= 0) return;
        if (forHub && city.stock[static_cast<usize>(d.production.outputGood)] >= cap) return;
        if (footprintDistance(home.origin, hd.footprint, b.origin, d.footprint) > radius) return;
        if (!hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, d.footprint)) return;
        if (forHub && b.outStock < d.buffer && consumerReachable(w, defs, s, i, b, d)) return;
        if (av > bestAvail || (av == bestAvail && i < best)) {
            bestAvail = av;
            best = i;
        }
    });
    simStats().producerScans += scanned;
    return best;
}

// Naechster aktiver Hub, in dessen Radius `home` liegt (Lager-Fallback fuer Verarbeiter).
BuildingHandle pickHub(const World& w, BuildingDefs defs, const ProduceScratch& s, const Building& home, const BuildingDef& hd) {
    BuildingHandle best = 0;
    i32 bestDist = 0;
    u64 scanned = 0;
    // Hub-Liste (island, owner) des Ticks statt Vollscan (M18.4); Gleichstand explizit ueber den kleineren Handle.
    s.forEachHub(home.island, home.owner, [&](const ProduceScratch::Hub& h) {
        ++scanned;
        const i32 dist = footprintDistance(home.origin, hd.footprint, h.origin, h.size);
        if (dist > h.radius) return;
        if (best == 0 || dist < bestDist || (dist == bestDist && h.handle < best)) {
            best = h.handle;
            bestDist = dist;
        }
    });
    (void)w;
    (void)defs;
    simStats().hubScans += scanned;
    return best;
}

Pick pickForProcessor(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home, const BuildingDef& hd) {
    const usize n = std::min(hd.production.inputs.size(), kMaxInputs);
    // Slots nach Fuellstand aufsteigend (n <= 2)
    usize order[kMaxInputs] = {0, 1};
    if (n == 2 && home.inStock[1] < home.inStock[0]) std::swap(order[0], order[1]);
    const IslandCity& city = w.city(home.island, home.owner);
    for (usize k = 0; k < n; ++k) {
        const usize slot = order[k];
        if (home.inStock[slot] >= hd.inputBuffer) continue;
        const i32 good = hd.production.inputs[slot].first;
        if (const BuildingHandle src = pickProducer(w, defs, s, home, hd, hd.fetchRadius, good, false))
            return {src, false, static_cast<i32>(slot), good};
        if (city.stock[static_cast<usize>(good)] > 0)
            if (const BuildingHandle hub = pickHub(w, defs, s, home, hd)) return {hub, true, static_cast<i32>(slot), good};
    }
    return {};
}

// Einwohner: Bedarf mit niedrigstem Hausvorrat (< houseBuffer) zuerst, erste vorraetige Alternativ-Ware, nur Hubs.
Pick pickForResident(const World& w, const SimDefs& sd, const ProduceScratch& s, const Building& home, const BuildingDef& hd) {
    const PopulationDef& pop = sd.pop();
    if (home.tier >= pop.tiers.size()) return {};
    const PopulationDef::Tier& t = pop.tiers[home.tier];
    const usize n = std::min(t.needs.size(), kMaxInputs);
    usize order[kMaxInputs] = {0, 1, 2};
    for (usize a = 1; a < n; ++a) // Insertion-Sort nach inStock aufsteigend (stabil, n <= 3)
        for (usize k = a; k > 0 && home.inStock[order[k]] < home.inStock[order[k - 1]]; --k) std::swap(order[k], order[k - 1]);
    const IslandCity& city = w.city(home.island, home.owner);
    for (usize k = 0; k < n; ++k) {
        const usize slot = order[k];
        if (home.inStock[slot] >= pop.houseBuffer) continue;
        for (const i32 good : t.needs[slot].goods) {
            if (good < 0 || static_cast<usize>(good) >= kMaxGoods || city.stock[static_cast<usize>(good)] <= 0) continue;
            if (const BuildingHandle hub = pickHub(w, sd.buildings, s, home, hd)) return {hub, true, static_cast<i32>(slot), good};
        }
    }
    return {};
}

void dispatch(World& w, const SimDefs& sd, ProduceScratch& s, Cart& c) {
    const BuildingDefs defs = sd.buildings;
    const Building& home = w.buildings[c.home];
    const BuildingDef& hd = defs[home.def];
    Pick p;
    if (hd.hub) p.source = pickProducer(w, defs, s, home, hd, hd.radius, -1, true);
    else if (hd.production.processor()) p = pickForProcessor(w, defs, s, home, hd);
    else if (hd.residence) p = pickForResident(w, sd, s, home, hd);
    if (p.source == 0) return;

    const Building& src = w.buildings[p.source];
    const BuildingDef& srcDef = defs[src.def];
    if (!roadPath(w, defs, home.origin, hd.footprint, src.origin, srcDef.footprint, home.island, home.owner, s.roads, c.path)) return;
    c.source = p.source;
    c.sourceOrigin = src.origin;
    c.fromStock = p.fromStock;
    c.inputSlot = p.slot;
    c.good = p.fromStock ? p.good : srcDef.production.outputGood;
    c.amount = 0;
    c.progress = 0;
    c.state = CartState::ToSource;
    c.reserved = 0;
    if (!p.fromStock) {
        c.reserved = std::min(available(src), hd.cartCapacity);
        w.buildings[p.source].outReserved += c.reserved;
    }
}

void load(World& w, BuildingDefs defs, Cart& c, const Building& home, const BuildingDef& hd) {
    Building* src = c.source < w.buildings.size() ? &w.buildings[c.source] : nullptr;
    const bool valid = src && src->alive && src->origin == c.sourceOrigin && src->def < defs.size();
    c.amount = 0;
    if (valid && c.fromStock) {
        if (src->island == home.island && src->owner == home.owner && defs[src->def].hub) {
            i32& st = w.city(home.island, home.owner).stock[static_cast<usize>(c.good)];
            c.amount = std::min(hd.cartCapacity, st);
            st -= c.amount;
        }
    } else if (valid && defs[src->def].production.outputGood == c.good) {
        const i32 take = std::min(c.reserved, src->outStock);
        src->outStock -= take;
        src->outReserved = std::max(0, src->outReserved - c.reserved);
        c.amount = take;
    }
    c.reserved = 0;
    c.state = CartState::ToHome;
    c.progress = 0;
}

// Abladen zu Hause. Hub: ins Insel-Lager bis zur Kapazitaet — der Ueberschuss verfaellt (wie in Anno; ein wartender
// Karren wuerde die gesamte Abholung der Insel blockieren). Verarbeiter: in den Eingangspuffer.
void unload(World& w, const ProduceScratch& s, Cart& c, Building& home, const BuildingDef& hd) {
    if (c.amount > 0 && c.good >= 0) {
        if (hd.hub) {
            i32& st = w.city(home.island, home.owner).stock[static_cast<usize>(c.good)];
            const i32 cap = s.cap(home.island, home.owner);
            st += std::clamp(cap - st, 0, c.amount);
        } else if (c.inputSlot >= 0 && static_cast<usize>(c.inputSlot) < kMaxInputs) {
            home.inStock[static_cast<usize>(c.inputSlot)] += c.amount;
        }
    }
    c.amount = 0;
}

} // namespace

void runCarts(World& w, const SimDefs& sd, ProduceScratch& s) {
    const BuildingDefs defs = sd.buildings;
    // Karren toter Gebaeude entfernen (Reservierungen freigeben)
    std::erase_if(w.carts, [&](const Cart& c) {
        const Building* home = w.building(c.home);
        if (home && home->def < defs.size()) return false;
        releaseCartReservation(w, c);
        return true;
    });
    if (s.roads.reach.size() != w.tiles.size()) roadReach(w, defs, s.roads);
    // Index (M18.4), falls produce() auf diesem Scratch nicht lief — derselbe Groessenvergleich wie beim reach-Guard,
    // nicht staerker: eine andere Welt gleicher Groesse und Gebaeudezahl auf demselben Thread saehe keiner von beiden.
    if (!s.grid.built(w)) buildIndex(w, defs, s);
    // Memo je Tick neu — **bedingungslos**, nie ueber einen Tick-Vergleich: der Scratch ist thread_local und wird von
    // Welten mit gleichen Tick-Nummern geteilt (Sandbox-Kopien, verifyReplay, Tests). Ein `if (memoTick != w.tick)`
    // waere exakt die Falle aus Devlog 006/017. buildings.size() aendert sich in runCarts nicht.
    s.consumerMemo.assign(w.buildings.size(), 0);

    for (usize ci = 0; ci < w.carts.size(); ++ci) {
        Cart& c = w.carts[ci];
        Building& home = w.buildings[c.home];
        if (!validPlayer(home.owner)) continue; // Karren ohne Partei gibt es nicht (placeBuilding setzt den Besitzer)
        const BuildingDef& hd = defs[home.def];
        switch (c.state) {
        case CartState::Idle:
            if ((w.tick + ci) % static_cast<u64>(std::max(1, hd.retryTicks)) == 0) dispatch(w, sd, s, c);
            break;
        case CartState::ToSource:
            c.progress += static_cast<u32>(std::max(1, hd.cartSpeed));
            if (c.progress >= c.total()) load(w, defs, c, home, hd);
            break;
        case CartState::ToHome:
            c.progress += static_cast<u32>(std::max(1, hd.cartSpeed));
            if (c.progress >= c.total()) {
                unload(w, s, c, home, hd);
                c.state = CartState::Idle;
                c.progress = 0;
                c.source = 0;
                c.good = -1;
                c.inputSlot = -1;
                c.fromStock = false;
                c.path.clear();
            }
            break;
        }
    }
}

namespace logistics_detail {
BuildingHandle pickProducer(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home, const BuildingDef& hd,
                            i32 radius, i32 wantGood, bool forHub) {
    return anno::sim::pickProducer(w, defs, s, home, hd, radius, wantGood, forHub);
}
BuildingHandle pickHub(const World& w, BuildingDefs defs, const ProduceScratch& s, const Building& home, const BuildingDef& hd) {
    return anno::sim::pickHub(w, defs, s, home, hd);
}
} // namespace logistics_detail

const char* cartStateName(CartState s) {
    switch (s) {
    case CartState::Idle: return "frei";
    case CartState::ToSource: return "unterwegs";
    case CartState::ToHome: return "auf dem Rückweg";
    }
    return "?";
}

} // namespace anno::sim
