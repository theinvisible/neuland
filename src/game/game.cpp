#include "game/game.h"

#include "core/log.h"
#include "gfx/footprint_draw.h"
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

namespace anno {

namespace {
// data::AnimDriveDef und anno::AnimDrive sind bewusst zwei Enums (data darf game/ nicht kennen) — hier die
// eine Stelle, die sie aufeinander abbildet.
AnimDrive animDrive(data::AnimDriveDef d) {
    switch (d) {
    case data::AnimDriveDef::Distance: return AnimDrive::Distance;
    case data::AnimDriveDef::Time: return AnimDrive::Time;
    case data::AnimDriveDef::Work: break;
    }
    return AnimDrive::Work;
}
} // namespace

// Bildfolgen einer Einheit: je Blickrichtung eine, Tempo aus animations.json. Fehlt der Eintrag, wird die
// Einheit richtungslos aus <sprite>.svg gezeichnet — der Stand vor Devlog 045.
bool Game::loadUnitClips(const char* id, CartRenderer::Clips& out) {
    const data::AnimUnitDef* def = defs_.animations().unit(id);
    const std::string sprite = def ? def->sprite : std::string("units/") + id;
    const int dirs = def ? def->dirs : 1;
    out.tilesPerCycle = def ? def->period : 1.f;
    for (int d = 0; d < 4; ++d) {
        // Bei dirs == 1 zeigen alle vier Richtungen auf dieselbe Bildfolge; bei 4 bekommt jede ihre eigene.
        const std::string name = dirs > 1 ? sprite + "_" + std::to_string(d % dirs) : sprite;
        out.dir[d] = gfx::findClip(sprites_, name, false);
        if (!out.dir[d].valid()) return false;
    }
    return true;
}

bool Game::init(App& app) {
    app_ = &app;
    log::info("Game init");
    videoDriverAtStart_ = settings_.display.videoDriver; // Vergleichswert fuer die Neustart-Warnung
    showDebug_ = opts_.debugPanel; // --debug: F1-Panel sofort auf
    // Der Haken zeigt den Ist-Stand des Geraets: nach --novsync (Laufzeit-Override, main.cpp) oder wenn der
    // Treiber keinen Tearing-Modus kennt, weicht settings.json ab — ohne Angleichung wuerde frame() auf Vulkan
    // sofort "zurueckschalten". Nicht als dirty markieren: geschrieben wird erst, wenn der Nutzer klickt.
    settings_.display.vsync = app_->gpu().vsync();

    if (!defs_.load(paths::asset("defs"))) return false;
    if (!opts_.mapFile.empty() && !defs_.loadIslands(opts_.mapFile)) return false; // --map: andere Karte, gleiche Defs
    if (opts_.noRivers) defs_.disableRivers(); // --no-rivers (Devlog 029)
    mapName_ = defs_.mapgen().name;
    scanMaps();

    // Rasterizer-Thread (M23.2): der Worker liefert Bitmaps, die Library packt sie in den Atlas. Er startet
    // sofort — bis warmBlocking() unten laufen nur Jobs ein, die er ohnehin abarbeiten soll.
    // Fabrik statt Instanz: der Pool baut einen Rasterizer je Thread (THREADING.md R7). 0 Threads =
    // --sync-raster, also inline im Main-Thread als A/B-Referenz.
    const int rasterThreads = opts_.syncRaster ? 0
                              : opts_.rasterThreads > 0 ? opts_.rasterThreads
                                                        : gfx::RasterWorker::defaultThreads();
    raster_.init(&gfx::createPlutoSvgRasterizer, rasterThreads);
    raster_.start();
    if (!sprites_.init(app.gpu().handle(), &raster_, paths::asset("svg"))) return false;
    if (!batch_.init(app.gpu().handle(), app.gpu().swapchainFormat())) return false;
    // 3D-Renderpfad (Devlog 052): scheitert der Aufbau, laeuft das Spiel mit Sprites weiter statt gar nicht.
    if (opts_.render3d && !init3d()) {
        log::warn("--render3d: 3D-Pfad nicht verfuegbar — weiter mit dem Sprite-Renderer");
        opts_.render3d = false;
    }

    const char* names[sim::kTerrainCount] = {"tiles/deep_water", "tiles/water",  "tiles/beach",   "tiles/grass",
                                             "tiles/forest",     "tiles/mountain", "tiles/river"};
    for (int i = 0; i < sim::kTerrainCount; ++i) {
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
        const gfx::RotatedSprite rs = sprites_.findRotated(d.sprite); // Drehvarianten _r1.._r3 optional (Devlog 034)
        if (!rs.valid()) {
            log::error("sprite fehlt: {} (Gebaeude '{}')", d.sprite, d.id);
            return false;
        }
        buildingSprite_.push_back(rs);
    }
    const char* armNames[4] = {"buildings/road_px", "buildings/road_nx", "buildings/road_py", "buildings/road_ny"};
    for (int i = 0; i < 4; ++i) {
        roadArm_[i] = sprites_.find(armNames[i]);
        if (roadArm_[i] == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {}", armNames[i]);
            return false;
        }
    }
    bridgeBase_ = sprites_.find("buildings/bridge_base"); // Devlog 029; fehlt es, zeichnet die Bruecke wie eine Strasse
    if (bridgeBase_ == gfx::kInvalidSprite) log::warn("sprite fehlt: buildings/bridge_base");
    const char* foamNames[4] = {"tiles/foam_px", "tiles/foam_nx", "tiles/foam_py", "tiles/foam_ny"};
    for (int i = 0; i < 4; ++i) {
        foamSprite_[i] = sprites_.find(foamNames[i]);
        if (foamSprite_[i] == gfx::kInvalidSprite) log::warn("sprite fehlt: {} — kein Kuestenschaum", foamNames[i]);
    }
    iconWarn_ = sprites_.find("ui/status_warn");
    iconError_ = sprites_.find("ui/status_error");
    if (iconWarn_ == gfx::kInvalidSprite || iconError_ == gfx::kInvalidSprite)
        log::warn("sprites ui/status_warn oder ui/status_error fehlen — Status-Icons aus");
    overlaySprite_ = sprites_.find("ui/tile_overlay");
    if (overlaySprite_ == gfx::kInvalidSprite) log::warn("sprite ui/tile_overlay fehlt — Radius-Anzeige aus");
    // Einheiten-Bildfolgen (Devlog 045): units/<id>_<dir>[_a<k>].svg. Richtungsabhaengige Sprites duerfen *nicht*
    // ueber findRotated laufen — dessen Spiegel-Rueckfall wuerde sie bei Kartendrehung 1 und 3 umdrehen, obwohl
    // der Richtungsindex die Drehung schon abbildet (gfx::findClip, Parameter `rotated`).
    if (!loadUnitClips("cart", cartSprites_.cart)) log::warn("sprites units/cart_0..3 fehlen — keine Karren sichtbar");
    if (!loadUnitClips("walker", cartSprites_.walker)) log::warn("sprites units/walker_0..3 fehlen — Einwohner werden als Karren gezeichnet");
    for (int h = 0; h < 8; ++h) {
        char name[64];
        std::snprintf(name, sizeof name, "%s_%d", defs_.ships().empty() ? "units/ship" : defs_.ships()[0].sprite.c_str(), h);
        shipSprites_.heading[static_cast<usize>(h)] = sprites_.find(name);
        if (shipSprites_.heading[static_cast<usize>(h)] == gfx::kInvalidSprite) log::warn("sprite fehlt: {} — Schiff unsichtbar", name);
    }
    shipSprites_.marker = sprites_.find("ui/move_marker");
    shipSprites_.select = overlaySprite_;
    shipSprites_.pennant = sprites_.find("ui/pennant"); // M20: Parteifarbe am Mast
    if (shipSprites_.pennant == gfx::kInvalidSprite) log::warn("sprite ui/pennant fehlt — Schiffe ohne Parteiwimpel");
    tierSprite_.clear();
    for (const sim::PopulationDef::Tier& t : defs_.population().tiers) {
        const gfx::RotatedSprite rs = sprites_.findRotated(t.sprite);
        if (!rs.valid()) {
            log::error("sprite fehlt: {} (Stufe '{}')", t.sprite, t.id);
            return false;
        }
        tierSprite_.push_back(rs);
    }
    // Gebaeude-Animationen (Devlog 045): Bildfolge statt Basis-Sprite und/oder ein Overlay darueber. Die Zahlen
    // stehen in animations.json, die Bilder in den Dateinamen — hier trifft beides zusammen, weil nur Game sowohl
    // die Defs als auch die SpriteLibrary kennt.
    buildingClip_.assign(defs_.buildings().size(), {});
    buildingOverlay_.assign(defs_.buildings().size(), {});
    buildingIcon_.clear();
    for (usize i = 0; i < defs_.buildings().size(); ++i) {
        const sim::BuildingDef& d = defs_.buildings()[i];
        // Bau-Menue-Bild: <sprite>_icon.svg, falls vorhanden — sonst das Basis-Sprite. Die Muehle braucht das,
        // weil ihre Fluegel seit dem Overlay nicht mehr im Gebaeude-Sprite stecken.
        const gfx::SpriteId icon = sprites_.find(d.sprite + "_icon");
        buildingIcon_.push_back(icon != gfx::kInvalidSprite ? icon : buildingSprite_[i].base());
        if (i >= defs_.animations().buildings.size()) continue;
        const data::AnimBuildingDef& a = defs_.animations().buildings[i];
        if (a.clip.active()) {
            // Gebaeude-Basisbilder *mit* Drehvarianten: hier ist findRotated richtig.
            buildingClip_[i] = {gfx::findClip(sprites_, a.clip.sprite, true), animDrive(a.clip.drive), a.clip.cycles, a.clip.period};
            if (!buildingClip_[i].valid()) log::warn("sprite {} fehlt — Gebaeude '{}' ohne Bildfolge", a.clip.sprite, d.id);
        }
        if (a.overlay.active()) {
            // Overlays sind Billboards und richtungslos: keine Drehvarianten (rotated = false).
            BuildingOverlay& ov = buildingOverlay_[i];
            static_cast<AnimBinding&>(ov) = {gfx::findClip(sprites_, a.overlay.sprite, false), animDrive(a.overlay.drive),
                                            a.overlay.cycles, a.overlay.period};
            ov.anchor = {a.overlay.ax, a.overlay.ay, a.overlay.az};
            if (!ov.valid()) log::warn("sprite {} fehlt — Gebaeude '{}' ohne Anbau", a.overlay.sprite, d.id);
        }
    }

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
    cam_.zoomLevel = std::clamp(opts_.zoomLevel, 0, gfx::kZoomLevels - 1);
    cam_.dpiScale = app.stats().displayScale;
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
        // worldHash mitloggen: macht `anno --demo --skip N` direkt mit `sim_headless --minutes N/600` vergleichbar.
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
    // Start-Aufwaermen (M23.2): die Sprites der Startstufe und der HUD-Skala synchron abwarten — bisher rasterte
    // der erste Frame sie ohnehin synchron, so ploppen Menue und erster Frame nicht. Danach rastert nur noch
    // der Worker im Hintergrund.
    sprites_.warmBlocking(cam_.scale());
    sprites_.warmBlocking(uiScale());
    // Danach *alle* uebrigen Zoomstufen als Hintergrund-Jobs, von der Startstufe nach aussen: wer gleich
    // zoomt, trifft die Nachbarstufen zuerst fertig an. Bewusst hier und nicht ueber die Frames verteilt —
    // eine neue Stufe kostet ~18 ms auf dem Main-Thread (SpriteAtlas::newPage: 16 MB Alpha-Kopie nullen
    // plus 4096er-Textur), und hier laeuft noch kein Frame, den das ruckeln koennte. Preis dafuer ist der
    // Speicher: acht Stufen sind acht Atlas-Seiten, also 128 MB CPU (nur Alpha) und 512 MB GPU (F1 zeigt es). Dieses
    // Dach erreichte man vorher auch schon, nur eben erst, wenn man einmal durch alle Stufen gezoomt hatte —
    // Stufen werden nie freigegeben (M18.7 waere der Hebel dagegen).
    // Im 3D-Pfad gibt es keine Zoomstufen der Welt-Sprites: dort bleibt es bei der Startstufe (Status-Icons).
    for (int d = 1; d < gfx::kZoomLevels && !opts_.render3d; ++d)
        for (const int lvl : {cam_.zoomLevel - d, cam_.zoomLevel + d})
            if (lvl >= 0 && lvl < gfx::kZoomLevels) sprites_.prewarm(gfx::kZoomScales[lvl] * cam_.dpiScale);
    sim_.start(); // ab hier tickt die Sim auf ihrem eigenen Thread, mit eigener Uhr
    return true;
}

const sim::Snapshot Game::kEmptySnapshot{};

void Game::shutdown() {
    sim_.stop(); // Sim-Thread zuerst anhalten: danach ruehrt sich an der Welt nichts mehr
    raster_.stop(); // dann der Rasterizer: offene Jobs verfallen, die Atlanten unten sind danach unbeobachtet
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

IVec2 Game::hoveredTile() const {
    if (opts_.render3d) { // Strahl durch den Mauspixel, geschnitten mit der Bodenebene
        Vec2 g;
        if (!s3_.cam.groundHit(mousePx_, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight), g)) return {-1, -1};
        const IVec2 t{static_cast<i32>(std::floor(g.x)), static_cast<i32>(std::floor(g.y))};
        return world().inBounds(t.x, t.y) ? t : IVec2{-1, -1};
    }
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const Vec2 v = gfx::worldToTile(cam_.screenToWorld(mousePx_, org)); // View-Tile (kontinuierlich)
    // Erst floor im View-Gitter, dann zurueck in die Welt: toView/fromView sind eine Bijektion auf ganz Z^2, der
    // Bounds-Check in Weltkoordinaten reicht.
    const IVec2 t = view().fromView({static_cast<i32>(std::floor(v.x)), static_cast<i32>(std::floor(v.y))});
    return world().inBounds(t.x, t.y) ? t : IVec2{-1, -1};
}

void Game::frame(f64 dt) {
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
    if (settingsDirty_) { // Regler losgelassen: einmal schreiben, nicht jeden Frame
        settings::save(settings_);
        settingsDirty_ = false;
    }
    cam_.dpiScale = app_->stats().displayScale;
    // Interpolation: seit M15 aus dem Alter des gehaltenen Snapshots statt aus einem Akkumulator im
    // Render-Loop. Bei Pause liefert der Runner -1 und wir halten den letzten Wert — sonst springen
    // Karren und Schiffe im Moment des Pausierens zurueck.
    if (const f32 a = sim_.alphaFor(lease_.stamp()); a >= 0.f) tickAlpha_ = a;
    frameDt_ = dt;
    realTime_ += dt;
    hud_.setViewport(app_->stats().pixelWidth, app_->stats().pixelHeight, uiScale());
    // Im Abriss-Modus zeigt die Markierung auf das Gebaeude, das der Klick auch trifft — also auf den Sprite,
    // nicht auf die Boden-Raute. Nur dort: die Platzier-Modi bauen auf den Boden und bleiben tile-basiert.
    const bool pickForDemolish = buildMode_.mode() == BuildMode::Mode::Demolish && !mouseOnUi();
    buildMode_.hover(mouseOnUi() ? IVec2{-1, -1} : hoveredTile(), pickForDemolish ? pickedOrigin(pickBuilding(mousePx_)) : IVec2{-1, -1});
    if (const IVec2 h = hoveredTile(); h.x >= 0 && !mouseOnUi()) { // Insel unter der Maus merken (Info-Tab, sticky)
        stickyTile_ = h;
        if (const sim::Island* isl = world().islandAt(h.x, h.y)) stickyIsland_ = isl->id;
    }

    // Solange ein HUD-Widget den Fokus hat (M22), gehoeren die Pfeiltasten dem Regler, nicht der Kamera —
    // sonst wuerde beides gleichzeitig laufen (die Kamera pollt den Tastenzustand, das HUD sieht Events).
    Vec2 pan3;          // 3D-Pfad: Scrollrichtung und -tempo dieses Frames, angewandt in updateCamera3d unten
    f32 panSpeed3 = 0.f;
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
            const f32 speedPx = (held(keymap::Action::CameraFast) ? base * 2.f : base) * cam_.dpiScale;
            if (opts_.render3d) {
                pan3 = dir;
                panSpeed3 = speedPx;
            } else {
                cam_.center += normalize(dir) * (speedPx * static_cast<f32>(dt) / cam_.scale());
            }
        }
    }
    // Auch ohne Tastendruck: das weiche Drehen (Q/E, Kompass) laeuft hier weiter und das Ziel bleibt auf der Karte.
    if (opts_.render3d) updateCamera3d(dt, pan3, panSpeed3);
    // Systemtastatur nur einschalten, wenn ein HUD-Textfeld den Fokus hat (M22) — sonst liefert Windows
    // keine SDL_EVENT_TEXT_INPUT, und mit IME stuende sonst dauerhaft ein Kandidatenfenster bereit.
    if (const bool wantText = hud_.wantsTextInput(); wantText != textInputOn_) {
        textInputOn_ = wantText;
        if (wantText) SDL_StartTextInput(app_->window());
        else SDL_StopTextInput(app_->window());
    }
    // Fahrbefehl ohne Weg: einmal melden — nur fuer eigene Schiffe, fremde Fahrten sind nicht unsere Meldung (M20)
    if (selectedShip_ != 0 && selectedShip_ <= world().ships.size() && world().ships[selectedShip_ - 1].owner == localPlayer_) {
        const bool noPath = world().ships[selectedShip_ - 1].noPath;
        if (noPath && !noPathToasted_) toast("Kein Seeweg zum Ziel", true);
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

void Game::render(gfx::Frame& f) {
    const Vec2 org = cam_.origin(f.width, f.height); // wie in prepare(): Wellen sind weltfest
    gfx::WaterParams water;
    water.origin[0] = org.x;
    water.origin[1] = org.y;
    water.time = static_cast<f32>(std::fmod(realTime_, 16.0)); // Shader-Frequenzen sind Vielfache von 2*pi/16
    water.scale = cam_.scale();
    gfx::OutlineParams outline;
    const f32 texel = 1.f / static_cast<f32>(std::max(1u, sprites_.atlasPageSize(cam_.scale())));
    outline.texel[0] = texel;
    outline.texel[1] = texel;
    batch_.render(f.cmd, f.pass, f.width, f.height, water, outline);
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

} // namespace anno
