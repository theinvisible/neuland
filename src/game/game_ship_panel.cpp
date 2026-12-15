// Game: Schiffs-Panel mit Laderaum und Routeneditor (aus game_hud.cpp herausgeloest, Review 2026-09).
#include "game/game.h"
#include "core/i18n.h"
#include "core/text_format.h"
#include "sim/roads.h"

#include "core/log.h"
#include "core/utf8.h"
#include "platform/paths.h"
#include "sim/ai.h"
#include "sim/economy.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/route.h"
#include "sim/trade.h"
#include "ui/party_colors.h"
#include "sim/ship.h"
#include "ui/debug_panel.h"
#include "ui/info_model.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace neuland {

void Game::hudShipInfo() {
    const sim::Ship& s = world().ships[selectedShip_ - 1];
    const sim::ShipDef* d = s.def < defs_.ships().size() ? &defs_.ships()[s.def] : nullptr;
    const sim::BuildingDefs bd = defs_.buildingDefs();
    // Fremde Schiffe (M20): ansehen ja (kein Fog-of-War), befehlen nein — Umladen, Route, Gruenden und Fahrbefehle
    // gibt es nur fuer eigene. Die Sim lehnt fremde Befehle ohnehin ab (commands.cpp ownShip); das HUD zeigt sie
    // gar nicht erst an, wie beim Abriss-Knopf fremder Gebaeude.
    const bool mine = s.owner == localPlayer_;
    hud_.infoLines(ui::shipInfoLines(defs_, snap(), selectedShip_));
    hud_.spacing(4);

    // Laderaum
    hud_.header(tr("Hold"));
    const i32 slots = d ? sim::holdSlotsUsable(*d) : 0;
    const f32 ih = hud_.s(20);
    for (i32 k = 0; k < slots; ++k) {
        const sim::HoldSlot& h = s.hold[static_cast<usize>(k)];
        const Rect r = hud_.row(hud_.metrics().rowH);
        const f32 ty = r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f);
        if (h.good >= 0 && h.amount > 0) {
            if (static_cast<usize>(h.good) < goodIcon_.size()) hud_.icon(goodIcon_[static_cast<usize>(h.good)], {r.x, r.y + std::round((r.h - ih) * 0.5f), ih, ih});
            hud_.text(fmt("%s", trName(defs_.goodName(h.good))), r.x + ih + hud_.s(6), ty, hud_.bodyPx(), ui::col::text);
            hud_.textRight(fmt("%d / %d", h.amount, d->slotCapacity), r, hud_.bodyPx(), ui::col::text);
        } else {
            hud_.text(fmt(tr("Slot %d: empty"), k + 1), r.x + ih + hud_.s(6), ty, hud_.bodyPx(), ui::col::textDim);
        }
    }

    // Umladen am Kontor-Anleger
    const u8 island = mine ? sim::dockedIsland(world(), bd, s) : u8{0};
    if (island != 0 && d) {
        const sim::Island& isl = world().islands[island - 1];
        const i32 cap = snap().islandCapacity(island);
        hud_.spacing(4);
        hud_.header(fmt(tr("Transfer – %s"), isl.name));
        hud_.labelRow(fmt(tr("Capacity %d per good · + to the ship · − to the storage"), cap), ui::col::textDim, hud_.smallPx());
        const f32 bw = hud_.s(44), bgap = hud_.s(4), bh = hud_.s(22);
        for (usize g = 0; g < defs_.goods().size(); ++g) {
            const i32 gi = static_cast<i32>(g);
            const i32 onShip = sim::holdTotal(s, gi);
            if (isl.city(localPlayer_).stock[g] <= 0 && onShip <= 0) continue;
            Rect r = hud_.row(hud_.metrics().rowH);
            const f32 ty = r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f);
            if (g < goodIcon_.size()) hud_.icon(goodIcon_[g], {r.x, r.y + std::round((r.h - ih) * 0.5f), ih, ih});
            hud_.text(trName(defs_.goods()[g].name), r.x + ih + hud_.s(6), ty, hud_.bodyPx(), ui::col::text);
            hud_.textRight(fmt(tr("Storage %d · ship %d"), isl.city(localPlayer_).stock[g], onShip), r, hud_.smallPx(), ui::col::textDim);
            r = hud_.row(24);
            const bool canLoad = isl.city(localPlayer_).stock[g] > 0 && sim::holdFree(s, *d, gi) > 0;
            const bool canUnload = onShip > 0 && isl.city(localPlayer_).stock[g] < cap;
            char id[32];
            f32 x = r.x + ih + hud_.s(6);
            std::snprintf(id, sizeof id, "ld10#%zu", g);
            if (hud_.button(id, "+10", {x, r.y, bw, bh}, canLoad)) commands_.push_back(sim::Transfer{selectedShip_, gi, 10});
            x += bw + bgap;
            std::snprintf(id, sizeof id, "ld50#%zu", g);
            if (hud_.button(id, "+50", {x, r.y, bw, bh}, canLoad)) commands_.push_back(sim::Transfer{selectedShip_, gi, 50});
            x += bw + bgap * 3;
            std::snprintf(id, sizeof id, "ul10#%zu", g);
            if (hud_.button(id, "−10", {x, r.y, bw, bh}, canUnload)) commands_.push_back(sim::Transfer{selectedShip_, gi, -10});
            x += bw + bgap;
            std::snprintf(id, sizeof id, "ulall#%zu", g);
            if (hud_.button(id, tr("all"), {x, r.y, bw, bh}, canUnload)) commands_.push_back(sim::Transfer{selectedShip_, gi, -onShip});
            hud_.spacing(2);
        }
    }

    // Handelsroute (M9; M21: 2..8 Stops im Rundkurs, Wartebedingung je Stop, freie Mengen per Regler): Entwurf je Schiff
    if (d && mine) {
        if (routeDraftShip_ != selectedShip_) {
            routeDraft_ = s.route;
            routeDraftShip_ = selectedShip_;
            routeStop_ = 0;
            if (routeDraft_.stops.size() < 2) routeDraft_.stops.assign(2, sim::RouteStop{});
            if (routeDraft_.stops[0].island == 0) { // Vorbelegung: die ersten beiden eigenen Inseln mit Anleger
                usize k = 0;
                for (const sim::Island& isl : world().islands)
                    if (k < 2 && isl.city(localPlayer_).kontor && sim::islandPier(world(), bd, isl.id, localPlayer_)) routeDraft_.stops[k++].island = isl.id;
            }
        }
        hud_.spacing(4);
        hud_.header(tr("Trade route"));
        std::vector<u8> ports; // eigene Inseln mit Kontor und Anleger
        for (const sim::Island& isl : world().islands)
            if (isl.city(localPlayer_).kontor && sim::islandPier(world(), bd, isl.id, localPlayer_)) ports.push_back(isl.id);
        if (ports.size() < 2) {
            hud_.labelRow(tr("Needs two settled islands with a pier"), ui::col::textDim, hud_.smallPx());
        } else {
            const Rect content = hud_.content();
            auto islandName = [&](u8 id) { return id >= 1 && id <= world().islands.size() ? world().islands[id - 1].name : std::string("–"); };
            const i32 maxHold = sim::holdSlotsUsable(*d) * d->slotCapacity;
            if (routeStop_ >= routeDraft_.stops.size()) routeStop_ = 0;
            // Stop-Liste: Zeile waehlt den Stop, ▸ schaltet die Insel weiter (Nachbarn ausgenommen), × entfernt ihn
            const f32 bw = hud_.s(26), bgap = hud_.s(4);
            for (usize k = 0; k < routeDraft_.stops.size(); ++k) {
                const Rect r = hud_.row(hud_.metrics().rowH + 4);
                char id[32];
                std::snprintf(id, sizeof id, "rt-sel#%zu", k);
                const f32 rowW = r.w - 2 * (bw + bgap);
                if (hud_.selectableRow(id, {r.x, r.y, rowW, r.h}, fmt(tr("Stop %zu: %s"), k + 1, islandName(routeDraft_.stops[k].island).c_str()), routeStop_ == k)) routeStop_ = k;
                std::snprintf(id, sizeof id, "rt-isl#%zu", k);
                if (hud_.button(id, ">", {r.x + rowW + bgap, r.y + hud_.s(1), bw, r.h - hud_.s(2)})) {
                    const usize n = routeDraft_.stops.size();
                    const u8 prev = routeDraft_.stops[(k + n - 1) % n].island, next = routeDraft_.stops[(k + 1) % n].island, cur = routeDraft_.stops[k].island;
                    usize start = 0;
                    for (usize i = 0; i < ports.size(); ++i)
                        if (ports[i] == cur) start = i + 1;
                    for (usize step = 0; step < ports.size(); ++step) {
                        const u8 cand = ports[(start + step) % ports.size()];
                        if (cand != prev && cand != next) { routeDraft_.stops[k].island = cand; break; }
                    }
                }
                std::snprintf(id, sizeof id, "rt-del#%zu", k);
                if (hud_.button(id, "×", {r.x + rowW + 2 * bgap + bw, r.y + hud_.s(1), bw, r.h - hud_.s(2)}, routeDraft_.stops.size() > 2)) {
                    routeDraft_.stops.erase(routeDraft_.stops.begin() + static_cast<std::ptrdiff_t>(k));
                    if (routeStop_ >= routeDraft_.stops.size()) routeStop_ = 0;
                    break; // Liste hat sich geaendert — naechster Frame zeichnet neu
                }
            }
            {
                const Rect r = hud_.row(hud_.metrics().buttonH);
                if (hud_.button("rt-add", tr("+ Stop"), {r.x, r.y, hud_.s(90), hud_.s(hud_.metrics().buttonH)}, routeDraft_.stops.size() < sim::kMaxRouteStops)) {
                    sim::RouteStop st;
                    const u8 last = routeDraft_.stops.back().island, first = routeDraft_.stops.front().island;
                    for (const u8 p : ports)
                        if (p != last && p != first) { st.island = p; break; }
                    if (st.island == 0) st.island = ports[0] != last ? ports[0] : ports[1];
                    routeDraft_.stops.push_back(st);
                    routeStop_ = routeDraft_.stops.size() - 1;
                }
                hud_.tooltip({{tr("Up to 8 stops in a loop; consecutive stops on different islands"), ui::Tone::Dim}});
            }
            // Waren des gewaehlten Stops: – / Laden / Entladen, Menge frei (Regler, Schritt 5)
            sim::RouteStop& stop = routeDraft_.stops[routeStop_];
            hud_.labelRow(fmt(tr("Stop %zu (%s): load / unload up to"), routeStop_ + 1, islandName(stop.island).c_str()), ui::col::textDim, hud_.smallPx());
            auto entry = [&](i32 good) -> sim::GoodAmount* {
                for (sim::GoodAmount& g : stop.goods)
                    if (g.first == good) return &g;
                return nullptr;
            };
            const f32 gih = hud_.s(18), tw = hud_.s(64), sw = hud_.s(90);
            for (usize g = 0; g < defs_.goods().size(); ++g) {
                const i32 gi = static_cast<i32>(g);
                bool relevant = sim::holdTotal(s, gi) > 0 || entry(gi) != nullptr;
                for (const sim::RouteStop& st : routeDraft_.stops) {
                    for (const sim::GoodAmount& ga : st.goods) relevant = relevant || ga.first == gi;
                    relevant = relevant || (st.island >= 1 && st.island <= world().islands.size() && world().city(st.island, localPlayer_).stock[g] > 0);
                }
                if (!relevant) continue;
                const Rect r = hud_.row(hud_.metrics().rowH + 4);
                if (g < goodIcon_.size()) hud_.icon(goodIcon_[g], {r.x, r.y + std::round((r.h - gih) * 0.5f), gih, gih});
                const f32 nameW = r.w - gih - hud_.s(6) - tw - sw - 2 * bgap;
                hud_.text(font_.ellipsize(trName(defs_.goods()[g].name), hud_.smallPx(), nameW), r.x + gih + hud_.s(6),
                          r.y + std::round((r.h - hud_.lineHeight(hud_.smallPx())) * 0.5f), hud_.smallPx(), ui::col::text);
                sim::GoodAmount* e = entry(gi);
                char id[32];
                std::snprintf(id, sizeof id, "rt-g#%zu", g);
                const f32 x = r.right() - tw - sw - bgap;
                if (hud_.button(id, !e ? "–" : (e->second > 0 ? tr({"Load", "cargo"}) : tr("Unload")), {x, r.y + hud_.s(2), tw, r.h - hud_.s(4)}, true, e != nullptr)) { // – -> Laden -> Entladen -> –
                    if (!e) stop.goods.emplace_back(gi, 25);
                    else if (e->second > 0) e->second = -e->second;
                    else std::erase_if(stop.goods, [gi](const sim::GoodAmount& ga) { return ga.first == gi; });
                }
                if (sim::GoodAmount* ea = entry(gi)) {
                    int amount = std::abs(ea->second);
                    std::snprintf(id, sizeof id, "rt-amt#%zu", g);
                    if (hud_.sliderInt(id, {r.right() - sw, r.y + hud_.s(2), sw, r.h - hud_.s(4)}, amount, 5, maxHold, 5)) ea->second = ea->second > 0 ? amount : -amount;
                }
            }
            { // Wartebedingung: liegen bleiben (und nachladen), bis N einer Ladeware an Bord sind
                const Rect r = hud_.row(hud_.metrics().rowH + 4);
                hud_.text(tr("Wait until on board"), r.x, r.y + std::round((r.h - hud_.lineHeight(hud_.smallPx())) * 0.5f), hud_.smallPx(), ui::col::textDim);
                const f32 x = r.right() - tw - sw - bgap;
                if (hud_.button("rt-wait", stop.waitGood >= 0 ? trName(defs_.goodName(stop.waitGood)) : "–", {x, r.y + hud_.s(2), tw, r.h - hud_.s(4)}, true, stop.waitGood >= 0)) {
                    i32 next = -1; // naechste Ladeware dieses Stops, nach der letzten wieder aus
                    bool take = stop.waitGood < 0;
                    for (const sim::GoodAmount& ga : stop.goods) {
                        if (ga.second <= 0) continue;
                        if (take) { next = ga.first; break; }
                        if (ga.first == stop.waitGood) take = true;
                    }
                    stop.waitGood = next;
                    if (next >= 0 && stop.waitAmount <= 0) {
                        const sim::GoodAmount* ga = entry(next);
                        stop.waitAmount = ga ? std::abs(ga->second) : 10;
                    }
                }
                hud_.tooltip({{tr("The ship stays at this stop and keeps loading until this much of the good is on board"), ui::Tone::Dim}});
                if (stop.waitGood >= 0) {
                    int amount = std::clamp(stop.waitAmount, 5, maxHold);
                    if (hud_.sliderInt("rt-waitamt", {r.right() - sw, r.y + hud_.s(2), sw, r.h - hud_.s(4)}, amount, 5, maxHold, 5)) stop.waitAmount = amount;
                }
            }
            hud_.spacing(4);
            const char* why = nullptr;
            sim::TradeRoute check = routeDraft_;
            check.active = true;
            const bool valid = sim::validateRoute(world(), defs_.simDefs(), selectedShip_, check, &why);
            const Rect r = hud_.row(hud_.metrics().buttonH);
            const f32 half = std::floor((content.w - hud_.s(4)) * 0.5f), bh = hud_.s(hud_.metrics().buttonH);
            if (s.route.active) {
                if (hud_.button("rt-stop", tr("Stop route"), {r.x, r.y, half, bh}, true, true)) {
                    sim::TradeRoute off = s.route;
                    off.active = false;
                    commands_.push_back(sim::SetRoute{selectedShip_, off});
                }
            } else if (hud_.button("rt-start", tr("Start route"), {r.x, r.y, half, bh}, valid)) {
                commands_.push_back(sim::SetRoute{selectedShip_, check});
            }
            if (!valid && !s.route.active) hud_.tooltip({{why ? trName(why) : tr("invalid"), ui::Tone::Warn}});
            bool anyGoods = false;
            for (const sim::RouteStop& st : routeDraft_.stops) anyGoods = anyGoods || !st.goods.empty();
            if (hud_.button("rt-clear", tr("Clear"), {r.x + half + hud_.s(4), r.y, half, bh}, s.route.active || anyGoods)) {
                commands_.push_back(sim::ClearRoute{selectedShip_});
                routeDraft_ = sim::TradeRoute{};
                routeDraftShip_ = 0;
            }
            if (!valid && !s.route.active && why) hud_.labelRow(fmt(tr("Route: %s"), trName(why)), ui::col::textDim, hud_.smallPx());
        }
    }

    // Kontor gruenden
    const i32 kontorDef = sim::kontorDefIndex(bd);
    const IVec2 t = sim::posTile(s.pos);
    if (mine && s.state != sim::ShipState::Moving && kontorDef >= 0) {
        if (const u8 near = ui::unsettledIslandNear(snap(), t, defs_.nav().foundRadius, localPlayer_); near != 0) {
            const sim::BuildingDef& kd = bd[static_cast<usize>(kontorDef)];
            hud_.spacing(4);
            hud_.header(fmt(tr("Unsettled island: %s"), world().islands[near - 1].name));
            const bool has = sim::holdHas(s, kd.cost.materials);
            std::string mats;
            for (const sim::GoodAmount& m : kd.cost.materials) mats += fmt("%s%d %s", mats.empty() ? "" : ", ", m.second, trName(defs_.goodName(m.first)));
            hud_.labelRow(fmt(tr("The trading post needs on board: %s"), mats), has ? ui::col::textOk : ui::col::textWarn, hud_.smallPx());
            if (kd.cost.money > 0) hud_.labelRow(fmt(tr("and %d gold"), kd.cost.money), ui::col::textDim, hud_.smallPx());
            const Rect r = hud_.row(hud_.metrics().buttonH);
            if (hud_.button("s-found", tr("Found trading post"), {r.x, r.y, r.w, hud_.s(hud_.metrics().buttonH)}, true, buildMode_.mode() == BuildMode::Mode::Found))
                buildMode_.foundMode(static_cast<u16>(kontorDef), selectedShip_);
            hud_.tooltip({{fmt(tr("Place the ghost on the coast within %d tiles of the ship"), defs_.nav().foundRadius), ui::Tone::Dim}});
        }
    }

    hud_.spacing(8);
    const Rect content = hud_.content();
    const f32 bh = hud_.s(hud_.metrics().buttonH), bgap = hud_.s(4), third = std::floor((content.w - 2 * bgap) / 3.f);
    const Rect r = hud_.row(hud_.metrics().buttonH);
    if (!mine) {
        if (hud_.button("s-close", tr("Close"), {r.x, r.y, r.w, bh})) clearSelection();
        return;
    }
    if (hud_.button("s-stop", tr("Stop"), {r.x, r.y, third, bh})) orderShip(t);
    if (hud_.button("s-pier", tr("To the pier"), {r.x + third + bgap, r.y, third, bh})) { // Anleger der Heimatinsel (M20: nicht mehr fest 1)
        if (const sim::BuildingHandle pier = sim::islandPier(world(), bd, homeIsland(), localPlayer_)) orderShip(world().buildings[pier].origin);
    }
    if (hud_.button("s-close", tr("Close"), {r.x + 2 * (third + bgap), r.y, third, bh})) clearSelection();
}

} // namespace neuland
