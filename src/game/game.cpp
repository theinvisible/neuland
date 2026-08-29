#include "game/game.h"

#include "core/log.h"
#include "gfx/footprint_draw.h"
#include "platform/paths.h"
#include "sim/buildings.h"
#include "sim/mapgen.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/route.h"
#include "sim/scenario.h"
#include "sim/economy.h"
#include "ui/debug_panel.h"
#include "ui/info_model.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstdio>

namespace anno {

namespace {

// Overlay-Bits pro Tile (Game::overlay_)
constexpr u8 kOvReach = 1; // Bauradius eines Hubs (blau)
constexpr u8 kOvArea = 2;  // Rohstoff-Radius eines Betriebs (gelb)
constexpr u8 kOvHit = 4;   // gezaehltes Rohstoff-Tile -> Terrain-Sprite gruen getoent
constexpr u32 kReachColor = gfx::rgbaPremul(70, 150, 255, 100);
constexpr u32 kAreaColor = gfx::rgbaPremul(255, 210, 80, 80);
constexpr u32 kHitTint = gfx::rgba(120, 255, 120);

// Misst CPU-Abschnitte fuer das F1-Panel und mittelt exponentiell: Einzelframes schwanken zu stark zum Ablesen.
// addMs fuer Abschnitte ohne eigenen Block (spart das Einruecken langer Schleifen), ScopeMs sonst.
void addMs(f64& out, std::chrono::steady_clock::time_point t0) {
    out = out * 0.9 + std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count() * 0.1;
}

struct ScopeMs {
    f64& out;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~ScopeMs() {
        const f64 ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
        out = out * 0.9 + ms * 0.1;
    }
};

} // namespace

bool Game::init(App& app) {
    app_ = &app;
    log::info("Game init");

    if (!defs_.load(paths::asset("defs"))) return false;

    raster_ = gfx::createPlutoSvgRasterizer();
    if (!sprites_.init(app.gpu().handle(), raster_.get(), paths::asset("svg"))) return false;
    if (!batch_.init(app.gpu().handle(), app.gpu().swapchainFormat())) return false;

    const char* names[6] = {"tiles/deep_water", "tiles/water", "tiles/beach",
                            "tiles/grass",      "tiles/forest", "tiles/mountain"};
    for (int i = 0; i < 6; ++i) {
        tileSprite_[i] = sprites_.find(names[i]);
        if (tileSprite_[i] == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {}", names[i]);
            return false;
        }
    }
    cursorSprite_ = sprites_.find("ui/tile_cursor");

    // Gebaeude-Sprites: jede Def muss ihr Sprite haben (Defs kennt die SpriteLibrary nicht -> hier pruefen)
    buildingSprite_.clear();
    for (const sim::BuildingDef& d : defs_.buildings()) {
        const gfx::SpriteId id = sprites_.find(d.sprite);
        if (id == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {} (Gebaeude '{}')", d.sprite, d.id);
            return false;
        }
        buildingSprite_.push_back(id);
    }
    const char* armNames[4] = {"buildings/road_px", "buildings/road_nx", "buildings/road_py", "buildings/road_ny"};
    for (int i = 0; i < 4; ++i) {
        roadArm_[i] = sprites_.find(armNames[i]);
        if (roadArm_[i] == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {}", armNames[i]);
            return false;
        }
    }
    const char* foamNames[4] = {"tiles/foam_px", "tiles/foam_nx", "tiles/foam_py", "tiles/foam_ny"};
    for (int i = 0; i < 4; ++i) {
        foamSprite_[i] = sprites_.find(foamNames[i]);
        if (foamSprite_[i] == gfx::kInvalidSprite) log::warn("sprite fehlt: {} — kein Kuestenschaum", foamNames[i]);
    }
    iconWarn_ = sprites_.find("ui/status_warn");
    iconError_ = sprites_.find("ui/status_error");
    cartSprite_ = sprites_.find("units/cart");
    if (iconWarn_ == gfx::kInvalidSprite || iconError_ == gfx::kInvalidSprite || cartSprite_ == gfx::kInvalidSprite)
        log::warn("sprites ui/status_warn, ui/status_error oder units/cart fehlen — Status-Icons/Karren aus");
    overlaySprite_ = sprites_.find("ui/tile_overlay");
    if (overlaySprite_ == gfx::kInvalidSprite) log::warn("sprite ui/tile_overlay fehlt — Radius-Anzeige aus");
    walkerSprite_ = sprites_.find("units/walker");
    if (walkerSprite_ == gfx::kInvalidSprite) log::warn("sprite units/walker fehlt — Einwohner werden als Karren gezeichnet");
    for (int h = 0; h < 8; ++h) {
        char name[64];
        std::snprintf(name, sizeof name, "%s_%d", defs_.ships().empty() ? "units/ship" : defs_.ships()[0].sprite.c_str(), h);
        shipSprites_.heading[static_cast<usize>(h)] = sprites_.find(name);
        if (shipSprites_.heading[static_cast<usize>(h)] == gfx::kInvalidSprite) log::warn("sprite fehlt: {} — Schiff unsichtbar", name);
    }
    shipSprites_.marker = sprites_.find("ui/move_marker");
    shipSprites_.select = overlaySprite_;
    tierSprite_.clear();
    for (const sim::PopulationDef::Tier& t : defs_.population().tiers) {
        const gfx::SpriteId id = sprites_.find(t.sprite);
        if (id == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {} (Stufe '{}')", t.sprite, t.id);
            return false;
        }
        tierSprite_.push_back(id);
    }
    // Waren-Icons (assets/svg/goods/<id>.svg) — fehlende werden im HUD als Text gezeigt
    goodIcon_.clear();
    for (const data::GoodDef& g : defs_.goods()) {
        const gfx::SpriteId id = sprites_.find("goods/" + g.id);
        if (id == gfx::kInvalidSprite) log::warn("sprite fehlt: goods/{} — Ware ohne Icon", g.id);
        goodIcon_.push_back(id);
    }

    // Ton (M10): audio.json liefert die Vorgaben, settings.json ueberschreibt sie.
    // Fehlt ein Geraet oder eine Datei, bleibt alles stumm — nie ein Startfehler.
    if (!opts_.noSound) {
        settings_.volumes = {defs_.audio().volMaster, defs_.audio().volMusic, defs_.audio().volAmbience,
                             defs_.audio().volSfx};
        settings::load(settings_);
        audio_.init(paths::asset("audio"), defs_.audio(), settings_.volumes);
    }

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
        hudSprites_.tabIcon[0] = ui("ui/icon_tab_build");
        hudSprites_.tabIcon[1] = ui("ui/icon_tab_stock");
        hudSprites_.tabIcon[2] = ui("ui/icon_tab_city");
        hudSprites_.tabIcon[3] = ui("ui/icon_tab_info");
        if (hudSprites_.panel == gfx::kInvalidSprite || hudSprites_.pixel == gfx::kInvalidSprite) return false;
        hud_.init(&batch_, &sprites_, &font_, hudSprites_);
        hud_.setViewport(app.stats().pixelWidth, app.stats().pixelHeight, uiScale());
    }
    if (!minimap_.init(app.gpu().handle())) log::warn("Minimap-Atlas fehlt — keine Minimap");

    // Startzustand: Karte, Wirtschaft, Kontor + Anleger, Startschiff
    resetWorld();
    scanScenarios(); // Liste fuer das Debug-Panel (F1)

    // Start ueber dem Kontor / der ersten Insel (oder Kartenmitte bei --overview), zentriert im freien Viewport
    cam_.zoomLevel = std::clamp(opts_.zoomLevel, 0, gfx::kZoomLevels - 1);
    cam_.dpiScale = app.stats().displayScale;
    if (opts_.overview || world_.islands.empty()) {
        centerOn(gfx::tileToWorld(static_cast<f32>(world_.size.x) * 0.5f, static_cast<f32>(world_.size.y) * 0.5f));
    } else if (const sim::Building* k = world_.building(world_.city(1, localPlayer_).kontor)) {
        centerOn(gfx::tileToWorld(static_cast<f32>(k->origin.x) + 1.5f, static_cast<f32>(k->origin.y) + 1.5f));
    } else {
        const IRect& b = world_.islands[0].bbox;
        centerOn(gfx::tileToWorld(static_cast<f32>(b.x) + static_cast<f32>(b.w) * 0.5f, static_cast<f32>(b.y) + static_cast<f32>(b.h) * 0.5f));
    }
    setTimeScale(opts_.speed);
    if (opts_.demo) queueDemoSettlement();
    for (int i = 0; i < opts_.skipTicks; ++i) tick(sim::kTickSeconds); // vorspulen (deterministisch, inkl. Zeitleiste)
    if (opts_.skipTicks > 0) log::info("{} Ticks vorgespult", opts_.skipTicks);
    if (!opts_.loadFile.empty() && !loadFrom(opts_.loadFile)) log::warn("--load {} fehlgeschlagen, Spiel startet neu", opts_.loadFile);
    return true;
}

std::string Game::quickSavePath() const { return paths::save("quick.sav"); }

bool Game::saveTo(const std::string& p) {
    data::SaveMeta m;
    m.demoActive = demoActive_;
    m.stockIsland = stockIsland_;
    m.camX = cam_.center.x;
    m.camY = cam_.center.y;
    m.zoomLevel = cam_.zoomLevel;
    m.timeScale = app_->stats().timeScale;
    const std::string name = p.substr(p.find_last_of('/') + 1);
    const bool ok = data::saveGame(p, world_, defs_.saveDefs(), m);
    if (ok) toast("Gespeichert: " + name + " (Tick " + std::to_string(world_.tick) + ")");
    else toast("Speichern fehlgeschlagen: " + p, true);
    slotInfoNext_ = 0.0; // Slot-Liste neu lesen
    return ok;
}

bool Game::loadFrom(const std::string& path) {
    data::SaveMeta m;
    const data::LoadError e = data::loadGame(path, defs_.saveDefs(), world_, m);
    if (e != data::LoadError::None) {
        toast(std::string("Laden fehlgeschlagen: ") + data::loadErrorName(e), true);
        return false;
    }
    // UI-Zustand zuruecksetzen; noch nicht angewendete Commands gehoeren zur alten Welt
    commands_.clear();
    statsTick_ = ~0ull; // stats_/roads_ gehoeren zur alten Welt (auch die Groesse von hubActive)
    clearSelection();
    buildMode_.cancel();
    // Die geladene Welt hat ihre eigenen Stufen — sonst haelt der Vergleich unten den
    // Unterschied zur alten Welt faelschlich fuer einen Aufstieg.
    tierSeen_ = {};
    levelUpMute_ = realTime_ + kLevelUpCooldown;
    if (app_) setTimeScale(m.timeScale);
    if (m.demoActive && demo_.timeline.empty()) defs_.loadScenario(paths::asset("scenarios/demo.json"), demo_);
    demoActive_ = m.demoActive && !demo_.timeline.empty() && !world_.ships.empty();
    stockIsland_ = (m.stockIsland >= 1 && m.stockIsland <= world_.islands.size()) ? m.stockIsland : u8{1};
    if (m.zoomLevel >= 0) {
        cam_.center = {m.camX, m.camY};
        cam_.zoomLevel = std::clamp(m.zoomLevel, 0, gfx::kZoomLevels - 1);
    }
    toast("Geladen: Tick " + std::to_string(world_.tick));
    return true;
}

// Frische Welt: Karte, Wirtschaft, Startkontor + Anleger, Startschiff. Genau der Zustand, den der
// Programmstart herstellt — deshalb nutzen init() und startScenario() dieselbe Funktion.
void Game::resetWorld() {
    sim::generateWorld(world_, defs_.mapgen());
    sim::initEconomy(world_, defs_.population());
    const int kontorDef = defs_.buildingIndex("kontor");
    const int pierDef = defs_.buildingIndex("pier");
    if (kontorDef >= 0 && !world_.islands.empty())
        sim::placeStartKontor(world_, defs_.buildingDefs(), static_cast<u16>(kontorDef),
                              pierDef >= 0 ? static_cast<u16>(pierDef) : u16{0xFFFF}, 1, localPlayer_);
    if (!defs_.ships().empty() && !world_.islands.empty() &&
        !sim::placeStartShip(world_, defs_.buildingDefs(), defs_.shipDefs(), 0, 1, localPlayer_))
        log::warn("kein Startschiff (kein Wasser am Kontor?)");
}

void Game::queueScenario(const sim::Scenario& sc) {
    demo_ = sc;
    commands_ = sim::buildSettlement(world_, defs_.buildingDefs(), demo_);
    demoActive_ = !demo_.timeline.empty() && !world_.ships.empty();
}

// --demo: Szenario aus assets/scenarios/demo.json als Commands einreihen (laeuft im ersten Tick).
void Game::queueDemoSettlement() {
    sim::Scenario sc;
    if (!defs_.loadScenario(paths::asset("scenarios/demo.json"), sc)) return;
    queueScenario(sc);
    log::info("demo: {} Commands eingereiht, {} Zeitleisten-Schritte", commands_.size(), demo_.timeline.size());
}

void Game::scanScenarios() {
    scenarioPaths_.clear();
    scenarioNames_.clear();
    std::error_code ec;
    const std::filesystem::path dir = paths::asset("scenarios");
    for (const std::filesystem::directory_entry& e : std::filesystem::directory_iterator(dir, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".json") continue;
        scenarioPaths_.push_back(e.path().string());
    }
    if (ec) {
        log::warn("scenarios: {} nicht lesbar ({})", dir.string(), ec.message());
        return;
    }
    std::sort(scenarioPaths_.begin(), scenarioPaths_.end()); // stabile Reihenfolge im Panel
    for (const std::string& p : scenarioPaths_) scenarioNames_.push_back(std::filesystem::path(p).stem().string());
    log::info("scenarios: {} Datei(en) fuer das Debug-Panel", scenarioPaths_.size());
}

// Debug-Panel (F1): Welt verwerfen, Szenario neu aufbauen, vorspulen. Dieselbe Kette wie `--demo --skip`,
// nur zur Laufzeit — fuer manuelle Tests, die sonst jedes Mal von Hand aufgebaut werden muessten.
bool Game::startScenario(const std::string& file, int skipTicks) {
    sim::Scenario sc;
    if (!defs_.loadScenario(file, sc)) { // zuerst laden: schlaegt es fehl, bleibt die laufende Welt unberuehrt
        toast("Szenario laden fehlgeschlagen", true);
        return false;
    }

    // Alles verwerfen, was zur alten Welt gehoerte (wie loadFrom)
    commands_.clear();
    statsTick_ = ~0ull; // stats_/roads_ gehoeren zur alten Welt (auch die Groesse von hubActive)
    clearSelection();
    selectedShip_ = 0;
    buildMode_.cancel();
    tierSeen_ = {};
    levelUpMute_ = realTime_ + kLevelUpCooldown; // realTime_ steht waehrend des Vorspulens -> kein Jingle-Gewitter
    stockIsland_ = cityIsland_ = 1;
    cityIslandAuto_ = 0;

    resetWorld();
    queueScenario(sc);
    for (int i = 0; i < skipTicks; ++i) tick(sim::kTickSeconds); // deterministisch, inkl. Zeitleiste

    // Aufraeumen nach dem Vorspulen: Bau-Blitze und ein evtl. angestossener Autosave gehoeren zu
    // Zwischenzustaenden, die es nie zu sehen gab.
    effects_.clear();
    pendingSavePath_.clear();
    minimapNext_ = 0.0; // Basisbild sofort neu, nicht erst in 2 s
    if (const sim::Building* k = world_.building(world_.city(1, localPlayer_).kontor))
        centerOn(gfx::tileToWorld(static_cast<f32>(k->origin.x) + 1.5f, static_cast<f32>(k->origin.y) + 1.5f));

    const std::string name = std::filesystem::path(file).stem().string();
    log::info("szenario '{}' geladen, {} Ticks vorgespult, {} Gebaeude", name, skipTicks, world_.buildings.size() - 1);
    toast("Szenario '" + name + "' geladen (" + std::to_string(skipTicks / static_cast<int>(sim::kTicksPerMinute)) + " Spielminuten)");
    return true;
}

void Game::shutdown() {
    log::info("Game shutdown after {} ticks", world_.tick);
    if (settingsDirty_) settings::save(settings_);
    audio_.shutdown();
    minimap_.shutdown();
    font_.shutdown();
    batch_.shutdown();
    sprites_.shutdown();
}

void Game::tick(f64 /*dt*/) {
    const ScopeMs tmr{timings_.tick};
    if (demoActive_) sim::timelineCommands(world_, defs_.simDefs(), demo_, world_.tick, 1, commands_); // Schiff 1
    sim::step(world_, defs_.simDefs(), commands_, localPlayer_); // alle Commands dieses Spiels kommen von localPlayer_
    commands_.clear();
    // Autosave im eingestellten Intervall (Einstellungen -> Allgemein; 0 = aus). Nicht waehrend
    // --skip: app_ laeuft dann zwar, aber realTime_ ist noch 0.
    const u64 autosaveTicks = static_cast<u64>(std::max(0, settings_.gameplay.autosaveMinutes)) * sim::kTicksPerMinute;
    if (autosaveTicks > 0 && world_.tick % autosaveTicks == 0 && realTime_ > 0.0 && pendingSavePath_.empty())
        requestSave(paths::save("autosave.sav"));

    // Aufstieg hoerbar machen: die Sim meldet keine Ereignisse, also vergleichen wir mit dem
    // Vortick. Gezaehlt werden **Haeuser** je Stufe, nicht Einwohner — Einwohner wachsen auch
    // durch normalen Zuzug, das feuerte den Jingle im Sekundentakt. Ein neu gebautes Haus startet
    // immer auf Stufe 0, mehr Haeuser auf einer hoeheren Stufe heisst also: da ist eines aufgestiegen.
    // Reine Leserei — die Sim bleibt unberuehrt und der worldHash aendert sich nicht.
    updateStats(); // zaehlt die Stufen fuer diesen Tick; HUD und Panels leben vom selben Ergebnis
    const std::array<sim::TierStats, sim::kMaxTiers>& ts = stats_.tiers;
    if (realTime_ > 0.0 && realTime_ >= levelUpMute_) {
        for (usize t = 1; t < sim::kMaxTiers; ++t) {
            if (static_cast<u32>(ts[t].houses) > tierSeen_[t]) {
                playCue(audio::Cue::LevelUp);
                levelUpMute_ = realTime_ + kLevelUpCooldown; // Sperre: steigen mehrere auf einmal auf, klingt es einmal
                break;
            }
        }
    }
    for (usize t = 0; t < sim::kMaxTiers; ++t) tierSeen_[t] = static_cast<u32>(ts[t].houses);
}

Vec2 Game::mouseToPixels(f32 x, f32 y) const {
    const f32 d = app_->stats().pixelDensity;
    return {x * d, y * d};
}

IVec2 Game::hoveredTile() const {
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const Vec2 t = gfx::worldToTile(cam_.screenToWorld(mousePx_, org));
    const i32 tx = static_cast<i32>(std::floor(t.x)), ty = static_cast<i32>(std::floor(t.y));
    return world_.inBounds(tx, ty) ? IVec2{tx, ty} : IVec2{-1, -1};
}

void Game::frame(f64 dt, f32 alpha) {
    updateStats(); // bei Pause (timeScale 0) laeuft kein tick() — hier sicherstellen, dass stats_ existieren
    if (!pendingSavePath_.empty()) { // Tick-Grenze: die Ticks dieses Frames sind durch, commands_ ist leer
        const std::string p = pendingSavePath_;
        pendingSavePath_.clear();
        saveTo(p);
    }
    if (settingsDirty_) { // Regler losgelassen: einmal schreiben, nicht jeden Frame
        settings::save(settings_);
        settingsDirty_ = false;
    }
    cam_.dpiScale = app_->stats().displayScale;
    tickAlpha_ = alpha;
    frameDt_ = dt;
    realTime_ += dt;
    hud_.setViewport(app_->stats().pixelWidth, app_->stats().pixelHeight, uiScale());
    buildMode_.hover(mouseOnUi() ? IVec2{-1, -1} : hoveredTile());
    if (const IVec2 h = hoveredTile(); h.x >= 0 && !mouseOnUi()) { // Insel unter der Maus merken (Info-Tab, sticky)
        stickyTile_ = h;
        if (const sim::Island* isl = world_.islandAt(h.x, h.y)) stickyIsland_ = isl->id;
    }

    if (!(showDebug_ && ImGui::GetIO().WantCaptureKeyboard)) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        Vec2 dir;
        if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP]) dir.y -= 1;
        if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN]) dir.y += 1;
        if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]) dir.x -= 1;
        if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) dir.x += 1;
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
            const f32 speedPx = (keys[SDL_SCANCODE_LSHIFT] ? base * 2.f : base) * cam_.dpiScale;
            cam_.center += normalize(dir) * (speedPx * static_cast<f32>(dt) / cam_.scale());
        }
    }
    // Fahrbefehl ohne Weg: einmal melden
    if (selectedShip_ != 0 && selectedShip_ <= world_.ships.size()) {
        const bool noPath = world_.ships[selectedShip_ - 1].noPath;
        if (noPath && !noPathToasted_) toast("Kein Seeweg zum Ziel", true);
        noPathToasted_ = noPath;
    } else {
        noPathToasted_ = false;
    }
}

const sim::Building* Game::selectedBuilding() {
    const sim::Building* b = world_.building(selected_);
    if (b && b->origin == selectedOrigin_) return b;
    selected_ = 0;
    return nullptr;
}

void Game::selectTile(IVec2 t) {
    selected_ = 0;
    if (!world_.inBounds(t.x, t.y)) return;
    const sim::BuildingHandle h = world_.at(t.x, t.y).building;
    const sim::Building* b = world_.building(h);
    if (!b || b->def >= defs_.buildings().size() || defs_.buildings()[b->def].road) return; // Strassen nicht waehlbar
    selected_ = h;
    selectedOrigin_ = b->origin;
}

// Radius-Flaechen: Auswahl (Hub -> Bauradius, Betrieb -> Rohstoff-Radius + gezaehlte Tiles) und im Baumodus der
// Bauradius aller Hubs plus der Radius des Ghosts. Nur Anzeige, wird jeden Frame neu berechnet.
// Kennzahlen fuer HUD/Panels einmal je Sim-Tick. Frueher lief jede davon mehrfach pro Frame — bei 240 fps also
// 24x haeufiger, als sich das Ergebnis ueberhaupt aendern kann (die Welt bewegt sich nur im 10-Hz-Tick).
void Game::updateStats() {
    if (statsTick_ == world_.tick) return;
    const sim::SimDefs sd = defs_.simDefs();
    const sim::BuildingDefs bd = sd.buildings;
    sim::roadReach(world_, bd, roads_);
    sim::tierStats(world_, sd, stats_.tiers);
    stats_.taxH = sim::taxPerMinuteH(world_, sd, localPlayer_);
    stats_.upkeepH = sim::upkeepPerMinuteH(world_, bd, localPlayer_);
    // Lagerkapazitaet je Insel: Summe der storage aller *aktiven eigenen* Hubs — Regel wie in sim::produce().
    stats_.capacity.assign(world_.islands.size() + 1, 0);
    for (usize i = 1; i < world_.buildings.size(); ++i) {
        const sim::Building& b = world_.buildings[i];
        if (!b.alive || b.owner != localPlayer_ || b.def >= bd.size() || !bd[b.def].hub || i >= roads_.hubActive.size() ||
            !roads_.hubActive[i])
            continue;
        if (b.island < stats_.capacity.size()) stats_.capacity[b.island] += bd[b.def].storage;
    }
    statsTick_ = world_.tick;
}

void Game::buildOverlayMask() {
    // Overlays kosten das Loeschen der ganzen Karte plus den Strassen-BFS. Beides lohnt nur, wenn ueberhaupt
    // etwas zu markieren ist (Auswahl mit Radius, Bau- oder Pflanzmodus) — sonst waere das bei 1024x1024 rund
    // 1 MB memset je Frame fuer eine leere Maske. Ist nichts aktiv, bleibt overlay_ unberuehrt und die Leser
    // (prepare/prepareBuildings) ueberspringen ihn ueber overlayActive_.
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const sim::Building* selB = selectedBuilding();
    const BuildMode::Mode mode = buildMode_.mode();
    const bool selMarks = selB && selB->def < bd.size() && (bd[selB->def].hub || bd[selB->def].resource.active());
    overlayActive_ = selMarks || mode == BuildMode::Mode::Place || mode == BuildMode::Mode::Plant;
    if (!overlayActive_) return;
    overlay_.assign(world_.tiles.size(), 0);
    auto forRect = [&](IRect r, auto&& fn) {
        const i32 x0 = std::max(0, r.x), x1 = std::min(world_.size.x, r.right());
        const i32 y0 = std::max(0, r.y), y1 = std::min(world_.size.y, r.bottom());
        for (i32 y = y0; y < y1; ++y)
            for (i32 x = x0; x < x1; ++x) fn(x, y, overlay_[static_cast<usize>(y) * world_.size.x + x]);
    };
    auto markReach = [&](IVec2 origin, IVec2 fp, i32 radius, u8 island) {
        if (island == 0) return;
        forRect(sim::reachRect(origin, fp, radius), [&](i32 x, i32 y, u8& o) {
            if (world_.at(x, y).island == island) o |= kOvReach;
        });
    };
    auto markResource = [&](IVec2 origin, IVec2 fp, const sim::BuildingDef::Resource& res) {
        forRect(sim::reachRect(origin, fp, res.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
            const sim::Tile& t = world_.at(x, y);
            if (res.terrainMask & sim::terrainBit(t.terrain)) o |= kOvHit;
            if (const sim::Building* fb = world_.building(t.building); fb && !res.buildingDefs.empty() &&
                std::find(res.buildingDefs.begin(), res.buildingDefs.end(), fb->def) != res.buildingDefs.end())
                o |= kOvHit;
        });
    };
    // Alle Betriebe, die `pred` erfuellen, mit ihrem Rohstoff-Radius markieren (Felder/Wald: wo darf ich hin?)
    auto markOwners = [&](auto&& pred) {
        for (usize i = 1; i < world_.buildings.size(); ++i) {
            const sim::Building& h = world_.buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].resource.active() && pred(bd[h.def], h.def))
                markResource(h.origin, bd[h.def].footprint, bd[h.def].resource);
        }
    };

    // roads_ kommt aus updateStats() und gilt fuer den laufenden Tick — nur aktive Hubs (Markthaus mit Strasse
    // zum Kontor) haben einen Bauradius.
    if (selMarks) {
        const sim::BuildingDef& d = bd[selB->def];
        if (d.hub && roads_.hubActive[selected_]) markReach(selB->origin, d.footprint, d.radius, selB->island);
        if (d.resource.active()) markResource(selB->origin, d.footprint, d.resource);
    }
    if (buildMode_.mode() == BuildMode::Mode::Place && buildMode_.selectedDef() < bd.size()) {
        for (usize i = 1; i < world_.buildings.size(); ++i) {
            const sim::Building& h = world_.buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].hub && roads_.hubActive[i])
                markReach(h.origin, bd[h.def].footprint, bd[h.def].radius, h.island);
        }
        const sim::BuildingDef& sel = bd[buildMode_.selectedDef()];
        if (sel.field && sel.fieldFor >= 0) // Felder: Radien aller passenden Hoefe
            markOwners([&](const sim::BuildingDef&, u16 def) { return static_cast<i32>(def) == sel.fieldFor; });
        const IVec2 hv = mouseOnUi() ? IVec2{-1, -1} : hoveredTile();
        if (hv.x >= 0) {
            if (sel.hub) markReach(hv, sel.footprint, sel.radius, world_.at(hv.x, hv.y).island);
            if (sel.resource.active()) markResource(hv, sel.footprint, sel.resource);
        }
    }
    if (buildMode_.mode() == BuildMode::Mode::Plant) // Wald pflanzen: Radien aller Holzfaeller
        markOwners([](const sim::BuildingDef& d, u16) { return (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) != 0; });
}

void Game::prepare(gfx::Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    batch_.begin();
    {
        const ScopeMs tmr{timings_.overlay};
        buildOverlayMask();
    }
    const bool overlayOn = overlaySprite_ != gfx::kInvalidSprite;

    const f32 s = cam_.scale();
    const Vec2 org = cam_.origin(f.width, f.height);
    const f32 halfW = gfx::kTileW * 0.5f * s;
    const f32 tileH = gfx::kTileH * s;
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(f.height);

    const Vec2 corners[4] = {{0, 0}, {vw, 0}, {0, vh}, {vw, vh}};
    f32 tx0 = 1e9f, ty0 = 1e9f, tx1 = -1e9f, ty1 = -1e9f;
    for (const Vec2 c : corners) {
        const Vec2 t = gfx::worldToTile(cam_.screenToWorld(c, org));
        tx0 = std::min(tx0, t.x); tx1 = std::max(tx1, t.x);
        ty0 = std::min(ty0, t.y); ty1 = std::max(ty1, t.y);
    }
    const i32 x0 = std::max(0, static_cast<i32>(std::floor(tx0)) - 2);
    const i32 x1 = std::min(world_.size.x - 1, static_cast<i32>(std::ceil(tx1)) + 2);
    const i32 y0 = std::max(0, static_cast<i32>(std::floor(ty0)) - 2);
    const i32 y1 = std::min(world_.size.y - 1, static_cast<i32>(std::ceil(ty1)) + 2);

    // Welt zeichnen: Kacheln, Gebaeude, Karren, Schiffe — der Loewenanteil von prepare()
    const auto tTiles0 = std::chrono::steady_clock::now();
    visibleTiles_ = 0;
    for (i32 ty = y0; ty <= y1; ++ty) {
        for (i32 tx = x0; tx <= x1; ++tx) {
            const auto t = static_cast<usize>(world_.at(tx, ty).terrain);
            const gfx::SpriteRegion& r = sprites_.get(tileSprite_[t], s);
            const Vec2 top = cam_.worldToScreen(gfx::tileToWorld(static_cast<f32>(tx), static_cast<f32>(ty)), org);
            const f32 x = top.x - halfW;
            const f32 y = top.y + tileH - static_cast<f32>(r.h); // Anker: Rauten-Unterkante
            if (x + static_cast<f32>(r.w) < 0 || x > vw || y + static_cast<f32>(r.h) < 0 || y > vh) continue;
            // Flache Kacheln (64x32) in den Boden-Layer, nur hohe (Wald/Berg) nehmen am Tiefensort teil;
            // Wasser in ein eigenes Band mit der Wasser-Pipeline (ein Run, animiert im Shader)
            const bool flat = static_cast<f32>(r.h) == tileH;
            const bool water = sim::isWater(world_.at(tx, ty).terrain);
            const f32 depth = !flat ? static_cast<f32>(tx + ty) : (water ? gfx::kWaterDepth : gfx::kGroundDepth);
            const u8 ov = overlayActive_ ? overlay_[static_cast<usize>(ty) * world_.size.x + tx] : 0;
            batch_.draw(r, x, y, (ov & kOvHit) ? kHitTint : gfx::kWhite, depth, water ? gfx::kFlagWater : 0u);
            ++visibleTiles_;
            if (water && foamSprite_[0] != gfx::kInvalidSprite) { // Kuestenschaum an Kanten zu Land-Nachbarn (Kartenrand zaehlt nicht)
                static const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                const f32 pulse = static_cast<f32>(std::sin(realTime_ * 2.0 + static_cast<f64>(tx + ty) * 0.7));
                const u8 alpha = static_cast<u8>(std::clamp(90.f + 70.f * pulse, 0.f, 255.f));
                for (int k = 0; k < 4; ++k) {
                    const i32 nx = tx + n4[k].x, ny = ty + n4[k].y;
                    if (!world_.inBounds(nx, ny) || !sim::isLand(world_.at(nx, ny).terrain)) continue;
                    const gfx::SpriteRegion& fr = sprites_.get(foamSprite_[k], s);
                    batch_.draw(fr, x, top.y + tileH - static_cast<f32>(fr.h), gfx::rgbaPremul(255, 255, 255, alpha), gfx::kFoamDepth);
                }
            }
            if (overlayOn && (ov & (kOvReach | kOvArea))) {
                const gfx::SpriteRegion& o = sprites_.get(overlaySprite_, s);
                const f32 oy = top.y + tileH - static_cast<f32>(o.h);
                const f32 od = gfx::overlayDepth({tx, ty});
                if (ov & kOvReach) batch_.draw(o, x, oy, kReachColor, od);
                if (ov & kOvArea) batch_.draw(o, x, oy, kAreaColor, od);
            }
        }
    }

    prepareBuildings(f, org);
    carts_.draw(batch_, sprites_, cartSprite_, walkerSprite_, cam_, org, world_, defs_.buildingDefs(), tickAlpha_,
                IRect{x0, y0, x1 - x0 + 1, y1 - y0 + 1});
    ships_.draw(batch_, sprites_, shipSprites_, cam_, org, world_, defs_.shipDefs(), tickAlpha_, selectedShip_);
    addMs(timings_.tiles, tTiles0);

    // Auswahl-Marker: Tile-Cursor auf allen Footprint-Tiles
    if (const sim::Building* sel = selectedBuilding(); sel && cursorSprite_ != gfx::kInvalidSprite && sel->def < defs_.buildings().size()) {
        const gfx::SpriteRegion& r = sprites_.get(cursorSprite_, s);
        const IVec2 fp = defs_.buildings()[sel->def].footprint;
        for (i32 dy = 0; dy < fp.y; ++dy)
            for (i32 dx = 0; dx < fp.x; ++dx)
                gfx::drawTileSprite(batch_, r, cam_, org, sel->origin + IVec2{dx, dy}, gfx::kWhite, gfx::kGhostDepth - 1.f);
    }

    if (!mouseOnUi()) {
        BuildMode::Sprites bs;
        bs.buildings = &buildingSprite_;
        bs.cursor = cursorSprite_;
        buildMode_.drawGhost(batch_, sprites_, cam_, org, world_, defs_.simDefs(), bs, localPlayer_);
    }

    // Bau-/Abriss-Blitze (M9): Footprint-Tiles kurz aufleuchten lassen
    if (overlaySprite_ != gfx::kInvalidSprite) {
        const gfx::SpriteRegion& r = sprites_.get(overlaySprite_, s);
        constexpr f64 kEffectSeconds = 0.45;
        for (const Effect& e : effects_) {
            const f64 age = realTime_ - e.t0;
            if (age < 0 || age > kEffectSeconds) continue;
            const u8 a = static_cast<u8>(200.0 * (1.0 - age / kEffectSeconds));
            const u32 tint = e.ok ? gfx::rgbaPremul(255, 255, 255, a) : gfx::rgbaPremul(255, 80, 60, a);
            for (const IVec2 t : e.tiles) gfx::drawTileSprite(batch_, r, cam_, org, t, tint, gfx::kGhostDepth - 1.f);
        }
        std::erase_if(effects_, [&](const Effect& e) { return realTime_ - e.t0 > kEffectSeconds; });
    }

    // Minimap-Basisbild alle 2 s neu (Terrain aendert sich nur durch Wald pflanzen, Gebaeude kommen dazu)
    if (realTime_ >= minimapNext_) {
        minimap_.rebuild(world_, defs_.buildingDefs());
        minimapNext_ = realTime_ + 2.0;
    }

    // Ton (M10): x0..y1 sind der sichtbare Kachelbereich von oben — genau die Region,
    // aus der sich das Ambiente speist.
    updateAudio(IRect{x0, y0, x1 - x0 + 1, y1 - y0 + 1}, static_cast<f32>(frameDt_));

    { const ScopeMs tmr{timings_.hud}; buildHud(f); } // Top-Bar + Seitenleiste (game_hud.cpp), Tiefenband ueber der Welt

    // Atlas-Prewarm (M9): pro Frame hoechstens einen Sprite der Nachbar-Zoomstufen rastern
    for (const int dz : {-1, 1}) {
        const int lvl = cam_.zoomLevel + dz;
        if (lvl < 0 || lvl >= gfx::kZoomLevels) continue;
        if (sprites_.prewarmStep(gfx::kZoomScales[lvl] * cam_.dpiScale)) break;
    }

    sprites_.flush(f.cmd);
    font_.flush(f.cmd);
    minimap_.flush(f.cmd);
    batch_.upload(f.cmd);
    prepareMs_ = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// Was der Spieler sieht, an das Ambiente weiterreichen. Der Hoerer sitzt in der Mitte des
// freien Viewports (ohne HUD), damit die Seitenleiste das Panorama nicht verzieht.
void Game::updateAudio(IRect visible, f32 dt) {
    if (!audio_.ready()) return;
    const ScopeMs tmr{timings_.audio};
    audio::ListenerView view;
    view.tiles = visible;
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    view.center = gfx::worldToTile(cam_.screenToWorld(viewCenterPx(), org));
    view.zoom = cam_.zoom();
    // Halbe Viewport-Breite in Welt-px, umgerechnet auf die Iso-Achse (tx - ty): x = (tx - ty) * kTileW/2.
    const f32 halfPx = std::max(1.f, hud_.layout().viewport.w * 0.5f);
    view.halfWidthIso = std::max(1.f, halfPx / cam_.scale() / (gfx::kTileW * 0.5f));
    audio_.update(world_, defs_.buildingDefs(), view, dt);
}

// Alle lebenden Gebaeude: Strassen als Basis + Arme (Nachbarschaft zur Render-Zeit), sonst Streifen-Sprite.
void Game::prepareBuildings(const gfx::Frame& f, Vec2 org) {
    const f32 s = cam_.scale();
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(f.height);
    const sim::BuildingDefs bd = defs_.buildingDefs();
    visibleBuildings_ = 0;

    for (usize i = 1; i < world_.buildings.size(); ++i) {
        const sim::Building& b = world_.buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const sim::BuildingDef& d = bd[b.def];
        // Wohnhaeuser: Sprite der Bevoelkerungsstufe
        const gfx::SpriteId spriteId = d.residence && b.tier < tierSprite_.size() ? tierSprite_[b.tier] : buildingSprite_[b.def];
        const gfx::SpriteRegion& r = sprites_.get(spriteId, s);
        const Rect rc = gfx::footprintScreenRect(r, cam_, org, b.origin, d.footprint);
        if (rc.right() < 0 || rc.x > vw || rc.bottom() < 0 || rc.y > vh) continue;
        ++visibleBuildings_;

        if (d.road) {
            const f32 depth = gfx::kRoadDepth; // Strassen liegen flach im Boden-Layer
            gfx::drawTileSprite(batch_, r, cam_, org, b.origin, gfx::kWhite, depth);
            const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (int k = 0; k < 4; ++k)
                if (sim::isRoad(world_, bd, b.origin.x + n4[k].x, b.origin.y + n4[k].y))
                    gfx::drawTileSprite(batch_, sprites_.get(roadArm_[k], s), cam_, org, b.origin, gfx::kWhite, depth);
            continue;
        }
        // Felder/Weiden, die fuer den markierten Hof zaehlen, gruen toenen (wie Wald/Wasser-Tiles)
        const bool hit = overlayActive_ && d.field && (overlay_[static_cast<usize>(b.origin.y) * world_.size.x + b.origin.x] & kOvHit);
        gfx::drawFootprint(batch_, r, cam_, org, b.origin, d.footprint, hit ? kHitTint : gfx::kWhite);

        // Status-Icon ueber der Gebaeudemitte
        gfx::SpriteId icon = gfx::kInvalidSprite;
        switch (b.status) {
        case sim::WorkStatus::NotConnected: case sim::WorkStatus::NoRoad: case sim::WorkStatus::NoResource: icon = iconError_; break;
        case sim::WorkStatus::MissingInput: case sim::WorkStatus::StorageFull: icon = iconWarn_; break;
        default: break;
        }
        if (icon != gfx::kInvalidSprite) { // leicht schwebend (+-2 px), Phase je Gebaeude
            const gfx::SpriteRegion& ir = sprites_.get(icon, s);
            const f32 bob = 2.f * s * static_cast<f32>(std::sin(realTime_ * 3.0 + static_cast<f64>(i) * 1.3));
            batch_.draw(ir, rc.x + rc.w * 0.5f - static_cast<f32>(ir.w) * 0.5f, rc.y - static_cast<f32>(ir.h) * 0.75f + bob,
                        gfx::kWhite, gfx::kGhostDepth - 1.f);
        }
    }
}

void Game::render(gfx::Frame& f) {
    const Vec2 org = cam_.origin(f.width, f.height); // wie in prepare(): Wellen sind weltfest
    gfx::WaterParams water;
    water.origin[0] = org.x;
    water.origin[1] = org.y;
    water.time = static_cast<f32>(std::fmod(realTime_, 16.0)); // Shader-Frequenzen sind Vielfache von 2*pi/16
    water.scale = cam_.scale();
    batch_.render(f.cmd, f.pass, f.width, f.height, water);
}

// Rechtsklick-Ziel: Anleger -> dorthin; Kontor/Gebaeude einer besiedelten Insel -> deren Anleger; sonst das Tile selbst
// (Land -> naechstes Wasser, eigenes Tile = Stopp; sim/ship.h orderMove).
void Game::orderShip(IVec2 target) {
    if (selectedShip_ == 0 || selectedShip_ > world_.ships.size()) return;
    const sim::BuildingDefs bd = defs_.buildingDefs();
    if (const sim::Building* b = world_.buildingAt(target.x, target.y); b && b->def < bd.size()) {
        if (bd[b->def].pier) target = b->origin;
        else if (const sim::BuildingHandle pier = sim::islandPier(world_, bd, b->island, localPlayer_)) target = world_.buildings[pier].origin;
    }
    commands_.push_back(sim::MoveShip{selectedShip_, target});
}

} // namespace anno
