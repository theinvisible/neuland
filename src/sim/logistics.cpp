#include "sim/logistics.h"

#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/stats.h"
#include "sim/trade.h"

#include <algorithm>

namespace neuland::sim {

namespace {

i32 available(const Building& b) { return b.outStock - b.outReserved; }

// The slots a cart can fill at home: the needs of a house, the inputs of a workshop. Out of range = no slot (cart of a hub).
bool slotOk(const BuildingDef& hd, i32 slot) { return slot >= 0 && static_cast<usize>(slot) < (hd.residence ? kMaxNeeds : kMaxInputs); }
i32 slotStock(const BuildingDef& hd, const Building& home, i32 slot) {
    return hd.residence ? home.needStock[static_cast<usize>(slot)] : home.inStock[static_cast<usize>(slot)];
}

// Wie viel passt zu Hause noch in den Ziel-Slot? Hub und Handel (inputSlot < 0) laden ins Insel-Lager — dort
// klemmt erst unload() auf die Inselkapazitaet, der Ueberschuss verfaellt (Devlog 008); hier ist die Antwort
// deshalb "so viel du tragen kannst". Ein Verarbeiter fasst `inputBuffer` je Input, ein Wohnhaus `houseBuffer`
// je Bedarf.
//
// Ohne diese Grenze holt der Karren immer `cartCapacity` — obwohl er nur losgeschickt wurde, *weil* der Puffer
// unter der Schwelle lag. Aus 5 + 4 werden dann 9 bei houseBuffer 6: genau der Wert, den das Panel als
// "Vorrat 9/6" zeigt und den README als unmoeglich beschreibt. Geklemmt wird beim **Beladen** und nicht beim
// Abladen: was gar nicht erst aus dem Lager genommen wird, kann auch nicht verfallen.
//
// Seit Devlog 065 haben Muehle, Baeckerei und Brennerei **zwei** Karren auf denselben Slot. Dann zaehlt auch, was die
// anderen Karren schon bringen: `ProduceScratch::inbound` (Devlog 043) traegt je (Handle, Slot) die gebuchte Menge aller
// Karren, `own` ist der Anteil dieses Karrens daran (beim Losfahren 0, beim Beladen am Produzenten seine Reservierung).
// Bei genau einem Karren ist `inbound - own` immer 0 — bitgleich zum Verhalten davor.
i32 roomFor(const SimDefs& sd, const ProduceScratch& s, const Building& home, BuildingHandle h, const BuildingDef& hd, i32 slot,
            i32 own = 0) {
    if (!slotOk(hd, slot)) return hd.cartCapacity; // hub or trade: no slot to fill
    const i32 buffer = hd.residence ? sd.pop().houseBuffer : hd.inputBuffer;
    // What the other carts (walkers) of the same building already bring counts too: since Devlog 089 a house has several walkers
    const i32 others = std::max(0, s.inboundOf(h, slot) - own);
    return std::max(0, buffer - slotStock(hd, home, slot) - others);
}

// Ist im Insel-Lager noch eine Einheit frei, auf die nicht schon ein Karren zufaehrt? Jeder anspruchende
// Karren nimmt beim Beladen **mindestens 1** (ration), bei stock > Karren bleibt also eine fuer diesen hier.
// Auf die *Menge* zu pruefen waere zu scharf: bei 3 Einheiten duerfte nur ein Haus losfahren und naehme alle
// drei mit — 3/0/0/0 statt 1/1/1/0. `city.stock` wird **nicht** abgebucht, sonst saehe die Erhaltungspruefung
// (Lager + Hausvorrat == konstant) den Anspruch als Schwund.
bool stockFree(const World& w, const ProduceScratch& s, const Building& home, i32 good) {
    if (good < 0 || static_cast<usize>(good) >= kMaxGoods) return false;
    return w.city(home.island, home.owner).stock[static_cast<usize>(good)] >
           s.claimCarts(home.island, home.owner, good);
}

constexpr i32 kNoShareLimit = 1 << 20; // "kein Limit"; geht nur in std::min ein

// Is this need of the house shared out evenly (Devlog 043)? Not the advance good of its tier — see buildClaims.
bool sharedNeed(const SimDefs& sd, const BuildingDef& hd, const Building& home, i32 slot) {
    if (!hd.residence || !slotOk(hd, slot)) return false;
    const NeedRole r = sd.pop().role(static_cast<usize>(slot), home.tier);
    return r == NeedRole::Basic || r == NeedRole::Extra;
}

// Stufenplan je Insel: wie viel darf dieses Haus jetzt holen, ohne dem aermsten bedienbaren Haus derselben
// Stadt um mehr als `houseShareStep` vorauszulaufen? `level` = Hausvorrat + was schon unterwegs ist.
// Das min(fl, level) faengt den einzigen Stale-Fall ab: der Boden stammt vom Tick-Anfang, und wer beim Beladen
// seine eigene Buchung zurueckgegeben hat, liegt kurz darunter — ohne das duerfte gerade das aermste Haus
// um seinen eigenen Anspruch ueberziehen.
i32 shareRoom(const SimDefs& sd, const ProduceScratch& s, const Building& home, i32 level, i32 good) {
    const i32 step = sd.pop().houseShareStep;
    if (step <= 0) return kNoShareLimit; // Stufe aus: Verhalten wie vor Devlog 043
    const i32 fl = s.floorOf(home.island, home.owner, good);
    if (fl == ProduceScratch::kNoFloor) return kNoShareLimit; // kein bedienbares Haus, auch dieses nicht
    return std::min(fl, level) + step - level;
}

// Knappes Lager auf die wartenden Karren aufteilen. `others` = Anspruch der uebrigen Karren, die auf dieselbe
// (Insel, Partei, Ware) zufahren. Reicht der Bestand fuer alle, bleibt es beim alten min(want, st) — deshalb
// aendert sich nichts, wo nur ein Karren faehrt. Sonst integer-proportional, aber **mindestens 1**: eine
// Nullfahrt waere die Rundungsfalle. Der Rest bleibt im Lager fuer den naechsten Ankoemmling; innerhalb eines
// Ticks laedt der kleinere Karren-Index zuerst (runCarts iteriert aufsteigend).
i32 ration(i32 st, i32 others, i32 want) {
    if (st <= 0 || want <= 0) return 0;
    if (static_cast<i64>(want) + others <= st) return std::min(want, st);
    const i32 share = static_cast<i32>(static_cast<i64>(st) * want / (static_cast<i64>(want) + others));
    return std::clamp(share, 1, std::min(want, st));
}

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
    const IVec2 bfp = footprintOf(defs, b); // M23.5: gedrehte Gebaeude belegen ein anderes Rechteck
    s.grid.forEachIn(s.queryRect(reachRect(b.origin, bfp, s.maxFetchRadius)), [&](BuildingHandle i) {
        if (found) return;
        ++scanned;
        const Building& p = w.buildings[i];
        if (!p.alive || p.island != b.island || p.owner != b.owner || p.def >= defs.size() || &p == &b) return;
        const BuildingDef& pd = defs[p.def];
        if (!pd.production.processor() || pd.carts <= 0) return;
        bool wants = false;
        for (const GoodAmount& in : pd.production.inputs) wants = wants || in.first == good;
        if (!wants) return;
        const IVec2 pfp = footprintOf(defs, p);
        if (footprintDistance(p.origin, pfp, b.origin, bfp) > pd.fetchRadius) return;
        if (!hasRoadAccess(w, s.roads.reach, p.island, p.owner, p.origin, pfp)) return;
        if (roadPath(w, defs, p.origin, pfp, b.origin, bfp, b.island, b.owner, s.roads, s.tmpPath)) found = true;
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
// Auswahlordnung: groesster Puffer; bei Gleichstand der **naechstgelegene** Betrieb (Footprint-Abstand), erst dann
// der kleinere Handle (Devlog 059). Volle Puffer sind alle gleich gross — der Gleichstand ist also der Normalfall,
// sobald ein Hub nicht mehr hinterherkommt, und der Handle als einziger Schiedsrichter liess dann immer dieselben
// (aelteren) Betriebe gewinnen: eine spaeter gebaute Muehle direkt am Kontor blieb voll, waehrend dessen Karren
// quer ueber die Insel fuhren. Der kurze Weg zuerst ist ausserdem der billigste — er bindet den Karren am kuerzesten.
// (afterAvail, afterDist, afterHandle) ist ein **Cursor** in dieser Ordnung: geliefert wird nur, was echt dahinter
// liegt. Mit den Vorgaben ist nichts ausgeschlossen; dispatch haengt sich daran entlang, wenn zum Sieger kein
// Karrenweg fuehrt (Devlog 044) — dieselbe Bauform wie nextHub.
BuildingHandle pickProducer(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home,
                            i32 radius, i32 wantGood, bool forHub, i32 afterAvail = kNoCursor, i32 afterDist = 0, BuildingHandle afterHandle = 0) {
    BuildingHandle best = 0;
    i32 bestAvail = 0, bestDist = 0;
    const IslandCity& city = w.city(home.island, home.owner);
    const i32 cap = s.cap(home.island, home.owner);
    u64 scanned = 0;
    // Kandidaten aus dem Gitter (M18.4), Filter unveraendert. Gleichstand explizit ueber den kleineren Handle: das
    // ist, was der alte handle-aufsteigende Vollscan mit `av > bestAvail` implizit tat — jetzt unabhaengig von der
    // Zellenreihenfolge.
    const IVec2 hfp = footprintOf(defs, home);
    s.grid.forEachIn(s.queryRect(reachRect(home.origin, hfp, radius)), [&](BuildingHandle i) {
        ++scanned;
        const Building& b = w.buildings[i];
        if (!b.alive || b.island != home.island || b.owner != home.owner || b.def >= defs.size() || &b == &home) return;
        const BuildingDef& d = defs[b.def];
        if (!d.production.active()) return;
        if (wantGood >= 0 && d.production.outputGood != wantGood) return;
        const i32 av = available(b);
        if (av <= 0 || av > afterAvail) return;
        if (forHub && city.stock[static_cast<usize>(d.production.outputGood)] >= cap) return;
        const IVec2 bfp = footprintOf(defs, b);
        const i32 dist = footprintDistance(home.origin, hfp, b.origin, bfp);
        if (dist > radius) return;
        if (av == afterAvail && (dist < afterDist || (dist == afterDist && i <= afterHandle))) return; // vor dem Cursor: schon probiert
        if (!hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, bfp)) return;
        if (forHub && b.outStock < d.buffer && consumerReachable(w, defs, s, i, b, d)) return;
        if (av > bestAvail || (av == bestAvail && (dist < bestDist || (dist == bestDist && i < best)))) {
            bestAvail = av;
            bestDist = dist;
            best = i;
        }
    });
    simStats().producerScans += scanned;
    return best;
}

// Naechster aktiver Hub, in dessen Radius `home` liegt (Lager-Fallback fuer Verarbeiter).
BuildingHandle pickHub(const World& w, BuildingDefs defs, const ProduceScratch& s, const Building& home) {
    BuildingHandle best = 0;
    i32 bestDist = 0;
    u64 scanned = 0;
    // Hub-Liste (island, owner) des Ticks statt Vollscan (M18.4); Gleichstand explizit ueber den kleineren Handle.
    const IVec2 hfp = footprintOf(defs, home);
    s.forEachHub(home.island, home.owner, [&](const ProduceScratch::Hub& h) {
        ++scanned;
        const i32 dist = footprintDistance(home.origin, hfp, h.origin, h.size);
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

// Naechster aktiver Hub im Radius **nach** (afterDist, afterHandle) in dieser Ordnung. Mit (-1, 0) ist das
// Ergebnis identisch zu pickHub; dispatch haengt sich daran entlang, bis ein Hub mit Karrenweg gefunden ist.
BuildingHandle nextHub(const ProduceScratch& s, BuildingDefs defs, const Building& home, IVec2 hfp, i32 afterDist,
                       BuildingHandle afterHandle, i32& outDist) {
    BuildingHandle best = 0;
    i32 bestDist = 0;
    u64 scanned = 0;
    s.forEachHub(home.island, home.owner, [&](const ProduceScratch::Hub& h) {
        ++scanned;
        const i32 dist = footprintDistance(home.origin, hfp, h.origin, h.size);
        if (dist > h.radius) return;
        if (dist < afterDist || (dist == afterDist && h.handle <= afterHandle)) return; // schon probiert
        if (best == 0 || dist < bestDist || (dist == bestDist && h.handle < best)) {
            best = h.handle;
            bestDist = dist;
        }
    });
    (void)defs;
    simStats().hubScans += scanned;
    outDist = bestDist;
    return best;
}

Pick pickForProcessor(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home, const BuildingDef& hd) {
    const usize n = std::min(hd.production.inputs.size(), kMaxInputs);
    // Slots nach Fuellstand aufsteigend (n <= 2)
    usize order[kMaxInputs] = {0, 1};
    if (n == 2 && home.inStock[1] < home.inStock[0]) std::swap(order[0], order[1]);
    for (usize k = 0; k < n; ++k) {
        const usize slot = order[k];
        // Was andere Karren dieses Verarbeiters schon bringen, zaehlt mit (Devlog 065, zwei Karren je Slot); mit einem
        // Karren ist inbound hier 0 — der Karren, der gerade sucht, steht still und hat nichts gebucht.
        const BuildingHandle self = static_cast<BuildingHandle>(&home - w.buildings.data());
        if (home.inStock[slot] + s.inboundOf(self, static_cast<i32>(slot)) >= hd.inputBuffer) continue;
        const i32 good = hd.production.inputs[slot].first;
        if (const BuildingHandle src = pickProducer(w, defs, s, home, hd.fetchRadius, good, false))
            return {src, false, static_cast<i32>(slot), good}; // `good` auch hier: dispatch braucht es fuer den Lager-Rueckfall
        if (stockFree(w, s, home, good))
            if (const BuildingHandle hub = pickHub(w, defs, s, home)) return {hub, true, static_cast<i32>(slot), good};
    }
    return {};
}

// Rueckfall aufs Insellager, wenn der gewaehlte Produzent nicht per Strasse erreichbar war (siehe dispatch).
// Nur fuer Verarbeiter und nur fuer die Ware, die schon gewaehlt war — der Slot bleibt derselbe.
Pick pickStockFallback(const World& w, BuildingDefs defs, const ProduceScratch& s, const Building& home,
                       const BuildingDef& hd, const Pick& failed) {
    if (failed.fromStock || failed.slot < 0 || failed.good < 0 || !hd.production.processor()) return {};
    if (!stockFree(w, s, home, failed.good)) return {};
    const BuildingHandle hub = pickHub(w, defs, s, home);
    if (hub == 0 || hub == failed.source) return {};
    return {hub, true, failed.slot, failed.good};
}

// Einwohner: Bedarf mit niedrigstem Hausvorrat zuerst, erste vorraetige Alternativ-Ware, nur Hubs.
// Drei Gates (Devlog 043), in dieser Reihenfolge: Nachbestellschwelle (Hysterese), freie Einheit im Lager
// (Anspruch), und der Stufenplan — kein Haus laeuft dem aermsten bedienbaren Haus derselben Stadt um mehr als
// `houseShareStep` voraus. `h` ist der eigene Handle: ohne das eigene `inbound` wuerde der Karren mit sich
// selbst konkurrieren und das Haus bliebe auf seinem Stand stehen.
Pick pickForResident(const World& w, const SimDefs& sd, const ProduceScratch& s, const Building& home, BuildingHandle h) {
    const PopulationDef& pop = sd.pop();
    if (home.tier >= pop.tiers.size()) return {};
    usize order[kMaxNeeds];
    usize n = 0;
    for (usize k = 0; k < pop.slots(); ++k)
        if (pop.role(k, home.tier) != NeedRole::None) order[n++] = k; // only what this tier wants
    for (usize a = 1; a < n; ++a) // insertion sort by stock, ascending (stable, n is small)
        for (usize k = a; k > 0 && home.needStock[order[k]] < home.needStock[order[k - 1]]; --k) std::swap(order[k], order[k - 1]);
    for (usize k = 0; k < n; ++k) {
        const usize slot = order[k];
        // Stock plus what the other walkers of the house already bring (Devlog 089): two of them never fetch the same need twice
        const i32 level = home.needStock[slot] + s.inboundOf(h, static_cast<i32>(slot));
        if (level >= pop.reorderPoint()) continue;
        const bool share = pop.role(slot, home.tier) != NeedRole::Advance; // the advance good stays unshared (see buildClaims)
        for (const i32 good : pop.needs[slot].goods) {
            if (good < 0 || static_cast<usize>(good) >= kMaxGoods) continue;
            if (!stockFree(w, s, home, good)) continue;
            if (share && shareRoom(sd, s, home, level, good) <= 0) {
                ++simStats().cartBlockedShare;
                continue;
            }
            if (const BuildingHandle hub = pickHub(w, sd.buildings, s, home)) return {hub, true, static_cast<i32>(slot), good};
        }
    }
    return {};
}

// Handel (M21, sim/trade.h): Quelle ist das Insel-Lager eines **fremden** Hubs. Wirtschaftender Hub: das Dorf der Insel
// (Kauf, groesstes Defizit gewinnt, Gleichstand kleinerer Warenindex). Dorf: das Kontor einer angeschlossenen Partei mit
// Verkaufsauftrag (Verkauf, groesste Menge, Gleichstand kleinere Partei, dann Ware). {} wenn nichts zu holen ist.
Pick pickTrade(const World& w, const SimDefs& sd, const ProduceScratch& s, const Building& home, const BuildingDef& hd) {
    const BuildingDefs defs = sd.buildings;
    if (!sd.trade || home.island == 0 || home.island > w.islands.size()) return {};
    const BuildingHandle vh = s.village(home.island);
    if (vh == 0 || vh >= w.buildings.size()) return {};
    const Building& v = w.buildings[vh];
    if (v.def >= defs.size()) return {};
    const BuildingDef& vd = defs[v.def];
    Pick best;
    if (hd.village.active) { // das Dorf holt beim Verkaeufer
        if (&home != &v) return {};
        i32 bestAmt = 0;
        const IslandCity& shop = w.city(home.island, home.owner);
        for (u8 p = 1; p <= kMaxPlayers; ++p) {
            if (!w.player(p).economic() || !s.linked(home.island, p)) continue;
            const IslandCity& seller = w.city(home.island, p);
            if (!w.building(seller.kontor)) continue;
            for (const BuildingDef::Village::Good& g : vd.village.goods) {
                if (g.sell || g.good < 0 || g.good >= static_cast<i32>(kMaxGoods) || tradePrice(sd, g.good) <= 0) continue;
                const i32 keep = sellKeepOf(seller.trade[static_cast<usize>(g.good)]);
                if (keep < 0) continue;
                const i32 amt = std::min(seller.stock[static_cast<usize>(g.good)] - keep, g.limit - shop.stock[static_cast<usize>(g.good)]);
                if (amt <= 0) continue;
                if (best.source == 0 || amt > bestAmt) {
                    best = Pick{seller.kontor, true, -1, g.good};
                    bestAmt = amt;
                }
            }
        }
        return best;
    }
    // wirtschaftender Hub kauft beim Dorf
    if (!w.player(home.owner).economic() || !s.linked(home.island, home.owner)) return {};
    const IslandCity& buyer = w.city(home.island, home.owner);
    const IslandCity& shop = w.city(home.island, v.owner);
    const i32 cap = s.cap(home.island, home.owner);
    const i64 money = w.player(home.owner).money;
    i32 bestDeficit = 0;
    for (const BuildingDef::Village::Good& g : vd.village.goods) {
        if (!g.sell || g.good < 0 || g.good >= static_cast<i32>(kMaxGoods)) continue;
        const i64 price = tradePrice(sd, g.good);
        if (price <= 0 || money < price) continue; // kein Kredit
        const usize gi = static_cast<usize>(g.good);
        const i32 deficit = buyTargetOf(buyer.trade[gi]) - buyer.stock[gi];
        if (deficit <= 0 || buyer.stock[gi] >= cap || shop.stock[gi] <= 0) continue;
        if (best.source == 0 || deficit > bestDeficit) {
            best = Pick{vh, true, -1, g.good};
            bestDeficit = deficit;
        }
    }
    return best;
}

// Aufladen beim fremden Hub (M21): Menge klemmen, Vorrat abbuchen, Geld bei der Uebergabe. Kaeufer zahlen den vollen
// Preis und nie auf Kredit; Verkaeufer bekommen price * sellPercent / 100 je Einheit (Summe abgerundet).
void tradeLoad(World& w, const SimDefs& sd, Cart& c, const Building& home, const BuildingDef& hd, const Building& src) {
    const BuildingDefs defs = sd.buildings;
    const usize gi = static_cast<usize>(c.good);
    i32& st = w.city(home.island, src.owner).stock[gi];
    const i64 price = tradePrice(sd, c.good);
    if (price <= 0) return;
    if (!hd.village.active) { // Kauf: Heim ist ein wirtschaftender Hub, Quelle das Dorf
        if (!defs[src.def].village.active || !w.player(home.owner).economic()) return;
        IslandCity& buyer = w.city(home.island, home.owner);
        i32 take = std::min({hd.cartCapacity, st, buyTargetOf(buyer.trade[gi]) - buyer.stock[gi]});
        take = static_cast<i32>(std::min<i64>(take, w.player(home.owner).money / price));
        if (take <= 0) return;
        st -= take;
        c.amount = take;
        bookTrade(w, home.owner, src.owner, static_cast<i64>(take) * price);
        simStats().tradeBought += static_cast<u64>(take);
        return;
    }
    // Verkauf: Heim ist das Dorf, Quelle das Kontor des Verkaeufers
    if (!w.player(src.owner).economic()) return;
    const BuildingDef::Village::Good* vg = hd.village.find(c.good, false);
    const i32 keep = sellKeepOf(w.city(home.island, src.owner).trade[gi]);
    if (!vg || keep < 0) return;
    const i32 take = std::min({hd.cartCapacity, st - keep, vg->limit - w.city(home.island, home.owner).stock[gi]});
    if (take <= 0) return;
    st -= take;
    c.amount = take;
    const i32 pct = sd.trade ? sd.trade->sellPercent : 0;
    bookTrade(w, home.owner, src.owner, static_cast<i64>(take) * price * pct / 100);
    simStats().tradeSold += static_cast<u64>(take);
}

void dispatch(World& w, const SimDefs& sd, ProduceScratch& s, Cart& c) {
    const BuildingDefs defs = sd.buildings;
    const Building& home = w.buildings[c.home];
    const BuildingDef& hd = defs[home.def];
    Pick p;
    if (hd.village.active) p = pickTrade(w, sd, s, home, hd); // Dorf: keine Betriebe, nur Handel (M21)
    else if (hd.hub) {
        p.source = pickProducer(w, defs, s, home, hd.radius, -1, true);
        if (p.source == 0) p = pickTrade(w, sd, s, home, hd); // Produzenten haben Vorrang, dann das Dorf (M21)
    } else if (hd.production.processor()) {
        if (hd.production.ship >= 0 && home.residents == 0) return; // Werft (M21): Material erst mit Auftrag, kein Horten
        p = pickForProcessor(w, defs, s, home, hd);
    }
    else if (hd.residence) p = pickForResident(w, sd, s, home, c.home);
    if (p.source == 0) return;

    // Weg zur Quelle. Scheitert er bei einem Verarbeiter, faellt der Karren aufs Insellager zurueck (Devlog 033):
    // "im Radius" heisst nicht "auf demselben Strassennetz" — die Hub-Kette Kontor -> Markthaus verbindet ueber das
    // Gebaeude, nicht ueber Strassen, und zwei Netzteile koennen beide angebunden und trotzdem getrennt sein. Ohne
    // den Rueckfall verhungert der Betrieb, obwohl die Ware im Lager liegt: pickForProcessor kennt den Lager-Zweig
    // nur fuer den Fall, dass gar kein Produzent gefunden wurde.
    auto pathTo = [&](const Pick& q) {
        const Building& b = w.buildings[q.source];
        const u8 via = b.owner != home.owner ? b.owner : u8{0}; // Handel: ueber die Strassen der Gegenseite bis an ihr Gebaeude
        return roadPath(w, defs, home.origin, footprintOf(defs, home), b.origin, footprintOf(defs, b), home.island, home.owner,
                        s.roads, c.path, via);
    };
    // An einem Hub-Pick haengt das Insel-Lager, und das ist fuer **alle** eigenen Hubs der Stadt dasselbe
    // (w.city je (Insel, Partei)). "Im Radius" heisst aber nicht "auf demselben Strassennetz": roadReach kettet
    // ueber Markthaus-Footprints, roadPath laeuft nicht darueber. Wer nur den naechsten Hub probiert und dann
    // aufgibt, laesst das Haus verhungern, obwohl ein erreichbarer Hub in Reichweite steht — gemessen vier
    // Wohnhaeuser dauerhaft auf "Rohstoff fehlt" bei 98 Nahrung im Lager. Also weiter zum naechsten Hub.
    auto nextReachableHub = [&](Pick& q) {
        if (q.source == 0 || !q.fromStock) return false;
        const Building& first = w.buildings[q.source];
        if (first.island != home.island || first.owner != home.owner || !defs[first.def].hub) return false;
        const IVec2 hfp = footprintOf(defs, home);
        i32 dist = footprintDistance(home.origin, hfp, first.origin, footprintOf(defs, first));
        BuildingHandle handle = q.source;
        for (;;) {
            i32 nextDist = 0;
            const BuildingHandle h = nextHub(s, defs, home, hfp, dist, handle, nextDist);
            if (h == 0) break;
            dist = nextDist;
            handle = h;
            Pick t = q;
            t.source = h;
            if (pathTo(t)) {
                q = t;
                return true;
            }
        }
        // Letzter Ausweg: der naechste per Strasse erreichbare eigene Hub **ohne** Radiusgrenze. Gemessen gab es
        // Haeuser, die im Radius von Hub A liegen (updatePopulation nennt sie darum "verbunden"), aber nur zu Hub B
        // einen Karrenweg haben und dort ausserhalb des Radius stehen — sie hungerten dauerhaft bei vollem Lager.
        // Der Radius entscheidet, wo gebaut werden darf; woher die Ware kommt, entscheidet der Weg, und am
        // Insel-Lager haengen alle eigenen Hubs gleich. Der Aufrufer hat ueber pickHub schon sichergestellt,
        // dass ueberhaupt ein Hub im Radius liegt — ohne das bliebe das Haus "nicht verbunden" und inert.
        BuildingHandle reachable = 0;
        if (roadPathToHub(w, defs, home.origin, hfp, home.island, home.owner, s.roads, c.path, &reachable) && reachable != 0) {
            q.source = reachable;
            return true;
        }
        return false;
    };
    // Ein Hub-Karren waehlt genau **einen** Betrieb (groesster freier Puffer, Gleichstand: der naechste).
    // Fuehrt dorthin kein Strassenweg, gab er bisher auf — und weil die Wahl deterministisch ist, traf er im
    // naechsten Versuch **dieselbe**. Ein einziger unerreichbarer Betrieb legte damit die ganze Abholung eines
    // Hubs still, obwohl daneben Ware verdarb (rene22, Insel 3: fisher @415/151 steht im Radius des Markthauses
    // @408/143 dauerhaft auf Puffer 4/4 und ist per Strasse nicht zu erreichen — roadPath quert keine
    // Hub-Footprints, roadReach schon, also meldet der Betrieb "Aktiv"). Also weiter zum naechstbesten Betrieb.
    auto nextReachableProducer = [&](Pick& q) {
        if (q.source == 0 || q.fromStock || !hd.hub) return false;
        const IVec2 hfp = footprintOf(defs, home);
        auto distTo = [&](BuildingHandle h) { return footprintDistance(home.origin, hfp, w.buildings[h].origin, footprintOf(defs, w.buildings[h])); };
        i32 avail = available(w.buildings[q.source]);
        i32 dist = distTo(q.source);
        BuildingHandle handle = q.source;
        for (;;) {
            const BuildingHandle n = pickProducer(w, defs, s, home, hd.radius, -1, true, avail, dist, handle);
            if (n == 0) return false;
            avail = available(w.buildings[n]);
            dist = distTo(n);
            handle = n;
            Pick t = q;
            t.source = n;
            if (pathTo(t)) {
                q = t;
                return true;
            }
        }
    };
    if (!pathTo(p) && !nextReachableHub(p) && !nextReachableProducer(p)) {
        p = pickStockFallback(w, defs, s, home, hd, p);
        if (p.source == 0 || (!pathTo(p) && !nextReachableHub(p))) return;
    }

    const Building& src = w.buildings[p.source];
    const BuildingDef& srcDef = defs[src.def];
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
        // Nur reservieren, was auch mitgenommen werden darf — sonst blockiert der Karren fremden Ausgangspuffer
        // fuer eine Menge, die zu Hause gar nicht mehr in den Puffer passt.
        c.reserved = std::min({available(src), hd.cartCapacity, roomFor(sd, s, home, c.home, hd, p.slot)});
        w.buildings[p.source].outReserved += c.reserved;
        if (p.slot >= 0) s.bookInbound(c.home, p.slot, c.reserved); // der naechste Karren desselben Hauses sieht es schon
    } else if (p.slot >= 0) {
        // Lager-Anspruch (Devlog 043): genau die Menge, die load() nehmen wird. Traeger ist Cart::reserved — das
        // Feld war bei fromStock bisher immer 0, wird aber schon gehasht (world.cpp) und gespeichert (save.cpp):
        // kein neues Feld, keine Save-Version, und ein geladener Stand bringt seine Ansprueche selbst mit.
        // Ein Idle-Karren hat kein eigenes inbound, `level` ist also der reine Hausvorrat.
        const i32 level = slotStock(hd, home, p.slot);
        const i32 room = std::min(hd.cartCapacity, roomFor(sd, s, home, c.home, hd, p.slot));
        const i32 share = sharedNeed(sd, hd, home, p.slot) ? shareRoom(sd, s, home, level, c.good) : kNoShareLimit;
        if (share < room) ++simStats().cartBlockedShare; // die Stufe bindet, nicht der Puffer: hier wirkt sie
        c.reserved = std::max(0, std::min(room, share));
        s.bookStock(home.island, home.owner, c.good, c.reserved, +1);
        s.bookInbound(c.home, p.slot, c.reserved);
    }
}

void load(World& w, const SimDefs& sd, ProduceScratch& s, Cart& c, const Building& home, const BuildingDef& hd) {
    const BuildingDefs defs = sd.buildings;
    Building* src = c.source < w.buildings.size() ? &w.buildings[c.source] : nullptr;
    const bool valid = src && src->alive && src->origin == c.sourceOrigin && src->def < defs.size();
    // Buchung **bedingungslos** und vor der valid-Pruefung zurueckgeben: sonst leckt sie fuer den Rest des Ticks,
    // wenn die Quelle inzwischen abgerissen wurde.
    if (c.fromStock && c.inputSlot >= 0) {
        s.bookStock(home.island, home.owner, c.good, -c.reserved, -1);
        s.bookInbound(c.home, c.inputSlot, -c.reserved);
    }
    c.amount = 0;
    if (valid && c.fromStock) {
        if (src->island == home.island && src->owner == home.owner && defs[src->def].hub) {
            i32& st = w.city(home.island, home.owner).stock[static_cast<usize>(c.good)];
            const i32 level = slotOk(hd, c.inputSlot) ? slotStock(hd, home, c.inputSlot) + s.inboundOf(c.home, c.inputSlot) : 0;
            const i32 want = std::max(0, std::min({hd.cartCapacity, roomFor(sd, s, home, c.home, hd, c.inputSlot),
                                                   sharedNeed(sd, hd, home, c.inputSlot) ? shareRoom(sd, s, home, level, c.good) : kNoShareLimit}));
            c.amount = ration(st, s.claimOf(home.island, home.owner, c.good), want);
            st -= c.amount;
            if (c.inputSlot >= 0) s.bookInbound(c.home, c.inputSlot, c.amount);
            if (c.amount == 0) ++simStats().cartLoadsEmpty;   // ganze Rundfahrt umsonst: ein anderer war schneller
            else if (c.amount < want) ++simStats().cartLoadsShort;
        } else if (src->island == home.island && defs[src->def].hub && c.good >= 0 && static_cast<usize>(c.good) < kMaxGoods) {
            tradeLoad(w, sd, c, home, hd, *src); // fremdes Hub-Lager = Handel (M21)
        }
    } else if (valid && defs[src->def].production.outputGood == c.good) {
        // Platz neu lesen: seit der Reservierung kann zu Hause verbraucht *und* geliefert worden sein.
        const i32 take = std::min({c.reserved, src->outStock, roomFor(sd, s, home, c.home, hd, c.inputSlot, c.reserved)});
        if (c.inputSlot >= 0) s.bookInbound(c.home, c.inputSlot, take - c.reserved); // statt der Reservierung zaehlt die Ladung
        src->outStock -= take;
        src->outReserved = std::max(0, src->outReserved - c.reserved);
        c.amount = take;
    }
    c.reserved = 0;
    c.state = CartState::ToHome;
    c.progress = 0;
}

// Abladen zu Hause. Hub: ins Insel-Lager bis zur Kapazitaet — der Ueberschuss verfaellt (wie im Vorbild; ein wartender
// Karren wuerde die gesamte Abholung der Insel blockieren). Verarbeiter: in den Eingangspuffer.
//
// Hier wird **nicht** auf `inputBuffer`/`houseBuffer` geklemmt, obwohl es die naheliegende Stelle waere: die Ware
// ist beim Beladen schon aus dem Lager genommen (und beim Handel bezahlt), ein Clamp wuerde sie also vernichten.
// Die Grenze zieht deshalb `roomFor` beim Beladen. Seit Devlog 065 zaehlt sie auch die Ladung der **anderen** Karren
// desselben Verarbeiters mit (ProduceScratch::inbound) — Muehle, Baeckerei und Brennerei haben zwei. Ein Feld in
// Building braucht das nicht: der Anspruch steht schon in Cart::reserved/amount und wird je Tick neu gezaehlt.
void unload(World& w, ProduceScratch& s, Cart& c, Building& home, const BuildingDef& hd) {
    if (c.inputSlot >= 0) s.bookInbound(c.home, c.inputSlot, -c.amount); // ist da, zaehlt nicht mehr als unterwegs
    if (c.amount > 0 && c.good >= 0) {
        if (hd.hub) {
            i32& st = w.city(home.island, home.owner).stock[static_cast<usize>(c.good)];
            i32 cap = s.cap(home.island, home.owner);
            if (hd.village.active) { // Dorf (M21): nimmt je Ware nur bis zum Limit an
                const BuildingDef::Village::Good* vg = hd.village.find(c.good, false);
                cap = vg ? vg->limit : 0;
            }
            st += std::clamp(cap - st, 0, c.amount);
        } else if (slotOk(hd, c.inputSlot)) {
            const usize slot = static_cast<usize>(c.inputSlot);
            if (hd.residence) home.needStock[slot] = static_cast<u16>(home.needStock[slot] + c.amount);
            else home.inStock[slot] += c.amount;
        }
    }
    c.amount = 0;
}

// Ansprueche ans Insel-Lager und Stufenboden je (Insel, Partei, Ware) — einmal je Tick, **bedingungslos**
// (Devlog 006/017). Zwei Teile:
//  (1) die Karren, die schon unterwegs sind: ToSource traegt seinen Anspruch in Cart::reserved (bei fromStock
//      war das Feld bis Devlog 043 immer 0, gehasht und gespeichert wurde es schon), ToHome die echte Ladung.
//  (2) die Fuellstaende der *bedienbaren* Wohnhaeuser. Wer nicht bedient werden kann, darf den Boden nicht
//      auf 0 nageln — sonst haengt die ganze Insel an einem Haus, das nie Ware sieht. Ausgeschlossen sind
//      Haeuser ohne Einwohner, ohne aktiven Hub im Radius und ohne Strassenanschluss; das ist genau die
//      Pruefung aus updatePopulation, und sie ist hier gratis (s.roads.reach liegt schon im Scratch).
void buildClaims(const World& w, const SimDefs& sd, ProduceScratch& s) {
    const BuildingDefs defs = sd.buildings;
    const usize keys = (w.islands.size() + 1) * kMaxPlayers * kMaxGoods;
    s.stockClaim.assign(keys, 0);
    s.stockCarts.assign(keys, 0);
    s.needFloor.assign(keys, ProduceScratch::kNoFloor);
    s.inbound.assign(w.buildings.size() * kMaxNeeds, 0);
    for (const Cart& c : w.carts) {
        if (c.inputSlot < 0 || c.state == CartState::Idle) continue;
        const Building* home = w.building(c.home);
        if (!home) continue;
        if (c.state == CartState::ToSource) {
            s.bookInbound(c.home, c.inputSlot, c.reserved);
            if (c.fromStock) s.bookStock(home->island, home->owner, c.good, c.reserved, +1);
        } else {
            s.bookInbound(c.home, c.inputSlot, c.amount); // schon geladen, faehrt heim
        }
    }
    const PopulationDef& pop = sd.pop();
    if (pop.houseShareStep <= 0 || pop.tiers.empty()) return; // sharing off: needFloor stays kNoFloor = no effect
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& b = w.buildings[i];
        if (!b.alive || b.def >= defs.size() || !defs[b.def].residence) continue;
        if (b.island == 0 || !validPlayer(b.owner) || b.residents == 0 || b.tier >= pop.tiers.size()) continue;
        const IVec2 fp = footprintOf(defs, b);
        if (!hubConnected(s, b.island, b.owner, b.origin, fp)) continue;
        if (!hasRoadAccess(w, s.roads.reach, b.island, b.owner, b.origin, fp)) continue;
        for (usize k = 0; k < pop.slots(); ++k) {
            // Not the advance good of the tier. Sharing it evenly helps nobody: everybody gets a piece, uses it up, and **nobody**
            // keeps it for advanceTicks in a row — measured, the normal AI reached no citizens at all that way. The plan is there
            // against hunger, not against advancing; scarce luxury may still gather at single houses. For a higher tier the same
            // good is an ordinary one and is shared (Devlog 089: smoked fish).
            const NeedRole r = pop.role(k, b.tier);
            if (r == NeedRole::None || r == NeedRole::Advance) continue;
            const i32 level = b.needStock[k] + s.inboundOf(static_cast<BuildingHandle>(i), static_cast<i32>(k));
            // A need with alternatives: the house is poor in *this* need, whichever of the goods it gets.
            for (const i32 g : pop.needs[k].goods) s.lowerFloor(b.island, b.owner, g, level);
        }
    }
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
    buildClaims(w, sd, s);

    const RoadSpeeds speeds = roadSpeeds(defs);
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
            c.progress += cartStep(w, speeds, c, hd.cartSpeed);
            if (c.progress >= c.total()) load(w, sd, s, c, home, hd);
            break;
        case CartState::ToHome:
            c.progress += cartStep(w, speeds, c, hd.cartSpeed);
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

    // Auslastung je Hub fortschreiben (Devlog 059): Anteil der Karren, die nach diesem Tick unterwegs sind, als
    // gleitendes Mittel. Ganzzahlig und ohne Division durch die Zeit — deterministisch auf jedem Rechner.
    s.cartBusy.assign(w.buildings.size(), 0);
    s.cartTotal.assign(w.buildings.size(), 0);
    for (const Cart& c : w.carts) {
        if (c.home >= w.buildings.size() || !defs[w.buildings[c.home].def].hub) continue;
        ++s.cartTotal[c.home];
        if (c.state != CartState::Idle) ++s.cartBusy[c.home];
    }
    for (const Cart& c : w.carts) {
        if (c.home >= s.cartTotal.size() || s.cartTotal[c.home] == 0) continue;
        Building& hub = w.buildings[c.home];
        const i64 target = static_cast<i64>(kCartLoadOne) * s.cartBusy[c.home] / s.cartTotal[c.home];
        const i64 load = static_cast<i64>(hub.needAcc[0]);
        hub.needAcc[0] = static_cast<u32>(load + ((target - load) >> kCartLoadShift)); // Traeger: siehe world.h
        s.cartTotal[c.home] = 0; // je Hub einmal, auch wenn er mehrere Karren hat
    }
}

namespace logistics_detail {
BuildingHandle pickProducer(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home,
                            i32 radius, i32 wantGood, bool forHub, i32 afterAvail, i32 afterDist, BuildingHandle afterHandle) {
    return neuland::sim::pickProducer(w, defs, s, home, radius, wantGood, forHub, afterAvail, afterDist, afterHandle);
}
BuildingHandle pickHub(const World& w, BuildingDefs defs, const ProduceScratch& s, const Building& home) {
    return neuland::sim::pickHub(w, defs, s, home);
}
} // namespace logistics_detail

const char* cartStateName(CartState s) {
    switch (s) {
    case CartState::Idle: return "idle";
    case CartState::ToSource: return "on the way";
    case CartState::ToHome: return "on the way back";
    }
    return "?";
}

} // namespace neuland::sim
