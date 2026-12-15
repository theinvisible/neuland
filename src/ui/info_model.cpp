#include "ui/info_model.h"

#include "data/defs.h"
#include "sim/roads.h"
#include "sim/logistics.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/ship.h"
#include "sim/trade.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace neuland::ui {

namespace {

std::string fmt(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

void add(InfoLines& out, Tone tone, std::string text, f32 progress = -1.f) { out.push_back({std::move(text), tone, progress}); }

std::string inputsText(const data::Defs& defs, const sim::BuildingDef& d) {
    std::string in;
    for (const sim::GoodAmount& g : d.production.inputs) {
        if (!in.empty()) in += " + ";
        in += std::to_string(g.second) + " " + defs.goodName(g.first);
    }
    return in.empty() ? "-" : in;
}

std::string productionText(const data::Defs& defs, const sim::BuildingDef& d) {
    return fmt("Produktion: %s → %d %s / %.1f s", inputsText(defs, d).c_str(), d.production.outputAmount, defs.goodName(d.production.outputGood),
               static_cast<f64>(d.production.cycleTicks) * sim::kTickSeconds);
}

const char* const kTerrainDisplay[sim::kTerrainCount] = {"Tiefwasser", "Wasser", "Strand", "Gras", "Wald", "Berg", "Fluss"};

// Wem gehoert das? Erst mit Gegnern (M14) ueberhaupt eine Frage — ohne die Zeile ist im Spiel nicht zu
// erkennen, wessen Stadt man gerade ansieht. Seit M20 mit dem Profil der KI: Voreinstellung ("Schwer") oder,
// wenn die Achsen frei stehen, "W3/E1/K2".
std::string ownerText(const data::Defs& defs, const sim::World& w, u8 owner) {
    if (!sim::validPlayer(owner)) return "niemandem";
    switch (w.player(owner).kind) {
    case sim::PlayerKind::Ai: {
        const sim::AiProfile p = w.aiState(owner).profile;
        const sim::AiDef::Preset* pr = defs.hasAi() ? defs.ai().presetFor(p) : nullptr;
        if (pr) return fmt("Gegner (Partei %u, %s)", owner, pr->name.c_str());
        return fmt("Gegner (Partei %u, W%u/E%u/K%u)", owner, p.economy, p.expansion, p.combat);
    }
    case sim::PlayerKind::Neutral: return fmt("Eingeborenen (Partei %u)", owner);
    default: return fmt("Partei %u", owner);
    }
}

} // namespace

InfoLines buildingInfoLines(const data::Defs& defs, const sim::Snapshot& snap, const sim::Building& b, sim::BuildingHandle handle) {
    InfoLines out;
    const sim::BuildingDefs bd = defs.buildingDefs();
    if (b.def >= bd.size()) return out;
    const sim::BuildingDef& d = bd[b.def];
    add(out, Tone::Title, sim::levelName(d, b.level)); // Ausbaustufe (Devlog 065): "Kontor II"
    const IVec2 fp = sim::footprintOf(bd, b); // gedrehtes Gebaeude (M23.5): 3x2 wird 2x3
    add(out, Tone::Dim, fmt("%d×%d Tiles, Insel %u%s", fp.x, fp.y, b.island, d.indestructible ? "  [unzerstörbar]" : ""));
    if (b.owner != snap.viewPlayer) add(out, Tone::Warn, "Gehört " + ownerText(defs, snap.world, b.owner));
    if (d.village.active) { // Eingeborenendorf (M21): Angebot, Nachfrage, Anschluss, eigene Auftraege
        const sim::IslandCity& shop = snap.world.city(b.island, b.owner);
        const sim::TradeDef& tr = defs.trade();
        add(out, Tone::Normal, fmt("Eingeborenendorf · Dorfgebiet Radius %d", d.radius));
        add(out, Tone::Normal, "Verkauft:");
        for (const sim::BuildingDef::Village::Good& g : d.village.goods)
            if (g.sell && g.good >= 0 && static_cast<usize>(g.good) < sim::kMaxGoods)
                add(out, Tone::Normal, fmt("  %s  %d Gold · Vorrat %d/%d", defs.goodName(g.good), tr.price[static_cast<usize>(g.good)], shop.stock[static_cast<usize>(g.good)], g.limit));
        add(out, Tone::Normal, "Kauft:");
        for (const sim::BuildingDef::Village::Good& g : d.village.goods)
            if (!g.sell && g.good >= 0 && static_cast<usize>(g.good) < sim::kMaxGoods)
                add(out, Tone::Normal, fmt("  %s  %d Gold · Platz %d/%d", defs.goodName(g.good), tr.price[static_cast<usize>(g.good)] * tr.sellPercent / 100,
                                           g.limit - shop.stock[static_cast<usize>(g.good)], g.limit));
        const sim::IslandCity& mine = snap.world.city(b.island, snap.viewPlayer);
        if (!snap.world.building(mine.kontor)) add(out, Tone::Warn, "Kein eigenes Kontor auf dieser Insel — kein Handel");
        else if (sim::villageLinked(snap.world, bd, b, snap.viewPlayer)) add(out, Tone::Ok, "Straße angeschlossen — Karren handeln");
        else add(out, Tone::Warn, fmt("Keine Straße zur Dorfstraße (die Dorfarme reichen %d Tiles weit)", d.village.roads));
        for (usize g = 0; g < sim::kMaxGoods && g < defs.goods().size(); ++g) {
            if (mine.trade[g] > 0) add(out, Tone::Ok, fmt("Auftrag: kaufe %s bis Lager %d", defs.goodName(static_cast<i32>(g)), mine.trade[g]));
            else if (mine.trade[g] < 0) add(out, Tone::Ok, fmt("Auftrag: verkaufe %s, %d bleiben", defs.goodName(static_cast<i32>(g)), sim::sellKeepOf(mine.trade[g])));
        }
    }
    if (d.hub && !d.village.active) {
        int inReach = 0;
        for (usize i = 1; i < snap.world.buildings.size(); ++i) {
            const sim::Building& o = snap.world.buildings[i];
            if (!o.alive || i == handle || o.island != b.island || o.owner != b.owner || o.def >= bd.size()) continue; // Strassen sind seit M19 keine Gebaeude
            if (sim::footprintDistance(b.origin, fp, o.origin, sim::footprintOf(bd, o)) <= d.radius) ++inReach;
        }
        if (b.status == sim::WorkStatus::NoRoad) {
            add(out, Tone::Warn, "Straße zum Kontor: nein → inaktiv");
            add(out, Tone::Dim, "(kein Bauradius, keine Anbindung, kein Lager)");
            add(out, Tone::Dim, fmt("Bauradius %d  (Gebäude im Radius: %d)", d.radius, inReach));
        } else {
            if (!d.kontor) add(out, Tone::Ok, "Straße zum Kontor: ja");
            add(out, Tone::Normal, fmt("Bauradius %d  (Gebäude im Radius: %d)", d.radius, inReach));
        }
        add(out, Tone::Normal, fmt("Lager +%d je Ware  (Insel gesamt %d)", sim::storageAt(d, b.level), sim::islandCapacity(snap.world, bd, b.island, b.owner, snap.hubActive)));
        // Naechste Ausbaustufe (Devlog 065): was sie bringt und was sie verlangt. Ob es reicht, sagt der Knopf darunter.
        if (const sim::BuildingDef::Upgrade* next = sim::nextUpgrade(d, b.level)) {
            std::string gain;
            if (next->storage != sim::storageAt(d, b.level)) gain += fmt("Lager %d", next->storage);
            if (next->carts != sim::cartsAt(d, b.level)) gain += fmt("%s%d Karren", gain.empty() ? "" : ", ", next->carts);
            add(out, Tone::Dim, fmt("Nächste Stufe: %s%s%s", next->name.c_str(), gain.empty() ? "" : " – ", gain.c_str()));
            if (next->reqTier >= 0 && next->reqResidents > 0 && static_cast<usize>(next->reqTier) < defs.population().tiers.size())
                add(out, Tone::Dim, fmt("  verlangt %d %s (hast %d)", next->reqResidents, defs.population().tiers[static_cast<usize>(next->reqTier)].name.c_str(),
                                        sim::residentsAtLeast(snap.world, bd, b.owner, next->reqTier)));
        } else if (!d.upgrades.empty()) {
            add(out, Tone::Dim, "Höchste Ausbaustufe");
        }
        // Auslastung (Devlog 059): wie viel der Zeit die Karren unterwegs sind (sim/world.h: hubCartLoad, gleitend ueber knapp eine
        // Spielminute) — und ob dabei Arbeit liegen bleibt. Die Auslastung allein sagt das nicht: ein Karren faehrt
        // auch fuer eine einzelne Einheit los. Erst volle Puffer trotz Platz im Lager heissen, dass er nicht nachkommt.
        if (d.carts > 0 && b.status != sim::WorkStatus::NoRoad) {
            const i32 cap = sim::islandCapacity(snap.world, bd, b.island, b.owner, snap.hubActive);
            const sim::IslandCity& city = snap.world.city(b.island, b.owner);
            int served = 0, waiting = 0;
            for (usize i = 1; i < snap.world.buildings.size(); ++i) {
                const sim::Building& o = snap.world.buildings[i];
                if (!o.alive || o.island != b.island || o.owner != b.owner || o.def >= bd.size() || !bd[o.def].production.active()) continue;
                if (sim::footprintDistance(b.origin, fp, o.origin, sim::footprintOf(bd, o)) > d.radius) continue;
                ++served;
                if (o.status == sim::WorkStatus::StorageFull && city.stock[static_cast<usize>(bd[o.def].production.outputGood)] < cap) ++waiting;
            }
            const int pct = sim::hubCartLoadPercent(b);
            // "Ueberlastet" nach demselben Massstab, mit dem die KI ein Markthaus zur Entlastung baut (ai.json, Regel
            // markthaus: maxHubLoad 85, minHubJam 3) — hier als feste Zahlen, das Panel kennt die KI-Regeln nicht.
            const bool over = pct >= 85 && waiting >= 3;
            add(out, over ? Tone::Warn : Tone::Normal, fmt("Auslastung der Karren: %d %%", pct), std::clamp(static_cast<f32>(pct) / 100.f, 0.f, 1.f));
            if (waiting > 0)
                add(out, Tone::Warn, fmt("%d von %d Betrieben %s mit vollem Puffer", waiting, served, waiting == 1 ? "wartet" : "warten"));
            else
                add(out, Tone::Dim, fmt("holt bei %d %s ab — keiner wartet", served, served == 1 ? "Betrieb" : "Betrieben"));
            if (over) add(out, Tone::Warn, "Überlastet: ein Markthaus in der Nähe teilt die Arbeit");
        }
    }
    if (d.production.active() && d.production.ship >= 0) { // Werft (M21): Auftraege statt Ausgangspuffer
        const sim::ShipDef* sd = static_cast<usize>(d.production.ship) < defs.ships().size() ? &defs.ships()[static_cast<usize>(d.production.ship)] : nullptr;
        add(out, Tone::Normal, fmt("Baut: %s aus %s in %.0f s", sd ? sd->name.c_str() : "?", inputsText(defs, d).c_str(), static_cast<f64>(d.production.cycleTicks) * sim::kTickSeconds));
        add(out, b.residents > 0 ? Tone::Ok : Tone::Warn, fmt("Aufträge: %u  (Status: %s)", b.residents, sim::workStatusName(b.status)));
        const f32 goal = static_cast<f32>(d.production.cycleTicks) * static_cast<f32>(sim::kProgressScale);
        add(out, Tone::Normal, "Stapellauf", goal > 0 ? std::clamp(static_cast<f32>(b.progress) / goal, 0.f, 1.f) : 0.f);
        for (usize k = 0; k < d.production.inputs.size() && k < sim::kMaxInputs; ++k)
            add(out, b.inStock[k] >= d.production.inputs[k].second ? Tone::Normal : Tone::Warn, fmt("Eingang: %d/%d %s", b.inStock[k], d.production.inputs[k].second, defs.goodName(d.production.inputs[k].first)));
        if (sd) add(out, Tone::Dim, fmt("%d Gold je Auftrag · Material holen die Werft-Karren", sd->costMoney));
    } else if (d.production.active()) {
        add(out, Tone::Normal, productionText(defs, d));
        add(out, b.status == sim::WorkStatus::Working ? Tone::Ok : Tone::Warn, fmt("Status: %s", sim::workStatusName(b.status)));
        if (d.resource.active()) {
            // Beansprucht, nicht bloss vorhanden: der Arbeitsradius ist unteilbar, aeltere Betriebe derselben Art
            // haben ihren Teil schon weg. Sonst stuende hier "Effizienz 25 % (30/12 Tiles)".
            const i32 mine = sim::claimedResourceTiles(snap.world, bd, handle);
            const i32 all = sim::countResourceTiles(snap.world, bd, b.origin, fp, d.resource, b.owner);
            std::string line = fmt("Effizienz: %u %%  (%d/%d Tiles im Radius %d)", b.efficiency, mine, d.resource.tiles, d.resource.radius);
            if (all > mine) line += fmt(" · %d an ältere Betriebe", all - mine);
            add(out, b.efficiency >= 100 ? Tone::Normal : Tone::Warn, line);
        }
        const f32 goal = static_cast<f32>(d.production.cycleTicks) * static_cast<f32>(sim::kProgressScale);
        add(out, Tone::Normal, "Fortschritt", goal > 0 ? std::clamp(static_cast<f32>(b.progress) / goal, 0.f, 1.f) : 0.f);
        add(out, Tone::Normal, fmt("Puffer: %d/%d %s%s", b.outStock, d.buffer, defs.goodName(d.production.outputGood), b.outReserved > 0 ? "  (Karren unterwegs)" : ""));
        for (usize k = 0; k < d.production.inputs.size() && k < sim::kMaxInputs; ++k)
            add(out, b.inStock[k] > 0 ? Tone::Normal : Tone::Warn, fmt("Eingang: %d/%d %s", b.inStock[k], d.inputBuffer, defs.goodName(d.production.inputs[k].first)));
        if (!d.hub) add(out, Tone::Dim, "braucht Straße zu Kontor/Markthaus");
    }
    const sim::PopulationDef& pop = defs.population();
    if (d.residence && pop.active() && b.tier < pop.tiers.size()) {
        const sim::PopulationDef::Tier& t = pop.tiers[b.tier];
        add(out, Tone::Normal, fmt("Stufe: %s  (%u/%d Einwohner)  Steuer %u %%", t.name.c_str(), b.residents, t.maxResidents, snap.world.taxRateOf(b.island, b.owner, b.tier)));
        add(out, b.status == sim::WorkStatus::Working ? Tone::Ok : Tone::Warn, fmt("Status: %s", sim::workStatusName(b.status)));
        for (usize k = 0; k < t.needs.size() && k < sim::kMaxInputs; ++k) {
            std::string names;
            for (const i32 g : t.needs[k].goods) {
                if (!names.empty()) names += "/";
                names += defs.goodName(g);
            }
            const bool met = sim::needMet(b, k);
            add(out, met ? Tone::Ok : Tone::Warn, fmt("%s %s: Vorrat %d/%d%s", met ? "✓" : "!", names.c_str(), b.inStock[k], pop.houseBuffer, t.needs[k].forAdvance ? "  (für Aufstieg)" : ""));
        }
        if (b.tier + 1u < pop.tiers.size())
            add(out, Tone::Normal, fmt("Aufstieg zu %s", pop.tiers[b.tier + 1].name.c_str()),
                std::clamp(static_cast<f32>(b.advance) / static_cast<f32>(std::max(1, pop.advanceTicks)), 0.f, 1.f));
        if (b.unmet > 0) add(out, Tone::Warn, fmt("Grundbedarf fehlt seit %u Ticks (Abstieg bei %d)", b.unmet, pop.declineTicks));
        add(out, Tone::Dim, "Einwohner holen beim Kontor/Markthaus im Radius ab");
    }
    const char* who = d.residence ? "Einwohner" : "Karren";
    int total = 0, busy = 0;
    for (const sim::Cart& c : snap.world.carts)
        if (c.home == handle) { ++total; if (c.state != sim::CartState::Idle) ++busy; }
    if (total > 0) {
        add(out, Tone::Normal, fmt("%s: %d (%d unterwegs)", who, total, busy));
        int shown = 0;
        for (const sim::Cart& c : snap.world.carts) {
            if (c.home != handle) continue;
            if (++shown > 6) { add(out, Tone::Dim, "  …"); break; }
            const sim::Building* src = snap.world.building(c.source);
            const char* srcName = src && src->def < bd.size() ? bd[src->def].name.c_str() : "?";
            switch (c.state) {
            case sim::CartState::Idle: add(out, Tone::Dim, "  frei"); break;
            case sim::CartState::ToSource: add(out, Tone::Dim, fmt("  unterwegs zu %s (holt %s)", srcName, c.good >= 0 ? defs.goodName(c.good) : "?")); break;
            case sim::CartState::ToHome:
                add(out, Tone::Dim, c.amount > 0 ? fmt("  bringt %d %s", c.amount, defs.goodName(c.good)) : std::string("  kehrt leer zurück"));
                break;
            }
        }
    }
    return out;
}

InfoLines buildingDatasheetLines(const data::Defs& defs, u16 def) {
    InfoLines out;
    const auto& b = defs.buildings();
    if (def >= b.size()) return out;
    const sim::BuildingDef& d = b[def];
    add(out, Tone::Title, d.name);
    add(out, Tone::Dim, fmt("%d×%d Tiles", d.footprint.x, d.footprint.y));
    std::string cost = fmt("Kosten: %d Gold", d.cost.money);
    for (const sim::GoodAmount& m : d.cost.materials) cost += fmt(", %d %s", m.second, defs.goodName(m.first));
    add(out, Tone::Normal, cost);
    if (d.upkeepH > 0) add(out, Tone::Normal, fmt("Unterhalt: %.1f Gold / min", static_cast<f64>(d.upkeepH) / 100.0));
    if (d.residence && !defs.population().tiers.empty())
        add(out, Tone::Dim, fmt("Wohnhaus: %s, bis %d Einwohner", defs.population().tiers[0].name.c_str(), defs.population().tiers[0].maxResidents));
    if (d.production.active()) add(out, Tone::Normal, productionText(defs, d));
    if (d.hub) add(out, Tone::Dim, fmt("Hub: Bauradius %d, Lager +%d, %d Karren%s", d.radius, d.storage, d.carts, d.kontor ? "" : " – braucht Straße zum Kontor"));
    if (!d.upgrades.empty()) add(out, Tone::Dim, fmt("Ausbaubar bis %s", d.upgrades.back().name.c_str()));
    if (d.production.active()) add(out, Tone::Dim, fmt("Puffer %d, wird von Karren abgeholt", d.buffer));
    if (d.carts > 0) add(out, Tone::Dim, fmt("Karren: %d (Kapazität %d)%s", d.carts, d.cartCapacity, d.production.processor() ? " – holt Inputs beim Produzenten" : ""));
    if (d.resource.active()) {
        std::string what;
        if (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) what = "Wald-Tiles";
        else if (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Mountain)) what = "Berg-Tiles";
        else if (d.resource.terrainMask) what = "Wasser-Tiles";
        for (const u16 fd : d.resource.buildingDefs) {
            if (!what.empty()) what += "/";
            if (fd < b.size()) what += b[fd].name;
        }
        add(out, Tone::Dim, fmt("Effizienz: %d %s im Radius %d = 100 %%", d.resource.tiles, what.c_str(), d.resource.radius));
    }
    if (d.field && d.fieldFor >= 0 && static_cast<usize>(d.fieldFor) < b.size())
        add(out, Tone::Dim, fmt("nur im Radius: %s (Ziehen = mehrere Tiles)", b[static_cast<usize>(d.fieldFor)].name.c_str()));
    if (d.road) add(out, Tone::Dim, "Ziehen = L-Linie");
    if (d.coast) add(out, Tone::Dim, "braucht Küste");
    if (d.fertilityGood >= 0) add(out, Tone::Dim, fmt("braucht Fruchtbarkeit: %s", defs.goodName(d.fertilityGood)));
    if (d.production.active() && !d.hub) add(out, Tone::Dim, "braucht Straße zu Kontor/Markthaus");
    return out;
}

InfoLines shipInfoLines(const data::Defs& defs, const sim::Snapshot& snap, u16 ship) {
    InfoLines out;
    if (ship == 0 || ship > snap.world.ships.size()) return out;
    const sim::Ship& s = snap.world.ships[ship - 1];
    const sim::ShipDef* d = s.def < defs.ships().size() ? &defs.ships()[s.def] : nullptr;
    add(out, Tone::Title, fmt("%s (Schiff %u)", d ? d->name.c_str() : "?", ship));
    if (s.owner != snap.viewPlayer) add(out, Tone::Warn, "Gehört " + ownerText(defs, snap.world, s.owner)); // M20: fremde Schiffe
    const IVec2 t = sim::posTile(s.pos);
    add(out, Tone::Normal, fmt("Zustand: %s", sim::shipStateName(s.state)));
    add(out, Tone::Dim, fmt("Position %d/%d, Heading %u", t.x, t.y, s.heading));
    if (s.state == sim::ShipState::Moving) add(out, Tone::Normal, fmt("Ziel %d/%d  (%zu Wegpunkte offen)", s.target.x, s.target.y, s.path.size() - s.pathIdx));
    else if (s.noPath) add(out, Tone::Warn, "Kein Weg zum letzten Ziel");
    if (d) add(out, Tone::Dim, fmt("Tempo %.1f Tiles/s", static_cast<f64>(d->speedQ) / sim::kPosScale / sim::kTickSeconds));
    if (s.route.active) {
        auto name = [&](u8 isl) { return isl >= 1 && isl <= snap.world.islands.size() ? snap.world.islands[isl - 1].name : std::string("?"); };
        std::string chain; // M21: 2..8 Stops
        for (const sim::RouteStop& st : s.route.stops) chain += (chain.empty() ? "" : " → ") + name(st.island);
        const usize n = std::max<usize>(1, s.route.stops.size());
        const sim::RouteStop& nextStop = s.route.stops[s.route.next % n];
        add(out, Tone::Ok, fmt("Route: %s · nächster Stop %s", chain.c_str(), name(nextStop.island).c_str()));
        if (nextStop.waitGood >= 0 && s.state == sim::ShipState::Docked && sim::dockedIsland(snap.world, defs.buildingDefs(), s) == nextStop.island)
            add(out, Tone::Dim, fmt("wartet auf %s (%d/%d an Bord)", defs.goodName(nextStop.waitGood), sim::holdTotal(s, nextStop.waitGood), nextStop.waitAmount));
        if (s.route.timer > 0 && s.noPath) add(out, Tone::Warn, fmt("wartet (kein Weg), neuer Versuch in %u Ticks", s.route.timer));
        else if (s.route.timer > 0) add(out, Tone::Dim, fmt("Liegezeit %u Ticks", s.route.timer));
    }
    if (s.owner == snap.viewPlayer) add(out, Tone::Dim, "Rechtsklick: fahren · auf Kontor/Anleger: anlegen");
    else add(out, Tone::Dim, "Fremdes Schiff: keine Befehle");
    return out;
}

InfoLines islandInfoLines(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player) {
    InfoLines out;
    if (!snap.world.inBounds(tile.x, tile.y)) return out;
    const sim::Tile& t = snap.world.at(tile.x, tile.y);
    const sim::BuildingDefs bd = defs.buildingDefs();
    if (const sim::Island* isl = snap.world.islandAt(tile.x, tile.y)) {
        add(out, Tone::Title, isl->name);
        add(out, Tone::Dim, fmt("Tile %d/%d: %s · Insel %u", tile.x, tile.y, kTerrainDisplay[static_cast<usize>(t.terrain)], isl->id));
        if (t.roadOwner != 0) // Strasse ist ein Tile-Byte (M19); auf Fluss eine Bruecke (Devlog 029)
            add(out, Tone::Normal, fmt("%s von %s", sim::isRiver(t.terrain) ? "Brücke" : "Straße", ownerText(defs, snap.world, t.roadOwner).c_str()));
        add(out, Tone::Normal, fmt("Land: %u Tiles", isl->landTiles));
        add(out, Tone::Normal, fmt("Fruchtbarkeit: %s", defs.fertilityNames(isl->fertilityMask).c_str()));
        const i32 cap = sim::islandCapacity(snap.world, bd, isl->id, player, snap.hubActive);
        const sim::IslandCity& city = isl->city(player);
        if (city.kontor) add(out, Tone::Ok, fmt("eigenes Kontor · Kapazität %d je Ware", cap));
        else if (isl->settled()) add(out, Tone::Warn, "fremd besiedelt – eigenes Kontor per Schiff gründen");
        else add(out, Tone::Warn, "unbesiedelt – Kontor per Schiff gründen");
        std::string stock;
        for (usize g = 0; g < defs.goods().size(); ++g)
            if (city.stock[g] != 0) stock += fmt("%s%s %d", stock.empty() ? "" : ", ", defs.goods()[g].name.c_str(), city.stock[g]);
        if (!stock.empty()) add(out, Tone::Dim, "Lager: " + stock);
    } else {
        add(out, Tone::Title, "Offenes Meer");
        add(out, Tone::Dim, fmt("Tile %d/%d: %s", tile.x, tile.y, kTerrainDisplay[static_cast<usize>(t.terrain)]));
    }
    return out;
}

InfoLine placeLine(const data::Defs& defs, const sim::Snapshot& snap, u16 def, IVec2 tile, u8 player, u8 rot) {
    if (def >= defs.buildings().size()) return {"", Tone::Dim};
    if (!snap.world.inBounds(tile.x, tile.y)) return {"Bauplatz: ausserhalb", Tone::Dim};
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::PlaceError err = sim::canPlace(snap.world, bd, def, tile, player, snap.hubActive, false, nullptr, rot);
    const sim::BuildingDef& d = defs.buildings()[def];
    if (err != sim::PlaceError::None) return {fmt("Bauplatz: %s", sim::placeErrorName(err)), Tone::Warn};
    int forest = 0; // Rodung: Wald unter dem Footprint wird beim Setzen Gras
    const IVec2 gfp = sim::rotFootprint(d.footprint, rot);
    for (i32 dy = 0; dy < gfp.y; ++dy)
        for (i32 dx = 0; dx < gfp.x; ++dx)
            if (snap.world.inBounds(tile.x + dx, tile.y + dy) && snap.world.at(tile.x + dx, tile.y + dy).terrain == sim::Terrain::Forest) ++forest;
    if (d.road && sim::isRiver(snap.world.at(tile.x, tile.y).terrain)) { // Bruecke (Devlog 029): eigener Preis
        const sim::BuildingDef::Cost& c = sim::costAt(snap.world, d, tile);
        std::string cost = fmt("%d Gold", c.money);
        for (const sim::GoodAmount& m : c.materials)
            if (m.first >= 0 && static_cast<usize>(m.first) < defs.goods().size()) cost += fmt(", %d %s", m.second, defs.goods()[static_cast<usize>(m.first)].name.c_str());
        return {fmt("Brücke möglich · %s", cost.c_str()), Tone::Ok};
    }
    std::string text = d.resource.active() ? fmt("Bauplatz frei · Effizienz %u %%", sim::resourceEfficiency(snap.world, bd, def, tile, player, rot)) : std::string("Bauplatz frei");
    if (forest > 0) text += fmt(" · rodet %d Wald-Tile%s", forest, forest == 1 ? "" : "s");
    return {text, Tone::Ok};
}

GhostEfficiency ghostEfficiency(const data::Defs& defs, const sim::Snapshot& snap, u16 def, IVec2 origin, u8 player, u8 rot) {
    GhostEfficiency g;
    if (def >= defs.buildings().size() || !snap.world.inBounds(origin.x, origin.y)) return g;
    const sim::BuildingDef& d = defs.buildings()[def];
    if (!d.resource.active() || d.resource.terrainMask == 0) return g;
    const sim::BuildingDefs bd = defs.buildingDefs();
    g.show = true;
    g.need = d.resource.tiles;
    g.tiles = std::min(g.need, sim::claimableResourceTiles(snap.world, bd, def, origin, player, 0, rot));
    g.efficiency = sim::resourceEfficiency(snap.world, bd, def, origin, player, rot);
    const char* what = (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) ? "Wald-Tiles"
                       : (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Mountain)) ? "Berg-Tiles"
                                                                                           : "Wasser-Tiles";
    const Tone tone = g.efficiency >= 100 ? Tone::Ok : g.efficiency >= 50 ? Tone::Normal : Tone::Warn;
    g.title = {g.efficiency == 0 ? std::string("Keine Ressourcen") : fmt("Effizienz %u %%", g.efficiency), tone};
    g.detail = {fmt("%d/%d %s im Radius", g.tiles, g.need, what), Tone::Dim};
    return g;
}

InfoLine plantLine(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player) {
    if (!snap.world.inBounds(tile.x, tile.y)) return {"Wald pflanzen: ausserhalb", Tone::Dim};
    const sim::PlaceError err = sim::canPlantForest(snap.world, defs.buildingDefs(), tile, player);
    return err == sim::PlaceError::None ? InfoLine{"Wald pflanzen: möglich", Tone::Ok} : InfoLine{fmt("Wald pflanzen: %s", sim::placeErrorName(err)), Tone::Warn};
}

InfoLine clearLine(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player) {
    if (!snap.world.inBounds(tile.x, tile.y)) return {"Roden: ausserhalb", Tone::Dim};
    const sim::PlaceError err = sim::canClearForest(snap.world, defs.buildingDefs(), tile, player, snap.hubActive);
    return err == sim::PlaceError::None ? InfoLine{"Roden: möglich", Tone::Ok} : InfoLine{fmt("Roden: %s", sim::placeErrorName(err)), Tone::Warn};
}

InfoLine foundLine(const data::Defs& defs, const sim::Snapshot& snap, u16 ship, IVec2 tile) {
    if (!snap.world.inBounds(tile.x, tile.y)) return {"Kontor gründen: ausserhalb", Tone::Dim};
    const sim::PlaceError err = sim::canFoundKontor(snap.world, defs.buildingDefs(), defs.shipDefs(), defs.nav(), ship, tile);
    return err == sim::PlaceError::None ? InfoLine{"Kontor gründen: möglich", Tone::Ok} : InfoLine{fmt("Kontor gründen: %s", sim::placeErrorName(err)), Tone::Warn};
}

u8 unsettledIslandNear(const sim::Snapshot& snap, IVec2 tile, i32 radius, u8 player) {
    for (i32 dy = -radius; dy <= radius; ++dy)
        for (i32 dx = -radius; dx <= radius; ++dx) {
            const sim::Island* isl = snap.world.islandAt(tile.x + dx, tile.y + dy);
            if (isl && sim::validPlayer(player) && isl->city(player).kontor == 0) return isl->id;
        }
    return 0;
}

StockSummary stockSummary(const data::Defs& defs, const sim::Snapshot& snap, u8 island, u8 player) {
    StockSummary s;
    if (island == 0 || island > snap.world.islands.size() || !sim::validPlayer(player)) return s;
    const sim::IslandCity& city = snap.world.city(island, player);
    const sim::BuildingDefs bd = defs.buildingDefs();
    s.capacity = sim::islandCapacity(snap.world, bd, island, player, snap.hubActive);
    for (usize g = 0; g < sim::kMaxGoods; ++g) s.relevant[g] = city.stock[g] != 0;
    for (usize i = 1; i < snap.world.buildings.size(); ++i) {
        const sim::Building& b = snap.world.buildings[i];
        if (!b.alive || b.island != island || b.owner != player || b.def >= bd.size()) continue;
        const sim::BuildingDef::Production& p = bd[b.def].production;
        if (!p.active()) continue;
        if (p.outputGood >= 0 && static_cast<usize>(p.outputGood) < sim::kMaxGoods) s.relevant[static_cast<usize>(p.outputGood)] = true;
        for (const sim::GoodAmount& in : p.inputs)
            if (in.first >= 0 && static_cast<usize>(in.first) < sim::kMaxGoods) s.relevant[static_cast<usize>(in.first)] = true;
        if (b.status == sim::WorkStatus::Working) ++s.working;
        else ++s.idle;
    }
    return s;
}

u8 settledIslandOr(const sim::Snapshot& snap, u8 island, u8 player) {
    if (!sim::validPlayer(player)) return 0;
    if (island != 0 && island <= snap.world.islands.size() && snap.world.city(island, player).kontor) return island;
    for (const sim::Island& i : snap.world.islands)
        if (i.city(player).kontor) return i.id;
    return 0;
}

std::string clockText(u64 tick) {
    const u64 seconds = tick / 10;
    return fmt("%02llu:%02llu", static_cast<unsigned long long>(seconds / 60), static_cast<unsigned long long>(seconds % 60));
}

} // namespace neuland::ui
