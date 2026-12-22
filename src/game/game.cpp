#include "game/game.h"

#include "core/i18n.h"
#include "core/log.h"
#include "core/text_format.h"
#include "game/terrain3d.h"
#include "platform/paths.h"
#include "sim/buildings.h"
#include "sim/layout.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/roads.h"
#include "sim/route.h"
#include "sim/scenario.h"
#include "ui/debug_panel.h"
#include "ui/info_model.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstdio>

namespace neuland {

bool Game::init(App& app) {
    app_ = &app;
    log::info("Game init");
    applyLanguage();
    videoDriverAtStart_ = settings_.display.videoDriver; // Vergleichswert fuer die Neustart-Warnung
    showDebug_ = opts_.debugPanel; // --debug: F1-Panel sofort auf
    if (!opts_.openSettings.empty()) { // --settings <gruppe>: Fenster beim Start offen (Sichtpruefung ohne Maus)
        static constexpr std::pair<const char*, SettingsGroup> kNames[] = {{"allgemein", SettingsGroup::General}, {"anzeige", SettingsGroup::Display},
                                                                            {"grafik", SettingsGroup::Graphics}, {"tasten", SettingsGroup::Keys},
                                                                            {"sound", SettingsGroup::Sound}};
        for (const auto& [name, group] : kNames)
            if (opts_.openSettings == name) {
                showSettings_ = true;
                settingsGroup_ = group;
            }
        if (!showSettings_) log::warn("--settings: unbekannte Gruppe '{}' (allgemein, anzeige, grafik, tasten, sound)", opts_.openSettings);
    }
    // Der Haken zeigt den Ist-Stand des Geraets: nach --novsync (Laufzeit-Override, main.cpp) oder wenn der
    // Treiber keinen Tearing-Modus kennt, weicht settings.json ab — ohne Angleichung wuerde frame() auf Vulkan
    // sofort "zurueckschalten". Nicht als dirty markieren: geschrieben wird erst, wenn der Nutzer klickt.
    settings_.display.vsync = app_->gpu().vsync();

    if (!defs_.load(paths::asset("defs"))) return false;
    if (!opts_.mapFile.empty() && !defs_.loadIslands(opts_.mapFile)) return false; // --map: andere Karte, gleiche Defs
    if (opts_.noRivers) defs_.disableRivers(); // --no-rivers (Devlog 029)
    mapName_ = defs_.mapgen().name;
    scanMaps();

    if (!sprites_.init(app.gpu().handle(), paths::asset("svg"))) return false;
    if (!batch_.init(app.gpu().handle(), app.gpu().swapchainFormat())) return false;
    // Die Welt wird als 3D-Szene gezeichnet (Devlog 052-054); ohne Tiefenformat oder Mesh-Shader gibt es kein Bild.
    if (!init3d()) {
        log::error("3D-Szene nicht verfuegbar (Tiefenformat oder Shader mesh/model/water3d fehlen)");
        return false;
    }
    iconWarn_ = sprites_.find("ui/status_warn");
    iconError_ = sprites_.find("ui/status_error");
    if (iconWarn_ == gfx::kInvalidSprite || iconError_ == gfx::kInvalidSprite)
        log::warn("sprites ui/status_warn oder ui/status_error fehlen — Status-Icons aus");

    // Waren-Icons (assets/svg/goods/<id>.svg) — fehlende werden im HUD als Text gezeigt
    goodIcon_.clear();
    for (const data::GoodDef& g : defs_.goods()) {
        const gfx::SpriteId id = sprites_.find("goods/" + g.id);
        if (id == gfx::kInvalidSprite) log::warn("sprite fehlt: goods/{} — Ware ohne Icon", g.id);
        goodIcon_.push_back(id);
    }

    // Ton (M10): audio.json liefert die Vorgaben, settings.json ueberschreibt sie. Gelesen wird
    // settings.json seit M22 in main.cpp (vor dem Fenster) — hier bleibt nur die Vorgabe fuer den Fall,
    // dass die Datei keinen "volumes"-Block hatte. Vorher hing das an `--nosound`: ohne Ton wurden auch
    // Autosave, Rand-Scrollen, Tempo und HUD-Groesse nicht gelesen.
    if (!settings_.volumesFromFile)
        settings_.volumes = {defs_.audio().volMaster, defs_.audio().volMusic, defs_.audio().volAmbience, defs_.audio().volSfx};
    if (!opts_.noSound) audio_.init(paths::asset("audio"), defs_.audio(), settings_.volumes);

    // HUD: Font + UI-Sprites (M8)
    if (!font_.init(app.gpu().handle(), paths::asset("fonts/Inter-Regular.ttf"))) log::warn("HUD-Font fehlt — HUD ohne Text");
    {
        auto ui = [&](const char* name, bool required = false) {
            const gfx::SpriteId id = sprites_.find(name);
            if (id == gfx::kInvalidSprite) {
                if (required) log::error("sprite fehlt: {}", name);
                else log::warn("sprite fehlt: {}", name);
            }
            return id;
        };
        hudSprites_.panel = ui("ui/panel", true);
        hudSprites_.panelInset = ui("ui/panel_inset", true);
        hudSprites_.button = ui("ui/button", true);
        hudSprites_.pixel = ui("ui/pixel", true);
        hudSprites_.sliderKnob = ui("ui/slider_knob");
        hudSprites_.iconCoin = ui("ui/icon_coin");
        hudSprites_.iconPeople = ui("ui/icon_people");
        hudSprites_.iconClock = ui("ui/icon_clock");
        hudSprites_.iconPause = ui("ui/icon_pause");
        hudSprites_.iconPlay = ui("ui/icon_play");
        hudSprites_.iconSave = ui("ui/icon_save");
        hudSprites_.iconLoad = ui("ui/icon_load");
        hudSprites_.iconClose = ui("ui/icon_close");
        hudSprites_.iconSettings = ui("ui/icon_settings");
        hudSprites_.iconCheck = ui("ui/icon_check");
        hudSprites_.iconRotateLeft = ui("ui/icon_rotate_left");   // Kompass-Leiste (Devlog 034)
        hudSprites_.iconRotateRight = ui("ui/icon_rotate_right");
        for (int r = 0; r < 4; ++r) hudSprites_.compass[r] = ui(("ui/compass_" + std::to_string(r)).c_str());
        hudSprites_.tabIcon[0] = ui("ui/icon_tab_build");
        hudSprites_.tabIcon[1] = ui("ui/icon_tab_stock");
        hudSprites_.tabIcon[2] = ui("ui/icon_tab_city");
        hudSprites_.tabIcon[3] = ui("ui/icon_tab_info");
        if (hudSprites_.panel == gfx::kInvalidSprite || hudSprites_.pixel == gfx::kInvalidSprite) return false;
        hud_.init(&batch_, &sprites_, &font_, hudSprites_);
        hud_.setViewport(app.stats().pixelWidth, app.stats().pixelHeight, uiScale());
    }
    if (!minimap_.init(app.gpu().handle())) log::warn("Minimap-Atlas fehlt — keine Minimap");

    // Startzustand: Karte, Wirtschaft, Kontor + Anleger, Startschiff. Der Sim-Thread startet erst am Ende
    // dieser Funktion — der ganze Aufbau inklusive --skip laeuft synchron (THREADING.md §10).
    sim_.init(&defs_, localPlayer_, !opts_.noAi, !opts_.syncSim, opts_.syncAi);
    // Karte, Wirtschaft, Startkontor + Anleger, Startschiff — mit --human-island/--opponent als Partie-Setup (M20)
    if (opts_.matchGiven()) sim_.requestReset(matchFromOptions());
    else sim_.requestReset();
    lease_ = sim_.acquire();
    sim_.setAutosaveTicks(static_cast<u64>(std::max(0, settings_.gameplay.autosaveMinutes)) * sim::kTicksPerMinute);
    scanScenarios(); // Liste fuer das Debug-Panel (F1)

    // Start ueber dem Kontor / der ersten Insel (oder Kartenmitte bei --overview), zentriert im freien Viewport
    if (opts_.overview || world().islands.empty()) {
        centerOnTile({static_cast<f32>(world().size.x) * 0.5f, static_cast<f32>(world().size.y) * 0.5f});
    } else if (const sim::Building* k = world().building(world().city(homeIsland(), localPlayer_).kontor)) {
        centerOnTile({static_cast<f32>(k->origin.x) + 1.5f, static_cast<f32>(k->origin.y) + 1.5f});
    } else {
        const IRect& b = world().islands[0].bbox;
        centerOnTile({static_cast<f32>(b.x) + static_cast<f32>(b.w) * 0.5f, static_cast<f32>(b.y) + static_cast<f32>(b.h) * 0.5f});
    }
    setTimeScale(opts_.speed);
    if (opts_.demo) queueDemoSettlement();
    if (opts_.skipTicks > 0) {
        lease_.release(); // der Runner braucht einen freien Puffer, um zu veroeffentlichen
        sim_.runTicks(static_cast<u64>(opts_.skipTicks)); // vorspulen (deterministisch, inkl. Zeitleiste)
        lease_ = sim_.acquire();
        // worldHash mitloggen: macht `neuland --demo --skip N` direkt mit `sim_headless --minutes N/600` vergleichbar.
        log::info("{} Ticks vorgespult, worldHash {:016x}", opts_.skipTicks, sim::worldHash(world()));
    }
    if (!opts_.loadFile.empty() && !loadFrom(opts_.loadFile)) log::warn("--load {} fehlgeschlagen, Spiel startet neu", opts_.loadFile);
    // Hauptmenue (M20): beim Start offen, solange nichts anderes den Start bestimmt (--demo/--load/--map/--skip/--opponent).
    // Die Welt der Standardkarte steht dahinter schon und ist pausiert; "Neues Spiel" ersetzt sie.
    const bool direct = opts_.demo || !opts_.loadFile.empty() || !opts_.mapFile.empty() || opts_.skipTicks > 0 || opts_.matchGiven() ||
                        opts_.modelSheet; // der Musterbogen ist zum Ansehen da, nicht hinter dem Menue
    if (direct) {
        screen_ = Screen::Game;
        inGame_ = true;
    } else {
        screen_ = Screen::Menu;
        inGame_ = false;
        resumeSpeed_ = opts_.speed > 0.f ? opts_.speed : 1.f;
        sim_.setTimeScale(0.f);
        centerOnTile({static_cast<f32>(world().size.x) * 0.5f, static_cast<f32>(world().size.y) * 0.5f});
    }
    sprites_.setScale(uiScale()); // part of the loading time; prepare() follows later changes of the HUD size
    // Sichtpruefung ohne Maus: --select waehlt das Gebaeude auf einem Tile aus, --demolish-at schaltet den
    // Abriss-Modus ein (frame() haelt die Maus dann ueber dem Tile). Beides laeuft durch dieselben Wege wie ein Klick.
    if (opts_.selectTile.x >= 0) {
        selectTile(opts_.selectTile);
        if (selected_) showInfoTab();
        centerOnTile({static_cast<f32>(opts_.selectTile.x) + 0.5f, static_cast<f32>(opts_.selectTile.y) + 0.5f});
    }
    if (opts_.demolishTile.x >= 0) {
        buildMode_.demolishMode();
        centerOnTile({static_cast<f32>(opts_.demolishTile.x) + 0.5f, static_cast<f32>(opts_.demolishTile.y) + 0.5f});
    }
    if (opts_.placeTile.x >= 0) { // --place-at id,x,y: Baumodus, die Maus steht im Frame ueber dem Tile
        if (const i32 def = defs_.buildingIndex(opts_.placeDef); def >= 0) {
            buildMode_.select(static_cast<u16>(def));
            centerOnTile({static_cast<f32>(opts_.placeTile.x) + 0.5f, static_cast<f32>(opts_.placeTile.y) + 0.5f});
        } else {
            log::warn("--place-at: unbekannte Def '{}'", opts_.placeDef);
            opts_.placeTile = {-1, -1};
        }
    }
    buildGroup_ = std::max(0, opts_.buildGroup); // --build-group N; hudBuildTab clamps it to the groups there are
    if (opts_.cam3dTargetGiven) s3_.cam.target = opts_.cam3dTarget; // --cam3d ...,x,z: nach allem, was die Kamera sonst hinstellt
    sim_.start(); // ab hier tickt die Sim auf ihrem eigenen Thread, mit eigener Uhr
    return true;
}

const sim::Snapshot Game::kEmptySnapshot{};

void Game::shutdown() {
    sim_.stop(); // Sim-Thread zuerst anhalten: danach ruehrt sich an der Welt nichts mehr
    log::info("Game shutdown after {} ticks", world().tick);
    if (settingsDirty_) settings::save(settings_);
    audio_.shutdown();
    minimap_.shutdown();
    font_.shutdown();
    shutdown3d();
    batch_.shutdown();
    sprites_.shutdown();
}

// Anfang jedes Render-Frames, noch vor den Events. Hier werden die Commands des letzten Frames
// abgeschickt und **genau ein** Snapshot gepachtet: event(), frame(), gui() und prepare() sehen damit
// dieselbe Welt, obwohl die Sim nebenher weitertickt. Das ist Pflicht, nicht Kosmetik — prepare() eicht
// mit `overlay_` einen kartengrossen Cache darauf, und das HUD haelt Referenzen in den Snapshot ueber
// ganze Funktionen.
void Game::beginFrame(f64 dt) {
    if (!commands_.empty()) { // alle Commands dieses Spiels kommen von localPlayer_
        sim_.post(commands_);
        commands_.clear();
    }
    sim_.pump(dt); // nur im Sync-Modus (--sync-sim): dort ist der Aufrufer die Uhr
    lease_ = sim_.acquire();
}

Vec2 Game::mouseToPixels(f32 x, f32 y) const {
    const f32 d = app_->stats().pixelDensity;
    return {x * d, y * d};
}

// Kachel unter der Maus: der Mausstrahl gegen das Gelaende selbst (Berge, Ufer) und gegen die Wasserflaeche —
// nicht gegen die Ebene y = 0, die an Bergen und ueber Wasser sichtbar daneben laege (Devlog 055).
IVec2 Game::hoveredTile() const {
    const gfx::Ray3 ray = s3_.cam.ray(mousePx_, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight));
    Vec2 g;
    if (!terrain3d::rayHit(world(), ray.origin, ray.dir, g)) return {-1, -1};
    const IVec2 t{static_cast<i32>(std::floor(g.x)), static_cast<i32>(std::floor(g.y))};
    return world().inBounds(t.x, t.y) ? t : IVec2{-1, -1};
}

void Game::frame(f64 dt) {
    if (languagePending_) {
        languagePending_ = false;
        applyLanguage();
    }
    // Was der Sim-Thread waehrend der letzten Frames gemeldet hat. Ton und Dateisystem laufen hier, nie
    // im Tick (THREADING.md §10). Mehrere gleiche Ereignisse werden zusammengefasst.
    bool levelUp = false, autosave = false;
    for (TickEvent ev; sim_.poll(ev);) {
        if (ev.kind == TickEvent::Kind::LevelUp) levelUp = true;
        else autosave = true;
    }
    if (levelUp && realTime_ >= levelUpMute_) {
        playCue(audio::Cue::LevelUp);
        levelUpMute_ = realTime_ + kLevelUpCooldown; // steigen mehrere auf einmal auf, klingt es einmal
    }
    if (autosave && pendingSavePath_.empty()) requestSave(paths::save(kAutosaveFile));
    // Antworten auf Ladeanfragen (F9, Spielstand-Panel): sie tauschen das Lease gegen die neue Welt.
    for (SimRunner::LoadResult r; sim_.pollLoadResult(r);) applyLoadResult(r);
    if (!pendingSavePath_.empty()) { // aus dem gehaltenen Snapshot, nebenlaeufig zum Sim-Thread
        const std::string p = pendingSavePath_, nm = pendingSaveName_;
        pendingSavePath_.clear();
        pendingSaveName_.clear();
        saveTo(p, nm);
    }
    if (vsyncPending_) { // hier, nicht im Haken-Handler: der laeuft in prepare() mit geholter Swapchain-Textur
        vsyncPending_ = false;
        gfx::GpuDevice& gpu = app_->gpu();
        if (gpu.setVsync(settings_.display.vsync) && settings_.display.vsync != gpu.vsync()) {
            settings_.display.vsync = gpu.vsync(); // Treiber ohne Tearing-Modus: der Haken darf nicht luegen
            settingsDirty_ = true;
        }
    }
    // Frame rate limit (devlog 107): only while the device really runs without VSync. On D3D12 the check box can already
    // say something else, there it takes effect after a restart.
    app_->setFpsLimit(app_->gpu().vsync() || opts_.noVsyncGiven ? 0 : settings::effectiveFpsLimit(settings_.display.fpsLimit, app_->refreshHz()));
    if (opts_.gfxCycle && realTime_ >= gfxCycleNext_) {
        // --gfx-cycle: alle zwei Sekunden die naechste Kombination, ueber denselben Weg wie ein Klick im Fenster.
        // Geschrieben wird in die Startschalter dieses Laufs, nicht in die Einstellungen — settings.json bleibt, wie sie ist.
        static constexpr struct {
            int shadow, msaa, textures;
        } kSteps[] = {{4096, 4, 1}, {2048, 4, 1}, {0, 4, 1}, {4096, 1, 1}, {4096, 2, 1}, {4096, 8, 1}, {4096, 4, 0}, {0, 1, 0}};
        const auto& st = kSteps[static_cast<usize>(gfxCycleStep_) % std::size(kSteps)];
        ++gfxCycleStep_;
        gfxCycleNext_ = realTime_ + 2.0;
        opts_.shadowsGiven = opts_.msaaGiven = true;
        opts_.shadowSize = st.shadow;
        opts_.msaa = st.msaa;
        opts_.texturesOverride = st.textures;
        graphicsPending_ = true;
        log::info("gfx-cycle: Schatten {}, MSAA x{}, Texturen {}", st.shadow, st.msaa, st.textures ? "an" : "aus");
    }
    if (graphicsPending_) { // wie VSync: hier, wo kein Pass offen ist
        graphicsPending_ = false;
        applyGraphics3d();
    }
    if (settingsDirty_) { // Regler losgelassen: einmal schreiben, nicht jeden Frame
        settings::save(settings_);
        settingsDirty_ = false;
    }
    // Interpolation: seit M15 aus dem Alter des gehaltenen Snapshots statt aus einem Akkumulator im
    // Render-Loop. Bei Pause liefert der Runner -1 und wir halten den letzten Wert — sonst springen
    // Karren und Schiffe im Moment des Pausierens zurueck.
    if (const f32 a = sim_.alphaFor(lease_.stamp()); a >= 0.f) tickAlpha_ = a;
    frameDt_ = dt;
    realTime_ += dt;
    hud_.setViewport(app_->stats().pixelWidth, app_->stats().pixelHeight, uiScale());
    if (opts_.demolishTile.x >= 0 || opts_.placeTile.x >= 0) { // --demolish-at/--place-at: Maus ueber der Mitte des Tiles
        const IVec2 at = opts_.demolishTile.x >= 0 ? opts_.demolishTile : opts_.placeTile;
        const f32 lift = opts_.demolishTile.x >= 0 ? 0.3f : 0.f; // Abriss trifft das Modell, Bauen den Boden
        Vec2 px;
        if (s3_.cam.project({static_cast<f32>(at.x) + 0.5f, lift, static_cast<f32>(at.y) + 0.5f},
                            static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight), px)) {
            mousePx_ = px;
            hud_.onMotion(mousePx_);
        }
    }
    // Im Abriss-Modus zeigt die Markierung auf das Gebaeude, das der Klick auch trifft — also auf das Modell,
    // nicht auf die Bodenkachel dahinter. Nur dort: die Platzier-Modi bauen auf den Boden und bleiben tile-basiert.
    const bool pickForDemolish = buildMode_.mode() == BuildMode::Mode::Demolish && !mouseOnUi();
    buildMode_.hover(mouseOnUi() ? IVec2{-1, -1} : hoveredTile(), pickForDemolish ? pickedOrigin(pickBuilding(mousePx_)) : IVec2{-1, -1});
    if (const IVec2 h = hoveredTile(); h.x >= 0 && !mouseOnUi()) { // Insel unter der Maus merken (Info-Tab, sticky)
        stickyTile_ = h;
        if (const sim::Island* isl = world().islandAt(h.x, h.y)) stickyIsland_ = isl->id;
    }

    // Solange ein HUD-Widget den Fokus hat (M22), gehoeren die Pfeiltasten dem Regler, nicht der Kamera —
    // sonst wuerde beides gleichzeitig laufen (die Kamera pollt den Tastenzustand, das HUD sieht Events).
    Vec2 pan;          // Scrollrichtung und -tempo dieses Frames, angewandt in updateCamera3d unten
    f32 panSpeed = 0.f;
    if (!(showDebug_ && ImGui::GetIO().WantCaptureKeyboard) && !hud_.wantsKeyboard()) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        // Die Keymap speichert Keycodes (auf QWERTZ liegt "+" anders als auf QWERTY); der gehaltene
        // Zustand kommt aber je Scancode. Das ist die einzige Stelle, die zwischen beidem umrechnet.
        auto held = [&](keymap::Action a) {
            for (int slot = 0; slot < keymap::kSlots; ++slot) {
                const u32 k = settings_.keys.at(slot, a);
                if (k == 0) continue;
                const SDL_Scancode sc = SDL_GetScancodeFromKey(static_cast<SDL_Keycode>(k), nullptr);
                if (sc != SDL_SCANCODE_UNKNOWN && keys[sc]) return true;
            }
            return false;
        };
        Vec2 dir;
        if (held(keymap::Action::CameraUp)) dir.y -= 1;
        if (held(keymap::Action::CameraDown)) dir.y += 1;
        if (held(keymap::Action::CameraLeft)) dir.x -= 1;
        if (held(keymap::Action::CameraRight)) dir.x += 1;
        // Edge-Scroll (M9, abschaltbar in den Einstellungen): Maus am Rand des freien Viewports,
        // nicht waehrend eines Drags, kein schwebendes Fenster offen, Fenster hat den Mausfokus
        if (settings_.gameplay.edgeScroll && !dragging_ && !mouseOnUi() && !showHelp_ && !showSettings_ && !showSaves_ &&
            (SDL_GetWindowFlags(app_->window()) & SDL_WINDOW_MOUSE_FOCUS)) {
            const Rect v = hud_.layout().viewport;
            const f32 m = hud_.s(24);
            if (v.contains(mousePx_)) {
                if (mousePx_.x < v.x + m) dir.x -= 1;
                if (mousePx_.x > v.right() - m) dir.x += 1;
                if (mousePx_.y < v.y + m) dir.y -= 1;
                if (mousePx_.y > v.bottom() - m) dir.y += 1;
            }
        }
        if (dir.x != 0 || dir.y != 0) {
            const f32 base = static_cast<f32>(settings_.gameplay.scrollSpeed);
            pan = dir;
            panSpeed = (held(keymap::Action::CameraFast) ? base * 2.f : base) * app_->stats().displayScale;
        }
    }
    // Auch ohne Tastendruck: das weiche Drehen (Q/E, Kompass) laeuft hier weiter und das Ziel bleibt auf der Karte.
    updateCamera3d(dt, pan, panSpeed);
    // Systemtastatur nur einschalten, wenn ein HUD-Textfeld den Fokus hat (M22) — sonst liefert Windows
    // keine SDL_EVENT_TEXT_INPUT, und mit IME stuende sonst dauerhaft ein Kandidatenfenster bereit.
    if (const bool wantText = hud_.wantsTextInput(); wantText != textInputOn_) {
        textInputOn_ = wantText;
        if (wantText) SDL_StartTextInput(app_->window());
        else SDL_StopTextInput(app_->window());
    }
    // New buildings in the menu (Devlog 081). Taken from the snapshot: the peaks only rise, so no unlock can be missed.
    if (const std::vector<u16> fresh = ui::newlyUnlocked(defs_, snap(), unlockedSeen_); !fresh.empty() && inGame_) {
        std::string names;
        for (const u16 def : fresh) names += (names.empty() ? "" : ", ") + std::string(trName(defs_.buildings()[def].name));
        toast(fmt(trn(static_cast<int>(fresh.size()), "New building available: %s", "New buildings available: %s"), names.c_str()), false, 8.f);
        playCue(audio::Cue::LevelUp);
    }
    if (const std::vector<i32> dry = ui::newlyExhausted(defs_, snap(), depositsSeen_); !dry.empty() && inGame_)
        toast(fmt(tr("A mine is exhausted: no %s left"), trName(defs_.goodName(dry.front()))), true, 8.f); // Devlog 082
    if (const ui::DeclineNews d = ui::newlyDeclining(defs_, snap(), declineSeen_); d.houses > 0 && inGame_) { // Devlog 090
        const char* island = d.island != 0 && d.island <= world().islands.size() ? world().islands[d.island - 1].name.c_str() : "?";
        if (!d.missing.empty())
            toast(fmt(trn(d.houses, "%d house on %s is about to decline (missing: %s)", "%d houses on %s are about to decline (missing: %s)"), d.houses, island, d.missing.c_str()), true, 8.f);
        else
            toast(fmt(trn(d.houses, "%d house on %s is about to decline (no road to a market)", "%d houses on %s are about to decline (no road to a market)"), d.houses, island), true, 8.f);
    }
    // Fahrbefehl ohne Weg: einmal melden — nur fuer eigene Schiffe, fremde Fahrten sind nicht unsere Meldung (M20)
    if (selectedShip_ != 0 && selectedShip_ <= world().ships.size() && world().ships[selectedShip_ - 1].owner == localPlayer_) {
        const bool noPath = world().ships[selectedShip_ - 1].noPath;
        if (noPath && !noPathToasted_) toast(tr("No sea route to the destination"), true);
        noPathToasted_ = noPath;
    } else {
        noPathToasted_ = false;
    }
}

const sim::Building* Game::selectedBuilding() {
    const sim::Building* b = world().building(selected_);
    if (b && b->origin == selectedOrigin_) return b;
    selected_ = 0;
    return nullptr;
}

void Game::selectBuilding(sim::BuildingHandle h) {
    selected_ = 0;
    const sim::Building* b = world().building(h);
    if (!b || b->def >= defs_.buildings().size()) return; // Strassen sind keine Gebaeude (M19): Klick darauf hebt auf
    selected_ = h;
    selectedOrigin_ = b->origin;
}

void Game::selectTile(IVec2 t) {
    selected_ = 0;
    if (!world().inBounds(t.x, t.y)) return;
    selectBuilding(world().at(t.x, t.y).building);
}

// Haupt-Pass: nur noch das HUD (und die Status-Icons) — die Szene steht seit prepare() schon im Bild.
void Game::render(gfx::Frame& f) {
    // Auswahl-Kontur zuerst: sie liegt ueber der Szene und unter dem HUD.
    if (s3_.outline.pending()) s3_.outline.composite(f.cmd, f.pass, s3_.outlineColor, 2.5f * app_->stats().displayScale);
    batch_.render(f.cmd, f.pass, f.width, f.height);
}

// Rechtsklick-Ziel: Anleger -> dorthin; Kontor/Gebaeude einer besiedelten Insel -> deren Anleger; sonst das Tile selbst
// (Land -> naechstes Wasser, eigenes Tile = Stopp; sim/ship.h orderMove).
void Game::orderShip(IVec2 target) {
    if (selectedShip_ == 0 || selectedShip_ > world().ships.size()) return;
    if (world().ships[selectedShip_ - 1].owner != localPlayer_) return; // fremdes Schiff: ansehen ja, befehlen nein (die Sim lehnt es ohnehin ab, M20)
    const sim::BuildingDefs bd = defs_.buildingDefs();
    if (const sim::Building* b = world().buildingAt(target.x, target.y); b && b->def < bd.size()) {
        if (bd[b->def].pier) target = b->origin;
        else if (const sim::BuildingHandle pier = sim::islandPier(world(), bd, b->island, localPlayer_)) target = world().buildings[pier].origin;
    }
    commands_.push_back(sim::MoveShip{selectedShip_, target});
}

// Heimatinsel des Spielers (aeltestes Kontor, sim/match.h); 1, solange er kein Kontor hat (frische Welt vor dem Setup).
u8 Game::homeIsland() const {
    const u8 h = sim::homeIslandOf(world(), localPlayer_);
    return h ? h : u8{1};
}

} // namespace neuland
