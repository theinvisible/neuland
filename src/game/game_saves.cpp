// Game: Spielstand-Panel (Speichern, Laden, Loeschen) (aus game_hud.cpp herausgeloest, Review 2026-09).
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

void Game::hudSavePanel() {
    // Stand-Infos lesen: nur wenn "schmutzig" (Panel geoeffnet, gespeichert, geloescht) — saveInfo dekodiert
    // die ganze CBOR-Payload, bei 512x512 Millisekunden je Datei (M18).
    if (slotInfoNext_ <= 0.0) {
        scanSaves();
        slotInfoNext_ = 1.0;
    }
    const ui::HudLayout& L = hud_.layout();
    const f32 pad = hud_.s(12), w = std::min(L.viewport.w - hud_.s(40), hud_.s(560));
    const f32 rowH = hud_.s(30);
    // Titel + 2 feste Staende + Trenner + Liste (scrollt) + Namenszeile + Schliessen
    const f32 listH = hud_.s(150);
    const f32 h = pad * 2 + hud_.s(28) + rowH * 2 + hud_.s(10) + listH + hud_.s(8) + rowH + hud_.s(8) + hud_.s(28);
    // Im Spiel unter der Top-Bar rechts; im Hauptmenue (M20) zentriert, dort gibt es keine Top-Bar
    const Rect box = screen_ == Screen::Game ? Rect{std::round(L.viewport.right() - w - hud_.s(8)), L.topBar.bottom() + hud_.s(6), w, h}
                                             : Rect{std::round((fbSize_.x - w) * 0.5f), std::round((fbSize_.y - h) * 0.5f), w, h};
    hud_.beginOverlay();
    hud_.panel(box);
    hud_.blockMouse(box);
    hud_.beginContent({box.x + pad, box.y + pad, w - 2 * pad, h - 2 * pad});
    Rect r = hud_.row(28);
    hud_.text(tr("Savegames"), r.x, r.y, hud_.titlePx(), ui::col::textTitle);
    const f32 bw = hud_.s(78), bgap = hud_.s(4), bh = hud_.s(24);

    // Eine Zeile: links Beschriftung, rechts Speichern/Laden (bzw. Laden/Löschen). `file` ohne Pfad.
    auto stateLines = [&](const data::SaveInfo& info, std::string& state, std::string& mapLine) {
        if (!info.exists) state = tr("empty");
        else if (info.error != data::LoadError::None) state = trName(data::loadErrorName(info.error));
        else {
            state = fmt(tr("Tick %llu · %s"), static_cast<unsigned long long>(info.tick), ui::clockText(info.tick).c_str());
            // Karte des Stands (M18, v6); aeltere Staende werden beim Laden migriert und sagen das vorher
            mapLine = fmt("%s %dx%d%s", trName(info.mapName), info.mapSize.x, info.mapSize.y,
                          info.version < data::kSaveVersion ? tr(" · will be migrated") : "");
        }
    };
    auto drawState = [&](Rect row, const data::SaveInfo& info, f32 x, f32 maxW) {
        std::string state, mapLine;
        stateLines(info, state, mapLine);
        const bool good = info.exists && info.error == data::LoadError::None;
        if (mapLine.empty()) {
            const f32 ty = row.y + std::round((row.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f);
            hud_.text(state, x, ty, hud_.smallPx(), good ? ui::col::textDim : ui::col::textWarn);
        } else { // zwei kleine Zeilen: Tick/Uhr und Karte
            const f32 lh = hud_.lineHeight(hud_.smallPx());
            const f32 y0 = row.y + std::round((row.h - 2.f * lh) * 0.5f);
            hud_.text(state, x, y0, hud_.smallPx(), ui::col::textDim);
            hud_.text(font_.ellipsize(mapLine, hud_.smallPx(), maxW), x, y0 + lh, hud_.smallPx(), ui::col::textDim);
        }
    };

    // --- Die zwei festen Staende ---
    for (usize i = 0; i < 2; ++i) {
        r = hud_.row(30);
        const data::SaveInfo& info = fixedInfo_[i];
        std::string label = tr(kFixedSlots[i].label);
        if (kFixedSlots[i].file == std::string(kAutosaveFile)) { // zeigt sein eingestelltes Intervall
            const int iv = settings_.gameplay.autosaveMinutes;
            label = iv > 0 ? fmt(tr("Autosave (every %d min)"), iv) : std::string(tr("Autosave (off)"));
        }
        hud_.text(label, r.x, r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f), hud_.bodyPx(), ui::col::text);
        drawState(r, info, r.x + hud_.s(170), r.w - hud_.s(170) - 2 * bw - bgap);
        char id[32];
        const f32 by = r.y + std::round((r.h - bh) * 0.5f);
        std::snprintf(id, sizeof id, "fix-save#%zu", i);
        if (hud_.button(id, tr("Save"), {r.right() - 2 * bw - bgap, by, bw, bh}, kFixedSlots[i].writable))
            requestSave(paths::save(kFixedSlots[i].file));
        std::snprintf(id, sizeof id, "fix-load#%zu", i);
        if (hud_.button(id, tr("Load"), {r.right() - bw, by, bw, bh}, info.exists && info.error == data::LoadError::None)) {
            if (loadFrom(paths::save(kFixedSlots[i].file))) showSaves_ = false;
        }
    }
    hud_.spacing(4);
    hud_.separator();

    // --- Freie Staende (M22): Liste mit Anzeigenamen, Laden und Loeschen ---
    const f32 listTop = hud_.cursorY();
    hud_.beginScroll("saves-list", {box.x + pad, listTop, w - 2 * pad, listH});
    if (saves_.empty()) hud_.labelRow(tr("no savegames of your own"), ui::col::textDim, hud_.smallPx());
    for (usize i = 0; i < saves_.size(); ++i) {
        const SaveEntry& e = saves_[i];
        r = hud_.row(30);
        const bool good = e.info.exists && e.info.error == data::LoadError::None;
        hud_.text(font_.ellipsize(e.label(), hud_.bodyPx(), hud_.s(160)), r.x,
                  r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f), hud_.bodyPx(), ui::col::text);
        drawState(r, e.info, r.x + hud_.s(170), r.w - hud_.s(170) - 2 * bw - bgap);
        char id[40];
        const f32 by = r.y + std::round((r.h - bh) * 0.5f);
        std::snprintf(id, sizeof id, "sv-load#%zu", i);
        if (hud_.button(id, tr("Load"), {r.right() - 2 * bw - bgap, by, bw, bh}, good)) {
            if (loadFrom(paths::save(e.file))) showSaves_ = false;
        }
        // Loeschen fragt nach: der zweite Klick auf dieselbe Zeile fuehrt aus.
        const bool asking = saveDeleteAsk_ == e.file;
        std::snprintf(id, sizeof id, "sv-del#%zu", i);
        if (hud_.button(id, asking ? tr("Sure?") : tr("Delete"), {r.right() - bw, by, bw, bh}, true, asking)) {
            if (asking) {
                std::error_code ec;
                const std::string p = paths::save(e.file);
                if (std::filesystem::remove(p, ec)) toast(fmt(tr("Deleted: %s"), e.label()));
                else toast(fmt(tr("Could not delete: %s"), e.file), true);
                saveDeleteAsk_.clear();
                slotInfoNext_ = 0.0; // Liste neu lesen
                break;               // saves_ ist ab hier veraltet
            }
            saveDeleteAsk_ = e.file;
        }
    }
    hud_.endScroll();

    // --- Neuer Stand: Name eintippen, Enter oder Knopf speichert ---
    hud_.beginContent({box.x + pad, listTop + listH + hud_.s(8), w - 2 * pad, rowH + hud_.s(8) + hud_.s(28)});
    r = hud_.row(30);
    const f32 saveW = hud_.s(110);
    const bool enter = hud_.textField("sv-name", {r.x, r.y + hud_.s(2), r.w - saveW - bgap, r.h - hud_.s(4)}, saveName_, 48, tr("Name of the savegame"));
    const bool named = !saveName_.empty();
    if (hud_.button("sv-new", tr("Save"), {r.right() - saveW, r.y + hud_.s(2), saveW, r.h - hud_.s(4)}, named) || (enter && named)) {
        // Dateiname aus dem Namen (ASCII, siehe data::saveSlug); Kollisionen bekommen -2, -3, ...
        const std::string slug = data::saveSlug(saveName_);
        std::string file = slug + ".sav";
        for (int n = 2; n < 100; ++n) {
            const bool taken = std::any_of(saves_.begin(), saves_.end(), [&](const SaveEntry& e) { return e.file == file && e.label() != saveName_; });
            if (!taken) break; // freier Name, oder genau der Stand, den wir ueberschreiben wollen
            file = slug + "-" + std::to_string(n) + ".sav";
        }
        requestSave(paths::save(file), saveName_);
        saveDeleteAsk_.clear();
    }
    hud_.spacing(8);
    r = hud_.row(28);
    if (hud_.button("saves-close", tr("Close"), {r.x + std::round((r.w - hud_.s(140)) * 0.5f), r.y, hud_.s(140), hud_.s(28)})) showSaves_ = false;
    hud_.endOverlay();
}

} // namespace neuland
