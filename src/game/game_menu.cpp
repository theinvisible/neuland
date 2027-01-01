#include "game/game.h"
#include "platform/web.h"

#include "core/i18n.h"
#include "core/log.h"
#include "core/text_format.h"
#include "sim/match.h"
#include "ui/party_colors.h"
#include "ui/ui_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

// Hauptmenue und Partie-Setup (M20). Das Menue ist ein Overlay ueber einer **pausierten** Welt — kein weltloser
// Vorzustand: Renderer, Minimap, HUD und Ton brauchen nirgends einen Sonderfall, der abgedunkelte Blick auf die Karte
// ist als Hintergrund sogar erwuenscht, und "Weiter" nach Esc ist dieselbe Ansicht mit laufender Partie dahinter.
// Der Weltwechsel bleibt eine Anfrage an den SimRunner (requestReset mit MatchSetup), Game pachtet weiter genau ein
// Lease je Frame. Widgets: nur das, was das HUD hat — Knopf mit Zustand statt Dropdown (Hausstil seit M11).
namespace neuland {

namespace {
std::string mapStem(const std::string& path) { return std::filesystem::path(path).stem().string(); }
} // namespace

void Game::openMenu() {
    if (screen_ == Screen::Menu) return;
    resumeSpeed_ = sim_.timeScale() > 0.f ? sim_.timeScale() : resumeSpeed_;
    closeOverlays();
    buildMode_.cancel();
    screen_ = Screen::Menu;
    sim_.setTimeScale(0.f);
}

void Game::resumeGame() {
    if (!inGame_) return;
    closeOverlays();
    screen_ = Screen::Game;
    sim_.setTimeScale(resumeSpeed_ > 0.f ? resumeSpeed_ : 1.f);
}

// Draft fuer eine Karte: zuletzt gewaehlte Belegung aus settings.json, sonst die Default-Partie (Mensch auf Insel 1,
// Gegner aus ai.json mit "normal"). Inselzahl kommt aus peekMap — die Karte ist noch nicht geladen.
void Game::draftForMap(usize mapIndex) {
    draft_ = {};
    if (mapIndex >= maps_.size()) return;
    const data::Defs::MapInfo& m = maps_[mapIndex];
    const usize n = m.islandList.size();
    draft_.mapIndex = mapIndex;
    draft_.humanIsland = 1;
    draft_.role.assign(n, sim::AiProfile{0, 0, 0});
    draft_.village.assign(n, 0);
    draft_.villageId.assign(n, std::string());
    for (usize i = 0; i < n; ++i) { // M21: Doerfer der Karte als Vorbelegung
        draft_.villageId[i] = m.islandList[i].village.empty() ? std::string("village_south") : m.islandList[i].village;
        draft_.village[i] = !m.islandList[i].village.empty() && defs_.villageIndex(m.islandList[i].village) >= 0 ? 1 : 0;
    }
    const sim::AiProfile normal = defs_.hasAi() && defs_.ai().preset("normal") ? defs_.ai().preset("normal")->profile : sim::AiProfile{2, 2, 2};
    const settings::NewGame& ng = settings_.newGame;
    if (ng.map == mapStem(m.path) && ng.humanIsland >= 1 && static_cast<usize>(ng.humanIsland) <= n) {
        draft_.humanIsland = static_cast<u8>(ng.humanIsland);
        std::fill(draft_.village.begin(), draft_.village.end(), u8{0}); // gemerkte Partie: Doerfer wie zuletzt gewaehlt
        for (const int v : ng.villages)
            if (v >= 1 && static_cast<usize>(v) <= n && v != ng.humanIsland && defs_.villageIndex(draft_.villageId[static_cast<usize>(v - 1)]) >= 0) draft_.village[static_cast<usize>(v - 1)] = 1;
        for (const settings::NewGame::Opponent& o : ng.opponents)
            if (o.island >= 1 && static_cast<usize>(o.island) <= n && o.island != ng.humanIsland && !draft_.village[static_cast<usize>(o.island - 1)])
                draft_.role[static_cast<usize>(o.island - 1)] = {static_cast<u8>(std::clamp(o.economy, 1, 3)), static_cast<u8>(std::clamp(o.expansion, 1, 3)),
                                                                 static_cast<u8>(std::clamp(o.combat, 1, 3))};
        return;
    }
    if (defs_.hasAi())
        for (const u8 id : defs_.ai().opponents)
            if (id >= 1 && id <= n && id != draft_.humanIsland && !draft_.village[id - 1]) draft_.role[id - 1] = normal;
    if (draft_.humanIsland >= 1 && draft_.humanIsland <= n) draft_.village[draft_.humanIsland - 1] = 0;
}

sim::MatchSetup Game::toSetup(const NewGameDraft& d) const {
    sim::MatchSetup m = sim::defaultMatch(defs_.simDefs(), !opts_.noAi, defs_.mapgen());
    m.opponents.clear();
    m.villages.clear();
    m.humanIsland = d.humanIsland;
    m.humanPlayer = localPlayer_;
    if (!opts_.noAi)
        for (usize i = 0; i < d.role.size(); ++i)
            if (d.role[i].economy != 0 && static_cast<u8>(i + 1) != d.humanIsland && !(i < d.village.size() && d.village[i])) m.opponents.push_back({static_cast<u8>(i + 1), d.role[i]});
    if (!opts_.noVillages) // M21: Doerfer aus dem Entwurf (Vorbelegung: die Karte)
        for (usize i = 0; i < d.village.size(); ++i)
            if (d.village[i] && static_cast<u8>(i + 1) != d.humanIsland) {
                const int vd = defs_.villageIndex(i < d.villageId.size() ? d.villageId[i] : std::string("village_south"));
                if (vd >= 0) m.villages.push_back({static_cast<u8>(i + 1), static_cast<u16>(vd)});
            }
    return m; // setupMatch sortiert nach Insel — die Klickreihenfolge im Menue spielt keine Rolle
}

// Dieselbe Kette wie frueher startMap (M18): Sim anhalten, Lease freigeben, Karte tauschen (die Defs gehoeren dem
// Main-Thread, der Sim-Thread liest mapgen() nur im Reset), Reset **mit** Partie-Setup anfordern, Szenario leeren.
bool Game::startMatch(const NewGameDraft& d) {
    if (d.mapIndex >= maps_.size()) return false;
    sim_.setTimeScale(0.f);
    lease_.release();
    sim_.waitIdle();
    if (!defs_.loadIslands(maps_[d.mapIndex].path)) {
        toast(fmt(tr("Could not load the map: %s"), maps_[d.mapIndex].path), true);
        lease_ = sim_.acquire();
        return false;
    }
    if (opts_.noRivers) defs_.disableRivers(); // --no-rivers gilt auch fuer Karten aus dem Menue (Devlog 029)
    beforeWorldChange();
    demo_ = {};
    const sim::MatchSetup setup = toSetup(d);
    sim_.requestReset(setup);
    sim_.requestScenario(demo_, false, false); // keine Zeitleiste aus einem frueheren --demo mehr
    sim_.waitIdle();
    lease_ = sim_.acquire();
    onWorldReplaced();
    mapName_ = defs_.mapgen().name;
    stockIsland_ = cityIsland_ = homeIsland();
    if (const sim::Building* k = world().building(world().city(homeIsland(), localPlayer_).kontor))
        centerOnTile({static_cast<f32>(k->origin.x) + 1.5f, static_cast<f32>(k->origin.y) + 1.5f});
    const std::string size = std::to_string(world().size.x) + "x" + std::to_string(world().size.y);
    log::info("neues spiel auf '{}' ({}), {} Inseln, Startinsel {}, {} Gegner, worldHash {:016x}", mapName_, size, world().islands.size(),
              setup.humanIsland, setup.opponents.size(), sim::worldHash(world()));
    toast(fmt(tr("New game: %s (%s)"), trName(mapName_), size));
    // Zuletzt gewaehlte Belegung merken (settings.json, nicht der Spielstand — sie gehoert zum Rechner)
    settings::NewGame& ng = settings_.newGame;
    ng.map = mapStem(maps_[d.mapIndex].path);
    ng.humanIsland = d.humanIsland;
    ng.opponents.clear();
    for (const sim::OpponentSetup& o : setup.opponents) ng.opponents.push_back({o.island, o.profile.economy, o.profile.expansion, o.profile.combat});
    ng.villages.clear();
    for (const sim::VillageSetup& v : setup.villages) ng.villages.push_back(v.island);
    settingsDirty_ = true;
    screen_ = Screen::Game;
    inGame_ = true;
    resumeSpeed_ = 1.f;
    sim_.setTimeScale(1.f);
    return true;
}

// Abgedunkelte Welt hinter dem Menue; liegt unter dem Overlay-Band.
void Game::hudMenuBackdrop() {
    hud_.fill({0.f, 0.f, fbSize_.x, fbSize_.y}, gfx::rgbaPremul(0, 0, 0, 120), ui::Layer::PanelBg);
}

void Game::hudMainMenu() {
    const ui::HudLayout& L = hud_.layout();
    const f32 pad = hud_.s(16), w = std::min(fbSize_.x - hud_.s(40), hud_.s(360));
    const f32 bh = hud_.s(40), gap = hud_.s(8);
    const int buttons = (inGame_ ? 5 : 4) - (web::kWeb ? 1 : 0); // a page is closed, not quit
    const f32 h = pad * 2 + hud_.s(44) + hud_.s(22) + hud_.s(12) + static_cast<f32>(buttons) * (bh + gap) + hud_.s(18);
    const Rect box{std::round((fbSize_.x - w) * 0.5f), std::round((fbSize_.y - h) * 0.5f), w, h};
    (void)L;
    hud_.beginOverlay();
    hud_.panel(box);
    hud_.blockMouse(box);
    hud_.beginContent({box.x + pad, box.y + pad, w - 2 * pad, h - 2 * pad});
    Rect r = hud_.row(44);
    hud_.textCentered("N E U L A N D", r, hud_.px(30), ui::col::textTitle);
    r = hud_.row(22);
    hud_.textCentered(fmt(tr("Neuland · map: %s"), trName(mapName_)), r, hud_.smallPx(), ui::col::textDim);
    hud_.spacing(12);
    auto menuButton = [&](const char* id, const char* label) {
        const Rect rr = hud_.row(40);
        const bool hit = hud_.button(id, label, {rr.x, rr.y, rr.w, bh});
        hud_.spacing(8);
        return hit;
    };
    if (inGame_ && menuButton("mm-resume", tr("Resume"))) resumeGame();
    if (menuButton("mm-new", tr("New game"))) {
        draftForMap(std::min(draft_.mapIndex, maps_.empty() ? usize{0} : maps_.size() - 1));
        screen_ = Screen::NewGame;
    }
    if (menuButton("mm-load", tr("Load"))) {
        closeOverlays();
        showSaves_ = true;
        slotInfoNext_ = 0.0;
    }
    if (menuButton("mm-options", tr("Options"))) {
        closeOverlays();
        showSettings_ = true;
    }
    if (!web::kWeb && menuButton("mm-quit", tr("Quit"))) app_->requestQuit();
    r = hud_.row(18);
    hud_.textCentered(inGame_ ? tr("Esc: resume · H: keys") : tr("H: keys"), r, hud_.smallPx(), ui::col::textDim);
    hud_.endOverlay();
}

// Neues Spiel: links die Karten, rechts je Insel eine Zeile mit Rolle (Spieler / frei / KI-Voreinstellung), darunter
// die drei Achsen der fokussierten KI. Genau eine Insel ist "Spieler".
void Game::hudNewGamePanel() {
    const f32 pad = hud_.s(12);
    const f32 w = std::min(fbSize_.x - hud_.s(40), hud_.s(700));
    const f32 h = std::min(fbSize_.y - hud_.s(40), hud_.s(460));
    if (w <= hud_.s(300) || h <= hud_.s(200)) return;
    const Rect box{std::round((fbSize_.x - w) * 0.5f), std::round((fbSize_.y - h) * 0.5f), w, h};
    hud_.beginOverlay();
    hud_.panel(box);
    hud_.blockMouse(box);
    const f32 btnH = hud_.s(28);
    hud_.beginContent({box.x + pad, box.y + pad, w - 2 * pad, h - 2 * pad});
    Rect r = hud_.row(28);
    hud_.text(tr("New game"), r.x, r.y, hud_.titlePx(), ui::col::textTitle);
    const f32 top = hud_.cursorY() + hud_.s(6);
    const f32 bottom = box.bottom() - pad - btnH - hud_.s(8);
    const ui::Panes p = ui::splitPanes({box.x + pad, top, w - 2 * pad, std::max(0.f, bottom - top)}, hud_.s(210), hud_.s(12));

    // Links: Karten
    hud_.inset(p.left);
    hud_.beginContent({p.left.x + hud_.s(6), p.left.y + hud_.s(6), p.left.w - hud_.s(12), p.left.h - hud_.s(12)});
    hud_.labelRow(tr("Map"), ui::col::textDim, hud_.smallPx());
    if (maps_.empty()) hud_.labelRow(tr("no islands*.json"), ui::col::textWarn, hud_.smallPx());
    for (usize i = 0; i < maps_.size(); ++i) {
        char id[32];
        std::snprintf(id, sizeof id, "ng-map#%zu", i);
        const data::Defs::MapInfo& m = maps_[i];
        if (hud_.selectableRow(id, hud_.row(26), fmt(tr("%s  %dx%d · %d islands"), trName(m.name), m.size.x, m.size.y, m.islands), draft_.mapIndex == i) &&
            draft_.mapIndex != i)
            draftForMap(i);
    }

    // Rechts: Inseln der gewaehlten Karte
    hud_.inset(p.right);
    hud_.beginContent({p.right.x + hud_.s(10), p.right.y + hud_.s(8), p.right.w - hud_.s(20), p.right.h - hud_.s(16)});
    if (draft_.mapIndex < maps_.size()) {
        const data::Defs::MapInfo& m = maps_[draft_.mapIndex];
        hud_.labelRow(fmt(tr("Islands on %s — player, opponent, natives (click changes the role) or free"), trName(m.name)), ui::col::textDim, hud_.smallPx());
        const std::vector<sim::AiDef::Preset>* presets = defs_.hasAi() ? &defs_.ai().presets : nullptr;
        const f32 bw = hud_.s(70), rw = hud_.s(104), gap = hud_.s(4);
        const Rect content = hud_.content();
        // Eight parties at most (Devlog 106): on a large map there are more islands than opponents that fit
        usize ais = 0, dorfCount = 0;
        for (usize i = 0; i < draft_.role.size(); ++i) {
            if (static_cast<u8>(i + 1) == draft_.humanIsland) continue;
            const bool v = i < draft_.village.size() && draft_.village[i] != 0;
            dorfCount += v;
            ais += !v && draft_.role[i].economy != 0;
        }
        const f32 rowsH = std::max(0.f, content.bottom() - hud_.cursorY() - hud_.s(60));
        hud_.beginScroll("ng-islands", {content.x, hud_.cursorY(), content.w, rowsH});
        for (usize i = 0; i < m.islandList.size() && i < draft_.role.size(); ++i) {
            const u8 id = static_cast<u8>(i + 1);
            const data::Defs::IslandPeek& isl = m.islandList[i];
            const Rect rr = hud_.row(30);
            const f32 ty = rr.y + std::round((rr.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f);
            std::string fert;
            for (const std::string& f : isl.fertility) {
                const data::GoodDef* g = defs_.good(f);
                fert += std::string(fert.empty() ? "" : ", ") + (g ? trName(g->name) : f.c_str());
            }
            const bool human = draft_.humanIsland == id;
            const bool dorf = i < draft_.village.size() && draft_.village[i] != 0 && !human;
            hud_.fill({rr.x, rr.y + hud_.s(9), hud_.s(10), hud_.s(10)},
                      human ? ui::partyColor(localPlayer_) : (dorf ? ui::col::textOk : (draft_.role[i].economy ? ui::partyColor(2) : ui::col::separator)), ui::Layer::Icon);
            hud_.text(isl.name, rr.x + hud_.s(16), ty, hud_.bodyPx(), ui::col::text);
            hud_.text(fert, rr.x + hud_.s(16), ty + hud_.lineHeight(hud_.bodyPx()) - hud_.s(4), hud_.smallPx(), ui::col::textDim);
            char id1[32], id2[32];
            std::snprintf(id1, sizeof id1, "ng-human#%zu", i);
            std::snprintf(id2, sizeof id2, "ng-role#%zu", i);
            const f32 by = rr.y + std::round((rr.h - hud_.s(24)) * 0.5f);
            if (hud_.button(id1, tr("Player"), {rr.right() - rw - gap - bw, by, bw, hud_.s(24)}, true, human) && !human) {
                draft_.humanIsland = id;
                draft_.role[i] = {0, 0, 0};
                if (i < draft_.village.size()) draft_.village[i] = 0;
            }
            // Rolle: frei -> Voreinstellungen der Reihe nach -> Eingeborene (wenn ein Dorf-Profil geladen ist) -> frei
            const bool dorfAvailable = i < draft_.villageId.size() && defs_.villageIndex(draft_.villageId[i]) >= 0;
            std::string label = tr("free");
            if (dorf) label = tr("Natives");
            else if (!human && draft_.role[i].economy != 0) {
                const sim::AiDef::Preset* pr = presets ? defs_.ai().presetFor(draft_.role[i]) : nullptr;
                label = pr ? fmt(tr("AI %s"), trName(pr->name)) : std::string(tr("AI (custom)"));
            }
            const usize nPresets = presets ? presets->size() : 0;
            const bool isAi = !human && !dorf && draft_.role[i].economy != 0;
            const bool aiFits = isAi || ais < sim::maxOpponents(dorfCount > (dorf ? 1u : 0u));
            const bool dorfFits = dorfAvailable && ais - (isAi ? 1u : 0u) <= sim::maxOpponents(true);
            if (hud_.button(id2, human ? "–" : label, {rr.right() - rw, by, rw, hud_.s(24)}, !human && (nPresets > 0 || dorfAvailable), !human && (dorf || draft_.role[i].economy != 0))) {
                usize cur = nPresets + 1; // free, see ui::nextRole
                if (dorf) cur = nPresets;
                else if (isAi) {
                    cur = nPresets - 1; // axes of its own count as the last preset
                    for (usize k = 0; k < nPresets; ++k)
                        if ((*presets)[k].profile == draft_.role[i]) { cur = k; break; }
                }
                const usize next = ui::nextRole(cur, nPresets, aiFits, dorfFits);
                draft_.role[i] = next < nPresets ? (*presets)[next].profile : sim::AiProfile{0, 0, 0};
                if (i < draft_.village.size()) draft_.village[i] = next == nPresets ? 1 : 0;
                draft_.focusIsland = draft_.role[i].economy != 0 ? id : u8{0};
            }
            if (!human && !dorf && !aiFits) hud_.tooltip({{fmt(tr("At most %d opponents fit into a match, one less with native villages"), static_cast<int>(sim::maxOpponents(false))), ui::Tone::Dim}});
            if (dorf) hud_.tooltip({{tr("Native village: buys and sells goods to parties with a trading post and a road connection"), ui::Tone::Dim}});
            if (!human && draft_.role[i].economy != 0 && hud_.lastHovered()) draft_.focusIsland = id;
            hud_.spacing(2);
        }
        hud_.endScroll();
        hud_.setCursorY(content.bottom() - hud_.s(56));
        // Achsen der fokussierten KI
        const u8 f = draft_.focusIsland;
        if (f >= 1 && f <= draft_.role.size() && draft_.role[f - 1].economy != 0 && f != draft_.humanIsland) {
            sim::AiProfile& pr = draft_.role[f - 1];
            const Rect ar = hud_.row(26);
            const f32 ty = ar.y + std::round((ar.h - hud_.lineHeight(hud_.smallPx())) * 0.5f);
            hud_.text(fmt(tr("Profile %s:"), m.islandList[f - 1].name.c_str()), ar.x, ty, hud_.smallPx(), ui::col::text);
            const char* names[3] = {tr("Economy"), tr("Expansion"), tr("Combat")};
            u8* axes[3] = {&pr.economy, &pr.expansion, &pr.combat};
            f32 x = ar.x + hud_.s(120);
            for (int k = 0; k < 3; ++k) {
                char id[24];
                std::snprintf(id, sizeof id, "ng-axis#%d", k);
                const f32 lw = hud_.textWidth(names[k], hud_.smallPx());
                hud_.text(names[k], x, ty, hud_.smallPx(), ui::col::textDim);
                x += lw + hud_.s(4);
                if (hud_.button(id, fmt("%u", *axes[k]), {x, ar.y + hud_.s(1), hud_.s(30), ar.h - hud_.s(2)})) *axes[k] = static_cast<u8>(*axes[k] % 3 + 1);
                if (k == 2) hud_.tooltip({{tr("Combat: no effect yet — stored and displayed only"), ui::Tone::Dim}});
                x += hud_.s(30) + hud_.s(10);
            }
            const sim::AiDef::Preset* pp = defs_.hasAi() ? defs_.ai().presetFor(pr) : nullptr;
            hud_.labelRow(pp ? fmt(tr("Preset %s"), trName(pp->name)) : std::string(tr("custom axes")), ui::col::textDim, hud_.smallPx());
        } else {
            hud_.row(26);
            hud_.labelRow(tr("Click an AI role to see its three axes here"), ui::col::textDim, hud_.smallPx());
        }
    }

    // Fusszeile
    hud_.beginContent({box.x + pad, bottom + hud_.s(8), w - 2 * pad, btnH});
    r = hud_.row(28);
    int opponents = 0, villages = 0;
    for (usize i = 0; i < draft_.role.size(); ++i) {
        const bool dorf = i < draft_.village.size() && draft_.village[i] != 0;
        opponents += draft_.role[i].economy != 0 && !dorf && static_cast<u8>(i + 1) != draft_.humanIsland;
        villages += dorf && static_cast<u8>(i + 1) != draft_.humanIsland;
    }
    hud_.text(fmt(tr("Opponents: %d · villages: %d · starting goods per party · human = party %u"), opponents, villages, localPlayer_), r.x, r.y + hud_.s(6), hud_.smallPx(), ui::col::textDim);
    const f32 bw = hud_.s(120);
    if (hud_.button("ng-back", tr("Back"), {r.right() - 2 * bw - hud_.s(8), r.y, bw, btnH})) screen_ = Screen::Menu;
    if (hud_.button("ng-start", tr("Start"), {r.right() - bw, r.y, bw, btnH}, !maps_.empty())) startMatch(draft_);
    hud_.endOverlay();
}

} // namespace neuland
