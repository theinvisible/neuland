// Game: Eingabe-Verteilung Welt/HUD (SDL-Ereignisse, Tasten, Maus) (aus game_hud.cpp herausgeloest, Review 2026-09).
#include "game/game.h"
#include "core/i18n.h"
#include "core/text_format.h"
#include "sim/roads.h"

#include "core/log.h"
#include "core/utf8.h"
#include "platform/paths.h"
#include "platform/web.h"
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

// --- Events -----------------------------------------------------------------------------------------------------

void Game::event(const SDL_Event& e) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool debugMouse = showDebug_ && io.WantCaptureMouse;
    switch (e.type) {
    case SDL_EVENT_LOCALE_CHANGED: languagePending_ = true; break; // only matters for "Automatic"
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_WINDOW_SHOWN:
        if constexpr (web::kWeb) onTabHidden(e.type == SDL_EVENT_WINDOW_HIDDEN);
        break;
    case SDL_EVENT_KEY_DOWN: {
        if (e.key.repeat) break;
        // F1/F2 und Esc bleiben fest verdrahtet: Entwicklerwerkzeuge bzw. die universelle Zurueck-Taste.
        if (e.key.key == SDLK_F1) { showDebug_ = !showDebug_; break; }
        if (showDebug_ && io.WantCaptureKeyboard) break; // Debug-Panel hat ein Textfeld o.ae. im Fokus
        // HUD zuerst (M22): Tab/Fokus, Space/Enter auf dem fokussierten Widget, Pfeile am Regler.
        // Nur was das HUD wirklich fuer sich beansprucht, verschwindet hier — sonst laufen die Hotkeys weiter.
        if (hud_.onKey(static_cast<u16>(e.key.scancode), e.key.key, (e.key.mod & SDL_KMOD_CTRL) != 0, (e.key.mod & SDL_KMOD_SHIFT) != 0)) break;
        // Erfassung fuer die Gruppe "Tasten": der naechste Tastendruck wird die neue Belegung.
        if (bindSlot_ >= 0) {
            if (e.key.key != SDLK_ESCAPE) {
                const u32 key = e.key.key == SDLK_BACKSPACE ? 0u : e.key.key; // Rueckschritt = freigeben
                keymap::bind(settings_.keys, bindSlot_, bindAction_, key);
                settingsDirty_ = true;
            }
            bindSlot_ = -1;
            break;
        }
        // Ein Textfeld im Fokus schluckt alles ausser den F-Tasten: sonst wuerde "Bäckerei" tippen
        // das halbe Spiel bedienen (n = naechste Insel, x = abreissen, o = Einstellungen).
        if (hud_.wantsTextInput() && !(e.key.key >= SDLK_F1 && e.key.key <= SDLK_F12)) break;
        const keymap::Action act = keymap::actionFor(settings_.keys, e.key.key);
        // Im Menue (M20) gelten nur Esc, Hilfe, Optionen und Schnellladen — keine Kamera-, Bau- oder Schiffstasten
        if (screen_ != Screen::Game && e.key.key != SDLK_ESCAPE && act != keymap::Action::Help &&
            act != keymap::Action::Settings && act != keymap::Action::QuickLoad)
            break;
        if (e.key.key == SDLK_ESCAPE) {
            // Erst die schwebenden Fenster, dann Baumodus, dann Auswahl, dann ins Hauptmenue (M20; beenden nur dort).
            if (showHelp_ || showSaves_ || showSettings_) closeOverlays();
            else if (screen_ == Screen::NewGame) screen_ = Screen::Menu;
            else if (screen_ == Screen::Menu) resumeGame();
            else if (buildMode_.active()) buildMode_.cancel();
            else if (selected_ != 0 || selectedShip_ != 0) clearSelection();
            else openMenu();
            break;
        }
        if (!web::kWeb && e.key.key == SDLK_F2) { // Atlas-/Font-Dump: Entwicklerwerkzeug, nicht belegbar
            const std::string p = paths::cache("atlas_dump.png");
            log::info("atlas dump -> {} ({})", p, sprites_.dumpAtlas(0, p) ? "ok" : "fehlgeschlagen");
            const std::string q = paths::cache("font_dump.png");
            log::info("font dump -> {} ({})", q, font_.dumpPage(0, q) ? "ok" : "fehlgeschlagen");
            break;
        }
        const f32 ts = sim_.timeScale();
        // Seit M22 laeuft alles Belegbare ueber die Keymap (platform/keymap.h) statt ueber feste Keycodes.
        switch (act) {
        case keymap::Action::QuickSave: quickSave(); break;
        case keymap::Action::QuickLoad: quickLoad(); break;
        case keymap::Action::Saves: {
            const bool open = !showSaves_;
            closeOverlays();
            showSaves_ = open;
            slotInfoNext_ = 0.0;
            break;
        }
        case keymap::Action::Help: {
            const bool open = !showHelp_;
            closeOverlays();
            showHelp_ = open;
            break;
        }
        case keymap::Action::Settings: {
            const bool open = !showSettings_;
            closeOverlays();
            showSettings_ = open;
            break;
        }
        case keymap::Action::NextShip: selectNextShip(); break;
        case keymap::Action::NextIsland: focusNextIsland(); break;
        case keymap::Action::Demolish: buildMode_.demolishMode(); tab_ = Tab::Build; break;
        case keymap::Action::Pause: setTimeScale(ts == 0.f ? resumeSpeed_ : 0.f); break; // Weiter = zuletzt gewaehltes Tempo
        case keymap::Action::Faster: setTimeScale(ts <= 0.f ? 1.f : (ts < 2.f ? 2.f : 4.f)); break;
        case keymap::Action::Slower: setTimeScale(ts > 2.f ? 2.f : (ts > 1.f ? 1.f : ts)); break;
        case keymap::Action::ZoomIn:
        case keymap::Action::ZoomOut: {
            const bool in = act == keymap::Action::ZoomIn;
            s3_.cam.zoomAt(in ? 0.8f : 1.25f, viewCenterPx(), static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight));
            break;
        }
        case keymap::Action::RotateLeft: rotateView(-1); break;  // Ansicht um ein Viertel drehen, reine Ansicht
        case keymap::Action::RotateRight: rotateView(+1); break;
        case keymap::Action::BuildRotateLeft: rotateBuild(-1); break;  // Gebaeude-Drehung (M23.5), Sim-Zustand
        case keymap::Action::BuildRotateRight: rotateBuild(+1); break;
        case keymap::Action::Build1: case keymap::Action::Build2: case keymap::Action::Build3:
        case keymap::Action::Build4: case keymap::Action::Build5: case keymap::Action::Build6:
        case keymap::Action::Build7: case keymap::Action::Build8: case keymap::Action::Build9: {
            // Keys 1..9 pick from the open group of the build menu (Devlog 098)
            const std::vector<std::vector<u16>> groups = BuildMode::menuGroups(defs_);
            const usize idx = static_cast<usize>(act) - static_cast<usize>(keymap::Action::Build1);
            const usize g = static_cast<usize>(std::max(0, buildGroup_));
            if (g < groups.size() && idx < groups[g].size()) { selectBuild(groups[g][idx]); tab_ = Tab::Build; }
            break;
        }
        default: break; // Kameratasten werden gehalten abgefragt (Game::frame), nicht als Flanke
        }
        break;
    }
    case SDL_EVENT_TEXT_INPUT: // fertige UTF-8-Stuecke (auch aus einer IME) fuer das fokussierte Textfeld
        hud_.onText(e.text.text);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        mousePx_ = mouseToPixels(e.motion.x, e.motion.y);
        hud_.onMotion(mousePx_);
        if (dragging_) {
            const Vec2 d = mouseToPixels(e.motion.xrel, e.motion.yrel);
            const f32 vw = static_cast<f32>(app_->stats().pixelWidth), vh = static_cast<f32>(app_->stats().pixelHeight);
            if (s3_.orbiting) { // drehen/neigen um die Mitte des freien Viewports: die Szene folgt der Maus
                const f32 k = 0.006f / std::max(0.5f, app_->stats().pixelDensity);
                s3_.cam.orbit(d.x * k, d.y * k, viewCenterPx(), vw, vh);
                s3_.turning = false; // freies Drehen bricht ein laufendes Q/E-Drehen ab
            } else if (s3_.grabbed) { // schieben: der gegriffene Bodenpunkt bleibt unter der Maus
                s3_.cam.placeUnder(s3_.grabTile, mousePx_, vw, vh);
            }
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        const int btn = e.button.button == SDL_BUTTON_LEFT ? 0 : (e.button.button == SDL_BUTTON_MIDDLE ? 1 : 2);
        if (hud_.onMouseDown(btn, mousePx_)) break; // HUD hat die Taste (bis zum Loslassen)
        if (debugMouse || screen_ != Screen::Game) break;
        if (e.button.button == SDL_BUTTON_LEFT) buildMode_.leftDown(hoveredTile(), defs_.buildingDefs());
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) {
            dragging_ = true;
            rmbDownPx_ = mousePx_;
            // Mittlere Taste dreht und neigt; ohne Mausrad-Taste (Notebook) geht dasselbe mit Strg + rechts.
            s3_.orbiting = e.button.button == SDL_BUTTON_MIDDLE || (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
            s3_.grabbed = !s3_.orbiting && s3_.cam.groundHit(mousePx_, static_cast<f32>(app_->stats().pixelWidth),
                                                             static_cast<f32>(app_->stats().pixelHeight), s3_.grabTile);
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        const int btn = e.button.button == SDL_BUTTON_LEFT ? 0 : (e.button.button == SDL_BUTTON_MIDDLE ? 1 : 2);
        if (hud_.onMouseUp(btn, mousePx_)) break; // Druck lag auf dem HUD
        // Wie beim Druecken: ausserhalb des Spiels (Haupt-/Pausenmenue) gehoert die Welt dahinter nicht zur Bedienung —
        // sonst waehlte ein Klick neben die Menuebox Gebaeude oder Schiffe hinter dem Menue aus.
        if (screen_ != Screen::Game) {
            dragging_ = false;
            s3_.orbiting = s3_.grabbed = false;
            break;
        }
        const bool onUi = hud_.contains(mousePx_) || debugMouse;
        if (e.button.button == SDL_BUTTON_LEFT) {
            if (!onUi) hud_.clearFocus(); // Klick in die Welt gibt den HUD-Fokus frei (M22) — sonst blieben die Pfeiltasten am Regler
            const IVec2 t = onUi ? IVec2{-1, -1} : hoveredTile();
            if (buildMode_.active() && onUi) {
                // Bau-Drag, der ueber dem HUD endet, setzt nichts. leftUp mit (-1,-1) reichte dafuer nicht: das heisst
                // dort "ausserhalb der Karte", und die bis dahin gesammelte Strasse/Felder wurden trotzdem gebaut.
                buildMode_.abortDrag();
            } else if (buildMode_.active()) {
                const usize before = commands_.size();
                // Abriss zielt auf das Modell (Devlog 038), alle anderen Modi auf die Bodenkachel.
                const IVec2 pick = (!onUi && buildMode_.mode() == BuildMode::Mode::Demolish) ? pickedOrigin(pickBuilding(mousePx_))
                                                                                            : IVec2{-1, -1};
                buildMode_.leftUp(t, pick, snap(), defs_.buildingDefs(), commands_);
                buildFeedback(before);
            } else if (!onUi) {
                // Schiff und Gebaeude werden beide gegen den Mausstrahl getestet; wer naeher an der Kamera liegt,
                // gewinnt. Der Gleichstand gehoert dem Schiff (>=) — kein Randfall, sondern der Normalfall am
                // Anleger: der steht 1x1 auf Wasser und blockiert die Navigation nicht, das Schiff haelt auf
                // derselben Kachel. Strasse/frei hebt die Auswahl auf.
                f32 shipDepth = 0.f, buildingDepth = 0.f;
                const u16 ship = pickShip(mousePx_, &shipDepth);
                const sim::BuildingHandle hit = pickBuilding(mousePx_, &buildingDepth);
                if (ship && (!hit || shipDepth >= buildingDepth)) {
                    selectedShip_ = ship;
                    selected_ = 0;
                    showInfoTab();
                } else if (hit) {
                    selectedShip_ = 0;
                    selectBuilding(hit);
                    if (selected_) showInfoTab();
                    else clearSelection();
                } else if (t.x >= 0) {
                    selectedShip_ = 0;
                    selectTile(t); // Rueckfall: Boden-Raute (Strasse, freies Tile) — hebt die Auswahl auf
                    if (selected_) showInfoTab();
                    else clearSelection();
                }
            }
        }
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) {
            dragging_ = false;
            s3_.orbiting = s3_.grabbed = false;
            // Rechtsklick ohne Bewegung (Drag bleibt Kamera-Pan): Baumodus abbrechen; sonst ausgewaehltes Schiff zum
            // Tile schicken (Land -> naechstes Wasser, eigenes Tile = Stopp); sonst Auswahl aufheben
            if (e.button.button == SDL_BUTTON_RIGHT && !onUi && length(mousePx_ - rmbDownPx_) < 4.f * app_->stats().pixelDensity) {
                const IVec2 t = hoveredTile();
                if (buildMode_.active()) buildMode_.cancel();
                else if (selectedShip_ != 0 && t.x >= 0) orderShip(t);
                else clearSelection();
            }
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        if (hud_.onWheel(e.wheel.y, mousePx_)) break;
        if (debugMouse || screen_ != Screen::Game) break;
        const int dir = e.wheel.y > 0 ? 1 : (e.wheel.y < 0 ? -1 : 0);
        if (dir != 0) // stufenlos, der Bodenpunkt unter der Maus bleibt stehen
            s3_.cam.zoomAt(dir > 0 ? 0.87f : 1.f / 0.87f, mousePx_, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight));
        break;
    }
    default:
        break;
    }
}

} // namespace neuland
