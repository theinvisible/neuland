// Game: Einstellungen-Fenster (Allgemein, Anzeige, Tasten) und Ton-Panel (aus game_hud.cpp herausgeloest, Review 2026-09).
#include "game/game.h"
#include "game/game_fmt.h"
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

using game_detail::fmt;
// Einstellungen-Fenster (O): zentriert im freien Viewport, links die Gruppen, rechts deren Werte.
// Feste Groesse statt aufsummierter Hoehe — der rechte Inhalt wechselt je Gruppe.
void Game::hudSettingsPanel() {
    const ui::HudLayout& L = hud_.layout();
    // Im Spiel im freien Viewport zentriert; im Hauptmenue (M20, keine Seitenleiste) im ganzen Fenster
    const Rect area = screen_ == Screen::Game ? L.viewport : Rect{0.f, 0.f, fbSize_.x, fbSize_.y};
    const f32 pad = hud_.s(12);
    const f32 w = std::min(area.w - hud_.s(40), hud_.s(620));
    // 520: die Gruppe "Anzeige" ist seit GPU- und (unter Linux) Videotreiber-Wahl die laengste.
    // Aufloesung und Treiber stecken je in einem Dropdown, sonst waeren es acht Zeilen allein dafuer.
    // Ein Scrollbereich geht dort nicht — seine Schere wuerde die aufgeklappten Listen abschneiden.
    const f32 h = std::min(area.h - hud_.s(40), hud_.s(520));
    if (w <= hud_.s(200) || h <= hud_.s(160)) return; // Fenster zu klein zum Anzeigen
    const Rect box{std::round(area.x + (area.w - w) * 0.5f), std::round(area.y + (area.h - h) * 0.5f), w, h};
    hud_.beginOverlay();
    hud_.panel(box);
    hud_.blockMouse(box);

    const f32 btnH = hud_.s(28);
    hud_.beginContent({box.x + pad, box.y + pad, w - 2 * pad, h - 2 * pad});
    Rect r = hud_.row(28);
    hud_.text("Einstellungen", r.x, r.y, hud_.titlePx(), ui::col::textTitle);

    // Zwei Spalten zwischen Titel und Schliessen-Zeile
    const f32 top = hud_.cursorY() + hud_.s(6);
    const f32 bottom = box.bottom() - pad - btnH - hud_.s(8);
    const ui::Panes p = ui::splitPanes({box.x + pad, top, w - 2 * pad, std::max(0.f, bottom - top)}, hud_.s(150), hud_.s(12));

    // Links: Gruppenliste
    static const char* const kGroups[] = {"Allgemein", "Anzeige", "Grafik", "Tasten", "Sound"};
    static_assert(std::size(kGroups) == static_cast<usize>(SettingsGroup::Count), "kGroups und SettingsGroup auseinander");
    hud_.inset(p.left);
    // Scrollbereich um die Gruppen (M22): bei zwei Gruppen war er unnoetig, ab "Anzeige"/"Tasten" nicht mehr.
    hud_.beginScroll("set-grp", {p.left.x + hud_.s(6), p.left.y + hud_.s(6), p.left.w - hud_.s(12), p.left.h - hud_.s(12)});
    for (int g = 0; g < static_cast<int>(SettingsGroup::Count); ++g) {
        char id[24];
        std::snprintf(id, sizeof id, "set-grp#%d", g);
        if (hud_.selectableRow(id, hud_.row(26), kGroups[g], static_cast<int>(settingsGroup_) == g))
            settingsGroup_ = static_cast<SettingsGroup>(g);
    }
    hud_.endScroll();

    // Rechts: Werte der gewaehlten Gruppe
    hud_.inset(p.right);
    hud_.beginContent({p.right.x + hud_.s(10), p.right.y + hud_.s(8), p.right.w - hud_.s(20), p.right.h - hud_.s(16)});
    switch (settingsGroup_) {
    case SettingsGroup::General: hudSettingsGeneral(); break;
    case SettingsGroup::Display: hudSettingsDisplay(); break;
    case SettingsGroup::Graphics: hudSettingsGraphics(); break;
    case SettingsGroup::Keys: hudSettingsKeys(); break;
    case SettingsGroup::Sound: hudAudioPanel(); break;
    default: break;
    }

    hud_.beginContent({box.x + pad, bottom + hud_.s(8), w - 2 * pad, btnH});
    r = hud_.row(28);
    if (hud_.button("set-close", "Schließen", {r.x + std::round((r.w - hud_.s(140)) * 0.5f), r.y, hud_.s(140), btnH})) showSettings_ = false;
    hud_.endOverlay();
}

// Gruppe "Allgemein". Werte wirken sofort; settings.json wird erst im naechsten frame()
// geschrieben (settingsDirty_), damit ein Zug am Regler nicht jede Bewegung auf die Platte legt.
void Game::hudSettingsGeneral() {
    settings::Gameplay& g = settings_.gameplay;
    const u32 body = hud_.bodyPx(), small = hud_.smallPx();
    const f32 labelW = hud_.s(120), valueW = hud_.s(90);
    bool changed = false;

    // Eine Zeile: Label links, Regler in der Mitte, Wert rechts.
    auto sliderRow = [&](const char* id, const char* label, int& value, int min, int max, int step, const std::string& text) {
        const Rect r = hud_.row(30);
        const f32 ty = r.y + std::round((r.h - hud_.lineHeight(body)) * 0.5f);
        hud_.text(label, r.x, ty, body, ui::col::text);
        const f32 sx = r.x + labelW, sw = std::max(hud_.s(40), r.w - labelW - valueW);
        if (hud_.sliderInt(id, {sx, r.y, sw, r.h}, value, min, max, step)) changed = true;
        hud_.text(text, sx + sw + hud_.s(10), ty, small, ui::col::textDim);
    };

    // Autosave laeuft ueber den Stufen-Index, damit der Regler nur sinnvolle Werte trifft.
    int idx = settings::autosaveIndex(g.autosaveMinutes);
    const int shown = settings::autosaveMinutes(idx);
    sliderRow("set-autosave", "Autosave", idx, 0, settings::kAutosaveStepCount - 1, 1,
              shown > 0 ? fmt("alle %d min", shown) : std::string("aus"));
    g.autosaveMinutes = settings::autosaveMinutes(idx);
    // Die Schwelle prueft die Sim (der Main-Thread sieht nicht mehr jeden Tick, `tick % n == 0` waere
    // sonst ueberspringbar).
    sim_.setAutosaveTicks(static_cast<u64>(std::max(0, g.autosaveMinutes)) * sim::kTicksPerMinute);

    {
        const Rect r = hud_.row(30);
        const f32 ty = r.y + std::round((r.h - hud_.lineHeight(body)) * 0.5f);
        // Echte Checkbox seit M22 (vorher ein Knopf mit Textwechsel An/Aus)
        if (hud_.checkbox("set-edge", {r.x, r.y, labelW + hud_.s(70), r.h}, "Rand-Scrollen", g.edgeScroll)) changed = true;
        hud_.text("Maus am Bildrand bewegt die Kamera", r.x + labelW + hud_.s(80), ty, small, ui::col::textDim);
    }

    sliderRow("set-speed", "Scrolltempo", g.scrollSpeed, settings::kScrollSpeedMin, settings::kScrollSpeedMax,
              settings::kScrollSpeedStep, fmt("%d px/s", g.scrollSpeed));

    // 0 = der Anzeige folgen; der Regler beginnt eine Stufe unter dem Minimum.
    int uiPct = g.uiScalePct == 0 ? settings::kUiScaleMin - settings::kUiScaleStep : g.uiScalePct;
    sliderRow("set-uiscale", "HUD-Größe", uiPct, settings::kUiScaleMin - settings::kUiScaleStep, settings::kUiScaleMax,
              settings::kUiScaleStep, uiPct < settings::kUiScaleMin ? std::string("Automatik") : fmt("%d %%", uiPct));
    g.uiScalePct = uiPct < settings::kUiScaleMin ? 0 : uiPct;
    if (opts_.uiScale > 0.f) hud_.text("(--uiscale gesetzt, überschreibt dies)", hud_.content().x, hud_.row(18).y, small, ui::col::textWarn);

    if (changed) settingsDirty_ = true;
}

// Fenstergroesse und Vollbild auf das laufende Fenster anwenden (M22): wirkt sofort. VSync wird nur
// vorgemerkt — siehe unten. Beim naechsten Start liest main.cpp alle drei Werte, bevor das Fenster entsteht.
void Game::applyDisplaySettings() {
    const settings::Display& d = settings_.display;
    SDL_Window* win = app_->window();
    const bool isFull = (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;
    if (d.fullscreen != isFull) SDL_SetWindowFullscreen(win, d.fullscreen);
    if (!d.fullscreen) { // im Vollbild bestimmt der Bildschirm die Groesse
        int w = 0, h = 0;
        SDL_GetWindowSize(win, &w, &h);
        if (w != d.width || h != d.height) SDL_SetWindowSize(win, d.width, d.height);
    }
    // VSync: nur vormerken. Diese Funktion laeuft aus buildHud() in prepare(), also mit geholter
    // Swapchain-Textur — ein Swapchain-Umbau jetzt zerstoerte das Bild unter dem offenen Render-Pass.
    // frame() schaltet vor dem naechsten GPU-Frame um (Devlog 048). Auf D3D12 geht es gar nicht
    // (gfx/gpu_device.cpp); dort bleibt der Wert gespeichert und main.cpp wendet ihn beim Start an.
    if (d.vsync != app_->gpu().vsync() && app_->gpu().canSwitchVsyncLive()) vsyncPending_ = true;
}

// Gruppe "Anzeige" (M22): feste Auflösungsliste, Vollbild und VSync. Groesse und Vollbild wirken sofort,
// VSync auf Vulkan ebenfalls (verzoegert um einen Frame), auf D3D12 erst beim naechsten Start.
void Game::hudSettingsDisplay() {
    settings::Display& d = settings_.display;
    const u32 small = hud_.smallPx();
    bool changed = false;

    // Kein beginScroll hier: die aufgeklappte Liste des Dropdowns wuerde an dessen Schere abgeschnitten.
    hud_.labelRow("Fenstergröße", ui::col::textDim, small);
    // Aktuelle Groesse anzeigen, auch wenn sie (per --size oder gezogenem Fenster) nicht in der Liste steht
    int curW = 0, curH = 0;
    SDL_GetWindowSize(app_->window(), &curW, &curH);
    static std::vector<std::string> resNames; // Beschriftungen wechseln nie — einmal aufbauen reicht
    if (resNames.empty())
        for (int i = 0; i < settings::kWindowSizeCount; ++i)
            resNames.push_back(fmt("%d x %d", settings::kWindowSizes[i].x, settings::kWindowSizes[i].y));
    int resIdx = -1;
    for (int i = 0; i < settings::kWindowSizeCount; ++i)
        if (curW == settings::kWindowSizes[i].x && curH == settings::kWindowSizes[i].y) resIdx = i;
    // Im Vollbild ist die Wahl gesperrt statt wirkungslos. Steht die laufende Groesse nicht in der Liste
    // (--size, von Hand gezogenes Fenster), zeigt sie der Platzhalter.
    if (hud_.combo("set-res", hud_.row(26), resNames, resIdx, fmt("%d x %d", curW, curH), !d.fullscreen)) {
        d.width = settings::kWindowSizes[resIdx].x;
        d.height = settings::kWindowSizes[resIdx].y;
        changed = true;
    }
    if (d.fullscreen) hud_.labelRow("(im Vollbild bestimmt der Bildschirm die Größe)", ui::col::textDim, small);
    hud_.spacing(6);

    if (hud_.checkbox("set-full", hud_.row(26), "Vollbild", d.fullscreen)) changed = true;
    if (hud_.checkbox("set-vsync", hud_.row(26), "VSync", d.vsync)) changed = true;
    if (app_->gpu().canSwitchVsyncLive()) {
        hud_.labelRow("VSync aus = mehr fps, dafür sichtbares Tearing — wirkt sofort", ui::col::textDim, small);
    } else {
        hud_.labelRow("VSync aus = mehr fps, dafür sichtbares Tearing", ui::col::textDim, small);
        if (d.vsync != app_->gpu().vsync())
            hud_.labelRow("VSync wirkt nach dem Neustart (Direct3D 12 lässt keine neue Swapchain im Betrieb zu)",
                          ui::col::textWarn, small);
    }
    hud_.spacing(6);

    // Grafikkarte: nur bei Hybrid-Grafik interessant, darum mit der laufenden GPU danebengeschrieben.
    // Wie VSync eine Start-Einstellung — das GPU-Gerät entsteht einmal beim Start (gfx/gpu_device.cpp).
    hud_.labelRow("Grafikkarte", ui::col::textDim, small);
    if (hud_.checkbox("set-lowpower", hud_.row(26), "Integrierte GPU bevorzugen", d.preferLowPowerGpu)) changed = true;
    hud_.labelRow(fmt("aktuell: %s (%s)", app_->gpu().deviceName(), app_->gpu().driver()), ui::col::textDim, small);
    hud_.labelRow("Hängt der Bildschirm an der integrierten GPU, ist sie oft die schnellere Wahl",
                  ui::col::textDim, small);
    if (d.preferLowPowerGpu != app_->gpu().preferLowPower())
        hud_.labelRow("Die GPU-Wahl wirkt nach dem Neustart", ui::col::textWarn, small);

#ifdef __linux__
    // Videotreiber (M23): unter KWin/Wayland bricht das Vollbild auf Hybrid-Notebooks ein, XWayland nicht.
    // Nur Linux — anderswo gibt es die Wahl nicht. Strengste Start-Einstellung: SDL legt den Treiber beim
    // ersten SDL_Init(SDL_INIT_VIDEO) fest, ein Wechsel braucht einen neuen Prozess (main.cpp).
    hud_.spacing(6);
    hud_.labelRow("Videotreiber", ui::col::textDim, small);
    static std::vector<std::string> drvLabels; // Beschriftungen wechseln nie
    static std::vector<std::string> drvValues;
    if (drvLabels.empty()) {
        for (const settings::VideoDriverOption& o : settings::kVideoDrivers) {
            // Nur anbieten, was in dieses SDL einkompiliert ist. Die beiden Funktionen brauchen kein
            // initialisiertes SDL, sie laufen die statische Backend-Liste ab. "Automatik" gilt immer.
            bool have = *o.value == '\0';
            for (int i = 0; !have && i < SDL_GetNumVideoDrivers(); ++i)
                have = SDL_strcmp(SDL_GetVideoDriver(i), o.value) == 0;
            if (!have) continue;
            drvLabels.emplace_back(o.label);
            drvValues.emplace_back(o.value);
        }
    }
    int drvIdx = 0;
    for (usize i = 0; i < drvValues.size(); ++i)
        if (drvValues[i] == d.videoDriver) drvIdx = static_cast<int>(i);
    if (hud_.combo("set-vdrv", hud_.row(26), drvLabels, drvIdx)) {
        d.videoDriver = drvValues[static_cast<usize>(drvIdx)];
        restartAsk_ = false; // andere Wahl: Rueckfrage von vorn
        changed = true;
    }
    if (const char* cur = SDL_GetCurrentVideoDriver()) hud_.labelRow(fmt("aktuell: %s", cur), ui::col::textDim, small);
    if (d.videoDriver != videoDriverAtStart_) {
        hud_.labelRow("Wirkt nach einem Neustart des Spiels", ui::col::textWarn, small);
        // Zweiter Klick fuehrt aus (Muster vom Loeschen im Spielstand-Panel): der Knopf sitzt zwischen
        // Auswahlfeldern, an denen man beim Stoebern vorbeiklickt, und ein Fehlklick kostet die Partie.
        const Rect r = hud_.row(28);
        if (hud_.button("set-restart", restartAsk_ ? "Sicher? Ungesicherter Stand geht verloren" : "Jetzt neu starten",
                        {r.x, r.y, std::min(r.w, hud_.s(320)), r.h}, true, restartAsk_)) {
            if (restartAsk_) {
                restartRequested_ = true;
                app_->requestQuit(); // main.cpp fuehrt den Neustart nach dem Herunterfahren aus
            }
            restartAsk_ = true;
        }
    } else {
        restartAsk_ = false;
    }
#endif

    if (changed) {
        applyDisplaySettings();
        settingsDirty_ = true;
    }
}

// Gruppe "Grafik" (Devlog 057): Schatten, Kantenglättung, Texturen. Alles wirkt sofort — vorgemerkt wie VSync
// (graphicsPending_) und in frame() vor dem GPU-Frame angewandt, weil diese Funktion mit offenem Render-Pass läuft.
void Game::hudSettingsGraphics() {
    settings::Graphics& g = settings_.graphics;
    const u32 small = hud_.smallPx();
    const gfx::GpuDevice& gpu = app_->gpu();
    bool changed = false;
    // Kein beginScroll hier: die aufgeklappten Listen würden an dessen Schere abgeschnitten (wie in "Anzeige").

    hud_.labelRow("Schatten", ui::col::textDim, small);
    static const std::vector<std::string> shadowNames = {"Aus", "Mittel", "Hoch"};
    static_assert(settings::kShadowSizeCount == 3, "shadowNames und kShadowSizes auseinander");
    int si = settings::shadowIndex(g.shadowSize);
    if (hud_.combo("set-shadow", hud_.row(26), shadowNames, si, {}, !opts_.shadowsGiven)) {
        g.shadowSize = settings::shadowSizeAt(si);
        changed = true;
    }
    if (opts_.shadowsGiven) hud_.labelRow("(--shadows gesetzt, überschreibt dies)", ui::col::textWarn, small);
    else hud_.labelRow("Mittel = weichere Kanten, ein Viertel des Speichers — für schwächere Grafikkarten", ui::col::textDim, small);
    hud_.spacing(6);

    // Kantenglättung: nur die Stufen, die diese Grafikkarte für Farb- und Tiefenziel kann.
    hud_.labelRow("Kantenglättung", ui::col::textDim, small);
    static std::vector<std::string> msaaNames; // hängt an der Grafikkarte, und die wechselt im Lauf nicht
    static std::vector<int> msaaValues;
    if (msaaNames.empty())
        for (const int n : settings::kMsaaSteps) {
            if (!gpu.supportsSceneMsaa(n)) continue;
            msaaNames.push_back(n == 1 ? std::string("Aus") : fmt("%d-fach", n));
            msaaValues.push_back(n);
        }
    // Gezeigt wird die größte verfügbare Stufe, die nicht über der gewählten liegt — genau die wendet initScene an.
    int mi = 0;
    for (usize i = 0; i < msaaValues.size(); ++i)
        if (msaaValues[i] <= g.msaa) mi = static_cast<int>(i);
    if (hud_.combo("set-msaa", hud_.row(26), msaaNames, mi, {}, !opts_.msaaGiven)) {
        g.msaa = msaaValues[static_cast<usize>(mi)];
        changed = true;
    }
    if (opts_.msaaGiven) hud_.labelRow("(--msaa gesetzt, überschreibt dies)", ui::col::textWarn, small);
    else hud_.labelRow("glättet die Kanten der Gebäude und des Geländes; höhere Stufen kosten Bildrate", ui::col::textDim, small);
    hud_.spacing(6);

    if (hud_.checkbox("set-tex", hud_.row(26), "Texturen", g.textures)) changed = true;
    hud_.labelRow("Mauerwerk, Schindeln, Pflaster, Struktur im Boden — aus: nur die Farben", ui::col::textDim, small);

    if (changed) {
        graphicsPending_ = true;
        settingsDirty_ = true;
    }
}

// Gruppe "Tasten" (M22): je Aktion zwei Knöpfe (Primär / Alternative). Ein Klick schaltet in die
// Erfassung — den nächsten Tastendruck fängt Game::event ab (bindSlot_) und bindet ihn.
void Game::hudSettingsKeys() {
    const u32 small = hud_.smallPx();
    const Rect area = hud_.content();
    const f32 bw = hud_.s(96), bgap = hud_.s(4), labelW = area.w - 2 * bw - bgap;
    // Platz unten für die Hinweiszeile und "Standard wiederherstellen"
    const f32 footer = hud_.s(52);
    hud_.beginScroll("set-keys", {area.x, area.y, area.w, std::max(hud_.s(40), area.h - footer)});
    for (usize i = 0; i < keymap::kActionCount; ++i) {
        const keymap::Action a = static_cast<keymap::Action>(i);
        const Rect r = hud_.row(26);
        hud_.text(keymap::actionLabel(a), r.x, r.y + std::round((r.h - hud_.lineHeight(small)) * 0.5f), small, ui::col::text);
        for (int slot = 0; slot < keymap::kSlots; ++slot) {
            const u32 key = settings_.keys.at(slot, a);
            const bool capturing = bindSlot_ == slot && bindAction_ == a;
            // Doppelt belegt? Dann in Warnfarbe zeigen, damit man es sieht, ohne zu klicken
            const bool clash = key != 0 && !keymap::conflicts(settings_.keys, key, a).empty();
            char id[32];
            std::snprintf(id, sizeof id, "key#%zu-%d", i, slot);
            const std::string label = capturing ? "Taste ..." : (key == 0 ? "–" : keymap::keyName(key));
            const Rect br{r.x + labelW + static_cast<f32>(slot) * (bw + bgap), r.y + hud_.s(1), bw, r.h - hud_.s(2)};
            if (hud_.button(id, label, br, true, capturing || clash)) {
                bindSlot_ = slot;
                bindAction_ = a;
            }
            if (clash) hud_.tooltip({{"doppelt belegt — die letzte Zuweisung gewinnt", ui::Tone::Warn}});
        }
    }
    hud_.endScroll();
    hud_.beginContent({area.x, area.bottom() - footer + hud_.s(4), area.w, footer});
    hud_.labelRow(bindSlot_ >= 0 ? "Taste drücken · Esc bricht ab · Rückschritt gibt frei"
                                 : "Klick auf eine Taste zum Umbelegen · Esc und F1/F2 sind fest",
                  bindSlot_ >= 0 ? ui::col::textTitle : ui::col::textDim, small);
    const Rect r = hud_.row(24);
    if (hud_.button("keys-reset", "Standard wiederherstellen", {r.x, r.y, hud_.s(200), r.h})) {
        settings_.keys = keymap::defaults();
        bindSlot_ = -1;
        settingsDirty_ = true;
    }
}

// Ton-Regler im Spielstand-Panel. Muss innerhalb eines beginContent-Blocks laufen.
// Die Werte gehen sofort an den Mixer; geschrieben wird settings.json erst im naechsten
// frame() (settingsDirty_), damit ein Zug am Regler nicht jede Bewegung auf die Platte legt.
void Game::hudAudioPanel() {
    const bool on = audio_.ready();
    Rect r{};
    // Die Gruppe heisst schon "Sound", darum keine eigene Ueberschrift — nur der Hinweis, falls stumm.
    if (!on) hud_.text("kein Ausgabegerät oder --nosound", hud_.content().x, hud_.row(22).y, hud_.smallPx(), ui::col::textWarn);

    struct Row {
        const char* id;
        const char* label;
        f32* value;
    };
    audio::Volumes v = audio_.volumes();
    const Row rows[4] = {{"vol-master", "Gesamt", &v.master},
                         {"vol-music", "Musik", &v.music},
                         {"vol-amb", "Ambiente", &v.ambience},
                         {"vol-sfx", "Effekte", &v.sfx}};
    bool changed = false;
    for (const Row& row : rows) {
        r = hud_.row(30);
        const f32 ty = r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f);
        hud_.text(row.label, r.x, ty, hud_.bodyPx(), on ? ui::col::text : ui::col::textDim);
        int pct = static_cast<int>(std::lround(*row.value * 100.f));
        // Gleiche Spaltenmasse wie in hudSettingsGeneral, damit beide Gruppen fluchten.
        const f32 sx = r.x + hud_.s(120), sw = std::max(hud_.s(40), r.w - hud_.s(120) - hud_.s(90));
        if (on && hud_.sliderInt(row.id, {sx, r.y, sw, r.h}, pct, 0, 100, 5)) changed = true;
        *row.value = static_cast<f32>(pct) / 100.f;
        hud_.text(fmt("%d%%", pct), sx + sw + hud_.s(10), ty, hud_.smallPx(), ui::col::textDim);
    }
    if (!on) return;
    // Waehrend des Ziehens sofort hoerbar, gespeichert wird beim Loslassen.
    audio_.setVolumes(v);
    settings_.volumes = v;
    if (changed) settingsDirty_ = true;
}

} // namespace neuland
