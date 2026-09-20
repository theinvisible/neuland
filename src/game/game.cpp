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

// Overlay-Bits pro Tile (Game::overlay_)
constexpr u8 kOvReach = 1; // Bauradius eines Hubs (blau)
constexpr u8 kOvArea = 2;  // Rohstoff-Radius eines Betriebs (gelb)
constexpr u8 kOvHit = 4;   // gezaehltes Rohstoff-Tile -> Terrain-Sprite gruen getoent
constexpr u32 kReachColor = gfx::rgbaPremul(70, 150, 255, 100);
constexpr u32 kAreaColor = gfx::rgbaPremul(255, 210, 80, 80);
constexpr u32 kHitTint = gfx::rgba(120, 255, 120);
// Auswahl (Devlog 038): Die Rauten sind seit der Kontur (gfx::kSelectOutline) nur noch die Nebenauskunft
// ("welche Tiles belegt das?") und werden heruntergedimmt — sonst streiten zwei Marker um dieselbe
// Aufmerksamkeit. Der Sprite ui/tile_cursor ist bereits blass (fill-opacity 0.18 + Kontur), der Tint
// multipliziert das noch einmal.
constexpr u32 kSelectFootprint = gfx::rgbaPremul(255, 255, 255, 90);
// Ab welchem Alpha ein Pixel als getroffen gilt. Nicht 0: der Antialiasing-Saum eines Sprites reicht ein bis
// zwei Pixel ueber die sichtbare Kante hinaus und finge sonst Klicks, die eigentlich dem Nachbarn gelten.
constexpr u8 kPickAlpha = 32;
// Wie viel je Frame aus dem Rasterizer in die Atlanten kopiert werden darf (SpriteLibrary::integrate).
constexpr usize kIntegrateBudgetBytes = 8u * 1024 * 1024;
// Halbe Kantenlaenge, um die ein Anbau ueber das Sprite-Rechteck seines Gebaeudes hinausragen darf
// (Welt-Pixel). Weitet Culling und Treffer-Grobfilter auf; grosszuegig statt exakt, weil es nur darum
// geht, dass nichts am Bildrand wegpoppt (Devlog 045).
constexpr f32 kOverlayPad = 64.f;
const BuildingOverlay kNoOverlay{}; // Rueckfall fuer Defs ohne Anbau — spart die Fallunterscheidung am Aufrufort
// Vier Nachbarn in Welt-Richtungen; Reihenfolge = roadArm_ / foamSprite_ (+x, -x, +y, -y)
constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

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
    const bool direct = opts_.demo || !opts_.loadFile.empty() || !opts_.mapFile.empty() || opts_.skipTicks > 0 || opts_.matchGiven();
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
    // eine neue Stufe kostet ~18 ms auf dem Main-Thread (SpriteAtlas::newPage: 64 MB Schattenkopie nullen
    // plus 4096er-Textur), und hier laeuft noch kein Frame, den das ruckeln koennte. Preis dafuer ist der
    // Speicher: acht Stufen sind acht Atlas-Seiten, also 512 MB CPU und 512 MB GPU (F1 zeigt es). Dieses
    // Dach erreichte man vorher auch schon, nur eben erst, wenn man einmal durch alle Stufen gezoomt hatte —
    // Stufen werden nie freigegeben (M18.7 waere der Hebel dagegen).
    for (int d = 1; d < gfx::kZoomLevels; ++d)
        for (const int lvl : {cam_.zoomLevel - d, cam_.zoomLevel + d})
            if (lvl >= 0 && lvl < gfx::kZoomLevels) sprites_.prewarm(gfx::kZoomScales[lvl] * cam_.dpiScale);
    sim_.start(); // ab hier tickt die Sim auf ihrem eigenen Thread, mit eigener Uhr
    return true;
}

std::string Game::quickSavePath() const { return paths::save(kQuickSaveFile); }

bool Game::saveTo(const std::string& p, const std::string& displayName) {
    data::SaveMeta m;
    m.demoActive = demoActive_;
    m.stockIsland = stockIsland_;
    m.camX = cam_.center.x;
    m.camY = cam_.center.y;
    m.zoomLevel = cam_.zoomLevel;
    m.camRot = cam_.rot; // Kartendrehung: camX/camY sind View-Welt-Pixel und nur zusammen mit ihr sinnvoll
    m.timeScale = sim_.timeScale();
    m.mapName = mapName_; // Kartengroesse schreibt save.cpp aus World::size
    m.name = displayName;  // M22: freier Anzeigename, leer bei quick/autosave
    const std::string name = displayName.empty() ? p.substr(p.find_last_of('/') + 1) : displayName;
    // Geschrieben wird aus dem gehaltenen Snapshot — der Sim-Thread tickt dabei weiter, der Snapshot
    // steht still. Genau dafuer wurde `save` in M13 auf den Snapshot umgestellt.
    const bool ok = sim_.save(p, m, snap());
    if (ok) toast("Gespeichert: " + name + " (Tick " + std::to_string(world().tick) + ")");
    else toast("Speichern fehlgeschlagen: " + p, true);
    slotInfoNext_ = 0.0; // Slot-Liste neu lesen
    return ok;
}

// Laden ist seit M15 eine **Anfrage** an den Sim-Thread: es ersetzt die ganze Welt und lief bisher mitten
// im SDL-Event (F9) bzw. mitten in prepare() (Spielstand-Panel) — beides waere mit laufendem Sim-Thread
// ein Datenrennen (THREADING.md §10). Ausgefuehrt wird an einer Tick-Grenze, die Antwort kommt in frame().
bool Game::loadFrom(const std::string& path) {
    // Die Zeitleiste muss die Anfrage begleiten: der Sim-Thread liest keine Dateien, und zwischen dem
    // Laden und dem Scharfschalten der Zeitleiste darf kein Tick liegen.
    if (demo_.timeline.empty()) defs_.loadScenario(paths::asset("scenarios/demo.json"), demo_);
    commands_.clear(); // noch nicht abgeschickte Commands gehoeren zur alten Welt
    clearSelection();
    buildMode_.cancel();
    sim_.requestLoad(path, demo_);
    if (!sim_.threaded()) { // vor start() (--load) und im Sync-Modus liegt das Ergebnis sofort vor
        SimRunner::LoadResult r;
        if (sim_.pollLoadResult(r)) {
            applyLoadResult(r);
            return r.error == data::LoadError::None;
        }
    }
    return true; // die Antwort kommt in frame() an
}

void Game::applyLoadResult(const SimRunner::LoadResult& r) {
    if (r.error != data::LoadError::None) {
        toast(std::string("Laden fehlgeschlagen: ") + data::loadErrorName(r.error), true);
        return;
    }
    lease_ = sim_.acquire(); // die neue Welt
    clearSelection();
    buildMode_.cancel();
    // Aus dem Hauptmenue geladen (M20): die Partie laeuft ab jetzt
    screen_ = Screen::Game;
    inGame_ = true;
    showSaves_ = false;
    // Die geladene Welt hat ihre eigenen Stufen. Das Vortick-Bild eicht der SimHost selbst neu, es gibt
    // also keinen Schein-Aufstieg mehr — der Cooldown deckt nur noch echte Aufstiege direkt nach dem Laden.
    levelUpMute_ = realTime_ + kLevelUpCooldown;
    setTimeScale(r.meta.timeScale);
    demoActive_ = r.meta.demoActive && !demo_.timeline.empty();
    stockIsland_ = (r.meta.stockIsland >= 1 && r.meta.stockIsland <= world().islands.size()) ? r.meta.stockIsland : u8{1};
    if (r.meta.zoomLevel >= 0) {
        cam_.center = {r.meta.camX, r.meta.camY};
        cam_.zoomLevel = std::clamp(r.meta.zoomLevel, 0, gfx::kZoomLevels - 1);
        cam_.rot = r.meta.camRot & 3; // aeltere Staende: 0
    }
    minimapNext_ = 0.0; // Basisbild sofort neu, nicht erst in 2 s
    // Karte des Stands (M18): der Name kommt aus dem Spielstand, nicht aus den geladenen Defs — ein v5-Stand bleibt
    // "unbekannt", geraten wird nichts. Passt er nicht zur aktiven Karte, ist das erklaerbar statt ein HashMismatch.
    mapName_ = r.meta.mapName;
    const std::string size = std::to_string(world().size.x) + "x" + std::to_string(world().size.y);
    toast("Geladen: " + mapName_ + " " + size + ", Tick " + std::to_string(world().tick) + (r.meta.migrated ? " (v5 migriert)" : ""));
    if (r.meta.mapName != defs_.mapgen().name)
        log::info("load: Spielstand von Karte '{}' ({}), aktive Kartendefinition ist '{}'", r.meta.mapName, size, defs_.mapgen().name);
}

// Spielstaende auflisten (M22): <pref>/saves/*.sav ohne die zwei festen. Muster wie scanMaps() unten;
// `saveInfo` dekodiert die ganze CBOR-Payload, deshalb ruft nur das offene Panel hier her (1x/Sekunde).
void Game::scanSaves() {
    for (usize i = 0; i < 2; ++i) fixedInfo_[i] = data::saveInfo(paths::save(kFixedSlots[i].file));
    saves_.clear();
    std::error_code ec;
    const std::filesystem::path dir = paths::save(""); // legt das Verzeichnis bei Bedarf an
    std::vector<std::string> files;
    for (const std::filesystem::directory_entry& e : std::filesystem::directory_iterator(dir, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".sav") continue;
        const std::string file = e.path().filename().string();
        if (file == kQuickSaveFile || file == kAutosaveFile) continue; // stehen oben fest
        files.push_back(file);
    }
    std::sort(files.begin(), files.end());
    for (const std::string& f : files) saves_.push_back({f, data::saveInfo(paths::save(f))});
}

void Game::scanMaps() {
    maps_.clear();
    std::error_code ec;
    const std::filesystem::path dir = paths::asset("defs");
    std::vector<std::string> files;
    for (const std::filesystem::directory_entry& e : std::filesystem::directory_iterator(dir, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ".json") continue;
        const std::string stem = e.path().stem().string();
        if (stem.rfind("islands", 0) != 0) continue; // islands.json, islands_512.json, ...
        files.push_back(e.path().string());
    }
    std::sort(files.begin(), files.end()); // stabile Reihenfolge im Menue: islands.json zuerst, dann islands_*.json
    for (const std::string& f : files) {
        data::Defs::MapInfo info;
        if (data::Defs::peekMap(f, info)) maps_.push_back(std::move(info));
    }
    log::info("karten: {} Datei(en) fuer die Kartenwahl", maps_.size());
}

// Partie aus --human-island / --opponent (M20): Preset-IDs werden gegen ai.json aufgeloest, unbekannte -> normal.
sim::MatchSetup Game::matchFromOptions() const {
    sim::MatchSetup m = sim::defaultMatch(defs_.simDefs(), !opts_.noAi, defs_.mapgen());
    if (opts_.humanIsland > 0) m.humanIsland = static_cast<u8>(std::clamp(opts_.humanIsland, 1, 255));
    if (opts_.noVillages) m.villages.clear(); // M21
    if (!opts_.villages.empty()) {
        m.villages.clear();
        for (const auto& [island, id] : opts_.villages) {
            const int vd = defs_.villageIndex(id.empty() ? "village_south" : id);
            if (vd < 0) { log::warn("--village {}: unbekanntes Dorf-Profil '{}'", island, id); continue; }
            m.villages.push_back({static_cast<u8>(std::clamp(island, 1, 255)), static_cast<u16>(vd)});
        }
    }
    if (!opts_.opponents.empty()) {
        m.opponents.clear();
        for (const auto& [island, preset] : opts_.opponents) {
            sim::AiProfile p{};
            if (defs_.hasAi()) {
                const sim::AiDef::Preset* pr = defs_.ai().preset(preset.empty() ? "normal" : preset);
                if (pr) p = pr->profile;
                else log::warn("--opponent {}: unbekanntes Preset '{}', normal", island, preset);
            }
            m.opponents.push_back({static_cast<u8>(std::clamp(island, 1, 255)), p});
        }
    }
    return m;
}

// Das Szenario geht komplett an die Sim: sie reiht die Startsiedlung ein (buildSettlement auf einer
// Weltkopie) und laesst die Zeitleiste **im Tick** mitlaufen. Vor M15 tat das Game::tick — damit haette
// der Main-Thread die Zuordnung Command->Tick bestimmt und `--demo --skip N` waere nicht mehr bitgleich
// zu `sim_headless`.
void Game::queueScenario(const sim::Scenario& sc) {
    demo_ = sc;
    sim_.requestScenario(demo_, true, true);
    demoActive_ = !demo_.timeline.empty(); // die Sim prueft zusaetzlich, ob es ein Schiff gibt
}

// --demo: Szenario aus assets/scenarios/demo.json (oder --scenario <file>) an die Sim geben (Siedlung laeuft im ersten Tick).
void Game::queueDemoSettlement() {
    sim::Scenario sc;
    if (!defs_.loadScenario(opts_.scenarioFile.empty() ? paths::asset("scenarios/demo.json") : opts_.scenarioFile, sc)) return;
    queueScenario(sc);
    log::info("demo: {} Gebaeude-Posten, {} Zeitleisten-Schritte", demo_.items.size(), demo_.timeline.size());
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
    clearSelection();
    selectedShip_ = 0;
    buildMode_.cancel();
    levelUpMute_ = realTime_ + kLevelUpCooldown; // realTime_ steht waehrend des Vorspulens -> kein Jingle-Gewitter
    stockIsland_ = cityIsland_ = 1;
    cityIslandAuto_ = 0;

    // Drei Anfragen in Reihenfolge; ausgefuehrt werden sie an einer Tick-Grenze auf dem Sim-Thread. Das
    // Lease muss vorher fallen, sonst fehlt dem Runner ein freier Puffer fuer die neue Welt.
    //
    // Waehrend des Vorspulens wird angehalten und danach das Tempo wiederhergestellt: sonst tickt die
    // Sim-Uhr weiter, waehrend der Main-Thread noch wartet, und der Stand waere **nicht** exakt bei
    // `skipTicks`. Der geloggte worldHash soll mit `sim_headless --minutes N` vergleichbar bleiben.
    const f32 restoreSpeed = sim_.timeScale();
    sim_.setTimeScale(0.f);
    lease_.release();
    sim_.requestReset();
    queueScenario(sc);
    sim_.runTicks(static_cast<u64>(std::max(0, skipTicks))); // deterministisch, inkl. Zeitleiste
    sim_.waitIdle();
    lease_ = sim_.acquire();

    // Aufraeumen nach dem Vorspulen: Bau-Blitze und ein evtl. angestossener Autosave gehoeren zu
    // Zwischenzustaenden, die es nie zu sehen gab.
    effects_.clear();
    pendingSavePath_.clear();
    minimapNext_ = 0.0; // Basisbild sofort neu, nicht erst in 2 s
    stockIsland_ = cityIsland_ = homeIsland();
    if (const sim::Building* k = world().building(world().city(homeIsland(), localPlayer_).kontor))
        centerOnTile({static_cast<f32>(k->origin.x) + 1.5f, static_cast<f32>(k->origin.y) + 1.5f});

    const std::string name = std::filesystem::path(file).stem().string();
    log::info("szenario '{}' geladen, {} Ticks vorgespult, {} Gebaeude, worldHash {:016x}", name, skipTicks,
              world().buildings.size() - 1, sim::worldHash(world()));
    toast("Szenario '" + name + "' geladen (" + std::to_string(skipTicks / static_cast<int>(sim::kTicksPerMinute)) + " Spielminuten)");
    sim_.setTimeScale(restoreSpeed); // erst jetzt weiterlaufen lassen — der Stand oben ist exakt bei skipTicks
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
            cam_.center += normalize(dir) * (speedPx * static_cast<f32>(dt) / cam_.scale());
        }
    }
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

// Treffertest gegen die gezeichnete Silhouette (Devlog 038). Ohne das faengt die Boden-Raute den Klick: alles,
// was ein Sprite ueber seinen Footprint hinaus nach oben zeichnet (Dach, Turm, Mast), waere unklickbar, und
// genau die davon verdeckten Tiles waeren es stattdessen.
//
// Laeuft ueber alle lebenden Gebaeude statt ueber eine im letzten prepare() gefuellte Liste: `event` kommt vor
// `prepare`, eine solche Liste waere beim Rand-Scrollen einen Frame alt und muesste bei jedem Weltwechsel
// (Laden, neue Partie) geleert werden. Der Grobfilter unten ist rein arithmetisch, die Sprite-Library sieht
// nur echte Kandidaten — auf einer grossen Karte sind das eine Handvoll statt Tausender.
// Ursprungs-Tile eines Handles ({-1,-1} = keins) — sim::Demolish adressiert ueber ein Tile, nicht ueber ein Handle.
IVec2 Game::pickedOrigin(sim::BuildingHandle h) const {
    const sim::Building* b = world().building(h);
    return b ? b->origin : IVec2{-1, -1};
}

// Das Bild, das fuer `b` in Blickvariante k gezeichnet wird — die eine Quelle fuer prepareBuildings,
// pickBuilding und die Auswahl-Kontur. Heute definiert keine Def eine Bildfolge, der Helfer liefert also
// ueberall das Basis-Sprite; er ist die Naht, die das spaeter gefahrlos macht.
Game::BuildingView Game::buildingFrame(const sim::Building& b, usize index, int k) const {
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const gfx::RotatedSprite* set =
        bd[b.def].residence && b.tier < tierSprite_.size() ? &tierSprite_[b.tier] : &buildingSprite_[b.def];
    if (b.def < buildingClip_.size() && buildingClip_[b.def].valid()) {
        const AnimBinding& a = buildingClip_[b.def];
        set = &a.clip.at(buildingFrameOf(a, b, bd[b.def], index, tickAlpha_, realTime_));
    }
    BuildingView v;
    v.id = set->id[k & 3];
    v.mirror = set->mirror[k & 3];
    v.drawnView = set->drawnView(k);
    return v;
}

sim::BuildingHandle Game::pickBuilding(Vec2 screenPx, f32* outDepth) {
    const f32 s = cam_.scale();
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const gfx::ViewRot vr = view();
    sim::BuildingHandle best = 0;
    f32 bestDepth = 0.f;
    for (usize i = 1; i < world().buildings.size(); ++i) {
        const sim::Building& b = world().buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const gfx::ViewRot::Rect2 v = vr.toViewRect(b.origin, sim::footprintOf(bd, b));
        // Grobfilter ohne Region, exakt aus der Sprite-Konvention (iso.h): der Sprite haengt nur nach *oben*
        // ueber seine Boden-Raute, nie darunter, und seine Breite ist genau (fp.x + fp.y) * 32 Welt-Pixel.
        const Vec2 anchor = cam_.worldToScreen(gfx::footprintAnchor(v.origin, v.fp), org);
        // Ein Anbau darf breiter sein als die Boden-Raute (Rauch weht, Fluegel greifen aus), deshalb den
        // Grobfilter um seine halbe Kantenlaenge aufweiten, sobald einer da ist.
        const f32 pad = b.def < buildingOverlay_.size() && buildingOverlay_[b.def].valid() ? kOverlayPad * s : 0.f;
        if (screenPx.y > anchor.y) continue;
        const f32 left = anchor.x - static_cast<f32>(v.fp.x * (gfx::kTileW / 2)) * s;
        if (screenPx.x < left - pad || screenPx.x >= left + static_cast<f32>((v.fp.x + v.fp.y) * (gfx::kTileW / 2)) * s + pad)
            continue;

        const int k = (b.rot + vr.r) & 3;
        const BuildingView bv = buildingFrame(b, i, k);
        const gfx::SpriteRegion& r = sprites_.get(bv.id, s);
        if (!r.valid()) continue; // noch nicht gerastert: was nicht gezeichnet ist, kann nicht getroffen werden
        const gfx::FootprintHit h = gfx::footprintHitTest(r, cam_, org, v.origin, v.fp, bv.mirror, screenPx);
        if (h.hit && h.depth >= bestDepth && sprites_.alphaAt(bv.id, s, h.sx, h.sy) > kPickAlpha) {
            best = static_cast<sim::BuildingHandle>(i); // >= : bei gleicher Tiefe gewinnt der spaeter gezeichnete
            bestDepth = h.depth;
        }
        // Anbauten zaehlen zur Silhouette: seit die Muehlenfluegel ein eigenes Sprite sind, waere der
        // auffaelligste Teil des Bildes sonst nicht mehr anklickbar und der Klick fiele auf den Boden durch.
        // Geprueft wird das *aktive* Bild, nicht das 80x80-Rechteck — sonst finge das Kreuz seine Luecken mit.
        const BuildingOverlay& ov = b.def < buildingOverlay_.size() ? buildingOverlay_[b.def] : kNoOverlay;
        if (!ov.valid()) continue;
        const f32 od = gfx::overlayAnchorDepth(v.origin, v.fp);
        if (od < bestDepth) continue;
        const u32 frame = buildingFrameOf(ov, b, bd[b.def], i, tickAlpha_, realTime_);
        const gfx::SpriteId oid = ov.clip.at(frame).base();
        const gfx::SpriteRegion& orr = sprites_.get(oid, s);
        if (!orr.valid()) continue;
        const Vec2 ap = gfx::footprintPointToView(v.origin, bd[b.def].footprint, k, bv.drawnView, bv.mirror,
                                                  {ov.anchor.fx, ov.anchor.fy});
        const gfx::AnchoredHit oh = gfx::anchoredHitTest(orr, cam_, org, ap, ov.anchor.z, screenPx);
        if (!oh.hit || sprites_.alphaAt(oid, s, oh.sx, oh.sy) <= kPickAlpha) continue;
        best = static_cast<sim::BuildingHandle>(i);
        bestDepth = od;
    }
    if (outDepth) *outDepth = bestDepth;
    return best;
}

// Radius-Flaechen: Auswahl (Hub -> Bauradius, Betrieb -> Rohstoff-Radius + gezaehlte Tiles) und im Baumodus der
// Bauradius aller Hubs plus der Radius des Ghosts. Nur Anzeige, wird jeden Frame neu berechnet.
void Game::buildOverlayMask() {
    // Overlays kosten das Loeschen der ganzen Karte plus den Strassen-BFS. Beides lohnt nur, wenn ueberhaupt
    // etwas zu markieren ist (Auswahl mit Radius, Bau- oder Pflanzmodus) — sonst waere das bei 1024x1024 rund
    // 1 MB memset je Frame fuer eine leere Maske. Ist nichts aktiv, bleibt overlay_ unberuehrt und die Leser
    // (prepare/prepareBuildings) ueberspringen ihn ueber overlayActive_.
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const sim::Building* selB = selectedBuilding();
    const BuildMode::Mode mode = buildMode_.mode();
    const bool selMarks = selB && selB->def < bd.size() && (bd[selB->def].hub || bd[selB->def].resource.active());
    overlayActive_ = selMarks || mode == BuildMode::Mode::Place || mode == BuildMode::Mode::Plant || mode == BuildMode::Mode::Clear;
    if (!overlayActive_) return;
    overlay_.assign(world().tiles.size(), 0);
    auto forRect = [&](IRect r, auto&& fn) {
        const i32 x0 = std::max(0, r.x), x1 = std::min(world().size.x, r.right());
        const i32 y0 = std::max(0, r.y), y1 = std::min(world().size.y, r.bottom());
        for (i32 y = y0; y < y1; ++y)
            for (i32 x = x0; x < x1; ++x) fn(x, y, overlay_[static_cast<usize>(y) * world().size.x + x]);
    };
    auto markReach = [&](IVec2 origin, IVec2 fp, i32 radius, u8 island) {
        if (island == 0) return;
        forRect(sim::reachRect(origin, fp, radius), [&](i32 x, i32 y, u8& o) {
            if (world().at(x, y).island == island) o |= kOvReach;
        });
    };
    auto markResource = [&](IVec2 origin, IVec2 fp, const sim::BuildingDef::Resource& res) {
        forRect(sim::reachRect(origin, fp, res.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
            const sim::Tile& t = world().at(x, y);
            if (res.terrainMask & sim::terrainBit(t.terrain)) o |= kOvHit;
            if (const sim::Building* fb = world().building(t.building); fb && !res.buildingDefs.empty() &&
                std::find(res.buildingDefs.begin(), res.buildingDefs.end(), fb->def) != res.buildingDefs.end())
                o |= kOvHit;
        });
    };
    // Wie markResource, aber gruen nur, was dieser Betrieb wirklich **beansprucht**: der Arbeitsradius ist
    // unteilbar, aeltere Betriebe derselben Art haben ihren Teil schon weg (sim/buildings.h). `self` 0 = Neubau,
    // also die Ghost-Vorschau. Ohne das zeigte das Overlay Tiles als gezaehlt, die dem Nachbarn gehoeren.
    std::vector<IVec2> claimed;
    auto markClaimed = [&](IVec2 origin, u16 def, u8 owner, sim::BuildingHandle self, u8 rot) {
        const sim::BuildingDef& d = bd[def];
        const IVec2 fp = sim::rotFootprint(d.footprint, rot); // Ghost wie Gebaeude: gedrehter Footprint (M23.5)
        forRect(sim::reachRect(origin, fp, d.resource.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
        });
        sim::claimedResourceTileList(world(), bd, def, origin, owner, self, claimed, rot);
        for (const IVec2 t : claimed)
            if (world().inBounds(t.x, t.y)) overlay_[static_cast<usize>(t.y) * world().size.x + t.x] |= kOvHit;
    };
    // Alle Betriebe, die `pred` erfuellen, mit ihrem Rohstoff-Radius markieren (Felder/Wald: wo darf ich hin?)
    auto markOwners = [&](auto&& pred) {
        for (usize i = 1; i < world().buildings.size(); ++i) {
            const sim::Building& h = world().buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].resource.active() && pred(bd[h.def], h.def))
                markResource(h.origin, sim::footprintOf(bd, h), bd[h.def].resource);
        }
    };

    // snap().hubActive gilt fuer den veroeffentlichten Tick — nur aktive Hubs (Markthaus mit Strasse zum
    // eigenen Kontor) haben einen Bauradius.
    if (selMarks) {
        const sim::BuildingDef& d = bd[selB->def];
        if (d.hub && snap().hubIsActive(selected_)) markReach(selB->origin, sim::footprintOf(bd, *selB), d.radius, selB->island);
        if (d.resource.active()) markClaimed(selB->origin, selB->def, selB->owner, selected_, selB->rot);
    }
    if (buildMode_.mode() == BuildMode::Mode::Place && buildMode_.selectedDef() < bd.size()) {
        for (usize i = 1; i < world().buildings.size(); ++i) {
            const sim::Building& h = world().buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].hub && snap().hubIsActive(static_cast<sim::BuildingHandle>(i)))
                markReach(h.origin, sim::footprintOf(bd, h), bd[h.def].radius, h.island);
        }
        const sim::BuildingDef& sel = bd[buildMode_.selectedDef()];
        if (sel.field && sel.fieldFor >= 0) // Felder: Radien aller passenden Hoefe
            markOwners([&](const sim::BuildingDef&, u16 def) { return static_cast<i32>(def) == sel.fieldFor; });
        const IVec2 hv = mouseOnUi() ? IVec2{-1, -1} : hoveredTile();
        if (hv.x >= 0) {
            const u8 grot = buildMode_.rot();
            if (sel.hub) markReach(hv, sim::rotFootprint(sel.footprint, grot), sel.radius, world().at(hv.x, hv.y).island);
            if (sel.resource.active()) markClaimed(hv, buildMode_.selectedDef(), snap().viewPlayer, 0, grot);
        }
    }
    if (buildMode_.mode() == BuildMode::Mode::Plant || buildMode_.mode() == BuildMode::Mode::Clear) // Wald pflanzen/Roden: Radien aller Holzfaeller (welcher Wald ernaehrt wen?)
        markOwners([](const sim::BuildingDef& d, u16) { return (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) != 0; });
}

void Game::prepare(gfx::Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    // Fertige Bitmaps des Rasterizers in die Atlanten, bevor der Frame Regionen aufloest. Mit Byte-Deckel:
    // beim Vorwaermen aller Zoomstufen treffen sonst hunderte auf einmal ein, und flush() zieht danach je
    // Seite die Huellbox aller Blits hoch. 8 MB je Frame sind bei 60 Hz ~480 MB/s — mehr, als der Rasterizer
    // bei warmem Disk-Cache liefert, der Deckel greift also nur in Spitzen.
    sprites_.integrate(cam_.scale(), kIntegrateBudgetBytes);
    // Einmal melden, wenn alle vorgewaermten Stufen komplett sind — ab hier ruckelt kein Zoomwechsel mehr.
    // Zugleich der Messpunkt fuer die Threadzahl des Rasterizers (Devlog 046).
    if (!prewarmLogged_ && sprites_.prewarmDone()) {
        prewarmLogged_ = true;
        const gfx::SpriteLibrary::Stats& st = sprites_.stats();
        log::info("sprites: alle {} Stufen vorgewaermt — {} Atlas-Seiten ({} MB CPU + ebenso viel GPU), {} gerastert, {} aus dem Cache",
                  st.levels, sprites_.pageCountTotal(), sprites_.atlasBytesTotal() / (1024 * 1024), st.rasterized, st.cacheHits);
    }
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

    // Kartendrehung (Devlog 034): die Schleife laeuft ueber *View*-Tiles (Bildschirm-AABB, Tiefe = vx+vy), die Welt wird
    // je Kachel ueber vr.fromView() gelesen. Bei ungerader Drehung ist die View-Karte (H x W).
    const gfx::ViewRot vr = view();
    const IVec2 vs = vr.viewSize();
    const Vec2 corners[4] = {{0, 0}, {vw, 0}, {0, vh}, {vw, vh}};
    f32 tx0 = 1e9f, ty0 = 1e9f, tx1 = -1e9f, ty1 = -1e9f;
    for (const Vec2 c : corners) {
        const Vec2 t = gfx::worldToTile(cam_.screenToWorld(c, org));
        tx0 = std::min(tx0, t.x); tx1 = std::max(tx1, t.x);
        ty0 = std::min(ty0, t.y); ty1 = std::max(ty1, t.y);
    }
    const i32 x0 = std::max(0, static_cast<i32>(std::floor(tx0)) - 2);
    const i32 x1 = std::min(vs.x - 1, static_cast<i32>(std::ceil(tx1)) + 2);
    const i32 y0 = std::max(0, static_cast<i32>(std::floor(ty0)) - 2);
    const i32 y1 = std::min(vs.y - 1, static_cast<i32>(std::ceil(ty1)) + 2);
    // Die Ecken-AABB dient seit M23.3 nur noch dem Welt-Rechteck fuer alles, das Weltkoordinaten filtert (Karren-Culling,
    // Ton) — bewusst grob, Karren sind keine Kachel-Sprites. Die Kachelschleife selbst laeuft ueber das exakte Sichtband.
    const IRect visibleWorld = vr.fromViewRect(IRect{x0, y0, x1 - x0 + 1, y1 - y0 + 1});
    // Strassenarme und Schaumkanten: Nachbar k liegt in Welt-Richtung kN4[k], gezeichnet wird der Arm der *View*-Richtung.
    int armFor[4];
    for (int k = 0; k < 4; ++k) {
        const IVec2 d = vr.rotDir(kN4[k]);
        armFor[k] = 0;
        for (int j = 0; j < 4; ++j)
            if (kN4[j] == d) armFor[k] = j;
    }

    // Welt zeichnen: Kacheln, Gebaeude, Karren, Schiffe — der Loewenanteil von prepare()
    const auto tTiles0 = std::chrono::steady_clock::now();
    // Regionen einmal je Frame aufloesen statt je Kachel: sprites_.get() kostet ein lround plus eine
    // Linearsuche ueber alle Scale-Stufen, und `s` steht den ganzen Frame fest — in der Schleife waeren
    // das rund 20 000 Aufrufe. Ungerasterte Sprites liefern eine ungueltige Region, die batch_.draw()
    // wie bisher verwirft.
    gfx::SpriteRegion terrainRegion[sim::kTerrainCount];
    for (int i = 0; i < sim::kTerrainCount; ++i) terrainRegion[i] = sprites_.get(tileSprite_[i], s);
    gfx::SpriteRegion foamRegion[4];
    if (foamSprite_[0] != gfx::kInvalidSprite)
        for (int k = 0; k < 4; ++k) foamRegion[k] = sprites_.get(foamSprite_[k], s);
    const gfx::SpriteRegion overlayRegion = overlayOn ? sprites_.get(overlaySprite_, s) : gfx::SpriteRegion{};
    // Strassen (M19) sind Boden, keine Gebaeude: Basis + vier Halbarme einmal je Frame aufloesen, gezeichnet in der
    // Kachelschleife — nur im Sichtfenster, die Arme sind vier Byte-Lesezugriffe statt vier Handle-Verfolgungen.
    const i32 roadDef = sim::roadDefIndex(defs_.buildingDefs());
    const gfx::SpriteRegion roadBase = roadDef >= 0 ? sprites_.get(buildingSprite_[static_cast<usize>(roadDef)].base(), s) : gfx::SpriteRegion{};
    gfx::SpriteRegion roadArm[4];
    for (int k = 0; k < 4; ++k) roadArm[k] = sprites_.get(roadArm_[k], s);
    const gfx::SpriteRegion bridgeBase = bridgeBase_ != gfx::kInvalidSprite ? sprites_.get(bridgeBase_, s) : roadBase; // Devlog 029
    visibleRoads_ = 0;
    const sim::World& w = world(); // das Lease einmal aufloesen, nicht drei- bis siebenmal je Kachel
    visibleTiles_ = 0;
    iteratedTiles_ = 0;
    // Exaktes Sichtband statt Ecken-AABB (M23.3, Devlog 050): je Zeile genau die Spalten, deren Kachel mit dem groessten
    // Terrain-Sprite den Bildschirm beruehren kann — die AABB lief ueber ~doppelt so viele. Der Kachel-Cull unten bleibt:
    // er macht das Ergebnis bitgleich (flache Kacheln im Rand, den nur hohe Sprites fuellen, fallen dort weiter raus).
    // Strasse, Schaum und Overlay haengen am selben Anker und sind nicht groesser als das Terrain — kein Zuschlag.
    f32 maxW = 0.f, maxH = 0.f;
    for (const gfx::SpriteRegion& r : terrainRegion)
        if (r.valid()) { maxW = std::max(maxW, static_cast<f32>(r.w)); maxH = std::max(maxH, static_cast<f32>(r.h)); }
    const gfx::ViewBand band = gfx::visibleBand(s, org, vw, vh, maxW, maxH);
    const IVec2 rows = gfx::bandRows(band);
    for (i32 vy = std::max(0, rows.x), vyEnd = std::min(vs.y - 1, rows.y); vy <= vyEnd; ++vy) {
        const IVec2 span = gfx::rowSpan(band, vy);
        for (i32 vx = std::max(0, span.x), vxEnd = std::min(vs.x - 1, span.y); vx <= vxEnd; ++vx) {
            ++iteratedTiles_;
            const IVec2 wt = vr.fromView({vx, vy}); // Welt-Tile: alles, was die Karte liest, geht ueber wt
            const i32 tx = wt.x, ty = wt.y;
            const sim::Terrain terrain = w.at(tx, ty).terrain;
            const gfx::SpriteRegion& r = terrainRegion[static_cast<usize>(terrain)];
            const Vec2 top = cam_.worldToScreen(gfx::tileToWorld(static_cast<f32>(vx), static_cast<f32>(vy)), org);
            const f32 x = top.x - halfW;
            const f32 y = top.y + tileH - static_cast<f32>(r.h); // Anker: Rauten-Unterkante
            if (x + static_cast<f32>(r.w) < 0 || x > vw || y + static_cast<f32>(r.h) < 0 || y > vh) continue;
            // Flache Kacheln (64x32) in den Boden-Layer, nur hohe (Wald/Berg) nehmen am Tiefensort teil;
            // Wasser in ein eigenes Band mit der Wasser-Pipeline (ein Run, animiert im Shader)
            const bool flat = static_cast<f32>(r.h) == tileH;
            const bool water = sim::isWater(terrain) || sim::isRiver(terrain); // Fluss (Devlog 029): Wasser-Pipeline, eigenes Band
            const f32 depth = !flat ? static_cast<f32>(vx + vy) : (water ? gfx::kWaterDepth : gfx::kGroundDepth);
            const u8 ov = overlayActive_ ? overlay_[static_cast<usize>(ty) * w.size.x + tx] : 0;
            batch_.draw(r, x, y, (ov & kOvHit) ? kHitTint : gfx::kWhite, depth, water ? gfx::kFlagWater : 0u);
            ++visibleTiles_;
            if (w.at(tx, ty).roadOwner != 0 && roadBase.valid()) { // Early-out ueber das Byte: Wasser/Gras zahlen nichts
                gfx::drawTileSprite(batch_, sim::isRiver(terrain) ? bridgeBase : roadBase, cam_, org, {vx, vy}, gfx::kWhite, gfx::kRoadDepth); // Bruecke auf Fluss
                for (int k = 0; k < 4; ++k) // Arme zu jeder Strasse, auch fremden (wie vor M19); Nachbar in Welt, Arm in View
                    if (sim::isRoadAt(w, tx + kN4[k].x, ty + kN4[k].y))
                        gfx::drawTileSprite(batch_, roadArm[armFor[k]], cam_, org, {vx, vy}, gfx::kWhite, gfx::kRoadDepth);
                ++visibleRoads_;
            }
            // Kuestenschaum an Kanten zu Land-Nachbarn (Kartenrand zaehlt nicht). Flussufer (Devlog 029) nutzen dieselben
            // Sprites; Meer gegen Fluss bekommt keinen Schaum, sonst stuende an der Muendung eine Kante im Wasser.
            if (water && foamRegion[0].valid()) {
                // Die Phase kostet ein sin() und haengt nur von (tx + ty) ab — sie erst beim ersten
                // Treffer berechnen: die allermeisten Wasserkacheln haben gar keine Kante zum Land.
                bool haveTint = false;
                u32 tint = 0;
                for (int k = 0; k < 4; ++k) {
                    const i32 nx = tx + kN4[k].x, ny = ty + kN4[k].y;
                    if (!w.inBounds(nx, ny) || !sim::isLand(w.at(nx, ny).terrain) || sim::isRiver(w.at(nx, ny).terrain)) continue;
                    if (!haveTint) {
                        const f32 pulse = static_cast<f32>(std::sin(realTime_ * 2.0 + static_cast<f64>(tx + ty) * 0.7));
                        tint = gfx::rgbaPremul(255, 255, 255, static_cast<u8>(std::clamp(90.f + 70.f * pulse, 0.f, 255.f)));
                        haveTint = true;
                    }
                    const gfx::SpriteRegion& fr = foamRegion[armFor[k]];
                    batch_.draw(fr, x, top.y + tileH - static_cast<f32>(fr.h), tint, gfx::kFoamDepth);
                }
            }
            if (overlayOn && (ov & (kOvReach | kOvArea))) {
                const gfx::SpriteRegion& o = overlayRegion;
                const f32 oy = top.y + tileH - static_cast<f32>(o.h);
                const f32 od = gfx::overlayDepth({vx, vy});
                if (ov & kOvReach) batch_.draw(o, x, oy, kReachColor, od);
                if (ov & kOvArea) batch_.draw(o, x, oy, kAreaColor, od);
            }
        }
    }

    prepareBuildings(f, org);
    carts_.draw(batch_, sprites_, cartSprites_, cam_, org, vr, world(), defs_.buildingDefs(), tickAlpha_, visibleWorld);
    ships_.draw(batch_, sprites_, shipSprites_, cam_, org, vr, world(), defs_.shipDefs(), tickAlpha_, selectedShip_);
    addMs(timings_.tiles, tTiles0);

    // Auswahl-Marker: Kontur entlang der Sprite-Silhouette (Devlog 038) plus Tile-Cursor auf allen
    // Footprint-Tiles — die Kontur zeigt, *was* angeklickt wurde, die Rauten, *welche Tiles* belegt sind.
    if (const sim::Building* sel = selectedBuilding(); sel && sel->def < defs_.buildings().size()) {
        const sim::BuildingDefs bd = defs_.buildingDefs();
        const IVec2 fp = sim::footprintOf(bd, *sel);
        const gfx::ViewRot::Rect2 v = vr.toViewRect(sel->origin, fp);
        // Ein einziger Quad, nicht gestreift: die Kontur liegt ohnehin ueber der ganzen Welt.
        if (batch_.hasOutline()) {
            const int k = (sel->rot + vr.r) & 3;
            const BuildingView bv = buildingFrame(*sel, selected_, k);
            const gfx::SpriteRegion& sr = sprites_.get(bv.id, s);
            const f32 t = static_cast<f32>(gfx::kOutlineRadius);
            if (sr.valid()) {
                const Rect rc = gfx::footprintScreenRect(sr, cam_, org, v.origin, v.fp);
                gfx::SpriteRegion big = gfx::inflate(sr, gfx::kOutlineRadius);
                if (bv.mirror) std::swap(big.u0, big.u1); // spiegeln *nach* dem Aufblasen
                // Wie drawFootprint erst runden, dann verschieben — round(rc.x - t) waere bei rc.x == -0.5 daneben.
                batch_.drawRect(big, std::round(rc.x) - t, std::round(rc.y) - t, static_cast<f32>(big.w), static_cast<f32>(big.h),
                                gfx::kSelectOutline, gfx::kGhostDepth - 1.f, gfx::kFlagOutline);
            }
            // Der Anbau gehoert zur Silhouette: ohne eigene Kontur saehe die markierte Muehle halb markiert aus.
            const BuildingOverlay& ov = sel->def < buildingOverlay_.size() ? buildingOverlay_[sel->def] : kNoOverlay;
            if (ov.valid()) {
                const u32 frame = buildingFrameOf(ov, *sel, bd[sel->def], selected_, tickAlpha_, realTime_);
                const gfx::SpriteRegion& orr = sprites_.get(ov.clip.at(frame).base(), s);
                if (orr.valid()) {
                    const Vec2 ap = gfx::footprintPointToView(v.origin, bd[sel->def].footprint, k, bv.drawnView, bv.mirror,
                                                             {ov.anchor.fx, ov.anchor.fy});
                    const Rect orc = gfx::anchoredScreenRect(orr, cam_, org, ap, ov.anchor.z);
                    const gfx::SpriteRegion obig = gfx::inflate(orr, gfx::kOutlineRadius);
                    batch_.drawRect(obig, orc.x - t, orc.y - t, static_cast<f32>(obig.w), static_cast<f32>(obig.h),
                                    gfx::kSelectOutline, gfx::kGhostDepth - 1.f, gfx::kFlagOutline);
                }
            }
        }
        if (cursorSprite_ != gfx::kInvalidSprite) {
            const gfx::SpriteRegion& r = sprites_.get(cursorSprite_, s);
            for (i32 dy = 0; dy < fp.y; ++dy)
                for (i32 dx = 0; dx < fp.x; ++dx)
                    gfx::drawTileSprite(batch_, r, cam_, org, vr.toView(sel->origin + IVec2{dx, dy}), kSelectFootprint,
                                        gfx::kGhostDepth - 1.f);
        }
    }

    if (!mouseOnUi()) {
        BuildMode::Sprites bs;
        bs.buildings = &buildingSprite_;
        bs.overlays = &buildingOverlay_;
        bs.cursor = cursorSprite_;
        buildMode_.drawGhost(batch_, sprites_, cam_, org, vr, snap(), defs_.simDefs(), bs, localPlayer_);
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
            for (const IVec2 t : e.tiles) gfx::drawTileSprite(batch_, r, cam_, org, vr.toView(t), tint, gfx::kGhostDepth - 1.f);
        }
        std::erase_if(effects_, [&](const Effect& e) { return realTime_ - e.t0 > kEffectSeconds; });
    }

    // Minimap-Basisbild alle 2 s neu (Terrain aendert sich durch Wald pflanzen/roden und Bauen auf Wald, Gebaeude kommen dazu)
    if (realTime_ >= minimapNext_) {
        minimap_.rebuild(world(), defs_.buildingDefs());
        minimapNext_ = realTime_ + 2.0;
    }

    // Ton (M10): der sichtbare Kachelbereich von oben (in Welt-Tiles) — genau die Region,
    // aus der sich das Ambiente speist.
    updateAudio(visibleWorld, static_cast<f32>(frameDt_));

    { const ScopeMs tmr{timings_.hud}; buildHud(f); } // Top-Bar + Seitenleiste (game_hud.cpp), Tiefenband ueber der Welt

    // Atlas-Prewarm: alle Zoomstufen einreihen — idempotent, nach dem ersten Mal kostet das nur den
    // Level-Lookup. Game::init hat sie bereits alle angelegt; hier steht die Schleife fuer den *DPI-Wechsel
    // zur Laufzeit* (Fenster auf einen anderen Monitor: cam_.dpiScale aendert sich und damit die ganze
    // Familie von Scales). Genau dort duerfen nicht acht neue Stufen in einem Frame entstehen, deshalb
    // hoechstens eine neue je Frame — acht mal newPage waeren ~145 ms Stillstand mitten im Spiel.
    bool created = false;
    for (int lvl = 0; lvl < gfx::kZoomLevels; ++lvl) {
        const f32 lvlScale = gfx::kZoomScales[lvl] * cam_.dpiScale;
        if (!sprites_.hasLevel(lvlScale)) {
            if (created) continue;
            created = true;
        }
        sprites_.prewarm(lvlScale);
    }

    sprites_.flush(f.cmd);
    font_.flush(f.cmd);
    minimap_.flush(f.cmd);
    batch_.upload(f.cmd);
    addMs(prepareMs_, t0); // wie die Unter-Timer geglaettet — sonst sind die beiden Panel-Zeilen nicht vergleichbar
}

// Was der Spieler sieht, an das Ambiente weiterreichen. Der Hoerer sitzt in der Mitte des
// freien Viewports (ohne HUD), damit die Seitenleiste das Panorama nicht verzieht.
void Game::updateAudio(IRect visible, f32 dt) {
    if (!audio_.ready()) return;
    const ScopeMs tmr{timings_.audio};
    audio::ListenerView view;
    view.tiles = visible;
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    view.center = this->view().fromViewF(gfx::worldToTile(cam_.screenToWorld(viewCenterPx(), org))); // Hoerer in Welt-Tiles
    view.rot = cam_.rot; // das Panorama folgt der Kartendrehung (soundscape.cpp isoPan)
    view.zoom = cam_.zoom();
    // Halbe Viewport-Breite in Welt-px, umgerechnet auf die Iso-Achse (tx - ty): x = (tx - ty) * kTileW/2.
    const f32 halfPx = std::max(1.f, hud_.layout().viewport.w * 0.5f);
    view.halfWidthIso = std::max(1.f, halfPx / cam_.scale() / (gfx::kTileW * 0.5f));
    audio_.update(world(), defs_.buildingDefs(), view, dt);
}

// Alle lebenden Gebaeude: Strassen als Basis + Arme (Nachbarschaft zur Render-Zeit), sonst Streifen-Sprite.
void Game::prepareBuildings(const gfx::Frame& f, Vec2 org) {
    const f32 s = cam_.scale();
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(f.height);
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const gfx::ViewRot vr = view();
    visibleBuildings_ = 0;

    for (usize i = 1; i < world().buildings.size(); ++i) {
        const sim::Building& b = world().buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const sim::BuildingDef& d = bd[b.def];
        // Wohnhaeuser: Sprite der Bevoelkerungsstufe. Blickvariante = Gebaeude-Rotation + Kartendrehung.
        // Welches *Bild* es ist, entscheidet buildingFrame — dieselbe Stelle, die auch der Treffertest fragt.
        const int k = (b.rot + vr.r) & 3;
        const BuildingView bv = buildingFrame(b, i, k);
        const gfx::SpriteRegion& r = sprites_.get(bv.id, s);
        const gfx::ViewRot::Rect2 v = vr.toViewRect(b.origin, sim::footprintOf(bd, b)); // View-Footprint (Gebaeude-Drehung + 90/270 transponiert)
        const Rect rc = gfx::footprintScreenRect(r, cam_, org, v.origin, v.fp);
        // Ein Anbau haengt ueber dem Sprite und kann breiter sein — sonst poppt er am Bildrand weg, waehrend
        // sein Gebaeude noch draussen liegt.
        const BuildingOverlay& ov = b.def < buildingOverlay_.size() ? buildingOverlay_[b.def] : kNoOverlay;
        const f32 pad = ov.valid() ? (ov.anchor.z + kOverlayPad) * s : 0.f;
        if (rc.right() + pad < 0 || rc.x - pad > vw || rc.bottom() + pad < 0 || rc.y - pad > vh) continue;
        ++visibleBuildings_;

        // Felder/Weiden, die fuer den markierten Hof zaehlen, gruen toenen (wie Wald/Wasser-Tiles)
        const bool hit = overlayActive_ && d.field && (overlay_[static_cast<usize>(b.origin.y) * world().size.x + b.origin.x] & kOvHit);
        const u32 tint = hit ? kHitTint : gfx::kWhite;
        gfx::drawFootprint(batch_, r, cam_, org, v.origin, v.fp, tint, -1.f, bv.mirror);

        // Anbau (Muehlenfluegel): ein einziges Quad, mittenverankert, direkt ueber den Streifen dieses
        // Gebaeudes und unter allem, was ein Band weiter vorn liegt (gfx::overlayAnchorDepth).
        if (ov.valid()) {
            const u32 frame = buildingFrameOf(ov, b, d, i, tickAlpha_, realTime_);
            const gfx::SpriteRegion& orr = gfx::clipRegion(sprites_, ov.clip, 0, s, frame);
            const Vec2 ap = gfx::footprintPointToView(v.origin, d.footprint, k, bv.drawnView, bv.mirror, {ov.anchor.fx, ov.anchor.fy});
            gfx::drawAnchored(batch_, orr, cam_, org, ap, ov.anchor.z, tint, gfx::overlayAnchorDepth(v.origin, v.fp));
        }

        // Status-Icon ueber der Gebaeudemitte
        gfx::SpriteId icon = gfx::kInvalidSprite;
        switch (b.status) {
        case sim::WorkStatus::NotConnected: case sim::WorkStatus::NoRoad: case sim::WorkStatus::NoResource: icon = iconError_; break;
        case sim::WorkStatus::MissingInput: case sim::WorkStatus::StorageFull: case sim::WorkStatus::NoOrder: icon = iconWarn_; break;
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
