// Game: HUD (Top-Bar + Seitenleiste auf dem SpriteBatch), Eingabe-Verteilung Welt/HUD, Debug-Panel (F1).
#include "game/game.h"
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
#include <cstdarg>
#include <cstdio>
#include <filesystem>

namespace anno {

namespace {
std::string fmt(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}
constexpr f32 kToastSeconds = 3.0f;
// Ausrichtung eines Gebaeudes in Worten (M23.5). rot 0 = wie gezeichnet; die Himmelsrichtung ist die des
// Blicks bei Kartendrehung 0 — dieselbe Rose wie im Kompass ueber der Minimap.
constexpr const char* kFacingName[4] = {"Nord", "Ost", "Süd", "West"};
} // namespace

// --- Hilfen -----------------------------------------------------------------------------------------------------

// HUD-Groesse: --uiscale gewinnt (Sichtpruefungen), sonst die Einstellung, sonst die Anzeige-Skalierung.
// Betrifft nur das HUD — die Iso-/Zoom-Ganzzahligkeit haengt an cam_.dpiScale und bleibt unberuehrt.
f32 Game::uiScale() const {
    if (opts_.uiScale > 0.f) return opts_.uiScale;
    if (settings_.gameplay.uiScalePct > 0) return static_cast<f32>(settings_.gameplay.uiScalePct) / 100.f;
    return app_->stats().displayScale;
}

bool Game::mouseOnUi() const { return screen_ != Screen::Game || hud_.wantsMouse() || (showDebug_ && ImGui::GetIO().WantCaptureMouse); }

Vec2 Game::viewCenterPx() const {
    const Rect& v = hud_.layout().viewport;
    return {v.x + v.w * 0.5f, v.y + v.h * 0.5f};
}

// Camera::origin legt `center` in die Framebuffer-Mitte; wir verschieben so, dass `world` in der Viewport-Mitte liegt.
void Game::centerOn(Vec2 world) {
    const Vec2 fbMid{static_cast<f32>(app_->stats().pixelWidth) * 0.5f, static_cast<f32>(app_->stats().pixelHeight) * 0.5f};
    cam_.center = world + (fbMid - viewCenterPx()) / cam_.scale();
}

void Game::centerOnTile(Vec2 worldTile) {
    const Vec2 v = view().toViewF(worldTile);
    centerOn(gfx::tileToWorld(v.x, v.y));
}

// Kartendrehung (Devlog 034): Pivot ist das Welt-Tile unter der Mitte des *freien* Viewports, nicht cam_.center —
// centerOn() versetzt um die Seitenleiste, um cam_.center gedreht wanderte die Ansicht bei jedem Druck ein Stueck.
void Game::rotateView(int delta) {
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const Vec2 pivot = view().fromViewF(gfx::worldToTile(cam_.screenToWorld(viewCenterPx(), org)));
    cam_.rot = (cam_.rot + delta) & 3;
    centerOnTile(pivot);
}

// --- Gebaeude-Drehung (M23.5) --------------------------------------------------------------------------------
//
// Die Regel selbst steht in build_mode.h (buildRotSteps, geprueft); hier kommen die beiden Eingaben zusammen:
// gezeichnete Ansichten aus den Sprites und Footprint/Richtungslosigkeit aus der Def.
u8 Game::buildRotSteps(u16 def) const {
    const auto& b = defs_.buildings();
    if (def >= b.size() || def >= buildingSprite_.size()) return 1;
    return anno::buildRotSteps(buildingSprite_[def].drawnViews(), b[def].footprint, b[def].road || b[def].field);
}

void Game::selectBuild(u16 def) {
    buildMode_.select(def);
    buildMode_.clampRot(buildRotSteps(def)); // Drehung bleibt stehen, passt sich aber dem neuen Zyklus an
}

void Game::rotateBuild(int delta) {
    if (buildMode_.mode() != BuildMode::Mode::Place && buildMode_.mode() != BuildMode::Mode::Found) return;
    buildMode_.rotate(delta, buildRotSteps(buildMode_.selectedDef()));
}

// Das Tempo gehoert seit M15 der Sim-Uhr, nicht mehr dem Akkumulator im Render-Loop.
// Im Menue steht die Sim (M20): ein Tempo-Wunsch wird gemerkt und beim "Weiter" angewendet.
void Game::setTimeScale(f32 s) {
    if (screen_ != Screen::Game) {
        if (s > 0.f) resumeSpeed_ = s;
        s = 0.f;
    }
    sim_.setTimeScale(s);
}

void Game::toast(std::string text, bool warn) {
    if (warn) log::warn("{}", text);
    else log::info("{}", text);
    toast_ = std::move(text);
    toastWarn_ = warn;
    toastUntil_ = realTime_ + kToastSeconds;
}

void Game::clearSelection() {
    selected_ = 0;
    selectedShip_ = 0;
    if (tab_ == Tab::Info) tab_ = tabBeforeInfo_;
}

void Game::showInfoTab() {
    if (tab_ != Tab::Info) tabBeforeInfo_ = tab_;
    tab_ = Tab::Info;
}

void Game::focusNextIsland() {
    // naechste besiedelte Insel nach stockIsland_ (zyklisch), Kamera auf ihr Kontor
    const usize n = world().islands.size();
    for (usize k = 1; k <= n; ++k) {
        const u8 id = static_cast<u8>((stockIsland_ - 1 + k) % n + 1);
        const sim::Building* kontor = world().building(world().city(id, localPlayer_).kontor);
        if (!kontor) continue;
        stockIsland_ = id;
        const IVec2 fp = kontor->def < defs_.buildings().size() ? sim::footprintOf(defs_.buildingDefs(), *kontor) : IVec2{3, 3};
        centerOnTile({static_cast<f32>(kontor->origin.x) + fp.x * 0.5f, static_cast<f32>(kontor->origin.y) + fp.y * 0.5f});
        return;
    }
}

void Game::selectNextShip() {
    if (world().ships.empty()) return;
    // Nur eigene Schiffe (M20: die Gegner haben welche); ab dem gewaehlten weiterzaehlen, einmal herum
    const usize n = world().ships.size();
    u16 next = 0;
    for (usize step = 1; step <= n && next == 0; ++step) {
        const usize i = (static_cast<usize>(selectedShip_) + step - 1) % n; // selectedShip_ ist Nr. + 1
        if (world().ships[i].owner == localPlayer_) next = static_cast<u16>(i + 1);
    }
    if (next == 0) return;
    selectedShip_ = next;
    selected_ = 0;
    showInfoTab();
    centerOnTile(ShipRenderer::position(world().ships[selectedShip_ - 1], defs_.shipDefs(), tickAlpha_));
}

// --- Events -----------------------------------------------------------------------------------------------------

void Game::event(const SDL_Event& e) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool debugMouse = showDebug_ && io.WantCaptureMouse;
    switch (e.type) {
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
        if (e.key.key == SDLK_F2) { // Atlas-/Font-Dump: Entwicklerwerkzeug, nicht belegbar
            const std::string p = paths::cache("atlas_dump.png");
            log::info("atlas dump -> {} ({})", p, sprites_.dumpAtlas(cam_.scale(), 0, p) ? "ok" : "fehlgeschlagen");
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
        case keymap::Action::Pause: setTimeScale(ts == 0.f ? 1.f : 0.f); break;
        case keymap::Action::Faster: setTimeScale(ts <= 0.f ? 1.f : (ts < 2.f ? 2.f : 4.f)); break;
        case keymap::Action::Slower: setTimeScale(ts > 2.f ? 2.f : (ts > 1.f ? 1.f : ts)); break;
        case keymap::Action::ZoomIn:
            cam_.zoomAt(cam_.zoomLevel + 1, viewCenterPx(), app_->stats().pixelWidth, app_->stats().pixelHeight);
            break;
        case keymap::Action::ZoomOut:
            cam_.zoomAt(cam_.zoomLevel - 1, viewCenterPx(), app_->stats().pixelWidth, app_->stats().pixelHeight);
            break;
        case keymap::Action::RotateLeft: rotateView(-1); break;  // Kartendrehung (Devlog 034), reine Ansicht
        case keymap::Action::RotateRight: rotateView(+1); break;
        case keymap::Action::BuildRotateLeft: rotateBuild(-1); break;  // Gebaeude-Drehung (M23.5), Sim-Zustand
        case keymap::Action::BuildRotateRight: rotateBuild(+1); break;
        case keymap::Action::Build1: case keymap::Action::Build2: case keymap::Action::Build3:
        case keymap::Action::Build4: case keymap::Action::Build5: case keymap::Action::Build6:
        case keymap::Action::Build7: case keymap::Action::Build8: case keymap::Action::Build9: {
            // menuOrder wird nur hier gebraucht — vorher baute sie jeder Tastendruck neu auf
            const std::vector<u16> order = BuildMode::menuOrder(defs_);
            const usize idx = static_cast<usize>(act) - static_cast<usize>(keymap::Action::Build1);
            if (idx < order.size()) { selectBuild(order[idx]); tab_ = Tab::Build; }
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
            cam_.center -= d / cam_.scale();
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
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        const int btn = e.button.button == SDL_BUTTON_LEFT ? 0 : (e.button.button == SDL_BUTTON_MIDDLE ? 1 : 2);
        if (hud_.onMouseUp(btn, mousePx_)) break; // Druck lag auf dem HUD
        const bool onUi = hud_.contains(mousePx_) || debugMouse;
        if (e.button.button == SDL_BUTTON_LEFT) {
            if (!onUi) hud_.clearFocus(); // Klick in die Welt gibt den HUD-Fokus frei (M22) — sonst blieben die Pfeiltasten am Regler
            const IVec2 t = onUi ? IVec2{-1, -1} : hoveredTile(); // Bau-Drag, der ueber dem HUD endet, setzt nichts
            if (buildMode_.active()) {
                const usize before = commands_.size();
                // Abriss zielt auf den Sprite (Devlog 038), alle anderen Modi auf die Boden-Raute.
                const IVec2 pick = (!onUi && buildMode_.mode() == BuildMode::Mode::Demolish) ? pickedOrigin(pickBuilding(mousePx_))
                                                                                            : IVec2{-1, -1};
                buildMode_.leftUp(t, pick, snap(), defs_.buildingDefs(), commands_);
                buildFeedback(before);
            } else if (!onUi) {
                // Schiff und Gebaeude werden beide pixelgenau getestet; wer oben liegt, entscheidet die
                // Sortiertiefe — dieselbe, mit der gezeichnet wurde (Devlog 038). Vorher gewann das Schiff
                // immer, auch mit einer transparenten Ecke ueber einem Gebaeude. Strasse/frei hebt auf.
                // Der Gleichstand gehoert dem Schiff (>=), und zwar aus derselben Regel: SpriteBatch::upload
                // sortiert *stabil*, und ships_.draw fuellt den Batch nach prepareBuildings — bei gleicher Tiefe
                // liegt das Schiff also oben. Das ist kein Randfall, sondern der Normalfall am Anleger: der steht
                // 1x1 auf Wasser und blockiert die Navigation nicht, das Schiff haelt auf der Tile-Mitte, und
                // entityDepth (s + 0.25 + 0.25*(fx+fy)) trifft dort exakt die Streifentiefe s + 0.5.
                const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
                f32 shipDepth = 0.f, buildingDepth = 0.f;
                const u16 ship = ships_.hit(sprites_, shipSprites_, cam_, org, view(), world(), defs_.shipDefs(), tickAlpha_, mousePx_,
                                            &shipDepth);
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
        if (dir != 0) cam_.zoomAt(cam_.zoomLevel + dir, mousePx_, app_->stats().pixelWidth, app_->stats().pixelHeight);
        break;
    }
    default:
        break;
    }
}

// --- Debug-Panel (ImGui, F1) --------------------------------------------------------------------------------------

void Game::gui() {
    if (!showDebug_) return;
    ui::DebugInfo d;
    d.app = app_;
    d.tick = world().tick;
    d.timeScale = sim_.timeScale();
    d.zoomLevel = cam_.zoomLevel;
    d.zoomLevels = gfx::kZoomLevels;
    d.zoom = cam_.zoom();
    d.scale = cam_.scale();
    d.uiScale = uiScale();
    d.camCenter = cam_.center;
    d.viewRot = cam_.rot;
    d.visibleTiles = visibleTiles_;
    d.iteratedTiles = iteratedTiles_;
    d.visibleBuildings = visibleBuildings_;
    d.visibleRoads = visibleRoads_;
    d.carts = static_cast<u32>(world().carts.size());
    d.ships = static_cast<u32>(world().ships.size());
    d.batchSprites = batch_.count();
    d.drawCalls = batch_.drawCalls();
    d.dropped = batch_.dropped();
    d.hudWidgets = hud_.widgets();
    d.prepareMs = prepareMs_;
    const SimRunner::Stats simStats = sim_.stats();
    d.tickMs = simStats.stepMs;
    d.publishMs = simStats.publishMs;
    d.simThreaded = sim_.threaded();
    d.simLagMs = simStats.lagSeconds * 1000.0;
    d.simSkippedPublishes = simStats.skippedPublishes;
    d.journalTicks = simStats.journalTicks;
    d.journalCommands = simStats.journalCommands;
    d.aiThinkMs = simStats.aiThinkMs;
    d.barrierMs = simStats.barrierMs;
    d.aiThreads = simStats.aiThreads;
    // M20: eine Zeile je KI-Partei — Denkzeit, Ziel, See-Phase, Inseln, Profil
    for (u8 p = 1; p <= sim::kMaxPlayers; ++p) {
        if (world().player(p).kind != sim::PlayerKind::Ai) continue;
        const sim::AiState& st = world().aiState(p);
        ui::DebugInfo::AiParty a;
        a.player = p;
        a.thinkMs = simStats.aiThinkMsBy[p - 1];
        a.goal = sim::aiGoalName(st.goal);
        a.sea = sim::aiSeaPhaseName(st.sea.phase);
        for (const sim::Island& isl : world().islands) a.islands += isl.city(p).kontor != 0;
        a.profile = st.profile;
        if (const sim::AiDef::Preset* pr = defs_.hasAi() ? defs_.ai().presetFor(st.profile) : nullptr) a.preset = pr->name;
        d.aiParties.push_back(std::move(a));
    }
    d.overlayMs = timings_.overlay;
    d.tilesMs = timings_.tiles;
    d.hudMs = timings_.hud;
    d.audioMs = timings_.audio;
    d.sortMs = batch_.sortMs();
    d.uploadMs = batch_.uploadMs();
    const auto& st = sprites_.stats();
    d.libSprites = st.sprites;
    d.libLevels = st.levels;
    d.libRasterized = st.rasterized;
    d.libCacheHits = st.cacheHits;
    {
        const gfx::RasterWorker::Stats rs = raster_.stats();
        d.rasterThreaded = rs.threaded;
        d.rasterQueued = rs.queuedUrgent + rs.queuedBackground;
        d.rasterUrgent = rs.queuedUrgent;
        d.rasterFailed = st.failed;
        d.rasterLastMs = rs.lastMs;
        d.rasterThreads = rs.threads;
        d.rasterDone = rs.done;
    }
    d.atlasPages = sprites_.pageCount(cam_.scale());
    d.atlasPagesTotal = sprites_.pageCountTotal();
    d.atlasMb = static_cast<u32>(sprites_.atlasBytesTotal() / (1024 * 1024));
    d.prewarmDone = sprites_.prewarmDone();
    d.waterPipeline = batch_.hasWater();
    d.outlinePipeline = batch_.hasOutline();
    d.fontGlyphs = font_.glyphCount();
    d.fontPages = font_.pageCount();
    d.audioReady = audio_.ready();
    d.audioZoomVolume = defs_.audio().zoomVolume.eval(cam_.zoom());
    if (const data::AudioDefs* ad = audio_.defs()) {
        const audio::Mix& m = audio_.mix();
        for (u32 i = 0; i < m.count && i < ad->layers.size(); ++i)
            d.audioLayers.push_back({ad->layers[i].id.c_str(), m.gain[i], m.pan[i]});
    }
    d.hoverTile = mouseOnUi() ? IVec2{-1, -1} : hoveredTile();
    if (d.hoverTile.x >= 0) {
        d.hoverLines = ui::islandInfoLines(defs_, snap(), d.hoverTile, localPlayer_);
        if (const sim::Building* b = world().buildingAt(d.hoverTile.x, d.hoverTile.y)) {
            const ui::InfoLines bl = ui::buildingInfoLines(defs_, snap(), *b, world().at(d.hoverTile.x, d.hoverTile.y).building);
            d.hoverLines.insert(d.hoverLines.end(), bl.begin(), bl.end());
        }
        switch (buildMode_.mode()) {
        case BuildMode::Mode::Place: d.placeText = ui::placeLine(defs_, snap(), buildMode_.selectedDef(), d.hoverTile, localPlayer_, buildMode_.rot()).text; break;
        case BuildMode::Mode::Plant: d.placeText = ui::plantLine(defs_, snap(), d.hoverTile, localPlayer_).text; break;
        case BuildMode::Mode::Clear: d.placeText = ui::clearLine(defs_, snap(), d.hoverTile, localPlayer_).text; break;
        case BuildMode::Mode::Found: d.placeText = ui::foundLine(defs_, snap(), buildMode_.foundShip(), d.hoverTile).text; break;
        default: break;
        }
    }
    switch (buildMode_.mode()) {
    case BuildMode::Mode::Place:
        d.modeText = buildMode_.selectedDef() < defs_.buildings().size() ? defs_.buildings()[buildMode_.selectedDef()].name + " setzen" : "?";
        break;
    case BuildMode::Mode::Demolish: d.modeText = "Abreissen"; break;
    case BuildMode::Mode::Plant: d.modeText = "Wald pflanzen"; break;
    case BuildMode::Mode::Clear: d.modeText = "Roden"; break;
    case BuildMode::Mode::Found: d.modeText = fmt("Kontor gruenden (Schiff %u)", buildMode_.foundShip()); break;
    default: break;
    }
    if (debugHashTick_ != world().tick) { // nur solange das Panel offen ist, hoechstens 1x je Tick
        debugHash_ = sim::worldHash(world());
        debugHashTick_ = world().tick;
    }
    d.worldHash = debugHash_;
    d.scenarios = scenarioNames_;
    d.replayText = replayText_;

    const ui::DebugAction act = ui::drawDebugPanel(d);
    // Erst nach dem Zeichnen anwenden: startScenario ersetzt die Welt, auf die `d` noch zeigt.
    if (act.scenario >= 0 && static_cast<usize>(act.scenario) < scenarioPaths_.size())
        startScenario(scenarioPaths_[static_cast<usize>(act.scenario)],
                      act.skipMinutes * static_cast<int>(sim::kTicksPerMinute));
    if (act.verifyReplay) {
        u64 live = 0, replay = 0, tick = 0;
        if (!sim_.verifyReplay(live, replay, tick)) replayText_ = "Journal nicht auswertbar";
        else replayText_ = fmt("Tick %llu: live %016llx / replay %016llx  %s", static_cast<unsigned long long>(tick),
                               static_cast<unsigned long long>(live), static_cast<unsigned long long>(replay),
                               live == replay ? "OK" : "ABWEICHUNG");
    }
}

// --- HUD --------------------------------------------------------------------------------------------------------

void Game::buildHud(const gfx::Frame& f) {
    hud_.beginFrame(f.width, f.height, uiScale(), uiScale(), static_cast<f32>(frameDt_));
    fbSize_ = {static_cast<f32>(f.width), static_cast<f32>(f.height)};
    if (screen_ == Screen::Game) {
        hudTopBar();
        hudSidebar();
    } else { // Hauptmenue (M20): abgedunkelte Welt, darueber das Menue bzw. die Neues-Spiel-Seite
        hudMenuBackdrop();
        // Laden/Optionen/Hilfe liegen im selben Overlay-Band wie das Menue — solange eines offen ist, bleibt das
        // Menuepanel weg (sonst scheint es durch); Schliessen bringt es zurueck, screen_ bleibt.
        if (!(showSettings_ || showSaves_ || showHelp_)) {
            if (screen_ == Screen::Menu) hudMainMenu();
            else hudNewGamePanel();
        }
    }
    if (showSettings_) hudSettingsPanel();
    if (showSaves_) hudSavePanel();
    if (showHelp_) hudHelp();
    hud_.endFrame();
}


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
    hud_.text("Spielstände", r.x, r.y, hud_.titlePx(), ui::col::textTitle);
    const f32 bw = hud_.s(78), bgap = hud_.s(4), bh = hud_.s(24);

    // Eine Zeile: links Beschriftung, rechts Speichern/Laden (bzw. Laden/Löschen). `file` ohne Pfad.
    auto stateLines = [&](const data::SaveInfo& info, std::string& state, std::string& mapLine) {
        if (!info.exists) state = "leer";
        else if (info.error != data::LoadError::None) state = data::loadErrorName(info.error);
        else {
            state = fmt("Tick %llu · %s", static_cast<unsigned long long>(info.tick), ui::clockText(info.tick).c_str());
            // Karte des Stands (M18, v6); aeltere Staende werden beim Laden migriert und sagen das vorher
            mapLine = fmt("%s %dx%d%s", info.mapName.c_str(), info.mapSize.x, info.mapSize.y,
                          info.version < data::kSaveVersion ? " · wird migriert" : "");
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
        std::string label = kFixedSlots[i].label;
        if (kFixedSlots[i].file == std::string(kAutosaveFile)) { // zeigt sein eingestelltes Intervall
            const int iv = settings_.gameplay.autosaveMinutes;
            label = iv > 0 ? fmt("Autosave (alle %d min)", iv) : "Autosave (aus)";
        }
        hud_.text(label, r.x, r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f), hud_.bodyPx(), ui::col::text);
        drawState(r, info, r.x + hud_.s(170), r.w - hud_.s(170) - 2 * bw - bgap);
        char id[32];
        const f32 by = r.y + std::round((r.h - bh) * 0.5f);
        std::snprintf(id, sizeof id, "fix-save#%zu", i);
        if (hud_.button(id, "Speichern", {r.right() - 2 * bw - bgap, by, bw, bh}, kFixedSlots[i].writable))
            requestSave(paths::save(kFixedSlots[i].file));
        std::snprintf(id, sizeof id, "fix-load#%zu", i);
        if (hud_.button(id, "Laden", {r.right() - bw, by, bw, bh}, info.exists && info.error == data::LoadError::None)) {
            if (loadFrom(paths::save(kFixedSlots[i].file))) showSaves_ = false;
        }
    }
    hud_.spacing(4);
    hud_.separator();

    // --- Freie Staende (M22): Liste mit Anzeigenamen, Laden und Loeschen ---
    const f32 listTop = hud_.cursorY();
    hud_.beginScroll("saves-list", {box.x + pad, listTop, w - 2 * pad, listH});
    if (saves_.empty()) hud_.labelRow("keine eigenen Spielstände", ui::col::textDim, hud_.smallPx());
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
        if (hud_.button(id, "Laden", {r.right() - 2 * bw - bgap, by, bw, bh}, good)) {
            if (loadFrom(paths::save(e.file))) showSaves_ = false;
        }
        // Loeschen fragt nach: der zweite Klick auf dieselbe Zeile fuehrt aus.
        const bool asking = saveDeleteAsk_ == e.file;
        std::snprintf(id, sizeof id, "sv-del#%zu", i);
        if (hud_.button(id, asking ? "Sicher?" : "Löschen", {r.right() - bw, by, bw, bh}, true, asking)) {
            if (asking) {
                std::error_code ec;
                const std::string p = paths::save(e.file);
                if (std::filesystem::remove(p, ec)) toast("Gelöscht: " + e.label());
                else toast("Löschen fehlgeschlagen: " + e.file, true);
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
    const bool enter = hud_.textField("sv-name", {r.x, r.y + hud_.s(2), r.w - saveW - bgap, r.h - hud_.s(4)}, saveName_, 48, "Name des Spielstands");
    const bool named = !saveName_.empty();
    if (hud_.button("sv-new", "Speichern", {r.right() - saveW, r.y + hud_.s(2), saveW, r.h - hud_.s(4)}, named) || (enter && named)) {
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
    if (hud_.button("saves-close", "Schließen", {r.x + std::round((r.w - hud_.s(140)) * 0.5f), r.y, hud_.s(140), hud_.s(28)})) showSaves_ = false;
    hud_.endOverlay();
}

// Schliesst alle schwebenden Fenster; `keep` (Zeiger auf eines der Flags) bleibt stehen.
void Game::closeOverlays(bool* keep) {
    for (bool* f : {&showSettings_, &showSaves_, &showHelp_})
        if (f != keep) *f = false;
}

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
    static const char* const kGroups[] = {"Allgemein", "Anzeige", "Tasten", "Sound"};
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

// Nach einem Klick im Baumodus: neu eingereihte Commands gegen die Welt pruefen. Fehler -> Toast (einmal je Klick),
// Erfolg -> Blitz auf den Footprint-Tiles. Die Sim prueft beim Anwenden ohnehin nochmal.
void Game::buildFeedback(usize firstNewCommand) {
    const sim::BuildingDefs bd = defs_.buildingDefs();
    std::string error;
    int okCount = 0;
    auto flash = [&](IVec2 origin, IVec2 fp, bool ok) {
        Effect e;
        e.t0 = realTime_;
        e.ok = ok;
        for (i32 dy = 0; dy < fp.y; ++dy)
            for (i32 dx = 0; dx < fp.x; ++dx) e.tiles.push_back({origin.x + dx, origin.y + dy});
        effects_.push_back(std::move(e));
        ++okCount;
        playCue(ok ? audio::Cue::Build : audio::Cue::Demolish);
    };
    for (usize i = firstNewCommand; i < commands_.size(); ++i) {
        const sim::Command& c = commands_[i];
        if (const auto* p = std::get_if<sim::PlaceBuilding>(&c)) {
            const sim::PlaceError err = sim::canPlace(world(), bd, p->def, p->origin, localPlayer_, false, nullptr, p->rot);
            if (err == sim::PlaceError::None) flash(p->origin, p->def < bd.size() ? sim::rotFootprint(bd[p->def].footprint, p->rot) : IVec2{1, 1}, true);
            else if (error.empty()) error = sim::placeErrorName(err);
        } else if (const auto* d = std::get_if<sim::Demolish>(&c)) {
            const sim::Building* b = world().buildingAt(d->tile.x, d->tile.y);
            if (!b) { // eigene Strasse/Bruecke (Devlog 029)
                if (sim::isRoadOfAt(world(), d->tile.x, d->tile.y, localPlayer_)) flash(d->tile, {1, 1}, false);
                continue;
            }
            if (b->def < bd.size() && bd[b->def].indestructible) { if (error.empty()) error = "unzerstörbar"; }
            else flash(b->origin, b->def < bd.size() ? sim::footprintOf(bd, *b) : IVec2{1, 1}, false);
        } else if (const auto* pf = std::get_if<sim::PlantForest>(&c)) {
            const sim::PlaceError err = sim::canPlantForest(world(), bd, pf->tile, localPlayer_);
            if (err == sim::PlaceError::None) flash(pf->tile, {1, 1}, true);
            else if (error.empty()) error = sim::placeErrorName(err);
        } else if (const auto* cf = std::get_if<sim::ClearForest>(&c)) {
            const sim::PlaceError err = sim::canClearForest(world(), bd, cf->tile, localPlayer_, snap().hubActive);
            if (err == sim::PlaceError::None) flash(cf->tile, {1, 1}, false); // roter Blitz + Abriss-Klang wie beim Abreissen
            else if (error.empty()) error = std::string("Roden: ") + sim::placeErrorName(err);
        } else if (const auto* fk = std::get_if<sim::FoundKontor>(&c)) {
            const sim::PlaceError err = sim::canFoundKontor(world(), bd, defs_.shipDefs(), defs_.nav(), fk->ship, fk->origin, nullptr, fk->rot);
            const i32 kd = sim::kontorDefIndex(bd);
            if (err == sim::PlaceError::None) flash(fk->origin, kd >= 0 ? sim::rotFootprint(bd[static_cast<usize>(kd)].footprint, fk->rot) : IVec2{3, 3}, true);
            else if (error.empty()) error = std::string("Kontor gründen: ") + sim::placeErrorName(err);
        }
    }
    if (okCount == 0 && !error.empty()) {
        toast(error, true);
        playCue(audio::Cue::Error);
    }
}

void Game::hudHelp() {
    // Seit M22 aus der Keymap erzeugt statt getippt: eine umbelegte Taste steht sofort hier drin.
    auto keys = [&](keymap::Action a) {
        std::string out = keymap::keyName(settings_.keys.at(0, a));
        const std::string alt = keymap::keyName(settings_.keys.at(1, a));
        if (!alt.empty()) out += out.empty() ? alt : " / " + alt;
        return out.empty() ? std::string("–") : out;
    };
    auto row = [&](keymap::Action a, const char* what) { return fmt("%s  %s", keys(a).c_str(), what); };
    ui::InfoLines lines = {
        {"Tasten", ui::Tone::Title},
        {fmt("Kamera: %s, %s, %s, %s", keys(keymap::Action::CameraUp).c_str(), keys(keymap::Action::CameraLeft).c_str(),
             keys(keymap::Action::CameraDown).c_str(), keys(keymap::Action::CameraRight).c_str()),
         ui::Tone::Normal},
        {fmt("%s  schneller · Rand des Spielfelds scrollt · MMB/RMB ziehen  Kamera",
             keys(keymap::Action::CameraFast).c_str()),
         ui::Tone::Normal},
        {fmt("Mausrad / %s / %s  Zoom · %s / %s  Ansicht drehen", keys(keymap::Action::ZoomIn).c_str(), keys(keymap::Action::ZoomOut).c_str(),
             keys(keymap::Action::RotateLeft).c_str(), keys(keymap::Action::RotateRight).c_str()),
         ui::Tone::Normal},
        {fmt("%s–%s  Gebäude wählen · %s  Abreißen · Esc  Abbrechen/Abwählen",
             keys(keymap::Action::Build1).c_str(), keys(keymap::Action::Build9).c_str(),
             keys(keymap::Action::Demolish).c_str()),
         ui::Tone::Normal},
        {fmt("%s / %s  Gebäude drehen (im Baumodus)", keys(keymap::Action::BuildRotateLeft).c_str(),
             keys(keymap::Action::BuildRotateRight).c_str()),
         ui::Tone::Normal},
        {"Bauen-Tab: Wald pflanzen / Roden (Ziehen = mehrere Tiles) · Bauen auf Wald rodet von selbst", ui::Tone::Normal},
        {"LMB  bauen / Gebäude oder Schiff wählen", ui::Tone::Normal},
        {"RMB  Baumodus abbrechen · Schiff: dorthin fahren (Kontor/Anleger = anlegen)", ui::Tone::Normal},
        {fmt("%s · %s", row(keymap::Action::NextShip, "nächstes Schiff").c_str(),
             row(keymap::Action::NextIsland, "nächste Insel").c_str()),
         ui::Tone::Normal},
        {fmt("%s · %s · %s (1×/2×/4×)", row(keymap::Action::Pause, "Pause").c_str(),
             row(keymap::Action::Slower, "langsamer").c_str(), row(keymap::Action::Faster, "schneller").c_str()),
         ui::Tone::Normal},
        {fmt("%s · %s · %s", row(keymap::Action::QuickSave, "Quick-Save").c_str(),
             row(keymap::Action::QuickLoad, "Quick-Load").c_str(), row(keymap::Action::Saves, "Spielstände").c_str()),
         ui::Tone::Normal},
        {fmt("%s · %s", row(keymap::Action::Settings, "Einstellungen (Allgemein, Anzeige, Tasten, Sound)").c_str(),
             row(keymap::Action::Help, "diese Übersicht").c_str()),
         ui::Tone::Normal},
        {"F1  Debug-Panel · F2  Atlas-Dump (nicht belegbar)", ui::Tone::Normal},
        {"Minimap: Klick oder Ziehen springt zur Stelle · Tab im Fenster: Fokus, Pfeile am Regler", ui::Tone::Dim},
    };
    const ui::HudLayout& L = hud_.layout();
    const Rect area = screen_ == Screen::Game ? L.viewport : Rect{0.f, 0.f, fbSize_.x, fbSize_.y}; // im Menue: ganzes Fenster (M20)
    const f32 w = std::min(area.w - hud_.s(40), hud_.s(600)), pad = hud_.s(12);
    const f32 h = hud_.s(22) * static_cast<f32>(lines.size()) + hud_.s(28 + 14) + pad * 2;
    const Rect box{std::round(area.x + (area.w - w) * 0.5f), std::round(area.y + (area.h - h) * 0.5f), w, h};
    hud_.beginOverlay();
    hud_.panel(box);
    hud_.beginContent({box.x + pad, box.y + pad, w - 2 * pad, h - 2 * pad});
    for (const ui::InfoLine& l : lines) {
        if (l.tone == ui::Tone::Title) {
            const Rect r = hud_.row(28);
            hud_.text(l.text, r.x, r.y, hud_.titlePx(), ui::col::textTitle);
            continue;
        }
        const Rect r = hud_.row(22);
        hud_.text(font_.ellipsize(l.text, hud_.bodyPx(), r.w), r.x, r.y + hud_.s(2), hud_.bodyPx(),
                  l.tone == ui::Tone::Dim ? ui::col::textDim : ui::col::text);
    }
    hud_.spacing(4);
    const Rect r = hud_.row(28);
    if (hud_.button("help-close", fmt("Schließen (%s)", keys(keymap::Action::Help).c_str()),
                    {r.x + std::round((r.w - hud_.s(160)) * 0.5f), r.y, hud_.s(160), hud_.s(28)}))
        showHelp_ = false;
    // Klick auf den Rest des Panels schliesst nicht — der Viewport darunter reagiert nicht, solange die Hilfe offen ist
    hud_.blockMouse(box);
    hud_.endOverlay();
}

void Game::hudMinimap() {
    const ui::HudLayout& L = hud_.layout();
    if (L.minimap.h <= 0.f) return;
    hud_.inset(L.minimap);
    const Rect map = ui::minimapMapRect(L.minimap, hud_.s(4));
    if (!minimap_.region().valid() || map.w <= 0.f) return;
    hud_.image(minimap_.region(), map, gfx::kWhite, ui::Layer::Icon);
    const IVec2 size = minimap_.size();
    const sim::BuildingDefs bd = defs_.buildingDefs();
    // Kontore als kleine Quadrate in der Parteifarbe (M20, ui/party_colors.h; bis M19 nur eigen gold / fremd rot).
    // Fog-of-War gibt es nicht, also darf man die Gegner sehen (M14) — ohne das waere ihre Stadt unsichtbar.
    const f32 dot = std::max(2.f, hud_.s(3));
    for (const sim::Island& isl : world().islands)
        for (u8 p = 1; p <= sim::kMaxPlayers; ++p)
            if (const sim::Building* k = world().building(isl.city(p).kontor)) {
                const Vec2 c = ui::tileToMinimap(map, size, toVec2(k->origin) + Vec2{1.5f, 1.5f});
                hud_.fill({c.x - dot, c.y - dot, dot * 2, dot * 2}, ui::partyColor(p), ui::Layer::Text);
            }
    for (usize i = 0; i < world().ships.size(); ++i) {
        const sim::Ship& sh = world().ships[i];
        const Vec2 tp = ShipRenderer::position(sh, defs_.shipDefs(), tickAlpha_);
        const Vec2 p = ui::tileToMinimap(map, size, tp);
        const bool sel = static_cast<u16>(i + 1) == selectedShip_;
        if (sel) hud_.fill({p.x - dot - 1.f, p.y - dot - 1.f, dot * 2 + 2.f, dot * 2 + 2.f}, ui::col::textTitle, ui::Layer::Text); // Rahmen
        hud_.fill({p.x - dot, p.y - dot, dot * 2, dot * 2}, ui::partyColor(sh.owner), ui::Layer::Text);
        if (sh.route.active && sh.owner == localPlayer_) { // eigene Route als gepunkteter Rundkurs ueber alle Stops (M21: 2..8)
            const usize n = sh.route.stops.size();
            for (usize k = 0; k < n; ++k) {
                const sim::BuildingHandle pa = sim::islandPier(world(), bd, sh.route.stops[k].island, localPlayer_);
                const sim::BuildingHandle pb = sim::islandPier(world(), bd, sh.route.stops[(k + 1) % n].island, localPlayer_);
                if (pa && pb && pa != pb)
                    hud_.dots(ui::tileToMinimap(map, size, toVec2(world().buildings[pa].origin)), ui::tileToMinimap(map, size, toVec2(world().buildings[pb].origin)),
                              hud_.s(5), std::max(1.f, hud_.s(1.5f)), gfx::rgbaPremul(255, 235, 200, 170), ui::Layer::Text);
            }
        }
    }
    // Kamera-Rahmen: die vier Viewport-Ecken in Tile-Koordinaten (Raute im Top-Down-Bild), gepunktet
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const Rect v = L.viewport;
    const Vec2 corners[4] = {{v.x, v.y}, {v.right(), v.y}, {v.right(), v.bottom()}, {v.x, v.bottom()}};
    Vec2 mp[4];
    for (int k = 0; k < 4; ++k) {
        // View-Tile -> Welt-Tile: die Minimap bleibt Nord-oben, der Rahmen dreht sich mit (Devlog 034)
        Vec2 t = view().fromViewF(gfx::worldToTile(cam_.screenToWorld(corners[k], org)));
        t.x = std::clamp(t.x, 0.f, static_cast<f32>(size.x));
        t.y = std::clamp(t.y, 0.f, static_cast<f32>(size.y));
        mp[k] = ui::tileToMinimap(map, size, t);
    }
    for (int k = 0; k < 4; ++k) hud_.dots(mp[k], mp[(k + 1) % 4], hud_.s(4), std::max(1.f, hud_.s(1.f)), gfx::rgbaPremul(255, 255, 255, 200), ui::Layer::Text);
    // Klick / Ziehen: Kamera dorthin
    bool hover = false, held = false;
    const bool clicked = hud_.hotspot("minimap", map, &hover, &held);
    if (clicked || held) {
        const Vec2 t = ui::minimapToTile(map, size, hud_.mouse());
        centerOnTile({std::clamp(t.x, 0.f, static_cast<f32>(size.x)), std::clamp(t.y, 0.f, static_cast<f32>(size.y))});
    }
    if (hover) hud_.tooltip({{"Minimap: Klick springt zur Stelle", ui::Tone::Dim}});
}

void Game::hudTopBar() {
    const Rect bar = hud_.layout().topBar;
    if (bar.w <= 0.f) return;
    hud_.panel(bar);
    const f32 pad = hud_.s(8), ih = hud_.s(22), gap = hud_.s(6);
    const f32 iy = bar.y + std::round((bar.h - ih) * 0.5f);
    const u32 body = hud_.bodyPx(), small = hud_.smallPx();
    const f32 ty = bar.y + std::round((bar.h - hud_.lineHeight(body)) * 0.5f);
    const f32 tySmall = bar.y + std::round((bar.h - hud_.lineHeight(small)) * 0.5f);
    f32 x = bar.x + pad;
    // Platz, den die Knopfleiste rechts belegt (8 Knoepfe + 3 Gruppenluecken). Bei grosser
    // HUD-Skalierung auf schmalem Fenster wird links sonst ueber die Knoepfe gezeichnet.
    const f32 rightLimit = bar.right() - pad - (8.f * (hud_.s(30) + hud_.s(3)) + 3.f * gap);

    // Gold + Bilanz
    const f64 net = static_cast<f64>(snap().taxH - snap().upkeepH) / 100.0; // aus dem Snapshot, einmal je Tick
    hud_.icon(hudSprites_.iconCoin, {x, iy, ih, ih});
    x += ih + hud_.s(4);
    x = hud_.text(fmt("%lld", static_cast<long long>(world().player(localPlayer_).money)), x, ty, body, world().player(localPlayer_).money < 0 ? ui::col::textWarn : ui::col::gold) + hud_.s(4);
    x = hud_.text(fmt("%+.1f/min", net), x, tySmall, small, net >= 0 ? ui::col::textOk : ui::col::textWarn) + gap * 2;

    // Einwohner gesamt + je Stufe (Haus-Sprite der Stufe als Icon)
    i32 total = 0;
    for (const sim::TierStats& t : snap().tiers) total += t.residents;
    hud_.icon(hudSprites_.iconPeople, {x, iy, ih, ih});
    x += ih + hud_.s(4);
    x = hud_.text(fmt("%d", total), x, ty, body, ui::col::text) + gap;
    // Aufschluesselung je Stufe ist der erste Posten, der bei Platzmangel entfaellt — Uhr und
    // Gesamtzahl bleiben. Der Bedarf der Uhr wird dabei schon mitgerechnet.
    const f32 clockW = ih + hud_.s(4) + hud_.textWidth("00:00", body) + gap;
    for (usize t = 0; t < defs_.population().tiers.size() && t < sim::kMaxTiers; ++t) {
        if (snap().tiers[t].residents == 0 && snap().tiers[t].houses == 0) continue;
        if (x + ih + hud_.s(2) + hud_.textWidth("000", small) + gap + clockW > rightLimit) break;
        if (t < tierSprite_.size()) hud_.icon(tierSprite_[t].base(), {x, iy, ih, ih});
        x += ih + hud_.s(2);
        x = hud_.text(fmt("%d", snap().tiers[t].residents), x, tySmall, small, ui::col::textDim) + gap;
    }
    x += gap;

    // Uhr + Pause-Hinweis
    const f32 ts = sim_.timeScale();
    if (x + clockW <= rightLimit) {
        hud_.icon(hudSprites_.iconClock, {x, iy, ih, ih});
        x += ih + hud_.s(4);
        x = hud_.text(ui::clockText(world().tick), x, ty, body, ui::col::text) + gap;
        if (ts == 0.f && x + hud_.textWidth("Pause", body) <= rightLimit) x = hud_.text("Pause", x, ty, body, ui::col::textWarn) + gap;
    }

    // Rechts: Laden/Speichern, Tempo, Pause/Play
    const f32 bw = hud_.s(30), bh = bar.h - hud_.s(8), by = bar.y + hud_.s(4);
    f32 rx = bar.right() - pad;
    auto rightButton = [&](const char* id, gfx::SpriteId icon, std::string_view label, bool enabled, bool toggled) {
        rx -= bw;
        const Rect r{rx, by, bw, bh};
        rx -= hud_.s(3);
        return icon != gfx::kInvalidSprite ? hud_.iconButton(id, icon, r, enabled, toggled) : hud_.button(id, label, r, enabled, toggled);
    };
    if (rightButton("tb-help", gfx::kInvalidSprite, "?", true, showHelp_)) {
        const bool open = !showHelp_;
        closeOverlays();
        showHelp_ = open;
    }
    hud_.tooltip({{fmt("Tastenübersicht (%s)", keymap::keyName(settings_.keys.at(0, keymap::Action::Help)).c_str()), ui::Tone::Normal}});
    rx -= gap;
    if (rightButton("tb-settings", hudSprites_.iconSettings, "O", true, showSettings_)) {
        const bool open = !showSettings_;
        closeOverlays();
        showSettings_ = open;
    }
    hud_.tooltip({{fmt("Einstellungen (%s)", keymap::keyName(settings_.keys.at(0, keymap::Action::Settings)).c_str()), ui::Tone::Normal},
                  {"Allgemein, Anzeige, Tasten, Sound", ui::Tone::Dim}});
    rx -= gap;
    if (rightButton("tb-new", gfx::kInvalidSprite, "+", true, false)) openMenu(); // Hauptmenue (M20; auch Esc)
    hud_.tooltip({{"Neues Spiel: Karte wählen", ui::Tone::Normal}, {"Standardkarte oder eine grosse Karte (512x512)", ui::Tone::Dim}});
    rx -= gap;
    if (rightButton("tb-load", hudSprites_.iconLoad, "L", true, showSaves_)) {
        const bool open = !showSaves_;
        closeOverlays();
        showSaves_ = open;
        slotInfoNext_ = 0.0; // Slot-Liste beim Oeffnen frisch lesen
    }
    hud_.tooltip({{"Spielstände laden", ui::Tone::Normal},
                  {fmt("%s = Quick-Load", keymap::keyName(settings_.keys.at(0, keymap::Action::QuickLoad)).c_str()), ui::Tone::Dim}});
    if (rightButton("tb-save", hudSprites_.iconSave, "S", true, showSaves_)) {
        const bool open = !showSaves_;
        closeOverlays();
        showSaves_ = open;
        slotInfoNext_ = 0.0;
    }
    hud_.tooltip({{"Spielstände speichern", ui::Tone::Normal},
                  {fmt("%s = Quick-Save", keymap::keyName(settings_.keys.at(0, keymap::Action::QuickSave)).c_str()), ui::Tone::Dim}});
    rx -= gap;
    if (rightButton("tb-x4", gfx::kInvalidSprite, "4×", true, ts == 4.f)) setTimeScale(4.f);
    if (rightButton("tb-x2", gfx::kInvalidSprite, "2×", true, ts == 2.f)) setTimeScale(2.f);
    if (rightButton("tb-x1", gfx::kInvalidSprite, "1×", true, ts == 1.f)) setTimeScale(1.f);
    if (rightButton("tb-pause", ts == 0.f ? hudSprites_.iconPlay : hudSprites_.iconPause, ts == 0.f ? ">" : "||", true, ts == 0.f))
        setTimeScale(ts == 0.f ? 1.f : 0.f);
    hud_.tooltip({{ts == 0.f ? "Weiter (Space)" : "Pause (Space)", ui::Tone::Normal},
                  {"Tempo: " + keymap::keyName(settings_.keys.at(0, keymap::Action::Slower)) + " langsamer  " +
                       keymap::keyName(settings_.keys.at(0, keymap::Action::Faster)) + " schneller",
                   ui::Tone::Dim}});

    // Toast in der Mitte
    if (realTime_ < toastUntil_ && !toast_.empty()) {
        const f32 tw = hud_.textWidth(toast_, body);
        const f32 avail = rx - x - gap * 2;
        if (avail > hud_.s(60)) {
            const std::string shown = tw > avail - hud_.s(12) ? toast_.substr(0, 60) + "…" : toast_;
            const f32 w = std::min(avail, hud_.textWidth(shown, body) + hud_.s(12));
            const Rect tr{x + gap, by, w, bh};
            hud_.fill(tr, ui::col::toast, ui::Layer::Frame);
            hud_.textCentered(shown, tr, body, toastWarn_ ? ui::col::textWarn : ui::col::textTitle);
        }
    }
}

void Game::hudSidebar() {
    const ui::HudLayout& L = hud_.layout();
    hud_.panel(L.sidebar);
    static const char* const names[4] = {"Bauen", "Lager", "Stadt", "Info"};
    const int before = static_cast<int>(tab_);
    const int after = hud_.tabBar(L.tabBar, names, hudSprites_.tabIcon, before);
    if (after != before) {
        tab_ = static_cast<Tab>(after);
        if (tab_ != Tab::Info) tabBeforeInfo_ = tab_;
    }
    hud_.beginScroll("sidebar", L.content);
    switch (tab_) {
    case Tab::Build: hudBuildTab(); break;
    case Tab::Stock: hudStockTab(); break;
    case Tab::City: hudCityTab(); break;
    case Tab::Info: hudInfoTab(); break;
    }
    hud_.endScroll();
    hudCompass();
    hudMinimap();
}

// Kompass-Leiste ueber der Minimap (Kartendrehung, Devlog 034): [links drehen] [Rose] [rechts drehen]. Die Rose zeigt,
// wohin Welt-Nord (-y) im Bild zeigt — bei Ausrichtung 0 nach rechts-oben, je Viertel um 90 Grad weiter — und springt
// per Klick zurueck auf Norden (Ausrichtung 0). Dieselben Wege wie die Tasten: rotateView() haelt den Punkt unter der
// Viewport-Mitte fest.
void Game::hudCompass() {
    const ui::HudLayout& L = hud_.layout();
    if (L.compass.h <= 0.f) return;
    const Rect c = L.compass;
    const f32 btn = std::min(c.h, hud_.s(28));
    const f32 gap = hud_.s(6);
    const f32 rose = std::min(c.h, hud_.s(32));
    const f32 totalW = btn * 2 + gap * 2 + rose;
    const f32 x0 = std::round(c.x + (c.w - totalW) * 0.5f);
    const f32 by = std::round(c.y + (c.h - btn) * 0.5f);
    auto keyHint = [&](keymap::Action a) {
        const std::string k = keymap::keyName(settings_.keys.at(0, a));
        return k.empty() ? std::string() : " (" + k + ")";
    };
    if (hud_.iconButton("compass#left", hudSprites_.iconRotateLeft, {x0, by, btn, btn})) rotateView(-1);
    hud_.tooltip({{"Ansicht links drehen" + keyHint(keymap::Action::RotateLeft), ui::Tone::Normal}});
    const Rect rr{x0 + btn + gap, std::round(c.y + (c.h - rose) * 0.5f), rose, rose};
    bool hover = false, held = false;
    const bool clicked = hud_.hotspot("compass#rose", rr, &hover, &held);
    const int r = cam_.rot & 3;
    hud_.icon(hudSprites_.compass[r], rr, hover || held ? gfx::kWhite : gfx::rgba(235, 235, 235), ui::Layer::Icon);
    if (clicked && r != 0) rotateView((4 - r) & 3); // kuerzester Weg zurueck: 1 -> +3 == -1, 2 -> +2, 3 -> +1
    static const char* kDeg[4] = {"0°", "90°", "180°", "270°"};
    hud_.tooltip({{r == 0 ? std::string("Ansicht: Norden (0°)") : std::string("Ansicht: ") + kDeg[r] + " gedreht — Klick: zurück auf Norden",
                   ui::Tone::Normal}});
    if (hud_.iconButton("compass#right", hudSprites_.iconRotateRight, {rr.right() + gap, by, btn, btn})) rotateView(+1);
    hud_.tooltip({{"Ansicht rechts drehen" + keyHint(keymap::Action::RotateRight), ui::Tone::Normal}});
}

void Game::hudBuildTab() {
    const std::vector<u16> order = BuildMode::menuOrder(defs_);
    const auto& b = defs_.buildings();
    const Rect content = hud_.content();
    const f32 cell = hud_.s(hud_.metrics().gridCell), gap = hud_.s(hud_.metrics().gridGap);
    const int cols = std::max(1, static_cast<int>(std::floor((content.w + gap) / (cell + gap))));
    int hotkey = 1, cat = -1, cellIdx = 0;
    Rect gridArea{};
    auto finishGrid = [&]() {
        if (cellIdx > 0) hud_.setCursorY(gridArea.y + static_cast<f32>(ui::gridRows(cellIdx, cols)) * (cell + gap));
        cellIdx = 0;
    };
    for (const u16 def : order) {
        if (b[def].category != cat) {
            finishGrid();
            cat = b[def].category;
            std::string title = cat < static_cast<int>(defs_.categories().size()) ? defs_.categories()[static_cast<usize>(cat)] : "?";
            if (!title.empty() && title[0] >= 'a' && title[0] <= 'z') title[0] = static_cast<char>(title[0] - 'a' + 'A'); // Kategorie-IDs sind klein
            hud_.header(title);
            hud_.spacing(2);
            gridArea = {content.x, hud_.cursorY(), content.w, 0.f};
        }
        const Rect r = ui::gridCellRect(gridArea, cellIdx, cols, cell, cell, gap);
        const bool selected = buildMode_.mode() == BuildMode::Mode::Place && buildMode_.selectedDef() == def;
        char id[32];
        std::snprintf(id, sizeof id, "build#%u", def);
        // buildingIcon_ statt buildingSprite_: ein Gebaeude, dessen Bild ohne seinen Anbau unvollstaendig
        // waere (die Muehle ohne Fluegel), liefert ein eigenes <sprite>_icon.svg (Devlog 045).
        if (hud_.gridCell(id, r, buildingIcon_[def], hotkey <= 9 ? hotkey : 0, selected, true)) selectBuild(def);
        hud_.tooltip(ui::buildingDatasheetLines(defs_, def));
        ++hotkey;
        ++cellIdx;
    }
    finishGrid();
    hud_.spacing(8);
    // Aktionen
    const f32 bh = hud_.s(hud_.metrics().buttonH), bgap = hud_.s(4);
    const f32 half = std::floor((content.w - bgap) * 0.5f);
    Rect r = hud_.row(hud_.metrics().buttonH);
    if (hud_.button("act-plant", "Wald pflanzen", {r.x, r.y, half, bh}, true, buildMode_.mode() == BuildMode::Mode::Plant)) buildMode_.plantMode();
    hud_.tooltip({{"Gras → Wald im Radius eines Holzfällers (Ziehen = mehrere Tiles)", ui::Tone::Dim}});
    if (hud_.button("act-clear", "Roden", {r.x + half + bgap, r.y, half, bh}, true, buildMode_.mode() == BuildMode::Mode::Clear)) buildMode_.clearMode();
    hud_.tooltip({{"Wald → Gras im eigenen Baugebiet (Ziehen = mehrere Tiles). Kostenlos.", ui::Tone::Dim},
                  {"Bauen auf Wald rodet von selbst — das Werkzeug ist für Fläche ohne Bauabsicht.", ui::Tone::Dim}});
    hud_.spacing(4);
    // Gebaeude drehen (M23.5): nur aktiv, wenn das gewaehlte Def mehr als eine Ansicht hat (buildRotSteps)
    r = hud_.row(hud_.metrics().buttonH);
    const bool canRot = (buildMode_.mode() == BuildMode::Mode::Place || buildMode_.mode() == BuildMode::Mode::Found) &&
                        buildRotSteps(buildMode_.selectedDef()) > 1;
    if (hud_.button("act-rot-l", "Drehen (,)", {r.x, r.y, half, bh}, canRot, false)) rotateBuild(-1);
    hud_.tooltip({{"Gebäude gegen den Uhrzeigersinn drehen", ui::Tone::Dim}});
    if (hud_.button("act-rot-r", "Drehen (.)", {r.x + half + bgap, r.y, half, bh}, canRot, false)) rotateBuild(+1);
    hud_.tooltip({{"Gebäude im Uhrzeigersinn drehen", ui::Tone::Dim}});
    hud_.spacing(4);
    r = hud_.row(hud_.metrics().buttonH);
    if (hud_.button("act-demolish", "Abreißen (X)", {r.x, r.y, content.w, bh}, true, buildMode_.mode() == BuildMode::Mode::Demolish))
        buildMode_.demolishMode();
    hud_.spacing(4);
    r = hud_.row(hud_.metrics().buttonH);
    if (hud_.button("act-cancel", "Abbrechen (Esc)", {r.x, r.y, content.w, bh}, buildMode_.active(), false)) buildMode_.cancel();
    hud_.spacing(6);
    switch (buildMode_.mode()) {
    case BuildMode::Mode::None: hud_.labelRow("Modus: –", ui::col::textDim); break;
    case BuildMode::Mode::Place: {
        std::string line = "Modus: " + (buildMode_.selectedDef() < b.size() ? b[buildMode_.selectedDef()].name : std::string("?")) + " setzen";
        if (buildRotSteps(buildMode_.selectedDef()) > 1) line += std::string(" · Ausrichtung: ") + kFacingName[buildMode_.rot() & 3];
        hud_.labelRow(line);
        break;
    }
    case BuildMode::Mode::Demolish: hud_.labelRow("Modus: Abreißen"); break;
    case BuildMode::Mode::Plant: hud_.labelRow("Modus: Wald pflanzen"); break;
    case BuildMode::Mode::Clear: hud_.labelRow("Modus: Roden"); break;
    case BuildMode::Mode::Found: hud_.labelRow(fmt("Modus: Kontor gründen (Schiff %u)", buildMode_.foundShip())); break;
    }
    if (buildMode_.active() && stickyTile_.x >= 0 && !mouseOnUi()) {
        const IVec2 h = hoveredTile();
        ui::InfoLine l;
        switch (buildMode_.mode()) {
        case BuildMode::Mode::Place: l = ui::placeLine(defs_, snap(), buildMode_.selectedDef(), h, localPlayer_, buildMode_.rot()); break;
        case BuildMode::Mode::Plant: l = ui::plantLine(defs_, snap(), h, localPlayer_); break;
        case BuildMode::Mode::Clear: l = ui::clearLine(defs_, snap(), h, localPlayer_); break;
        case BuildMode::Mode::Found: l = ui::foundLine(defs_, snap(), buildMode_.foundShip(), h); break;
        default: break;
        }
        if (!l.text.empty()) hud_.labelRow(l.text, l.tone == ui::Tone::Ok ? ui::col::textOk : (l.tone == ui::Tone::Warn ? ui::col::textWarn : ui::col::textDim));
    }
    hud_.labelRow("LMB setzen · Ziehen: Straße, Felder, Wald, Roden", ui::col::textDim, hud_.smallPx());
    hud_.labelRow("RMB/Esc abbrechen · , / . drehen · Bauen nur im Bauradius", ui::col::textDim, hud_.smallPx());
}

void Game::hudStockTab() {
    stockIsland_ = ui::settledIslandOr(snap(), stockIsland_, localPlayer_);
    if (stockIsland_ == 0) {
        hud_.header("Lager");
        hud_.labelRow("Keine Insel besiedelt", ui::col::textDim);
        return;
    }
    const sim::Island& isl = world().islands[stockIsland_ - 1];
    int settled = 0;
    for (const sim::Island& i : world().islands) settled += i.city(localPlayer_).kontor ? 1 : 0;
    hud_.header("Lager " + isl.name);
    if (settled > 1) {
        for (const sim::Island& i : world().islands) {
            if (!i.city(localPlayer_).kontor) continue;
            char id[32];
            std::snprintf(id, sizeof id, "isl#%u", i.id);
            if (hud_.selectableRow(id, hud_.row(hud_.metrics().rowH), i.name, i.id == stockIsland_)) stockIsland_ = i.id;
        }
        hud_.spacing(4);
    }
    const ui::StockSummary st = ui::stockSummary(defs_, snap(), stockIsland_, localPlayer_);
    hud_.labelRow(fmt("Kapazität %d je Ware", st.capacity), ui::col::textDim, hud_.smallPx());
    hud_.labelRow(fmt("Betriebe: %d aktiv, %d warten", st.working, st.idle), st.idle > 0 ? ui::col::textWarn : ui::col::textDim, hud_.smallPx());
    hud_.spacing(4);
    const f32 ih = hud_.s(20), nameW = hud_.s(96), numW = hud_.s(40);
    for (usize g = 0; g < defs_.goods().size() && g < sim::kMaxGoods; ++g) {
        if (!st.relevant[g]) continue;
        const Rect r = hud_.row(hud_.metrics().rowH + 2);
        const f32 cy = r.y + std::round((r.h - ih) * 0.5f);
        f32 x = r.x;
        if (g < goodIcon_.size() && goodIcon_[g] != gfx::kInvalidSprite) hud_.icon(goodIcon_[g], {x, cy, ih, ih});
        x += ih + hud_.s(6);
        hud_.text(defs_.goods()[g].name, x, r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f), hud_.bodyPx(), ui::col::text);
        x += nameW;
        hud_.textRight(fmt("%d", isl.city(localPlayer_).stock[g]), {x, r.y, numW, r.h}, hud_.bodyPx(), isl.city(localPlayer_).stock[g] >= st.capacity && st.capacity > 0 ? ui::col::textWarn : ui::col::text);
        x += numW + hud_.s(8);
        const f32 frac = st.capacity > 0 ? static_cast<f32>(isl.city(localPlayer_).stock[g]) / static_cast<f32>(st.capacity) : 0.f;
        hud_.progress({x, r.y + hud_.s(6), std::max(0.f, r.right() - x), r.h - hud_.s(12)}, frac, frac >= 1.f ? ui::col::barFillWarn : ui::col::barFill);
    }
}

// Insel in der Mitte des freien Viewports (der Stadt-Tab folgt der Kamera). Die Mitte kann auf Wasser liegen,
// darum ringweise nach aussen suchen; 0 = keine besiedelte Insel in der Naehe.
u8 Game::cameraIsland() const {
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const Vec2 c = view().fromViewF(gfx::worldToTile(cam_.screenToWorld(viewCenterPx(), org)));
    const IVec2 mid{static_cast<i32>(std::floor(c.x)), static_cast<i32>(std::floor(c.y))};
    constexpr i32 kSearch = 16;
    for (i32 r = 0; r <= kSearch; ++r)
        for (i32 dy = -r; dy <= r; ++dy)
            for (i32 dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue; // nur der Ring dieses Radius
                const sim::Island* isl = world().islandAt(mid.x + dx, mid.y + dy);
                if (isl && isl->city(localPlayer_).kontor) return isl->id;
            }
    return 0;
}

void Game::hudCityTab() {
    const sim::SimDefs sd = defs_.simDefs();
    const sim::PopulationDef& pop = defs_.population();
    // Vorauswahl: die Insel unter der Kamera, flankengetriggert — eine Auswahl in der Liste bleibt stehen,
    // bis die Kamera auf eine andere Insel faehrt.
    if (const u8 cam = cameraIsland(); cam != 0 && cam != cityIslandAuto_) {
        cityIslandAuto_ = cam;
        cityIsland_ = cam;
    }
    cityIsland_ = ui::settledIslandOr(snap(), cityIsland_, localPlayer_);

    // Kopf: Gold und Gesamtbilanz gelten fuer alle Inseln zusammen
    i32 totalResidents = 0;
    for (const sim::TierStats& t : snap().tiers) totalResidents += t.residents; // aus dem Snapshot
    if (cityIsland_ == 0) {
        hud_.header("Stadt");
        hud_.labelRow(fmt("Gold %lld", static_cast<long long>(world().player(localPlayer_).money)), world().player(localPlayer_).money < 0 ? ui::col::textWarn : ui::col::gold);
        hud_.labelRow("Keine Insel besiedelt", ui::col::textDim);
        return;
    }
    const sim::Island& isl = world().islands[cityIsland_ - 1];
    hud_.header("Stadt " + isl.name);
    int settled = 0;
    for (const sim::Island& i : world().islands) settled += i.city(localPlayer_).kontor ? 1 : 0;
    if (settled > 1) {
        for (const sim::Island& i : world().islands) {
            if (!i.city(localPlayer_).kontor) continue;
            char id[32];
            std::snprintf(id, sizeof id, "city#%u", i.id);
            if (hud_.selectableRow(id, hud_.row(hud_.metrics().rowH), i.name, i.id == cityIsland_)) cityIsland_ = i.id;
        }
        hud_.spacing(4);
    }
    hud_.labelRow(fmt("Gold %lld", static_cast<long long>(world().player(localPlayer_).money)), world().player(localPlayer_).money < 0 ? ui::col::textWarn : ui::col::gold);
    hud_.labelRow(fmt("Gesamt: %d Einwohner · Steuern +%.1f  Unterhalt −%.1f je Minute", totalResidents,
                      static_cast<f64>(snap().taxH) / 100.0, static_cast<f64>(snap().upkeepH) / 100.0),
                  ui::col::textDim, hud_.smallPx());
    // Ab hier nur die gewaehlte Insel: Steuern, Stufen, Regler
    std::array<sim::TierStats, sim::kMaxTiers> stats;
    sim::tierStats(world(), sd, stats, cityIsland_, localPlayer_);
    i32 islandResidents = 0;
    for (const sim::TierStats& t : stats) islandResidents += t.residents;
    hud_.labelRow(fmt("Einwohner: %d · Steuern +%.1f je Minute", islandResidents,
                      static_cast<f64>(sim::taxPerMinuteH(world(), sd, localPlayer_, cityIsland_)) / 100.0));
    hud_.spacing(4);
    static int taxUi[sim::kMaxTiers] = {100, 100, 100, 100};
    static int taxWorld[sim::kMaxTiers] = {-1, -1, -1, -1};
    static u8 taxUiIsland = 0;
    if (taxUiIsland != cityIsland_) { // Insel gewechselt: Regler aus deren Saetzen neu laden
        taxUiIsland = cityIsland_;
        for (int& t : taxWorld) t = -1;
    }
    const f32 ih = hud_.s(20);
    for (usize t = 0; t < pop.tiers.size() && t < sim::kMaxTiers; ++t) {
        if (taxWorld[t] != isl.city(localPlayer_).taxRate[t]) { // Welt hat sich geaendert (SetTax angewendet / geladen) -> Regler folgt
            taxWorld[t] = isl.city(localPlayer_).taxRate[t];
            taxUi[t] = isl.city(localPlayer_).taxRate[t];
        }
        hud_.separator();
        Rect r = hud_.row(hud_.metrics().rowH + 2);
        const f32 cy = r.y + std::round((r.h - ih) * 0.5f);
        if (t < tierSprite_.size()) hud_.icon(tierSprite_[t].base(), {r.x, cy, ih, ih});
        hud_.text(pop.tiers[t].name, r.x + ih + hud_.s(6), r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f), hud_.bodyPx(), ui::col::textTitle);
        hud_.textRight(fmt("%d Häuser (%d ok) · %d Einw.", stats[t].houses, stats[t].satisfied, stats[t].residents), r, hud_.smallPx(), ui::col::textDim);
        r = hud_.row(hud_.metrics().rowH + 2);
        const f32 valW = hud_.s(52);
        char id[32];
        std::snprintf(id, sizeof id, "tax#%zu", t);
        if (hud_.sliderInt(id, {r.x, r.y, r.w - valW - hud_.s(6), r.h}, taxUi[t], 0, 200, 10))
            commands_.push_back(sim::SetTax{cityIsland_, static_cast<u8>(t), static_cast<u8>(std::clamp(taxUi[t], 0, 200))});
        const u32 col = taxUi[t] > pop.stayMaxTax ? ui::col::textWarn : (taxUi[t] > pop.growthMaxTax ? ui::col::barFillWarn : ui::col::text);
        hud_.textRight(fmt("%d %%", taxUi[t]), {r.right() - valW, r.y, valW, r.h}, hud_.bodyPx(), col);
    }
    hud_.spacing(6);
    hud_.labelRow(fmt("Zuzug bis %d %% Steuer, Abwanderung ab %d %%", pop.growthMaxTax, pop.stayMaxTax + 1), ui::col::textDim, hud_.smallPx());
    hud_.labelRow("Steuern gelten je Stadt / Insel", ui::col::textDim, hud_.smallPx());
}

void Game::hudInfoTab() {
    if (const sim::Building* b = selectedBuilding()) hudBuildingInfo(*b, selected_);
    else if (selectedShip_ != 0 && selectedShip_ <= world().ships.size()) hudShipInfo();
    else hudIslandInfo();
}

void Game::hudBuildingInfo(const sim::Building& b, sim::BuildingHandle handle) {
    const sim::BuildingDefs bd = defs_.buildingDefs();
    if (b.def >= bd.size()) return;
    const sim::BuildingDef& d = bd[b.def];
    hud_.infoLines(ui::buildingInfoLines(defs_, snap(), b, handle));
    hud_.spacing(8);
    const Rect content = hud_.content();
    const f32 bh = hud_.s(hud_.metrics().buttonH), bgap = hud_.s(4), half = std::floor((content.w - bgap) * 0.5f);
    // Rohstoff-Aktionen: Holzfaeller pflanzt Wald, Hoefe legen Felder/Weiden an (Bau nur in ihrem Radius)
    std::vector<std::pair<std::string, int>> actions; // Label, Def (-1 = Wald pflanzen)
    if (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) actions.emplace_back("Wald pflanzen", -1);
    for (usize i = 0; i < bd.size(); ++i)
        if (bd[i].field && bd[i].fieldFor == static_cast<i32>(b.def)) actions.emplace_back(bd[i].name + " anlegen", static_cast<int>(i));
    for (usize k = 0; k < actions.size(); k += 2) {
        const Rect r = hud_.row(hud_.metrics().buttonH);
        for (usize j = k; j < std::min(actions.size(), k + 2); ++j) {
            char id[32];
            std::snprintf(id, sizeof id, "bact#%zu", j);
            const bool toggled = actions[j].second < 0 ? buildMode_.mode() == BuildMode::Mode::Plant
                                                       : (buildMode_.mode() == BuildMode::Mode::Place && buildMode_.selectedDef() == actions[j].second);
            if (hud_.button(id, actions[j].first, {r.x + static_cast<f32>(j - k) * (half + bgap), r.y, half, bh}, true, toggled)) {
                if (actions[j].second < 0) buildMode_.plantMode();
                else selectBuild(static_cast<u16>(actions[j].second));
            }
        }
        hud_.spacing(4);
    }
    // Eingeborenendorf (M21): Kauf-/Verkaufsauftraege je Ware — nur mit eigenem Kontor auf der Insel; ob die Strasse
    // anschliesst, sagt der Text oben. Die Sim prueft den Auftrag (SetTrade) und handelt erst mit Anschluss.
    if (d.village.active && b.island != 0 && world().city(b.island, localPlayer_).kontor != 0) {
        const sim::IslandCity& city = world().city(b.island, localPlayer_);
        const i32 cap = std::max(5, snap().islandCapacity(b.island));
        const f32 gih = hud_.s(18), tw = hud_.s(80), sw = hud_.s(96);
        hud_.header("Handel");
        for (usize k = 0; k < d.village.goods.size(); ++k) {
            const sim::BuildingDef::Village::Good& g = d.village.goods[k];
            if (g.good < 0 || static_cast<usize>(g.good) >= sim::kMaxGoods) continue;
            const usize gi = static_cast<usize>(g.good);
            const Rect r = hud_.row(hud_.metrics().rowH + 4);
            if (gi < goodIcon_.size()) hud_.icon(goodIcon_[gi], {r.x, r.y + std::round((r.h - gih) * 0.5f), gih, gih});
            const f32 nameW = r.w - gih - hud_.s(6) - tw - sw - 2 * bgap;
            hud_.text(font_.ellipsize(defs_.goods()[gi].name, hud_.smallPx(), nameW), r.x + gih + hud_.s(6),
                      r.y + std::round((r.h - hud_.lineHeight(hud_.smallPx())) * 0.5f), hud_.smallPx(), ui::col::text);
            char id[32];
            std::snprintf(id, sizeof id, "vt-%zu", k);
            const f32 x = r.right() - tw - sw - bgap;
            const i32 t = city.trade[gi];
            if (g.sell) { // kaufen bis Lagerstand
                if (hud_.button(id, "Kaufen", {x, r.y + hud_.s(2), tw, r.h - hud_.s(4)}, true, t > 0))
                    commands_.push_back(sim::SetTrade{b.island, g.good, t > 0 ? 0 : std::min(cap, 20)});
                hud_.tooltip({{fmt("%d Gold je Einheit · Karren holen ab, bis das Lager den Zielstand hat", defs_.trade().price[gi]), ui::Tone::Dim}});
                if (t > 0) {
                    int v = sim::buyTargetOf(t);
                    std::snprintf(id, sizeof id, "vta-%zu", k);
                    if (hud_.sliderInt(id, {r.right() - sw, r.y + hud_.s(2), sw, r.h - hud_.s(4)}, v, 5, cap, 5)) commands_.push_back(sim::SetTrade{b.island, g.good, v});
                }
            } else { // verkaufen, N behalten
                if (hud_.button(id, "Verkaufen", {x, r.y + hud_.s(2), tw, r.h - hud_.s(4)}, true, t < 0))
                    commands_.push_back(sim::SetTrade{b.island, g.good, t < 0 ? 0 : sim::encodeSell(0)});
                hud_.tooltip({{fmt("%d Gold je Einheit · die Dorf-Karren holen am Kontor ab", defs_.trade().price[gi] * defs_.trade().sellPercent / 100), ui::Tone::Dim},
                              {"Regler: so viel bleibt im eigenen Lager", ui::Tone::Dim}});
                if (t < 0) {
                    int keep = sim::sellKeepOf(t);
                    std::snprintf(id, sizeof id, "vta-%zu", k);
                    if (hud_.sliderInt(id, {r.right() - sw, r.y + hud_.s(2), sw, r.h - hud_.s(4)}, keep, 0, cap, 5)) commands_.push_back(sim::SetTrade{b.island, g.good, sim::encodeSell(keep)});
                }
            }
        }
        hud_.spacing(4);
    }
    // Werft (M21): Schiffsauftrag — Geld sofort, Material holen die Werft-Karren, Stapellauf nach cycleTicks
    if (d.production.ship >= 0 && b.owner == localPlayer_ && static_cast<usize>(d.production.ship) < defs_.ships().size()) {
        const sim::ShipDef& sd = defs_.ships()[static_cast<usize>(d.production.ship)];
        std::string mats;
        for (const sim::GoodAmount& m : d.production.inputs) mats += fmt("%s%d %s", mats.empty() ? "" : ", ", m.second, defs_.goodName(m.first));
        const Rect r = hud_.row(hud_.metrics().buttonH);
        if (hud_.button("b-ship", fmt("%s bauen (%d Gold)", sd.name.c_str(), sd.costMoney), {r.x, r.y, content.w, bh}, b.residents < sim::kMaxShipOrders))
            commands_.push_back(sim::BuildShip{b.origin});
        hud_.tooltip({{fmt("Material %s holen die Werft-Karren; %u Auftrag/Aufträge offen (max. %u)", mats.c_str(), b.residents, sim::kMaxShipOrders), ui::Tone::Dim}});
        hud_.spacing(4);
    }
    // Fremdes darf man nicht abreissen (M12: applyCommands verwirft es ohnehin) — der Knopf bleibt aus,
    // statt eine Aktion anzubieten, die die Sim still ablehnt.
    const bool mine = b.owner == localPlayer_;
    const Rect r = hud_.row(hud_.metrics().buttonH);
    if (hud_.button("b-demolish", "Abreißen", {r.x, r.y, half, bh}, mine && !d.indestructible)) {
        commands_.push_back(sim::Demolish{b.origin});
        clearSelection();
        return;
    }
    if (!mine) hud_.tooltip({{"Gehoert einer anderen Partei", ui::Tone::Dim}});
    else if (d.indestructible) hud_.tooltip({{"Kontor und Anleger sind unzerstörbar", ui::Tone::Dim}});
    if (hud_.button("b-close", "Schließen", {r.x + half + bgap, r.y, half, bh}, true, false, hudSprites_.iconClose)) clearSelection();
}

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
    hud_.header("Laderaum");
    const i32 slots = d ? sim::holdSlotsUsable(*d) : 0;
    const f32 ih = hud_.s(20);
    for (i32 k = 0; k < slots; ++k) {
        const sim::HoldSlot& h = s.hold[static_cast<usize>(k)];
        const Rect r = hud_.row(hud_.metrics().rowH);
        const f32 ty = r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f);
        if (h.good >= 0 && h.amount > 0) {
            if (static_cast<usize>(h.good) < goodIcon_.size()) hud_.icon(goodIcon_[static_cast<usize>(h.good)], {r.x, r.y + std::round((r.h - ih) * 0.5f), ih, ih});
            hud_.text(fmt("%s", defs_.goodName(h.good)), r.x + ih + hud_.s(6), ty, hud_.bodyPx(), ui::col::text);
            hud_.textRight(fmt("%d / %d", h.amount, d->slotCapacity), r, hud_.bodyPx(), ui::col::text);
        } else {
            hud_.text(fmt("Slot %d: leer", k + 1), r.x + ih + hud_.s(6), ty, hud_.bodyPx(), ui::col::textDim);
        }
    }

    // Umladen am Kontor-Anleger
    const u8 island = mine ? sim::dockedIsland(world(), bd, s) : u8{0};
    if (island != 0 && d) {
        const sim::Island& isl = world().islands[island - 1];
        const i32 cap = snap().islandCapacity(island);
        hud_.spacing(4);
        hud_.header("Umladen – " + isl.name);
        hud_.labelRow(fmt("Kapazität %d je Ware · + Lager → Schiff · − Schiff → Lager", cap), ui::col::textDim, hud_.smallPx());
        const f32 bw = hud_.s(44), bgap = hud_.s(4), bh = hud_.s(22);
        for (usize g = 0; g < defs_.goods().size(); ++g) {
            const i32 gi = static_cast<i32>(g);
            const i32 onShip = sim::holdTotal(s, gi);
            if (isl.city(localPlayer_).stock[g] <= 0 && onShip <= 0) continue;
            Rect r = hud_.row(hud_.metrics().rowH);
            const f32 ty = r.y + std::round((r.h - hud_.lineHeight(hud_.bodyPx())) * 0.5f);
            if (g < goodIcon_.size()) hud_.icon(goodIcon_[g], {r.x, r.y + std::round((r.h - ih) * 0.5f), ih, ih});
            hud_.text(defs_.goods()[g].name, r.x + ih + hud_.s(6), ty, hud_.bodyPx(), ui::col::text);
            hud_.textRight(fmt("Lager %d · Schiff %d", isl.city(localPlayer_).stock[g], onShip), r, hud_.smallPx(), ui::col::textDim);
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
            if (hud_.button(id, "alle", {x, r.y, bw, bh}, canUnload)) commands_.push_back(sim::Transfer{selectedShip_, gi, -onShip});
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
        hud_.header("Handelsroute");
        std::vector<u8> ports; // eigene Inseln mit Kontor und Anleger
        for (const sim::Island& isl : world().islands)
            if (isl.city(localPlayer_).kontor && sim::islandPier(world(), bd, isl.id, localPlayer_)) ports.push_back(isl.id);
        if (ports.size() < 2) {
            hud_.labelRow("Braucht zwei besiedelte Inseln mit Anleger", ui::col::textDim, hud_.smallPx());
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
                if (hud_.selectableRow(id, {r.x, r.y, rowW, r.h}, fmt("Stop %zu: %s", k + 1, islandName(routeDraft_.stops[k].island).c_str()), routeStop_ == k)) routeStop_ = k;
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
                if (hud_.button("rt-add", "+ Stop", {r.x, r.y, hud_.s(90), hud_.s(hud_.metrics().buttonH)}, routeDraft_.stops.size() < sim::kMaxRouteStops)) {
                    sim::RouteStop st;
                    const u8 last = routeDraft_.stops.back().island, first = routeDraft_.stops.front().island;
                    for (const u8 p : ports)
                        if (p != last && p != first) { st.island = p; break; }
                    if (st.island == 0) st.island = ports[0] != last ? ports[0] : ports[1];
                    routeDraft_.stops.push_back(st);
                    routeStop_ = routeDraft_.stops.size() - 1;
                }
                hud_.tooltip({{"Bis zu 8 Stops im Rundkurs; aufeinanderfolgende Stops auf verschiedenen Inseln", ui::Tone::Dim}});
            }
            // Waren des gewaehlten Stops: – / Laden / Entladen, Menge frei (Regler, Schritt 5)
            sim::RouteStop& stop = routeDraft_.stops[routeStop_];
            hud_.labelRow(fmt("Stop %zu (%s): Laden / Entladen bis", routeStop_ + 1, islandName(stop.island).c_str()), ui::col::textDim, hud_.smallPx());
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
                hud_.text(font_.ellipsize(defs_.goods()[g].name, hud_.smallPx(), nameW), r.x + gih + hud_.s(6),
                          r.y + std::round((r.h - hud_.lineHeight(hud_.smallPx())) * 0.5f), hud_.smallPx(), ui::col::text);
                sim::GoodAmount* e = entry(gi);
                char id[32];
                std::snprintf(id, sizeof id, "rt-g#%zu", g);
                const f32 x = r.right() - tw - sw - bgap;
                if (hud_.button(id, !e ? "–" : (e->second > 0 ? "Laden" : "Entladen"), {x, r.y + hud_.s(2), tw, r.h - hud_.s(4)}, true, e != nullptr)) { // – -> Laden -> Entladen -> –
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
                hud_.text("Warten bis an Bord", r.x, r.y + std::round((r.h - hud_.lineHeight(hud_.smallPx())) * 0.5f), hud_.smallPx(), ui::col::textDim);
                const f32 x = r.right() - tw - sw - bgap;
                if (hud_.button("rt-wait", stop.waitGood >= 0 ? defs_.goodName(stop.waitGood) : "–", {x, r.y + hud_.s(2), tw, r.h - hud_.s(4)}, true, stop.waitGood >= 0)) {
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
                hud_.tooltip({{"Das Schiff bleibt an diesem Stop liegen und lädt nach, bis so viel von der Ware an Bord ist", ui::Tone::Dim}});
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
                if (hud_.button("rt-stop", "Route stoppen", {r.x, r.y, half, bh}, true, true)) {
                    sim::TradeRoute off = s.route;
                    off.active = false;
                    commands_.push_back(sim::SetRoute{selectedShip_, off});
                }
            } else if (hud_.button("rt-start", "Route starten", {r.x, r.y, half, bh}, valid)) {
                commands_.push_back(sim::SetRoute{selectedShip_, check});
            }
            if (!valid && !s.route.active) hud_.tooltip({{why ? why : "ungültig", ui::Tone::Warn}});
            bool anyGoods = false;
            for (const sim::RouteStop& st : routeDraft_.stops) anyGoods = anyGoods || !st.goods.empty();
            if (hud_.button("rt-clear", "Löschen", {r.x + half + hud_.s(4), r.y, half, bh}, s.route.active || anyGoods)) {
                commands_.push_back(sim::ClearRoute{selectedShip_});
                routeDraft_ = sim::TradeRoute{};
                routeDraftShip_ = 0;
            }
            if (!valid && !s.route.active && why) hud_.labelRow(std::string("Route: ") + why, ui::col::textDim, hud_.smallPx());
        }
    }

    // Kontor gruenden
    const i32 kontorDef = sim::kontorDefIndex(bd);
    const IVec2 t = sim::posTile(s.pos);
    if (mine && s.state != sim::ShipState::Moving && kontorDef >= 0) {
        if (const u8 near = ui::unsettledIslandNear(snap(), t, defs_.nav().foundRadius, localPlayer_); near != 0) {
            const sim::BuildingDef& kd = bd[static_cast<usize>(kontorDef)];
            hud_.spacing(4);
            hud_.header("Unbesiedelte Insel: " + world().islands[near - 1].name);
            const bool has = sim::holdHas(s, kd.cost.materials);
            std::string mats;
            for (const sim::GoodAmount& m : kd.cost.materials) mats += fmt("%s%d %s", mats.empty() ? "" : ", ", m.second, defs_.goodName(m.first));
            hud_.labelRow("Kontor braucht an Bord: " + mats, has ? ui::col::textOk : ui::col::textWarn, hud_.smallPx());
            if (kd.cost.money > 0) hud_.labelRow(fmt("und %d Gold", kd.cost.money), ui::col::textDim, hud_.smallPx());
            const Rect r = hud_.row(hud_.metrics().buttonH);
            if (hud_.button("s-found", "Kontor gründen", {r.x, r.y, r.w, hud_.s(hud_.metrics().buttonH)}, true, buildMode_.mode() == BuildMode::Mode::Found))
                buildMode_.foundMode(static_cast<u16>(kontorDef), selectedShip_);
            hud_.tooltip({{fmt("Ghost an der Küste im Umkreis von %d Tiles um das Schiff setzen", defs_.nav().foundRadius), ui::Tone::Dim}});
        }
    }

    hud_.spacing(8);
    const Rect content = hud_.content();
    const f32 bh = hud_.s(hud_.metrics().buttonH), bgap = hud_.s(4), third = std::floor((content.w - 2 * bgap) / 3.f);
    const Rect r = hud_.row(hud_.metrics().buttonH);
    if (!mine) {
        if (hud_.button("s-close", "Schließen", {r.x, r.y, r.w, bh})) clearSelection();
        return;
    }
    if (hud_.button("s-stop", "Stopp", {r.x, r.y, third, bh})) orderShip(t);
    if (hud_.button("s-pier", "Zum Anleger", {r.x + third + bgap, r.y, third, bh})) { // Anleger der Heimatinsel (M20: nicht mehr fest 1)
        if (const sim::BuildingHandle pier = sim::islandPier(world(), bd, homeIsland(), localPlayer_)) orderShip(world().buildings[pier].origin);
    }
    if (hud_.button("s-close", "Schließen", {r.x + 2 * (third + bgap), r.y, third, bh})) clearSelection();
}

void Game::hudIslandInfo() {
    if (stickyTile_.x < 0) {
        hud_.header("Info");
        hud_.labelRow("Maus über die Karte bewegen: Insel", ui::col::textDim);
        hud_.labelRow("Klick auf Gebäude oder Schiff: Details", ui::col::textDim);
        return;
    }
    hud_.infoLines(ui::islandInfoLines(defs_, snap(), stickyTile_, localPlayer_));
    if (const sim::Building* b = world().buildingAt(stickyTile_.x, stickyTile_.y); b && !mouseOnUi()) {
        hud_.spacing(4);
        hud_.infoLines(ui::buildingInfoLines(defs_, snap(), *b, world().at(stickyTile_.x, stickyTile_.y).building));
    }
    if (buildMode_.active() && !mouseOnUi()) {
        const IVec2 h = hoveredTile();
        ui::InfoLine l;
        switch (buildMode_.mode()) {
        case BuildMode::Mode::Place: l = ui::placeLine(defs_, snap(), buildMode_.selectedDef(), h, localPlayer_, buildMode_.rot()); break;
        case BuildMode::Mode::Plant: l = ui::plantLine(defs_, snap(), h, localPlayer_); break;
        case BuildMode::Mode::Clear: l = ui::clearLine(defs_, snap(), h, localPlayer_); break;
        case BuildMode::Mode::Found: l = ui::foundLine(defs_, snap(), buildMode_.foundShip(), h); break;
        default: break;
        }
        if (!l.text.empty()) {
            hud_.spacing(4);
            hud_.labelRow(l.text, l.tone == ui::Tone::Ok ? ui::col::textOk : (l.tone == ui::Tone::Warn ? ui::col::textWarn : ui::col::textDim));
        }
    }
}

} // namespace anno
