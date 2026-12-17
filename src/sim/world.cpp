#include "sim/world.h"

#include "core/hash.h"

namespace neuland::sim {

u64 terrainHash(const World& w) {
    u64 h = fnv1a(&w.size, sizeof w.size);
    for (const Tile& t : w.tiles) {
        h = fnv1a(&t.terrain, sizeof t.terrain, h);
        h = fnv1a(&t.island, sizeof t.island, h);
    }
    return h;
}

u64 worldHash(const World& w) {
    // Feldweise hashen (kein sizeof(Building) — Padding waere nicht deterministisch initialisiert).
    u64 h = terrainHash(w);
    h = fnv1a(&w.tick, sizeof w.tick, h);
    // Strassen (M19): sparsam, nur belegte Tiles — Index und Besitzer. Nicht in terrainHash (Mapgen-Vertrag).
    for (usize i = 0; i < w.tiles.size(); ++i) {
        if (w.tiles[i].roadOwner == 0) continue;
        const u32 idx = static_cast<u32>(i);
        h = fnv1a(&idx, sizeof idx, h);
        h = fnv1a(&w.tiles[i].roadOwner, sizeof w.tiles[i].roadOwner, h);
        // Only where it is not the default (Devlog 071): a world of dirt roads keeps the hash it had before.
        if (w.tiles[i].roadType != kRoadDirt) h = fnv1a(&w.tiles[i].roadType, sizeof w.tiles[i].roadType, h);
    }
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive) continue;
        const BuildingHandle handle = static_cast<BuildingHandle>(i);
        const u8 status = static_cast<u8>(b.status);
        h = fnv1a(&handle, sizeof handle, h);
        h = fnv1a(&b.def, sizeof b.def, h);
        h = fnv1a(&b.island, sizeof b.island, h);
        h = fnv1a(&b.owner, sizeof b.owner, h);
        h = fnv1a(&b.rot, sizeof b.rot, h);
        h = fnv1a(&b.origin.x, sizeof b.origin.x, h);
        h = fnv1a(&b.origin.y, sizeof b.origin.y, h);
        h = fnv1a(&b.builtTick, sizeof b.builtTick, h); // M20
        h = fnv1a(&b.progress, sizeof b.progress, h);
        h = fnv1a(&status, sizeof status, h);
        h = fnv1a(&b.efficiency, sizeof b.efficiency, h);
        h = fnv1a(&b.outStock, sizeof b.outStock, h);
        h = fnv1a(&b.outReserved, sizeof b.outReserved, h);
        // A building has either input buffers or the stock of a house, the other one is 0. Adding them up keeps the hash every
        // world had when both shared one array (before Devlog 079).
        for (usize k = 0; k < kMaxInputs; ++k) {
            const i32 stock = b.inStock[k] + b.needStock[k];
            h = fnv1a(&stock, sizeof stock, h);
        }
        h = fnv1a(&b.tier, sizeof b.tier, h);
        h = fnv1a(&b.residents, sizeof b.residents, h);
        h = fnv1a(&b.unmet, sizeof b.unmet, h);
        h = fnv1a(&b.advance, sizeof b.advance, h);
        h = fnv1a(b.needAcc.data(), sizeof(u32) * kMaxInputs, h);
        for (usize k = kMaxInputs; k < kMaxNeeds; ++k) { // the further slots only where they are in use
            if (b.needStock[k] == 0 && b.needAcc[k] == 0) continue;
            const u32 slot = static_cast<u32>(k);
            h = fnv1a(&slot, sizeof slot, h);
            h = fnv1a(&b.needStock[k], sizeof b.needStock[k], h);
            h = fnv1a(&b.needAcc[k], sizeof b.needAcc[k], h);
        }
        // Ausbaustufe (Devlog 065) nur, wenn gesetzt: aeltere Spielstaende tragen ihren worldHash mit, und der Loader
        // prueft ihn — mit einem bedingungslosen Feld waere jeder Altstand ein HashMismatch. Stufe 0 hasht wie vorher.
        if (b.level != 0) {
            static constexpr u8 kLevelTag = 0x4C; // 'L': trennt die Stufe von den Feldern davor
            h = fnv1a(&kLevelTag, sizeof kLevelTag, h);
            h = fnv1a(&b.level, sizeof b.level, h);
        }
    }
    // Parteien: feste Zahl Slots, damit der Hash-Umfang nicht von der Spielerzahl abhaengt.
    for (const Player& p : w.players) {
        const u8 kind = static_cast<u8>(p.kind);
        h = fnv1a(&kind, sizeof kind, h);
        h = fnv1a(&p.money, sizeof p.money, h);
        h = fnv1a(&p.moneyAcc, sizeof p.moneyAcc, h);
        for (usize t = 0; t < kMaxTiers; ++t) { // Devlog 081; a party without residents hashes as it always did
            if (p.peakResidents[t] == 0) continue;
            const u32 tier = static_cast<u32>(t);
            h = fnv1a(&tier, sizeof tier, h);
            h = fnv1a(&p.peakResidents[t], sizeof p.peakResidents[t], h);
        }
    }
    // KI-Gedaechtnis (M14): ebenfalls alle Slots, damit der Umfang konstant bleibt.
    for (const AiState& a : w.ai) {
        const u8 goal = static_cast<u8>(a.goal);
        h = fnv1a(&a.rng.state, sizeof a.rng.state, h);
        h = fnv1a(&a.nextThink, sizeof a.nextThink, h);
        h = fnv1a(&goal, sizeof goal, h);
        h = fnv1a(&a.goalDef, sizeof a.goalDef, h);
        h = fnv1a(&a.fails, sizeof a.fails, h);
        // M20: Profil, See-Automat, Abriss-Gedaechtnis — in genau dieser Reihenfolge (Save v8)
        const u8 phase = static_cast<u8>(a.sea.phase);
        h = fnv1a(&a.profile.economy, sizeof a.profile.economy, h);
        h = fnv1a(&a.profile.expansion, sizeof a.profile.expansion, h);
        h = fnv1a(&a.profile.combat, sizeof a.profile.combat, h);
        h = fnv1a(&phase, sizeof phase, h);
        h = fnv1a(&a.sea.island, sizeof a.sea.island, h);
        h = fnv1a(&a.sea.origin.x, sizeof a.sea.origin.x, h);
        h = fnv1a(&a.sea.origin.y, sizeof a.sea.origin.y, h);
        h = fnv1a(&a.sea.since, sizeof a.sea.since, h);
        h = fnv1a(&a.sea.tries, sizeof a.sea.tries, h);
        h = fnv1a(&a.sea.failedMask, sizeof a.sea.failedMask, h);
        h = fnv1a(&a.lastDemolishTick, sizeof a.lastDemolishTick, h);
        h = fnv1a(&a.lastDemolishDef, sizeof a.lastDemolishDef, h);
    }
    for (const Cart& c : w.carts) {
        const u8 state = static_cast<u8>(c.state);
        const u8 fromStock = c.fromStock ? 1 : 0;
        h = fnv1a(&c.home, sizeof c.home, h);
        h = fnv1a(&c.source, sizeof c.source, h);
        h = fnv1a(&c.sourceOrigin.x, sizeof c.sourceOrigin.x, h);
        h = fnv1a(&c.sourceOrigin.y, sizeof c.sourceOrigin.y, h);
        h = fnv1a(&state, sizeof state, h);
        h = fnv1a(&fromStock, sizeof fromStock, h);
        h = fnv1a(&c.good, sizeof c.good, h);
        h = fnv1a(&c.amount, sizeof c.amount, h);
        h = fnv1a(&c.reserved, sizeof c.reserved, h);
        h = fnv1a(&c.inputSlot, sizeof c.inputSlot, h);
        h = fnv1a(&c.progress, sizeof c.progress, h);
        for (const IVec2 p : c.path) {
            h = fnv1a(&p.x, sizeof p.x, h);
            h = fnv1a(&p.y, sizeof p.y, h);
        }
    }
    for (const Ship& s : w.ships) {
        const u8 state = static_cast<u8>(s.state), noPath = s.noPath ? 1 : 0;
        h = fnv1a(&s.def, sizeof s.def, h);
        h = fnv1a(&s.owner, sizeof s.owner, h);
        h = fnv1a(&state, sizeof state, h);
        h = fnv1a(&s.pos.x, sizeof s.pos.x, h);
        h = fnv1a(&s.pos.y, sizeof s.pos.y, h);
        h = fnv1a(&s.heading, sizeof s.heading, h);
        h = fnv1a(&s.targetHeading, sizeof s.targetHeading, h);
        h = fnv1a(&s.turnAcc, sizeof s.turnAcc, h);
        h = fnv1a(&noPath, sizeof noPath, h);
        h = fnv1a(&s.pathIdx, sizeof s.pathIdx, h);
        h = fnv1a(&s.target.x, sizeof s.target.x, h);
        h = fnv1a(&s.target.y, sizeof s.target.y, h);
        h = fnv1a(&s.dockedAt, sizeof s.dockedAt, h);
        for (const HoldSlot& hs : s.hold) {
            h = fnv1a(&hs.good, sizeof hs.good, h);
            h = fnv1a(&hs.amount, sizeof hs.amount, h);
        }
        // Handelsroute (auch inaktiv: Konfiguration ist Zustand)
        const u8 routeActive = s.route.active ? 1 : 0;
        h = fnv1a(&routeActive, sizeof routeActive, h);
        h = fnv1a(&s.route.next, sizeof s.route.next, h);
        h = fnv1a(&s.route.timer, sizeof s.route.timer, h);
        const u32 nStops = static_cast<u32>(s.route.stops.size()); // M21: variable Laenge — [A]+[B] != [A,B]
        h = fnv1a(&nStops, sizeof nStops, h);
        for (const RouteStop& st : s.route.stops) {
            const u32 n = static_cast<u32>(st.goods.size());
            h = fnv1a(&st.island, sizeof st.island, h);
            h = fnv1a(&st.waitGood, sizeof st.waitGood, h);
            h = fnv1a(&st.waitAmount, sizeof st.waitAmount, h);
            h = fnv1a(&n, sizeof n, h);
            for (const GoodAmount& g : st.goods) {
                h = fnv1a(&g.first, sizeof g.first, h);
                h = fnv1a(&g.second, sizeof g.second, h);
            }
        }
        for (const IVec2 p : s.path) {
            h = fnv1a(&p.x, sizeof p.x, h);
            h = fnv1a(&p.y, sizeof p.y, h);
        }
    }
    for (const Island& isl : w.islands) {
        for (const IslandCity& c : isl.cities) { // alle kMaxPlayers Slots, auch leere
            h = fnv1a(&c.kontor, sizeof c.kontor, h);
            h = fnv1a(c.stock.data(), sizeof(i32) * kMaxGoods, h); // std::array<i32> hat kein Padding
            h = fnv1a(c.taxRate.data(), kMaxTiers, h);
            h = fnv1a(c.trade.data(), sizeof(i32) * kMaxGoods, h); // M21: Handelsauftraege
        }
    }
    for (const Deposit& o : w.deposits) { // Devlog 080; a world without deposits keeps its hash
        h = fnv1a(&o.tile.x, sizeof o.tile.x, h);
        h = fnv1a(&o.tile.y, sizeof o.tile.y, h);
        h = fnv1a(&o.good, sizeof o.good, h);
        h = fnv1a(&o.amount, sizeof o.amount, h);
        h = fnv1a(&o.initial, sizeof o.initial, h);
    }
    return h;
}

} // namespace neuland::sim
