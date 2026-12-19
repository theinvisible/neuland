#include "ui/info_model.h"

#include "core/i18n.h"
#include "core/text_format.h"
#include "data/defs.h"
#include "sim/deposits.h"
#include "sim/roads.h"
#include "sim/logistics.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/ship.h"
#include "sim/trade.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace neuland::ui {

namespace {

void add(InfoLines& out, Tone tone, std::string text, f32 progress = -1.f) { out.push_back({std::move(text), tone, progress}); }

std::string inputsText(const data::Defs& defs, const sim::BuildingDef& d) {
    std::string in;
    for (const sim::GoodAmount& g : d.production.inputs) {
        if (!in.empty()) in += " + ";
        in += std::to_string(g.second) + " " + trName(defs.goodName(g.first));
    }
    return in.empty() ? "-" : in;
}

std::string productionText(const data::Defs& defs, const sim::BuildingDef& d) {
    return fmt(tr("Production: %s → %d %s / %.1f s"), inputsText(defs, d).c_str(), d.production.outputAmount, trName(defs.goodName(d.production.outputGood)),
               static_cast<f64>(d.production.cycleTicks) * sim::kTickSeconds);
}

constexpr TextKey kTerrainDisplay[] = {TextKey("Deep water"), TextKey("Water"), TextKey("Beach"), TextKey("Grass"), TextKey("Forest"), TextKey("Mountain"), TextKey("River")};
static_assert(std::size(kTerrainDisplay) == sim::kTerrainCount);

std::string fertilityText(const data::Defs& defs, u32 mask) {
    std::string out;
    for (usize g = 0; g < defs.goods().size() && g < 32; ++g)
        if (mask & (1u << g)) out += (out.empty() ? "" : ", ") + std::string(trName(defs.goods()[g].name));
    return out.empty() ? "-" : out;
}

// Wem gehoert das? Erst mit Gegnern (M14) ueberhaupt eine Frage — ohne die Zeile ist im Spiel nicht zu
// erkennen, wessen Stadt man gerade ansieht. Seit M20 mit dem Profil der KI: Voreinstellung ("Schwer") oder,
// wenn die Achsen frei stehen, "W3/E1/K2".
std::string ownerText(const data::Defs& defs, const sim::World& w, u8 owner) {
    if (!sim::validPlayer(owner)) return tr("nobody");
    switch (w.player(owner).kind) {
    case sim::PlayerKind::Ai: {
        const sim::AiProfile p = w.aiState(owner).profile;
        const sim::AiDef::Preset* pr = defs.hasAi() ? defs.ai().presetFor(p) : nullptr;
        if (pr) return fmt(tr("opponent (party %u, %s)"), owner, trName(pr->name));
        return fmt(tr("opponent (party %u, E%u/X%u/C%u)"), owner, p.economy, p.expansion, p.combat);
    }
    case sim::PlayerKind::Neutral: return fmt(tr("natives (party %u)"), owner);
    default: return fmt(tr("party %u"), owner);
    }
}

// "Fish", or "Alcohol/Tobacco" for a need with alternatives
// What a workshop with a terrain resource counts in its radius, for the datasheet and the ghost. Empty without terrain.
const char* resourceWhat(const sim::BuildingDef& d) {
    const u32 m = d.resource.terrainMask;
    if (m & sim::terrainBit(sim::Terrain::Forest)) return tr("forest tiles");
    if (m & sim::terrainBit(sim::Terrain::Mountain)) return tr("mountain tiles");
    if (m & sim::terrainBit(sim::Terrain::River)) return tr("river tiles");
    return m ? tr("water tiles") : "";
}

std::string needName(const data::Defs& defs, const sim::PopulationDef::Need& n) {
    std::string names;
    for (const i32 g : n.goods) names += (names.empty() ? "" : "/") + std::string(trName(defs.goodName(g)));
    return names.empty() ? "?" : names;
}

// The basic goods of the tier of the house that are not in stock, by name ("Bread, Felt hats"); empty if none is missing
std::string missingNames(const data::Defs& defs, const sim::PopulationDef& pop, const sim::Building& b) {
    std::string out;
    for (usize k = 0; k < pop.slots(); ++k)
        if (pop.role(k, b.tier) == sim::NeedRole::Basic && b.needStock[k] == 0) out += (out.empty() ? "" : ", ") + needName(defs, pop.needs[k]);
    return out;
}

// The goods of one role on one tier, with what they add: "Fish +5, Cloth +3"; `onlyNew` leaves out what the tier before wanted
// with the same role already
std::string tierGoodsText(const data::Defs& defs, const sim::PopulationDef& pop, usize tier, sim::NeedRole role, bool withResidents, bool onlyNew) {
    std::string out;
    for (usize k = 0; k < pop.slots(); ++k) {
        if (pop.role(k, tier) != role) continue;
        if (onlyNew && tier > 0 && pop.role(k, tier - 1) == role) continue;
        out += (out.empty() ? "" : ", ") + needName(defs, pop.needs[k]);
        if (withResidents) out += fmt(" +%d", pop.needs[k].residents);
    }
    return out;
}

// The house part of the building info (Devlog 090): who lives there and why, one line per good with what it adds, advance and
// decline with their reasons
void houseLines(InfoLines& out, const data::Defs& defs, const sim::Snapshot& snap, const sim::Building& b) {
    const sim::PopulationDef& pop = defs.population();
    const sim::PopulationDef::Tier& t = pop.tiers[b.tier];
    const i32 tax = snap.world.taxRateOf(b.island, b.owner, b.tier);
    add(out, Tone::Normal, fmt(tr("Tier: %s · tax %u %%"), trName(t.name), static_cast<unsigned>(tax)));
    const bool road = b.status != sim::WorkStatus::NotConnected && b.status != sim::WorkStatus::NoRoad;
    const i32 cap = road ? sim::residentCap(pop, b, true) : 0;
    const i32 most = std::max(t.maxResidents, cap);
    const std::string missing = missingNames(defs, pop, b);
    const int residents = static_cast<int>(b.residents);
    if (!missing.empty()) add(out, Tone::Warn, fmt(tr("%d of %d residents · missing: %s"), residents, most, missing.c_str()));
    else if (residents < cap) add(out, Tone::Normal, fmt(tr("%d of %d residents · more are moving in"), residents, most));
    else add(out, road ? Tone::Ok : Tone::Warn, fmt(tr("%d of %d residents"), residents, most));
    if (tax > pop.stayMaxTax) add(out, Tone::Warn, fmt(tr("Tax above %d %%: everybody moves out"), pop.stayMaxTax));
    else if (tax > pop.growthMaxTax) add(out, Tone::Warn, fmt(tr("Tax above %d %%: nobody moves in"), pop.growthMaxTax));
    if (!road) add(out, Tone::Warn, fmt(tr("Status: %s"), trName(sim::workStatusName(b.status))));

    const bool top = b.tier + 1u >= pop.tiers.size();
    for (usize k = 0; k < pop.slots(); ++k) {
        const sim::NeedRole role = pop.role(k, b.tier);
        if (role == sim::NeedRole::None) continue;
        const sim::PopulationDef::Need& n = pop.needs[k];
        const std::string name = needName(defs, n);
        const int stock = static_cast<int>(b.needStock[k]);
        std::string text;
        switch (role) {
        case sim::NeedRole::Basic: text = fmt(tr("%s %d/%d · +%d residents"), name.c_str(), stock, pop.houseBuffer, n.residents); break;
        case sim::NeedRole::Extra: text = fmt(tr("%s %d/%d · +%d residents (optional)"), name.c_str(), stock, pop.houseBuffer, n.residents); break;
        default: text = fmt(tr("%s %d/%d · to advance to %s"), name.c_str(), stock, pop.houseBuffer, top ? "?" : trName(pop.tiers[b.tier + 1].name)); break;
        }
        // a missing advance good or extra is a chance, not a lack: grey, not yellow
        InfoLine l{std::move(text), stock > 0 ? Tone::Ok : (role == sim::NeedRole::Basic ? Tone::Warn : Tone::Dim)};
        l.good = n.goods.empty() ? -1 : n.goods.front();
        out.push_back(std::move(l));
    }
    if (!top) {
        const char* next = trName(pop.tiers[b.tier + 1].name);
        if (b.advance > 0)
            add(out, Tone::Normal, fmt(tr("Advancing to %s"), next), std::clamp(static_cast<f32>(b.advance) / static_cast<f32>(std::max(1, pop.advanceTicks)), 0.f, 1.f));
        else if (const std::string with = tierGoodsText(defs, pop, b.tier, sim::NeedRole::Advance, false, false); !with.empty())
            add(out, Tone::Dim, fmt(tr("Advances to %s when full and with %s"), next, with.c_str()));
    }
    if (b.unmet > 0 && b.tier > 0) { // decline (E1): the limit without extras stays below what the tier before holds
        const sim::PopulationDef::Tier& below = pop.tiers[b.tier - 1u];
        const i32 left = std::max(0, pop.declineTicks - static_cast<i32>(b.unmet));
        const int secs = static_cast<int>(std::ceil(static_cast<f64>(left) * sim::kTickSeconds));
        add(out, Tone::Warn, fmt(tr("Declines to %s in %d s: the goods make room for only %d, it needs %d"), trName(below.name), secs, road ? sim::residentCap(pop, b, false) : 0, below.maxResidents),
            std::clamp(static_cast<f32>(b.unmet) / static_cast<f32>(std::max(1, pop.declineTicks)), 0.f, 1.f));
    }
    add(out, Tone::Dim, tr("Residents collect from a trading post or market house in range"));
}

} // namespace

InfoLines buildingInfoLines(const data::Defs& defs, const sim::Snapshot& snap, const sim::Building& b, sim::BuildingHandle handle) {
    InfoLines out;
    const sim::BuildingDefs bd = defs.buildingDefs();
    if (b.def >= bd.size()) return out;
    const sim::BuildingDef& d = bd[b.def];
    add(out, Tone::Title, trName(sim::levelName(d, b.level))); // Ausbaustufe (Devlog 065): "Kontor II"
    const IVec2 fp = sim::footprintOf(bd, b); // gedrehtes Gebaeude (M23.5): 3x2 wird 2x3
    add(out, Tone::Dim, fmt(tr("%d×%d tiles, island %u%s"), fp.x, fp.y, b.island, d.indestructible ? tr("  [indestructible]") : ""));
    if (b.owner != snap.viewPlayer) add(out, Tone::Warn, fmt(tr("Belongs to %s"), ownerText(defs, snap.world, b.owner)));
    if (d.village.active) { // Eingeborenendorf (M21): Angebot, Nachfrage, Anschluss, eigene Auftraege
        const sim::IslandCity& shop = snap.world.city(b.island, b.owner);
        const sim::TradeDef& trade = defs.trade();
        add(out, Tone::Normal, fmt(tr("Native village · village area radius %d"), d.radius));
        add(out, Tone::Normal, tr("Sells:"));
        for (const sim::BuildingDef::Village::Good& g : d.village.goods)
            if (g.sell && g.good >= 0 && static_cast<usize>(g.good) < sim::kMaxGoods)
                add(out, Tone::Normal, fmt(tr("  %s  %d gold · in stock %d/%d"), trName(defs.goodName(g.good)), trade.price[static_cast<usize>(g.good)], shop.stock[static_cast<usize>(g.good)], g.limit));
        add(out, Tone::Normal, tr("Buys:"));
        for (const sim::BuildingDef::Village::Good& g : d.village.goods)
            if (!g.sell && g.good >= 0 && static_cast<usize>(g.good) < sim::kMaxGoods)
                add(out, Tone::Normal, fmt(tr("  %s  %d gold · room for %d/%d"), trName(defs.goodName(g.good)), trade.price[static_cast<usize>(g.good)] * trade.sellPercent / 100,
                                           g.limit - shop.stock[static_cast<usize>(g.good)], g.limit));
        const sim::IslandCity& mine = snap.world.city(b.island, snap.viewPlayer);
        if (!snap.world.building(mine.kontor)) add(out, Tone::Warn, tr("You have no trading post on this island — no trade"));
        else if (sim::villageLinked(snap.world, bd, b, snap.viewPlayer)) add(out, Tone::Ok, tr("Road connected — carts are trading"));
        else add(out, Tone::Warn, fmt(tr("No road to the village road (the village arms reach %d tiles)"), d.village.roads));
        for (usize g = 0; g < sim::kMaxGoods && g < defs.goods().size(); ++g) {
            if (mine.trade[g] > 0) add(out, Tone::Ok, fmt(tr("Order: buy %s up to a stock of %d"), trName(defs.goodName(static_cast<i32>(g))), mine.trade[g]));
            else if (mine.trade[g] < 0) add(out, Tone::Ok, fmt(tr("Order: sell %s, keep %d"), trName(defs.goodName(static_cast<i32>(g))), sim::sellKeepOf(mine.trade[g])));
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
            add(out, Tone::Warn, tr("Road to the trading post: no → inactive"));
            add(out, Tone::Dim, tr("(no build radius, no connection, no storage)"));
            add(out, Tone::Dim, fmt(tr("Build radius %d  (buildings in range: %d)"), d.radius, inReach));
        } else {
            if (!d.kontor) add(out, Tone::Ok, tr("Road to the trading post: yes"));
            add(out, Tone::Normal, fmt(tr("Build radius %d  (buildings in range: %d)"), d.radius, inReach));
        }
        add(out, Tone::Normal, fmt(tr("Storage +%d per good  (island total %d)"), sim::storageAt(d, b.level), sim::islandCapacity(snap.world, bd, b.island, b.owner, snap.hubActive)));
        // Naechste Ausbaustufe (Devlog 065): was sie bringt und was sie verlangt. Ob es reicht, sagt der Knopf darunter.
        if (const sim::BuildingDef::Upgrade* next = sim::nextUpgrade(d, b.level)) {
            std::string gain;
            if (next->storage != sim::storageAt(d, b.level)) gain += fmt(tr("storage %d"), next->storage);
            if (next->carts != sim::cartsAt(d, b.level)) gain += (gain.empty() ? "" : ", ") + fmt(trn(next->carts, "%d cart", "%d carts"), next->carts);
            add(out, Tone::Dim, fmt(tr("Next level: %s"), trName(next->name)) + (gain.empty() ? "" : " – ") + gain);
            if (next->reqTier >= 0 && next->reqResidents > 0 && static_cast<usize>(next->reqTier) < defs.population().tiers.size())
                add(out, Tone::Dim, fmt(tr("  requires %d %s (you have %d)"), next->reqResidents, trName(defs.population().tiers[static_cast<usize>(next->reqTier)].name),
                                        sim::residentsAtLeast(snap.world, bd, b.owner, next->reqTier)));
        } else if (!d.upgrades.empty()) {
            add(out, Tone::Dim, tr("Highest level"));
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
            add(out, over ? Tone::Warn : Tone::Normal, fmt(tr("Cart load: %d %%"), pct), std::clamp(static_cast<f32>(pct) / 100.f, 0.f, 1.f));
            if (waiting > 0)
                add(out, Tone::Warn, fmt(trn(waiting, "%d of %d workshops is waiting with a full buffer", "%d of %d workshops are waiting with a full buffer"), waiting, served));
            else
                add(out, Tone::Dim, fmt(trn(served, "collects from %d workshop — none is waiting", "collects from %d workshops — none is waiting"), served));
            if (over) add(out, Tone::Warn, tr("Overloaded: a market house nearby shares the work"));
        }
    }
    if (d.production.active() && d.production.ship >= 0) { // Werft (M21): Auftraege statt Ausgangspuffer
        const sim::ShipDef* sd = static_cast<usize>(d.production.ship) < defs.ships().size() ? &defs.ships()[static_cast<usize>(d.production.ship)] : nullptr;
        add(out, Tone::Normal, fmt(tr("Builds: %s from %s in %.0f s"), sd ? trName(sd->name) : "?", inputsText(defs, d).c_str(), static_cast<f64>(d.production.cycleTicks) * sim::kTickSeconds));
        add(out, b.residents > 0 ? Tone::Ok : Tone::Warn, fmt(tr("Orders: %u  (status: %s)"), b.residents, trName(sim::workStatusName(b.status))));
        const f32 goal = static_cast<f32>(d.production.cycleTicks) * static_cast<f32>(sim::kProgressScale);
        add(out, Tone::Normal, tr("Launch"), goal > 0 ? std::clamp(static_cast<f32>(b.progress) / goal, 0.f, 1.f) : 0.f);
        for (usize k = 0; k < d.production.inputs.size() && k < sim::kMaxInputs; ++k)
            add(out, b.inStock[k] >= d.production.inputs[k].second ? Tone::Normal : Tone::Warn, fmt(tr("Input: %d/%d %s"), b.inStock[k], d.production.inputs[k].second, trName(defs.goodName(d.production.inputs[k].first))));
        if (sd) add(out, Tone::Dim, fmt(tr("%d gold per order · the shipyard carts fetch the materials"), sd->costMoney));
    } else if (d.production.active()) {
        add(out, Tone::Normal, productionText(defs, d));
        add(out, b.status == sim::WorkStatus::Working ? Tone::Ok : Tone::Warn, fmt(tr("Status: %s"), trName(sim::workStatusName(b.status))));
        if (d.resource.active()) {
            // Claimed, not merely there: the working radius is indivisible, older workshops of the same kind have
            // taken their share already. Otherwise this would say "Efficiency 25 % (30/12 tiles)".
            const i32 mine = sim::claimedResourceTiles(snap.world, bd, handle);
            const i32 taken = sim::takenResourceTiles(snap.world, bd, handle); // not the surplus it leaves free (Devlog 092)
            std::string line = fmt(tr("Efficiency: %u %%  (%d/%d tiles within radius %d)"), b.efficiency, mine, d.resource.tiles, d.resource.radius);
            if (taken > 0) line += fmt(tr(" · %d taken by older workshops"), taken);
            add(out, b.efficiency >= 100 ? Tone::Normal : Tone::Warn, line);
        }
        if (d.depositGood >= 0)
            if (const i32 k = sim::depositOf(snap.world, bd, handle); k >= 0) { // mine (Devlog 082)
                const sim::Deposit& o = snap.world.deposits[static_cast<usize>(k)];
                if (o.amount > 0) add(out, Tone::Normal, fmt(tr("Deposit: %s %d/%d"), trName(defs.goodName(o.good)), o.amount, o.initial), static_cast<f32>(o.amount) / static_cast<f32>(std::max(1, o.initial)));
                else add(out, Tone::Warn, tr("The deposit is empty for good: demolish the mine to save its upkeep"));
            }
        const f32 goal = static_cast<f32>(d.production.cycleTicks) * static_cast<f32>(sim::kProgressScale);
        add(out, Tone::Normal, tr("Progress"), goal > 0 ? std::clamp(static_cast<f32>(b.progress) / goal, 0.f, 1.f) : 0.f);
        add(out, Tone::Normal, fmt(tr("Buffer: %d/%d %s%s"), b.outStock, d.buffer, trName(defs.goodName(d.production.outputGood)), b.outReserved > 0 ? tr("  (cart on the way)") : ""));
        for (usize k = 0; k < d.production.inputs.size() && k < sim::kMaxInputs; ++k)
            add(out, b.inStock[k] > 0 ? Tone::Normal : Tone::Warn, fmt(tr("Input: %d/%d %s"), b.inStock[k], d.inputBuffer, trName(defs.goodName(d.production.inputs[k].first))));
        if (!d.hub) add(out, Tone::Dim, tr("needs a road to a trading post or market house"));
    }
    if (d.residence && defs.population().active() && b.tier < defs.population().tiers.size()) houseLines(out, defs, snap, b);
    int total = 0, busy = 0;
    for (const sim::Cart& c : snap.world.carts)
        if (c.home == handle) { ++total; if (c.state != sim::CartState::Idle) ++busy; }
    if (total > 0) {
        add(out, Tone::Normal, fmt(d.residence ? tr("Carriers: %d (%d on the way)") : tr("Carts: %d (%d on the way)"), total, busy));
        int shown = 0;
        for (const sim::Cart& c : snap.world.carts) {
            if (c.home != handle) continue;
            if (++shown > 6) { add(out, Tone::Dim, "  …"); break; }
            const sim::Building* src = snap.world.building(c.source);
            const char* srcName = src && src->def < bd.size() ? trName(bd[src->def].name) : "?";
            switch (c.state) {
            case sim::CartState::Idle: add(out, Tone::Dim, tr("  idle")); break;
            case sim::CartState::ToSource: add(out, Tone::Dim, fmt(tr("  on the way to %s (collects %s)"), srcName, c.good >= 0 ? trName(defs.goodName(c.good)) : "?")); break;
            case sim::CartState::ToHome:
                add(out, Tone::Dim, c.amount > 0 ? fmt(tr("  brings %d %s"), c.amount, trName(defs.goodName(c.good))) : std::string(tr("  returns empty")));
                break;
            }
        }
    }
    return out;
}

LockInfo lockInfo(const data::Defs& defs, const sim::Snapshot& snap, u16 def) {
    if (def >= defs.buildings().size()) return {};
    const sim::BuildingDef& d = defs.buildings()[def];
    if (sim::unlocked(snap.world, d, snap.viewPlayer)) return {};
    i32 have = 0;
    for (usize t = static_cast<usize>(d.reqTier); t < sim::kMaxTiers; ++t) have += snap.tiers[t].residents;
    const auto& tiers = defs.population().tiers;
    const char* tier = static_cast<usize>(d.reqTier) < tiers.size() ? trName(tiers[static_cast<usize>(d.reqTier)].name) : "?";
    return {have, d.reqResidents, fmt(tr("Requires %d %s (you have %d)"), d.reqResidents, tier, have)};
}

std::vector<u16> newlyUnlocked(const data::Defs& defs, const sim::Snapshot& snap, std::vector<u8>& seen) {
    std::vector<u16> out;
    const auto& b = defs.buildings();
    const bool first = seen.size() != b.size();
    if (first) seen.assign(b.size(), 0);
    for (usize i = 0; i < b.size(); ++i) {
        if (seen[i] || !sim::unlocked(snap.world, b[i], snap.viewPlayer)) continue;
        seen[i] = 1;
        if (!first && b[i].buildable) out.push_back(static_cast<u16>(i));
    }
    return out;
}

std::vector<i32> newlyExhausted(const data::Defs& defs, const sim::Snapshot& snap, std::vector<i32>& seen) {
    std::vector<i32> out;
    const auto& deposits = snap.world.deposits;
    const bool first = seen.size() != deposits.size();
    for (usize i = 0; i < deposits.size() && !first; ++i) {
        if (seen[i] <= 0 || deposits[i].amount > 0) continue;
        for (usize h = 1; h < snap.world.buildings.size(); ++h) {
            const sim::Building& b = snap.world.buildings[h];
            if (b.alive && b.owner == snap.viewPlayer && sim::depositOf(snap.world, defs.buildingDefs(), static_cast<sim::BuildingHandle>(h)) == static_cast<i32>(i)) {
                out.push_back(deposits[i].good);
                break;
            }
        }
    }
    seen.resize(deposits.size());
    for (usize i = 0; i < deposits.size(); ++i) seen[i] = deposits[i].amount;
    return out;
}

std::string oldSaveNote(const data::Defs& defs, const sim::Snapshot& snap, int version) {
    if (version >= 17) return {};
    const sim::PopulationDef& pop = defs.population();
    const int kite = defs.goodIndex("kite"), distillery = defs.buildingIndex("distillery"), tobacco = defs.buildingIndex("farm_tobacco");
    const bool before16 = version < 16; // kites and coal came with 16, cigars with 17 (which no release ever wrote)
    i32 kiteTier = -1; // the tier that needs kites as a basic good
    for (const sim::PopulationDef::Need& n : pop.needs)
        if (n.advanceTier >= 0 && std::find(n.goods.begin(), n.goods.end(), kite) != n.goods.end()) kiteTier = n.advanceTier + 1;
    const sim::BuildingDefs bd = defs.buildingDefs();
    for (usize h = 1; h < snap.world.buildings.size(); ++h) {
        const sim::Building& b = snap.world.buildings[h];
        if (!b.alive || b.owner != snap.viewPlayer || b.def >= bd.size()) continue;
        const bool changed = static_cast<int>(b.def) == tobacco || (before16 && static_cast<int>(b.def) == distillery) ||
                             (before16 && bd[b.def].residence && kiteTier >= 0 && static_cast<i32>(b.tier) >= kiteTier);
        if (changed) return tr("New rules: citizens need kites, distilleries need coal, and tobacco is rolled into cigars with paper");
    }
    return {};
}

DeclineNews newlyDeclining(const data::Defs& defs, const sim::Snapshot& snap, std::vector<u8>& seen) {
    DeclineNews news;
    const auto& bs = snap.world.buildings;
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::PopulationDef& pop = defs.population();
    const bool first = seen.empty();
    seen.resize(bs.size(), 0);
    const u32 half = static_cast<u32>(std::max(1, pop.declineTicks / 2));
    std::array<bool, sim::kMaxNeeds> missing{};
    for (usize h = 1; h < bs.size(); ++h) {
        const sim::Building& b = bs[h];
        const bool house = b.alive && b.owner == snap.viewPlayer && b.def < bd.size() && bd[b.def].residence && b.tier < pop.tiers.size();
        if (!house || b.unmet == 0) {
            seen[h] = 0;
            continue;
        }
        if (seen[h] || b.unmet < half) continue;
        seen[h] = 1;
        if (first) continue;
        if (news.houses++ == 0) news.island = b.island;
        for (usize k = 0; k < pop.slots(); ++k)
            if (pop.role(k, b.tier) == sim::NeedRole::Basic && b.needStock[k] == 0) missing[k] = true;
    }
    for (usize k = 0; k < pop.slots(); ++k)
        if (missing[k]) news.missing += (news.missing.empty() ? "" : ", ") + needName(defs, pop.needs[k]);
    return news;
}

InfoLines buildingDatasheetLines(const data::Defs& defs, u16 def) {
    InfoLines out;
    const auto& b = defs.buildings();
    if (def >= b.size()) return out;
    const sim::BuildingDef& d = b[def];
    add(out, Tone::Title, trName(d.name));
    add(out, Tone::Dim, fmt(tr("%d×%d tiles"), d.footprint.x, d.footprint.y));
    auto withMaterials = [&](std::string text, const sim::BuildingDef::Cost& c) {
        for (const sim::GoodAmount& m : c.materials) text += fmt(", %d %s", m.second, trName(defs.goodName(m.first)));
        return text;
    };
    add(out, Tone::Normal, withMaterials(fmt(tr("Cost: %d gold"), d.cost.money), d.cost));
    if (d.bridge) add(out, Tone::Normal, withMaterials(fmt(tr("Bridge over a river: %d gold"), d.bridgeCost.money), d.bridgeCost));
    if (d.upkeepH > 0) add(out, Tone::Normal, fmt(tr("Upkeep: %.1f gold / min"), static_cast<f64>(d.upkeepH) / 100.0));
    if (d.residence) { // what each tier wants (Devlog 090): only what is new on it, then what it advances with
        const sim::PopulationDef& pop = defs.population();
        for (usize t = 0; t < pop.tiers.size(); ++t) {
            const std::string basic = tierGoodsText(defs, pop, t, sim::NeedRole::Basic, true, true);
            const char* name = trName(pop.tiers[t].name);
            add(out, Tone::Normal, t == 0 ? fmt(tr("%s, up to %d residents: %s"), name, pop.tiers[t].maxResidents, basic.c_str())
                                          : fmt(tr("%s, up to %d residents: also %s"), name, pop.tiers[t].maxResidents, basic.c_str()));
            if (const std::string extra = tierGoodsText(defs, pop, t, sim::NeedRole::Extra, true, true); !extra.empty()) add(out, Tone::Dim, fmt(tr("  optional: %s"), extra.c_str()));
            if (const std::string adv = tierGoodsText(defs, pop, t, sim::NeedRole::Advance, false, false); !adv.empty()) add(out, Tone::Dim, fmt(tr("  advance with %s"), adv.c_str()));
        }
    }
    if (d.production.active()) add(out, Tone::Normal, productionText(defs, d));
    if (d.hub) add(out, Tone::Dim, fmt(tr("Hub: build radius %d, storage +%d, %d carts%s"), d.radius, d.storage, d.carts, d.kontor ? "" : tr(" – needs a road to the trading post")));
    if (!d.upgrades.empty()) add(out, Tone::Dim, fmt(tr("Upgrades up to %s"), trName(d.upgrades.back().name)));
    if (d.production.active()) add(out, Tone::Dim, fmt(tr("Buffer %d, collected by carts"), d.buffer));
    if (d.residence && d.carts > 0 && defs.population().residentsPerWalker > 0)
        add(out, Tone::Dim, fmt(tr("Carriers: 1, one more per %d residents (capacity %d)"), defs.population().residentsPerWalker, d.cartCapacity));
    else if (d.carts > 0) add(out, Tone::Dim, fmt(tr("Carts: %d (capacity %d)%s"), d.carts, d.cartCapacity, d.production.processor() ? tr(" – fetches inputs from the producer") : ""));
    if (d.resource.active()) {
        std::string what = resourceWhat(d);
        for (const u16 fd : d.resource.buildingDefs) {
            if (!what.empty()) what += "/";
            if (fd < b.size()) what += trName(b[fd].name);
        }
        add(out, Tone::Dim, fmt(tr("Efficiency: %d %s within radius %d = 100 %%"), d.resource.tiles, what.c_str(), d.resource.radius));
    }
    if (d.field && d.fieldFor >= 0 && static_cast<usize>(d.fieldFor) < b.size())
        add(out, Tone::Dim, fmt(tr("only in range of: %s (drag = several tiles)"), trName(b[static_cast<usize>(d.fieldFor)].name)));
    if (d.road && d.roadSpeed > 100) add(out, Tone::Ok, fmt(tr("Carts and residents are %d %% faster on it"), d.roadSpeed - 100));
    if (d.road && d.roadLevel > 0) add(out, Tone::Dim, tr("Can be built over your own simpler roads"));
    if (d.road) add(out, Tone::Dim, tr("Drag = L-shaped line"));
    if (d.coast) add(out, Tone::Dim, tr("needs a coast"));
    if (d.river) add(out, Tone::Dim, tr("needs a river"));
    if (d.depositGood >= 0) add(out, Tone::Dim, fmt(tr("needs a deposit at the mountain: %s"), trName(defs.goodName(d.depositGood))));
    if (d.fertilityGood >= 0) add(out, Tone::Dim, fmt(tr("needs fertility: %s"), trName(defs.goodName(d.fertilityGood))));
    if (d.production.active() && !d.hub) add(out, Tone::Dim, tr("needs a road to a trading post or market house"));
    return out;
}

InfoLines shipInfoLines(const data::Defs& defs, const sim::Snapshot& snap, u16 ship) {
    InfoLines out;
    if (ship == 0 || ship > snap.world.ships.size()) return out;
    const sim::Ship& s = snap.world.ships[ship - 1];
    const sim::ShipDef* d = s.def < defs.ships().size() ? &defs.ships()[s.def] : nullptr;
    add(out, Tone::Title, fmt(tr("%s (ship %u)"), d ? trName(d->name) : "?", ship));
    if (s.owner != snap.viewPlayer) add(out, Tone::Warn, fmt(tr("Belongs to %s"), ownerText(defs, snap.world, s.owner))); // M20: fremde Schiffe
    const IVec2 t = sim::posTile(s.pos);
    add(out, Tone::Normal, fmt(tr("State: %s"), trName(sim::shipStateName(s.state))));
    add(out, Tone::Dim, fmt(tr("Position %d/%d, heading %u"), t.x, t.y, s.heading));
    if (s.state == sim::ShipState::Moving) add(out, Tone::Normal, fmt(tr("Destination %d/%d  (%zu waypoints left)"), s.target.x, s.target.y, s.path.size() - s.pathIdx));
    else if (s.noPath) add(out, Tone::Warn, tr("No way to the last destination"));
    if (d) add(out, Tone::Dim, fmt(tr("Speed %.1f tiles/s"), static_cast<f64>(d->speedQ) / sim::kPosScale / sim::kTickSeconds));
    if (s.route.active) {
        auto name = [&](u8 isl) { return isl >= 1 && isl <= snap.world.islands.size() ? snap.world.islands[isl - 1].name : std::string("?"); };
        std::string chain; // M21: 2..8 Stops
        for (const sim::RouteStop& st : s.route.stops) chain += (chain.empty() ? "" : " → ") + name(st.island);
        const usize n = std::max<usize>(1, s.route.stops.size());
        const sim::RouteStop& nextStop = s.route.stops[s.route.next % n];
        add(out, Tone::Ok, fmt(tr("Route: %s · next stop %s"), chain.c_str(), name(nextStop.island).c_str()));
        if (nextStop.waitGood >= 0 && s.state == sim::ShipState::Docked && sim::dockedIsland(snap.world, defs.buildingDefs(), s) == nextStop.island)
            add(out, Tone::Dim, fmt(tr("waiting for %s (%d/%d on board)"), trName(defs.goodName(nextStop.waitGood)), sim::holdTotal(s, nextStop.waitGood), nextStop.waitAmount));
        if (s.route.timer > 0 && s.noPath) add(out, Tone::Warn, fmt(tr("waiting (no way), next attempt in %u ticks"), s.route.timer));
        else if (s.route.timer > 0) add(out, Tone::Dim, fmt(tr("In port for %u ticks"), s.route.timer));
    }
    if (s.owner == snap.viewPlayer) add(out, Tone::Dim, tr("Right click: sail · on a trading post or pier: dock"));
    else add(out, Tone::Dim, tr("Foreign ship: no orders"));
    return out;
}

InfoLines islandInfoLines(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player) {
    InfoLines out;
    if (!snap.world.inBounds(tile.x, tile.y)) return out;
    const sim::Tile& t = snap.world.at(tile.x, tile.y);
    const sim::BuildingDefs bd = defs.buildingDefs();
    if (const sim::Island* isl = snap.world.islandAt(tile.x, tile.y)) {
        add(out, Tone::Title, isl->name);
        add(out, Tone::Dim, fmt(tr("Tile %d/%d: %s · island %u"), tile.x, tile.y, tr(kTerrainDisplay[static_cast<usize>(t.terrain)]), isl->id));
        if (t.roadOwner != 0) { // a road is bytes in the tile (M19, surface: Devlog 071); on a river it is a bridge (Devlog 029)
            const bool stone = t.roadType == sim::kRoadStone;
            const char* text = sim::isRiver(t.terrain) ? (stone ? tr("Stone bridge of %s") : tr("Wooden bridge of %s")) : (stone ? tr("Stone road of %s") : tr("Dirt road of %s"));
            add(out, Tone::Normal, fmt(text, ownerText(defs, snap.world, t.roadOwner)));
        }
        if (const i32 k = sim::depositAt(snap.world, tile.x, tile.y); k >= 0) { // ore in the mountain (Devlog 080)
            const sim::Deposit& o = snap.world.deposits[static_cast<usize>(k)];
            if (o.amount > 0) add(out, Tone::Ok, fmt(tr("Deposit: %s %d/%d"), trName(defs.goodName(o.good)), o.amount, o.initial));
            else add(out, Tone::Warn, fmt(tr("Deposit: %s, exhausted"), trName(defs.goodName(o.good))));
        }
        add(out, Tone::Normal, fmt(tr("Land: %u tiles"), isl->landTiles));
        add(out, Tone::Normal, fmt(tr("Fertility: %s"), fertilityText(defs, isl->fertilityMask)));
        const i32 cap = sim::islandCapacity(snap.world, bd, isl->id, player, snap.hubActive);
        const sim::IslandCity& city = isl->city(player);
        if (city.kontor) add(out, Tone::Ok, fmt(tr("your trading post · capacity %d per good"), cap));
        else if (isl->settled()) add(out, Tone::Warn, tr("settled by others – found your own trading post by ship"));
        else add(out, Tone::Warn, tr("unsettled – found a trading post by ship"));
        std::string stock;
        for (usize g = 0; g < defs.goods().size(); ++g)
            if (city.stock[g] != 0) stock += fmt("%s%s %d", stock.empty() ? "" : ", ", trName(defs.goods()[g].name), city.stock[g]);
        if (!stock.empty()) add(out, Tone::Dim, fmt(tr("Storage: %s"), stock));
    } else {
        add(out, Tone::Title, tr("Open sea"));
        add(out, Tone::Dim, fmt(tr("Tile %d/%d: %s"), tile.x, tile.y, tr(kTerrainDisplay[static_cast<usize>(t.terrain)])));
    }
    return out;
}

InfoLine placeLine(const data::Defs& defs, const sim::Snapshot& snap, u16 def, IVec2 tile, u8 player, u8 rot) {
    if (def >= defs.buildings().size()) return {"", Tone::Dim};
    if (!snap.world.inBounds(tile.x, tile.y)) return {tr("Building site: off the map"), Tone::Dim};
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::PlaceError err = sim::canPlace(snap.world, bd, def, tile, player, snap.hubActive, false, nullptr, rot);
    const sim::BuildingDef& d = defs.buildings()[def];
    if (err == sim::PlaceError::Locked) return {lockInfo(defs, snap, def).text, Tone::Warn};
    if (err != sim::PlaceError::None) return {fmt(tr("Building site: %s"), trName(sim::placeErrorName(err))), Tone::Warn};
    int forest = 0; // Rodung: Wald unter dem Footprint wird beim Setzen Gras
    const IVec2 gfp = sim::rotFootprint(d.footprint, rot);
    for (i32 dy = 0; dy < gfp.y; ++dy)
        for (i32 dx = 0; dx < gfp.x; ++dx)
            if (snap.world.inBounds(tile.x + dx, tile.y + dy) && snap.world.at(tile.x + dx, tile.y + dy).terrain == sim::Terrain::Forest) ++forest;
    const bool bridge = sim::isRiver(snap.world.at(tile.x, tile.y).terrain);
    const bool upgrade = snap.world.at(tile.x, tile.y).roadOwner != 0; // canPlace only lets a better road over an own one (Devlog 071)
    if (d.road && (bridge || upgrade)) { // a bridge has its own price (Devlog 029)
        const sim::BuildingDef::Cost& c = sim::costAt(snap.world, d, tile);
        std::string cost = fmt(tr("%d gold"), c.money);
        for (const sim::GoodAmount& m : c.materials)
            if (m.first >= 0 && static_cast<usize>(m.first) < defs.goods().size()) cost += fmt(", %d %s", m.second, trName(defs.goods()[static_cast<usize>(m.first)].name));
        return {fmt(upgrade ? tr("Upgrade possible · %s") : tr("Bridge possible · %s"), cost.c_str()), Tone::Ok};
    }
    std::string text = d.resource.active() ? fmt(tr("Building site free · efficiency %u %%"), sim::resourceEfficiency(snap.world, bd, def, tile, player, rot)) : std::string(tr("Building site free"));
    if (forest > 0) text += fmt(trn(forest, " · clears %d forest tile", " · clears %d forest tiles"), forest);
    return {text, Tone::Ok};
}

GhostEfficiency ghostEfficiency(const data::Defs& defs, const sim::Snapshot& snap, u16 def, IVec2 origin, u8 player, u8 rot) {
    GhostEfficiency g;
    if (def >= defs.buildings().size() || !snap.world.inBounds(origin.x, origin.y)) return g;
    const sim::BuildingDef& d = defs.buildings()[def];
    if (d.depositGood >= 0) { // mine (Devlog 082)
        i32 k = -1;
        const sim::PlaceError e = sim::mineSite(snap.world, defs.buildingDefs(), d, origin, sim::rotFootprint(d.footprint, rot), &k);
        if (k < 0) return g;
        const sim::Deposit& o = snap.world.deposits[static_cast<usize>(k)];
        g.show = true;
        g.title = {std::string(trName(defs.goodName(o.good))), e == sim::PlaceError::None ? Tone::Ok : Tone::Warn};
        g.detail = {e == sim::PlaceError::None ? fmt(tr("%d/%d left"), o.amount, o.initial) : std::string(trName(sim::placeErrorName(e))), Tone::Dim};
        return g;
    }
    if (!d.resource.active() || d.resource.terrainMask == 0) return g;
    const sim::BuildingDefs bd = defs.buildingDefs();
    g.show = true;
    g.need = d.resource.tiles;
    g.tiles = std::min(g.need, sim::claimableResourceTiles(snap.world, bd, def, origin, player, 0, rot));
    g.efficiency = sim::resourceEfficiency(snap.world, bd, def, origin, player, rot);
    const char* what = resourceWhat(d);
    const Tone tone = g.efficiency >= 100 ? Tone::Ok : g.efficiency >= 50 ? Tone::Normal : Tone::Warn;
    g.title = {g.efficiency == 0 ? std::string(tr("No resources")) : fmt(tr("Efficiency %u %%"), g.efficiency), tone};
    g.detail = {fmt(tr("%d/%d %s in range"), g.tiles, g.need, what), Tone::Dim};
    return g;
}

InfoLine plantLine(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player) {
    if (!snap.world.inBounds(tile.x, tile.y)) return {tr("Plant forest: off the map"), Tone::Dim};
    const sim::PlaceError err = sim::canPlantForest(snap.world, defs.buildingDefs(), tile, player);
    return err == sim::PlaceError::None ? InfoLine{tr("Plant forest: possible"), Tone::Ok} : InfoLine{fmt(tr("Plant forest: %s"), trName(sim::placeErrorName(err))), Tone::Warn};
}

InfoLine clearLine(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player) {
    if (!snap.world.inBounds(tile.x, tile.y)) return {tr("Clear forest: off the map"), Tone::Dim};
    const sim::PlaceError err = sim::canClearForest(snap.world, defs.buildingDefs(), tile, player, snap.hubActive);
    return err == sim::PlaceError::None ? InfoLine{tr("Clear forest: possible"), Tone::Ok} : InfoLine{fmt(tr("Clear forest: %s"), trName(sim::placeErrorName(err))), Tone::Warn};
}

InfoLine foundLine(const data::Defs& defs, const sim::Snapshot& snap, u16 ship, IVec2 tile) {
    if (!snap.world.inBounds(tile.x, tile.y)) return {tr("Found trading post: off the map"), Tone::Dim};
    const sim::PlaceError err = sim::canFoundKontor(snap.world, defs.buildingDefs(), defs.shipDefs(), defs.nav(), ship, tile);
    return err == sim::PlaceError::None ? InfoLine{tr("Found trading post: possible"), Tone::Ok} : InfoLine{fmt(tr("Found trading post: %s"), trName(sim::placeErrorName(err))), Tone::Warn};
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
