#pragma once
#include "audio/audio.h"
#include "core/i18n.h"
#include "core/math.h"
#include "data/defs.h"
#include "data/lang.h"
#include "game/anim.h"
#include "game/build_mode.h"
#include "game/fields3d.h"
#include "game/minimap.h"
#include "game/sim_runner.h"
#include "game/terrain3d.h"
#include "game/units.h"
#include "gfx/camera3d.h"
#include "gfx/font.h"
#include "gfx/icon_atlas.h"
#include "gfx/mesh_renderer.h"
#include "gfx/model_mesh.h"
#include "gfx/outline_pass.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "platform/app.h"
#include "platform/settings.h"
#include "sim/commands.h"
#include "sim/match.h"
#include "sim/scenario.h"
#include "sim/world.h"
#include "ui/hud.h"

#include <array>
#include <memory>
#include <string>
#include <optional>
#include <vector>

namespace neuland {

struct GameOptions {
    bool overview = false; // Kamera auf Kartenmitte statt erster Insel
    bool demo = false;     // Demo-Siedlung per Commands um das Kontor setzen (Sichtpruefung)
    int skipTicks = 0;     // so viele Sim-Ticks beim Start vorspulen (Sichtpruefung spaeter Zustaende, z.B. --demo --skip 2000)
    std::string loadFile;  // Spielstand beim Start laden (data/save.h)
    std::string mapFile;   // --map: Karte (islands.json) statt assets/defs/islands.json; --size bleibt die Fenstergroesse (M18)
    std::string scenarioFile; // --scenario: Szenario-Datei fuer --demo statt assets/scenarios/demo.json (M18)
    f32 uiScale = 0.f;     // HUD-Skalierung erzwingen (0 = displayScale des Fensters), z.B. 2 fuer 4K-Sichtpruefung
    f32 speed = 1.f;       // Start-Tempo (0 = Pause)
    bool noSound = false;  // --nosound: Audio gar nicht erst starten
    bool noAi = false;     // --no-ai: keine Gegner aufsetzen (Balancing ohne KI-Rauschen messen)
    bool syncSim = false;  // --sync-sim: Sim inline im Main-Thread statt auf eigenem Thread (A/B-Referenz, M15)
    bool syncAi = false;   // --sync-ai: KI-Parteien inline auf dem Sim-Thread planen (A/B-Referenz, M16)
    bool debugPanel = false; // --debug: F1-Panel beim Start offen (Messlaeufe ohne Tastatur, Devlog 049)
    // M20: Partie ohne Menue — --human-island N und --opponent N[:preset] (mehrfach). Aufgeloest in Game::init.
    int humanIsland = 0;                                        // 0 = Default (Insel 1)
    std::vector<std::pair<int, std::string>> opponents;         // (Insel, Preset-ID oder leer = normal)
    std::vector<std::pair<int, std::string>> villages;          // M21: --village N[:profil] ersetzt die Doerfer der Karte
    bool noVillages = false;                                    // M21: --no-villages
    bool noRivers = false;                                      // Devlog 029: --no-rivers (Kontrollkarte ohne Fluesse)
    // --msaa N / --shadows N: Kantenglaettung (1 = aus) und Kantenlaenge der Schattenkarte (0 = keine Schatten) fuer
    // diesen Start. Ohne Schalter gelten die Einstellungen (settings::Graphics, Devlog 057).
    bool msaaGiven = false, shadowsGiven = false;
    int msaa = 4;
    int shadowSize = 4096;
    int texturesOverride = -1;                                  // 0/1: Texturen fuer diesen Lauf erzwingen (--gfx-cycle), -1 = Einstellung
    std::string lang;      // --lang: language code or "pseudo", overrides settings.json for this run (devlog 069)
    std::string openSettings;                                   // --settings <gruppe>: Einstellungen-Fenster beim Start offen (Sichtpruefung ohne Maus)
    bool noVsyncGiven = false;                                  // --novsync: this run also ignores the frame rate limit (devlog 107)
    bool gfxCycle = false;                                      // --gfx-cycle: alle 2 s die naechste Grafik-Kombination anwenden (dito)
    bool cam3dGiven = false;                                    // --cam3d yaw,pitch,dist: Startansicht (Grad, Grad, Tiles)
    f32 cam3dYaw = 0.f, cam3dPitch = 38.f, cam3dDist = 42.f;
    bool cam3dTargetGiven = false;                              // --cam3d ...,x,z: dazu das Tile, auf das sie schaut
    Vec2 cam3dTarget{};
    IVec2 selectTile{-1, -1};                                   // --select x,y: Gebaeude auf diesem Tile beim Start auswaehlen (Sichtpruefung ohne Maus)
    IVec2 demolishTile{-1, -1};                                 // --demolish-at x,y: Abriss-Modus mit der Maus ueber diesem Tile (dito)
    int buildGroup = 0;                                         // --build-group N: open group of the build menu at start (Devlog 098)
    std::string placeDef;                                       // --place-at id,x,y: Baumodus fuer diese Def, Maus ueber dem Tile (Devlog 067)
    IVec2 placeTile{-1, -1};
    bool modelSheet = false;                                    // --model-sheet: alle Modelle im Raster statt der Welt (Devlog 053)
    bool matchGiven() const { return humanIsland > 0 || !opponents.empty() || !villages.empty(); }
};

class Game final : public IGame {
public:
    // `settings` kommt seit M22 aus main.cpp (vor dem Fenster gelesen, damit Groesse/VSync sofort stimmen).
    explicit Game(const GameOptions& opts = {}, const settings::Settings& settings = {}) : opts_(opts), settings_(settings) {}

    bool init(App& app) override;
    // true = das Einstellungen-Fenster hat einen Neustart angefordert (Videotreiber gewechselt).
    // main.cpp wertet das nach app.shutdown() aus.
    bool restartRequested() const { return restartRequested_; }
    void shutdown() override;
    void beginFrame(f64 dt) override;
    void frame(f64 dt) override;
    void prepare(gfx::Frame& f) override;
    void render(gfx::Frame& f) override;
    void gui() override;
    void event(const SDL_Event& e) override;

private:
    // Seitenleisten-Tabs (ui::Hud). Info zeigt Auswahl (Gebaeude/Schiff) oder die Insel unter der Maus.
    enum class Tab : int { Build = 0, Stock = 1, City = 2, Info = 3 };
    // Gruppen im Einstellungen-Fenster (linke Spalte). Reihenfolge = Anzeigereihenfolge.
    enum class SettingsGroup : int { General = 0, Display = 1, Graphics = 2, Keys = 3, Sound = 4, Count = 5 };

    Vec2 mouseToPixels(f32 x, f32 y) const;
    IVec2 hoveredTile() const; // (-1,-1) wenn ausserhalb der Karte
    bool mouseOnUi() const;    // Maus ueber HUD (oder Debug-Panel): Welt-Hover/-Klicks aus
    // Kontinuierliche Welt-Tile-Koordinate unter einem Framebuffer-Pixel (Strahl durch den Pixel, geschnitten mit der
    // Bodenebene) — fuer alles, was nicht selbst zeichnet: Minimap-Rahmen, Kamera-Insel, Hoerer, Drehpunkt.
    Vec2 tileUnderPx(Vec2 px) const;

    // --- Weltbild: 3D-Szene (Devlog 052-054; game_render3d.cpp) -------------------------------------------------
    // Seit Devlog 054 der einzige Renderer der Welt; das HUD liegt als Sprite-Schicht darueber.
    struct Scene3D {
        gfx::Camera3D cam;
        f32 yawGoal = 0.f;     // Q/E und Kompass drehen weich auf dieses Ziel zu ...
        bool turning = false;  // ... solange das hier gesetzt ist (freies Drehen mit der Maus hebt es auf)
        bool orbiting = false; // Drag dreht/neigt (mittlere Maustaste oder Strg + rechte) statt zu schieben
        bool grabbed = false;  // rechte Maustaste: der Bodenpunkt `grabTile` haengt an der Maus
        Vec2 grabTile{};
        gfx::MeshRenderer mesh;
        // Gelaende: ein statisches Netz je Chunk (game/terrain3d.h), gebaut, sobald der Chunk ins Bild kommt, und
        // neu gebaut, wenn seine Pruefsumme wechselt (Wald, Strassen).
        struct Chunk {
            gfx::MeshRenderer::Mesh mesh;
            u64 hash = 0;
            bool built = false;
        };
        std::vector<Chunk> chunks;
        IVec2 grid{};      // Chunks je Achse
        IVec2 worldSize{}; // Kartengroesse, fuer die `chunks` angelegt wurde
        std::vector<u32> visible; // Chunk-Indizes im Sichtkoerper dieses Frames
        u32 hashCursor = 0;       // Reihum-Pruefung der sichtbaren Chunks auf Aenderungen
        gfx::MeshBuilder opaque, water, alpha, scratch;
        std::vector<BuildMode::GhostItem> ghost;
        std::vector<IVec2> ghostFields; // fields being laid out, sorted (game/fields3d.h)
        gfx::SceneParams params;
        u32 chunksDrawn = 0;
        bool ready = false;
        // Modelle (Devlog 053): alle Koerper aus models.json als ein Netz, gezeichnet instanziert.
        gfx::ModelSet modelSet;            // CPU: Netz, Teilbereiche, Huellboxen
        gfx::MeshRenderer::Mesh modelMesh; // dasselbe Netz auf der GPU
        bool modelsDirty = true;           // neu bauen: erster Frame, "Modelle neu laden" (F1)
        std::vector<u32> buildingModel;    // Def-Index -> Modell (kNoPart: Strasse, Wohnhaus)
        std::vector<u32> tierModel;        // Bevoelkerungsstufe -> Modell
        std::vector<std::vector<u32>> levelModel; // Def-Index -> Modell je Ausbaustufe 1..n (Devlog 065), leer = Grundmodell
        std::vector<u32> shipModel;        // ShipDef-Index -> Modell
        std::vector<u32> cartModels, walkerModels; // Varianten, je Einheit eine
        // Sichtbare Arbeiter (Devlog 067, game/workers.h): Def-Index -> "worker:<id>" (geht hin und zurueck) und
        // "workspot:<id>" (steht am Ziel, z. B. der Baum), kNoPart = keins; dazu die Aufteilung des Zyklus.
        struct WorkerLook {
            f32 out = 0.25f, back = 0.75f, reach = 0.f;
            f32 stride = 0.f; // Tiles je Umlauf des distance-Clips (Schritt, Ruderschlag), 0 = keiner
        };
        std::vector<u32> workerModel, workspotModel;
        std::vector<u32> workspotWarm; // "workspot:<id>:warm" on a warm island (Devlog 104), without one the same as workspotModel
        std::vector<WorkerLook> workerLook;
        std::vector<IVec2> workerTiles; // Arbeitsspeicher fuer workerTrip
        std::vector<gfx::MeshBuilder> trees;       // Baumvarianten, werden in die Chunks gebacken
        terrain3d::ChunkLook roadLook;             // texture layers of roads and bridges (models.json), what stands beside them
        // Variants of the small things (models.json: roadside, meadow, forest, beach, mountain), baked into the chunks like the
        // trees; roadLook points at them
        std::vector<gfx::MeshBuilder> leafTrees, rareTrees;
        std::vector<gfx::MeshBuilder> tufts, roadStones, kerbs, flowers, bushes, mushrooms, ferns, logs, shells, driftwood, duneGrass, crags, ore,
            corals, weed, seagrass, clams, urchins, reefRocks;
        std::vector<gfx::MeshBuilder> palms, beachPalms, dryTrees, dryRareTrees, dryTufts, dryBushes, dryCrags; // warm islands (Devlog 104)
        terrain3d::ChunkLook warmLook;             // what grows there; roadLook.warm points at it
        u32 texLayers = 0;                         // Texturschichten auf der GPU (F1-Anzeige)
        // Schatten (Devlog 056): die Sonne zeichnet vor dem Szene-Pass eine Tiefenkarte des sichtbaren Ausschnitts.
        // Hinein gehen auch Chunks und Gebaeude knapp ausserhalb des Bildes, deren Schatten hineinfaellt.
        bool texturesOn = true;                    // angewandter Stand der Einstellung "Texturen"
        bool shadowPass = false;                   // dieses Frame gibt es eine Schattenkarte
        gfx::Mat4 lightViewProj;
        f32 shadowTexel = 0.f;                     // Tiles je Texel der Karte (F1-Anzeige)
        std::vector<gfx::Vec3> receivers;          // Arbeitsliste fuer gfx::fitShadow
        std::vector<u32> shadowChunks;             // Chunk-Indizes im Ausschnitt der Sonne
        u32 shadowHashCursor = 0;                  // Reihum-Pruefung dieser Chunks auf Aenderungen
        struct Inst {
            u32 part = 0; // Index in modelSet.parts
            gfx::ModelInstance data{};
        };
        std::vector<Inst> solid, translucent;            // Instanzen dieses Frames (Ghosts sind halbtransparent)
        std::vector<gfx::ModelInstance> instData;        // beide Listen nach Teilnetz geordnet hintereinander
        std::vector<gfx::ModelDraw> solidDraws, translucentDraws;
        std::vector<Inst> casters;                       // Gebaeude ausserhalb des Bildes, die nur Schatten werfen
        std::vector<gfx::ModelDraw> casterDraws;
        // Auswahl-Kontur (Devlog 055): die markierten Instanzen gehen zusaetzlich in eine Maske, aus der im
        // Haupt-Pass ein Ring um ihre Silhouette wird. Leer = nichts markiert, kein Pass.
        gfx::OutlinePass outline;
        std::vector<Inst> outlined;
        std::vector<gfx::ModelDraw> outlineDraws;
        u32 outlineColor = 0;     // vormultipliziert
        f32 outlineFloorY = 0.f;  // Welt-Hoehe, unter der die Maske nichts schreibt (Boden bzw. Wasserlinie)
        bool sheetCentered = false;                      // --model-sheet: Kamera steht schon ueber dem Bogen
        // Vorschaubilder der Modelle fuers HUD (Devlog 054): Zelle = Modell-Index. Neu gezeichnet, wenn die Modelle
        // neu gebaut wurden; die Instanzen dafuer haengen in dem Frame hinten an instData.
        gfx::IconAtlas icons;
        bool iconsDirty = false;
        u32 iconInstBase = 0;                            // erste Icon-Instanz in instData (nur im Frame mit iconsDirty)
        struct IconDraw {
            u32 cell = 0;
            gfx::Mat4 viewProj;
            gfx::Vec3 eye{};
            u32 firstDraw = 0, drawCount = 0; // Bereich in iconDraws
        };
        std::vector<IconDraw> iconCells;
        std::vector<gfx::ModelDraw> iconDraws;
    };
    Scene3D s3_;
    bool init3d();
    void shutdown3d();
    // Grafik-Einstellungen (Devlog 057): was gilt — der Startschalter, sonst settings.json — und das Anwenden im
    // Betrieb. applyGraphics3d laeuft aus frame() vor dem GPU-Frame (graphicsPending_), nie aus dem HUD heraus.
    int gfxMsaa() const { return opts_.msaaGiven ? opts_.msaa : settings_.graphics.msaa; }
    int gfxShadowSize() const { return opts_.shadowsGiven ? opts_.shadowSize : settings_.graphics.shadowSize; }
    bool gfxTextures() const { return opts_.texturesOverride >= 0 ? opts_.texturesOverride != 0 : settings_.graphics.textures; }
    void applyGraphics3d();
    void resetChunks3d();                 // Weltwechsel: alle Gelaendenetze verwerfen
    void buildModels3d();                 // models.json -> ein Netz + Tabellen; verwirft die Chunks (Baeume)
    u32 modelOf3d(u16 def, u8 tier, u8 level = 0) const;
    f32 modelTop3d(u16 def, u8 tier, u8 level = 0) const;
    f32 markerTop3d(u16 def, u8 tier, u8 level = 0) const; // where the status icon and the ghost label sit (ModelDef::marker)
    template <class Phase>
    void emitModel3d(std::vector<Scene3D::Inst>& list, u32 model, const gfx::Affine& m, u32 tint, u32 party, Phase&& phase, const FieldLook& field = {}) const;
    void flushInstances3d(std::vector<Scene3D::Inst>& list, std::vector<gfx::ModelDraw>& draws);
    // Die Instanzen eines Gebaeudes bzw. Schiffs in ihrer *aktuellen* Stellung (Rotoren, Schaukeln) — die eine
    // Quelle fuer Zeichnen, Kontur und Treffertest: was man sieht, ist, was man trifft.
    bool warmIsland3d(IVec2 tile) const; // does the tile belong to a warm island (Devlog 104)?
    void buildingInstances3d(const sim::Building& b, usize index, u32 tint, std::vector<Scene3D::Inst>& out) const;
    void shipInstances3d(const sim::Ship& ship, usize index, u32 tint, std::vector<Scene3D::Inst>& out) const;
    // Naechster Schnitt des Strahls mit den Dreiecken dieser Instanzen.
    bool rayInstances3d(const gfx::Ray3& ray, std::span<const Scene3D::Inst> insts, f32& t) const;
    void prepareModelSheet3d(const gfx::Frustum& frustum); // --model-sheet
    void prepareIcons3d();                // Instanzen und Kameras fuer die Vorschaubilder sammeln (nur wenn iconsDirty)
    void drawIcons3d(gfx::Frame& f);      // ... und in den Icon-Atlas zeichnen, vor dem Szene-Pass
    // Vorschaubild eines Gebaeudes / einer Wohnstufe fuers HUD; ungueltig, bis der erste Frame gezeichnet ist.
    gfx::SpriteRegion buildingIcon(u16 def) const { return s3_.icons.region(modelOf3d(def, 0)); }
    gfx::SpriteRegion tierIcon(usize tier) const { return tier < s3_.tierModel.size() ? s3_.icons.region(s3_.tierModel[tier]) : gfx::SpriteRegion{}; }
    IRect prepareWorld3d(gfx::Frame& f);  // Gegenstueck zu prepareWorld2d: Netze bauen und hochladen
    void drawScene3d(gfx::Frame& f);      // Szene-Pass (Farbe + Tiefe), am Ende von prepare()
    void updateCamera3d(f64 dt, Vec2 panDir, f32 speedPx); // gehaltene Kameratasten, Rand-Scrollen, weiches Drehen
    // Treffertest: Strahl durch den Pixel gegen die *Form* der Modelle (ihre Dreiecke, samt Rotoren in der
    // aktuellen Stellung); der Quader um das Modell ist nur der Vorfilter. `outDepth` ist der negative
    // Strahlparameter (groesser = naeher), damit der Aufrufer Schiff gegen Gebaeude abwaegen kann. 0 = kein Treffer.
    // Schiffe sind klein: verfehlt der Strahl den Rumpf knapp, zaehlt ihr Quader trotzdem — dann aber hinter
    // jedem Gebaeude.
    sim::BuildingHandle pickBuilding(Vec2 screenPx, f32* outDepth = nullptr) const;
    u16 pickShip(Vec2 screenPx, f32* outDepth = nullptr) const;
    void queueDemoSettlement();
    // Szenario an die Sim uebergeben: sie reiht die Startsiedlung ein und laesst die Zeitleiste im Tick
    // mitlaufen. Seit M15 sim-seitig — sonst haengt die Zuordnung Command->Tick am Main-Thread.
    void queueScenario(const sim::Scenario& sc);
    // Debug (F1): Welt neu aufbauen, Szenario einreihen, `skipTicks` vorspulen. Spart beim manuellen Testen das
    // Nachbauen einer Siedlung von Hand; deterministisch, derselbe Weg wie `--demo --skip`.
    bool startScenario(const std::string& file, int skipTicks);
    void scanScenarios(); // assets/scenarios/*.json einlesen (einmal beim Start)
    // Kartenwahl (M18): assets/defs/islands*.json auflisten. Die Standardkarte bleibt Default fuer --demo, sim_headless und Tests.
    void scanMaps();
    // Hauptmenue (M20, game_menu.cpp): Overlay ueber einer pausierten Welt. Neues Spiel = Karte, Startinsel, Gegner je
    // Insel mit Profil (Voreinstellung oder drei Achsen); Laden/Optionen oeffnen die bestehenden Fenster.
    enum class Screen : u8 { Menu, NewGame, Game };
    struct NewGameDraft {
        usize mapIndex = 0;
        u8 humanIsland = 1;
        std::vector<sim::AiProfile> role; // je Insel (Index = ID - 1); economy 0 = frei (keine KI)
        std::vector<u8> village;          // M21: 1 = Eingeborenendorf auf dieser Insel (schliesst KI/Spieler dort aus)
        std::vector<std::string> villageId; // Dorf-Profil je Insel (aus der Karte, sonst village_south)
        u8 focusIsland = 0;               // Insel, deren Achsen unten editiert werden
    };
    void openMenu();                        // Esc im Spiel / "+" in der Top-Bar: Partie pausieren, Menue zeigen
    void resumeGame();                      // "Weiter"
    void hudMenuBackdrop();
    void hudMainMenu();
    void hudNewGamePanel();
    void draftForMap(usize mapIndex);       // Draft aus settings.json oder der Default-Partie fuer diese Karte
    sim::MatchSetup toSetup(const NewGameDraft& d) const;
    bool startMatch(const NewGameDraft& d); // Karte laden, Welt mit Partie-Setup neu aufbauen
    sim::MatchSetup matchFromOptions() const; // --human-island/--opponent (Preset-IDs gegen ai.json)
    // Auswahl: lebendes Gebaeude zu selected_ (Handle-Reuse nach Abriss wird ueber origin erkannt), sonst nullptr + reset.
    const sim::Building* selectedBuilding();
    void selectTile(IVec2 t);
    void selectBuilding(sim::BuildingHandle h); // Handle + Ursprung setzen (Strassen/tote Handles: hebt auf)
    IVec2 pickedOrigin(sim::BuildingHandle h) const; // Ursprungs-Tile dazu, {-1,-1} = keins
    void clearSelection();
    void showInfoTab();           // Auswahl -> Info-Tab (merkt sich den vorigen Tab)
    void buildOverlayMask();      // overlay_ pro Frame aus Auswahl + Baumodus
    void orderShip(IVec2 target); // MoveShip fuer das ausgewaehlte Schiff einreihen
    void selectNextShip();        // Tab: naechstes Schiff waehlen + Kamera zentrieren
    void focusNextIsland();       // N: Kamera auf das Kontor der naechsten besiedelten Insel
    void centerOnTile(Vec2 worldTile); // Kamera: Welt-Tile (kontinuierlich) in die Mitte des freien Viewports (ohne HUD)
    Vec2 viewCenterPx() const;    // Mitte des freien Viewports in Framebuffer-px
    void rotateView(int delta);   // +-1 Viertel, weich; der Weltpunkt unter der Viewport-Mitte bleibt stehen

    // Gebaeude-Drehung (M23.5): wie viele Stufen bietet dieses Def? Richtungslose (Strasse, Feld) keine, alle
    // anderen vier — ein Modell sieht aus jeder Richtung anders aus.
    u8 buildRotSteps(u16 def) const;
    void selectBuild(u16 def);    // Def waehlen und die stehengebliebene Drehung auf seinen Zyklus holen
    void rotateBuild(int delta);  // `,`/`.` im Baumodus
    u8 cameraIsland() const;      // besiedelte Insel um die Viewport-Mitte (Stadt-Tab), 0 = keine in der Naehe
    void setTimeScale(f32 s);
    void toast(std::string text, bool warn = false, f32 seconds = 3.f);
    // Save/Load (data/save.h): Speichern laeuft an der Tick-Grenze (frame() nach dem Tick-Block), Laden sofort.
    // Zwei feste Staende: quick.sav (F5/F9) und autosave.sav (Intervall: Einstellungen). Alles andere sind
    // seit M22 frei benannte Staende im selben Verzeichnis.
    // `displayName` landet als SaveMeta::name im Stand (M22); leer = fester Stand (quick/autosave).
    void requestSave(const std::string& path, std::string displayName = {}) {
        pendingSavePath_ = path;
        pendingSaveName_ = std::move(displayName);
    }
    void onTabHidden(bool hidden); // browser version: pause, save and be quiet in the background
    void quickSave() { requestSave(quickSavePath()); }
    void quickLoad() { loadFrom(quickSavePath()); }
    // Antwort auf eine Ladeanfrage (laeuft seit M15 auf dem Sim-Thread): UI-Zustand nachziehen.
    void applyLoadResult(const SimRunner::LoadResult& r);
    // Weltwechsel (Laden, neues Spiel, Szenario): *ein* Protokoll statt fuenf leicht verschiedener Kopien.
    // `beforeWorldChange` vor der Anfrage — was der Main-Thread gegen die alte Welt gesammelt oder gewaehlt hat
    // (Commands, Auswahl, Baumodus, Routenentwurf). `onWorldReplaced` nach dem Pachten der neuen Welt — alles,
    // was an Handles, Schiffsnummern oder Zwischenstaenden der alten hing (Effekte, Autosave, Minimap, Jingles).
    // Beides ist idempotent; `onWorldReplaced` raeumt die Auswahl noch einmal, weil zwischen Anfrage und
    // Ergebnis (asynchrones Laden) Frames liegen, in denen geklickt werden kann.
    void beforeWorldChange();
    void onWorldReplaced();
    bool saveTo(const std::string& path, const std::string& displayName = {});
    bool loadFrom(const std::string& path);
    std::string quickSavePath() const;
    void hudSavePanel(); // Spielstand-Panel unter der Top-Bar
    // Die zwei festen Staende. Alles andere sind seit M22 freie Namen: Datei = data::saveSlug(Name),
    // Anzeigename in SaveMeta::name. Diese beiden Dateinamen stehen genau hier — sonst nirgends.
    static constexpr const char* kQuickSaveFile = "quick.sav";
    static constexpr const char* kAutosaveFile = "autosave.sav";
    struct SaveSlot {
        TextKey label;
        const char* file;
        bool writable; // Autosave schreibt die Sim, nicht der Knopf
    };
    static constexpr SaveSlot kFixedSlots[2] = {{TextKey("Quick (F5/F9)"), kQuickSaveFile, true}, {TextKey("Autosave"), kAutosaveFile, false}};
    // Freie Staende aus <pref>/saves/*.sav (ohne die festen), einmal je Sekunde eingelesen.
    struct SaveEntry {
        std::string file; // Dateiname mit Endung
        data::SaveInfo info;
        std::string label() const { return info.name.empty() ? file.substr(0, file.size() - 4) : info.name; }
    };
    void scanSaves();
    std::vector<SaveEntry> saves_;
    data::SaveInfo fixedInfo_[2]{};
    std::string saveName_;         // Textfeld im Spielstand-Panel
    std::string saveDeleteAsk_;    // Datei, deren Loeschen auf den zweiten Klick wartet
    // Videotreiber-Wechsel (M23, nur Linux): der Wert beim Programmstart, damit das Einstellungen-Fenster
    // erkennt, ob die Auswahl inzwischen davon abweicht. Der Vergleich gegen SDL_GetCurrentVideoDriver()
    // taugt dafuer nicht — bei "Automatik" gibt es nichts zu vergleichen.
    std::string videoDriverAtStart_;
    f32 hiddenSpeed_ = 0.f;         // browser version: speed before the tab was hidden, 0 = it was paused
    bool restartRequested_ = false; // main.cpp startet den Prozess nach dem Herunterfahren neu
    bool restartAsk_ = false;       // Neustart-Knopf wartet auf den zweiten Klick

    // HUD (game_hud.cpp): einmal pro Frame in prepare(), Aktionen wirken direkt (Commands, BuildMode, Auswahl).
    void buildHud(const gfx::Frame& f);
    void hudTopBar();
    void hudSidebar();
    void hudGhostEfficiency(); // Effizienz-Schild ueber dem Bauplatz (Devlog 067)
    void hudBuildTab();
    void hudStockTab();
    void hudCityTab();
    void hudInfoTab();
    void hudBuildingInfo(const sim::Building& b, sim::BuildingHandle handle);
    void hudShipInfo();
    void hudIslandInfo();
    // Einstellungen (Taste O): zentriertes Fenster, links die Gruppen, rechts deren Werte.
    void hudSettingsPanel();
    void hudSettingsGeneral(); // Gruppe "Allgemein" — Autosave, Rand-Scrollen, Tempo, HUD-Groesse
    void applyLanguage();      // loads the catalog for --lang / settings / operating system
    void hudSettingsDisplay(); // Gruppe "Anzeige" (M22) — Fenstergroesse, Vollbild, VSync
    void hudSettingsGraphics(); // Gruppe "Grafik" (Devlog 057) — Schatten, Kantenglaettung, Texturen
    void hudSettingsKeys();    // Gruppe "Tasten" (M22) — Aktion -> zwei Belegungen, Erfassung, Konflikte
    void applyDisplaySettings(); // Fenstergroesse/Vollbild sofort anwenden; VSync nur vormerken (vsyncPending_)
    void hudAudioPanel();      // Gruppe "Sound" — Lautstaerkeregler
    // Nur eins der schwebenden Fenster (Einstellungen/Spielstaende/Hilfe) ist offen.
    void closeOverlays(bool* keep = nullptr);
    void hudMinimap();   // unten in der Seitenleiste: Basisbild + Kontore/Schiffe/Kamera-Rahmen/Route, Klick = hinspringen
    void hudCompass();   // Leiste ueber der Minimap (Devlog 034): links/rechts drehen, Rose zeigt Nord, Klick = zurueck auf Norden
    void hudHelp();      // Hotkey-Uebersicht (H)
    void buildFeedback(usize firstNewCommand); // nach BuildMode::leftUp: Toast bei Fehler, Blitz bei Erfolg
    f32 uiScale() const;
    // Ambiente: was der Spieler gerade sieht (aus dem sichtbaren Kachelbereich in prepare()).
    void updateAudio(IRect visible, f32 dt);
    // "Zoom" fuer den Ton (audio.json zoomVolume): der Vorgabe-Abstand der Kamera ist 1, naeher ist groesser.
    f32 audioZoom() const { return std::clamp(gfx::Camera3D::kDefaultDist / s3_.cam.dist, 0.25f, 4.f); }
    void playCue(audio::Cue cue) { audio_.play(cue); }


    GameOptions opts_;
    App* app_ = nullptr;

    data::Defs defs_;
    SimRunner sim_;             // Sim-Thread + Puffer-Ring; die Welt liegt privat im SimHost darin

    // Genau ein Lease je Frame, geholt in beginFrame(): event(), frame(), gui() und prepare() sehen
    // damit dieselbe Welt — noetig, weil prepare() kartengrosse Caches (overlay_) darauf eicht und das
    // HUD Referenzen in den Snapshot ueber ganze Funktionen haelt.
    SnapshotLease lease_;
    static const sim::Snapshot kEmptySnapshot; // bevor das erste Lease steht (init)

    // Alles, was Game liest, kommt aus dem Snapshot — die lebende Welt ist privat in SimHost.
    const sim::Snapshot& snap() const { return lease_.valid() ? *lease_ : kEmptySnapshot; }
    const sim::World& world() const { return snap().world; }

    std::vector<sim::Command> commands_; // gesammelt pro Frame, angewendet am naechsten Tick
    sim::Scenario demo_;                 // --demo / F1: Szenario inkl. Zeitleiste (Schiff 1), pro Tick abgefragt
    // Szenario-Dateien fuer das Debug-Panel: Pfade und die Anzeigenamen (Dateiname ohne .json), gleiche Reihenfolge.
    std::vector<std::string> scenarioPaths_;
    std::vector<std::string> scenarioNames_;
    u8 stockIsland_ = 1;                 // im Lager-Tab gezeigte Insel (folgt der Auswahl)
    u8 cityIsland_ = 1;                  // im Stadt-Tab gezeigte Insel / Stadt (folgt der Kamera, Liste ueberschreibt)
    u8 cityIslandAuto_ = 0;              // zuletzt automatisch erkannte Kamera-Insel (Flankenerkennung)
    BuildMode buildMode_;
    u16 selectedShip_ = 0; // ausgewaehltes Schiff (Nr. + 1), exklusiv zu selected_

    // Sprites (SVG, zur Laufzeit gerastert) gibt es seit Devlog 054 nur noch fuers HUD: Rahmen, Icons, Waren —
    // und die Status-Icons, die als Billboards ueber den Gebaeuden der 3D-Szene stehen.
    gfx::SpriteLibrary sprites_;
    gfx::SpriteBatch batch_;
    gfx::Font font_;
    gfx::SpriteId iconWarn_ = gfx::kInvalidSprite;  // ui/status_warn (Rohstoff fehlt, Lager voll)
    gfx::SpriteId iconError_ = gfx::kInvalidSprite; // ui/status_error (nicht verbunden, kein Rohstoff)
    std::vector<gfx::SpriteId> goodIcon_;              // Index = Ware (assets/svg/goods/<id>.svg), kInvalidSprite = Text

    // HUD
    ui::Hud hud_;
    ui::HudSprites hudSprites_;
    Tab tab_ = Tab::Build;
    Tab tabBeforeInfo_ = Tab::Build;
    int buildGroup_ = 0; // open group of the build menu (Devlog 098), not saved
    u8 stickyIsland_ = 0;      // zuletzt gehoverte Insel (Info-Tab flackert nicht beim Wechsel auf die Leiste)
    IVec2 stickyTile_{-1, -1};
    std::vector<u8> unlockedSeen_; // which buildings were available last frame (Devlog 081), empty = world is new
    std::vector<i32> depositsSeen_; // what the deposits held last frame (Devlog 082), empty = world is new
    std::vector<u8> declineSeen_;   // own houses already warned about a decline (Devlog 090), empty = world is new
    std::string toast_;
    bool toastWarn_ = false;
    f64 toastUntil_ = 0.0;     // Spielzeit-unabhaengig: Sekunden Echtzeit (frame dt akkumuliert)
    f64 realTime_ = 0.0;
    bool showHelp_ = false;    // Hotkey-Uebersicht (H)
    bool noPathToasted_ = false;
    Minimap minimap_;
    f64 minimapNext_ = 0.0;    // naechster Neuaufbau des Basisbilds (Echtzeit)
    // Bau-/Abriss-Feedback (M9): kurzer Blitz auf den Footprint-Tiles
    struct Effect {
        std::vector<IVec2> tiles;
        f64 t0 = 0.0;
        bool ok = true;
    };
    std::vector<Effect> effects_;

    // Overlay-Bits pro Tile (overlay_). Hier statt dateilokal, weil beide Renderpfade sie lesen.
    static constexpr u8 kOvReach = 1; // Bauradius eines Hubs (blau)
    static constexpr u8 kOvArea = 2;  // Rohstoff-Radius eines Betriebs (gelb)
    static constexpr u8 kOvHit = 4;   // gezaehltes Rohstoff-Tile -> gruen getoent
    std::vector<u8> overlay_; // pro Tile: Overlay-Bits (kOv*), nur gefuellt wenn overlayActive_
    bool overlayActive_ = false; // false: nichts zu markieren, overlay_ ist ungueltig und wird nicht gelesen

    // worldHash fuers Debug-Panel: laeuft ueber alle Tiles und waere je Frame zu teuer (bei 1024^2 rund
    // 1 Mio. Tiles). Hoechstens einmal je Sim-Tick, und nur solange das Panel offen ist.
    u64 debugHash_ = 0;
    u64 debugHashTick_ = ~0ull;
    // Partei, die dieses Spiel steuert (M12). Kein Sim-Zustand — geht in SaveMeta, nicht in den worldHash.
    u8 localPlayer_ = 1;
    u8 homeIsland() const; // Heimatinsel des Spielers (aeltestes Kontor), 1 ohne Kontor (M20)
    sim::BuildingHandle selected_ = 0; // ausgewaehltes Gebaeude (Handle), 0 = nichts
    IVec2 selectedOrigin_{};

    // Ton und Dateisystem gehoeren nicht in den Sim-Tick (THREADING.md §10) — er laeuft seit M15 auf
    // einem eigenen Thread, wo beides verboten ist. Der Tick meldet nur Ereignisse (SimHost::TickEvent),
    // abgeholt und ausgefuehrt wird hier, im Main-Thread.
    f32 tickAlpha_ = 0.f; // Anteil des laufenden Sim-Ticks (aus dem Alter des Leases), fuer die Interpolation

    bool showDebug_ = false;   // F1
    std::string pendingSavePath_; // nicht leer: speichern im naechsten frame() (nach den Ticks, Commands leer)
    std::string pendingSaveName_; // Anzeigename dazu (M22), leer bei quick/autosave
    bool showSaves_ = false;      // Spielstand-Panel offen
    bool showSettings_ = false;   // Einstellungen-Fenster offen (O)
    Screen screen_ = Screen::Game; // M20: Hauptmenue-Zustand; ausserhalb von Game ist die Sim pausiert
    bool inGame_ = false;          // eine Partie laeuft (Weiter/Esc-Rueckkehr moeglich)
    f32 resumeSpeed_ = 1.f;        // zuletzt gewaehltes Tempo > 0: fuer "Weiter" nach Menue und Pause
    NewGameDraft draft_;
    Vec2 fbSize_;                  // Framebuffer in px (buildHud) fuer Menue-Backdrop und -Zentrierung
    std::vector<data::Defs::MapInfo> maps_; // Kartenliste aus assets/defs/islands*.json
    std::string mapName_;         // Karte der laufenden Welt: aus defs_.mapgen().name, beim Laden aus SaveMeta (v5: "unbekannt")
    SettingsGroup settingsGroup_ = SettingsGroup::General;
    // Gruppe "Tasten" (M22): waehrend der Erfassung wartet Game::event auf den naechsten Tastendruck.
    int bindSlot_ = -1;                                    // -1 = nicht am Umbelegen
    keymap::Action bindAction_ = keymap::Action::Count;
    f64 slotInfoNext_ = 0.0;      // Slot-Infos hoechstens 1x je Sekunde lesen, solange das Panel offen ist
    std::string replayText_;      // Ergebnis der letzten Replay-Pruefung im F1-Panel (M15)
    // Routen-Editor (Info-Tab, Schiff): Entwurf je ausgewaehltem Schiff
    sim::TradeRoute routeDraft_;
    u16 routeDraftShip_ = 0;
    usize routeStop_ = 0; // M21: im Editor gewaehlter Stop
    bool dragging_ = false;
    Vec2 rmbDownPx_;
    Vec2 mousePx_;
    u32 visibleBuildings_ = 0;
    u32 visibleTiles_ = 0; // Kacheln der sichtbaren Gelaende-Chunks (F1-Panel)
    f64 prepareMs_ = 0; // ganzes prepare(), ueber addMs geglaettet wie die Timings darunter (sonst unvergleichbar)
    // Aufschluesselung der CPU-Zeit des **Main-Threads** fuer das F1-Panel, exponentiell gemittelt
    // (ScopeMs in game.cpp). Tick und Publish laufen seit M15 auf dem Sim-Thread und kommen aus
    // SimRunner::stats().
    // Reine Messung: nichts davon beeinflusst die Sim.
    struct Timings {
        f64 overlay = 0, tiles = 0, hud = 0, audio = 0; // Tick und Publish misst seit M15 der SimRunner
    };
    Timings timings_;

    // Ton (M10): Musik + kamera-getriebenes Ambiente. Ohne Geraet/Assets bleibt alles stumm.
    audio::AudioSystem audio_;
    settings::Settings settings_;
    std::vector<data::Language> languages_; // English plus every language file found, refreshed by applyLanguage
    std::string autoLanguage_;              // name of the language "Automatic" stands for
    bool languagePending_ = false;          // language chosen: applied in frame(), no text pointer of the HUD is alive there
    bool settingsDirty_ = false; // Regler bewegt: beim naechsten frame() schreiben
    bool vsyncPending_ = false;  // VSync-Haken geaendert: in frame() vor dem GPU-Frame umschalten (Devlog 048)
    bool graphicsPending_ = false; // Grafik-Einstellung geaendert: ebenso (Devlog 057)
    f64 gfxCycleNext_ = 0.0;       // --gfx-cycle: Zeitpunkt des naechsten Wechsels
    int gfxCycleStep_ = 0;
    bool textInputOn_ = false;   // SDL_StartTextInput ist aktiv (nur solange ein HUD-Textfeld den Fokus hat, M22)
    f64 frameDt_ = 0.0;            // Echtzeit-dt aus frame(), in prepare() fuer den Ton gebraucht
    f64 levelUpMute_ = 0.0;                      // vor dieser Echtzeit kein weiterer Aufstiegs-Jingle
    static constexpr f64 kLevelUpCooldown = 6.0;
};

} // namespace neuland
