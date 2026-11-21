#pragma once
#include "audio/audio.h"
#include "core/math.h"
#include "data/defs.h"
#include "game/anim.h"
#include "game/build_mode.h"
#include "game/carts.h"
#include "game/minimap.h"
#include "game/sim_runner.h"
#include "game/ships.h"
#include "gfx/camera3d.h"
#include "gfx/font.h"
#include "gfx/iso.h"
#include "gfx/mesh_renderer.h"
#include "gfx/model_mesh.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "gfx/svg_raster.h"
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

namespace anno {

struct GameOptions {
    int zoomLevel = gfx::kDefaultZoomLevel;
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
    bool syncRaster = false; // --sync-raster: SVGs inline im Main-Thread rastern statt auf dem Worker (A/B-Referenz, M23.2)
    bool debugPanel = false; // --debug: F1-Panel beim Start offen (Messlaeufe ohne Tastatur, Devlog 049)
    int rasterThreads = 0;   // --raster-threads N: Groesse des Rasterizer-Pools; 0 = automatisch (Devlog 046)
    // M20: Partie ohne Menue — --human-island N und --opponent N[:preset] (mehrfach). Aufgeloest in Game::init.
    int humanIsland = 0;                                        // 0 = Default (Insel 1)
    std::vector<std::pair<int, std::string>> opponents;         // (Insel, Preset-ID oder leer = normal)
    std::vector<std::pair<int, std::string>> villages;          // M21: --village N[:profil] ersetzt die Doerfer der Karte
    bool noVillages = false;                                    // M21: --no-villages
    bool noRivers = false;                                      // Devlog 029: --no-rivers (Kontrollkarte ohne Fluesse)
    // Devlog 052: --render3d zeichnet die Welt als 3D-Szene (freier Zoom, freie Drehung) statt mit Iso-Sprites.
    // Zweiter Renderer hinter demselben Snapshot — Sim, HUD und Ton merken davon nichts. Scheitert der Aufbau
    // (kein Tiefenformat, Shader fehlen), faellt Game::init auf den Sprite-Pfad zurueck.
    bool render3d = false;
    int msaa = 4;                                               // --msaa N: Kantenglaettung der 3D-Szene (1 = aus)
    bool cam3dGiven = false;                                    // --cam3d yaw,pitch,dist: Startansicht (Grad, Grad, Tiles)
    f32 cam3dYaw = 0.f, cam3dPitch = 38.f, cam3dDist = 42.f;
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
    enum class SettingsGroup : int { General = 0, Display = 1, Keys = 2, Sound = 3, Count = 4 };

    Vec2 mouseToPixels(f32 x, f32 y) const;
    IVec2 hoveredTile() const; // (-1,-1) wenn ausserhalb der Karte
    bool mouseOnUi() const;    // Maus ueber HUD (oder Debug-Panel): Welt-Hover/-Klicks aus
    void prepareBuildings(const gfx::Frame& f, Vec2 org);
    // Weltbild in den Sprite-Batch: Kacheln, Gebaeude, Karren, Schiffe, Auswahl, Ghost, Blitze. Liefert den
    // sichtbaren Kachelbereich in Welt-Tiles (Ton, Karren-Culling). Der Rumpf war bis Devlog 052 Teil von prepare().
    IRect prepareWorld2d(gfx::Frame& f);
    // Kontinuierliche Welt-Tile-Koordinate unter einem Framebuffer-Pixel — die eine Naht "Bildschirm -> Welt"
    // fuer alles, was nicht selbst zeichnet (Minimap-Rahmen, Kamera-Insel, Hoerer, Drehpunkt), in beiden Renderpfaden.
    Vec2 tileUnderPx(Vec2 px) const;

    // --- 3D-Renderpfad (--render3d, Devlog 052; game_render3d.cpp) ---------------------------------------------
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
        gfx::SceneParams params;
        u32 chunksDrawn = 0;
        bool ready = false;
        // Modelle (Devlog 053): alle Koerper aus models.json als ein Netz, gezeichnet instanziert.
        gfx::ModelSet modelSet;            // CPU: Netz, Teilbereiche, Huellboxen
        gfx::MeshRenderer::Mesh modelMesh; // dasselbe Netz auf der GPU
        bool modelsDirty = true;           // neu bauen: erster Frame, "Modelle neu laden" (F1)
        std::vector<u32> buildingModel;    // Def-Index -> Modell (kNoPart: Strasse, Wohnhaus)
        std::vector<u32> tierModel;        // Bevoelkerungsstufe -> Modell
        std::vector<u32> shipModel;        // ShipDef-Index -> Modell
        std::vector<u32> cartModels, walkerModels; // Varianten, je Einheit eine
        std::vector<gfx::MeshBuilder> trees;       // Baumvarianten, werden in die Chunks gebacken
        struct Inst {
            u32 part = 0; // Index in modelSet.parts
            gfx::ModelInstance data{};
        };
        std::vector<Inst> solid, translucent;            // Instanzen dieses Frames (Ghosts sind halbtransparent)
        std::vector<gfx::ModelInstance> instData;        // beide Listen nach Teilnetz geordnet hintereinander
        std::vector<gfx::ModelDraw> solidDraws, translucentDraws;
        bool sheetCentered = false;                      // --model-sheet: Kamera steht schon ueber dem Bogen
    };
    Scene3D s3_;
    bool init3d();
    void shutdown3d();
    void resetChunks3d();                 // Weltwechsel: alle Gelaendenetze verwerfen
    void buildModels3d();                 // models.json -> ein Netz + Tabellen; verwirft die Chunks (Baeume)
    u32 modelOf3d(u16 def, u8 tier) const;
    f32 modelTop3d(u16 def, u8 tier) const;
    template <class Phase>
    void emitModel3d(std::vector<Scene3D::Inst>& list, u32 model, const gfx::Affine& m, u32 tint, u32 party, Phase&& phase) const;
    void flushInstances3d(std::vector<Scene3D::Inst>& list, std::vector<gfx::ModelDraw>& draws);
    void prepareModelSheet3d(const gfx::Frustum& frustum); // --model-sheet
    IRect prepareWorld3d(gfx::Frame& f);  // Gegenstueck zu prepareWorld2d: Netze bauen und hochladen
    void drawScene3d(gfx::Frame& f);      // Szene-Pass (Farbe + Tiefe), am Ende von prepare()
    void updateCamera3d(f64 dt, Vec2 panDir, f32 speedPx); // gehaltene Kameratasten, Rand-Scrollen, weiches Drehen
    sim::BuildingHandle pickBuilding3d(Vec2 screenPx, f32* outDepth) const; // Strahl gegen die Quader der Gebaeude
    u16 pickShip3d(Vec2 screenPx, f32* outDepth) const;
    // Die 2D-Kamera bleibt das, was im Spielstand steht; im 3D-Modus wird sie beim Speichern aus der 3D-Kamera
    // abgeleitet und nach dem Laden zurueckuebersetzt (Ziel-Tile + naechste Vierteldrehung).
    void syncCam2dFrom3d();
    void syncCam3dFrom2d();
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
    // Gebaeude unter dem Bildschirm-Pixel — gegen die *Silhouette* des gezeichneten Sprites, nicht gegen die
    // Boden-Raute (Devlog 038). Liefert zusaetzlich die Sortiertiefe des getroffenen Streifens, damit der
    // Aufrufer gegen Schiffe abwaegen kann. 0 = kein Treffer.
    sim::BuildingHandle pickBuilding(Vec2 screenPx, f32* outDepth = nullptr);
    // Das Bild, das fuer Gebaeude `b` in Blickvariante k tatsaechlich gezeichnet wird. Bild *und* Treffertest
    // *und* Auswahl-Kontur gehen hier durch — sonst driften sie auseinander, sobald eine Def eine Bildfolge
    // bekommt (Devlog 038 hat gezeigt, was das kostet).
    struct BuildingView {
        gfx::SpriteId id = gfx::kInvalidSprite;
        bool mirror = false;
        bool drawnView = true; // gezeichnete Blickvariante statt Basis-Rueckfall -> Anker dreht mit
    };
    BuildingView buildingFrame(const sim::Building& b, usize index, int k) const;
    // Bildfolgen einer Einheit (units/<id>_<dir>[_a<k>].svg) aus animations.json aufloesen.
    bool loadUnitClips(const char* id, CartRenderer::Clips& out);
    IVec2 pickedOrigin(sim::BuildingHandle h) const; // Ursprungs-Tile dazu, {-1,-1} = keins
    void clearSelection();
    void showInfoTab();           // Auswahl -> Info-Tab (merkt sich den vorigen Tab)
    void buildOverlayMask();      // overlay_ pro Frame aus Auswahl + Baumodus
    void orderShip(IVec2 target); // MoveShip fuer das ausgewaehlte Schiff einreihen
    void selectNextShip();        // Tab: naechstes Schiff waehlen + Kamera zentrieren
    void focusNextIsland();       // N: Kamera auf das Kontor der naechsten besiedelten Insel
    void centerOn(Vec2 world);    // Kamera: Weltpunkt (View-Welt-Pixel) in die Mitte des freien Viewports (ohne HUD)
    void centerOnTile(Vec2 worldTile); // dasselbe fuer eine (kontinuierliche) Welt-Tile-Position, drehungsbewusst
    Vec2 viewCenterPx() const;    // Mitte des freien Viewports in Framebuffer-px
    // Kartendrehung (Devlog 034): Welt-Tiles <-> View-Tiles. Kein Member — die Kartengroesse wechselt bei init/
    // startMatch/startScenario/applyLoadResult, ein Cache waere eine Falle; zwei Ints je Aufruf kosten nichts.
    gfx::ViewRot view() const { return {cam_.rot, world().size}; }
    void rotateView(int delta);   // +-1 Viertel; der Weltpunkt unter der Viewport-Mitte bleibt stehen

    // Gebaeude-Drehung (M23.5): wie viele Stufen bietet dieses Def? Braucht die Sprites (gezeichnete Ansichten)
    // und die Def (Footprint, richtungslos) — deshalb hier und nicht im BuildMode.
    u8 buildRotSteps(u16 def) const;
    void selectBuild(u16 def);    // Def waehlen und die stehengebliebene Drehung auf seinen Zyklus holen
    void rotateBuild(int delta);  // `,`/`.` im Baumodus
    u8 cameraIsland() const;      // besiedelte Insel um die Viewport-Mitte (Stadt-Tab), 0 = keine in der Naehe
    void setTimeScale(f32 s);
    void toast(std::string text, bool warn = false);
    // Save/Load (data/save.h): Speichern laeuft an der Tick-Grenze (frame() nach dem Tick-Block), Laden sofort.
    // Zwei feste Staende: quick.sav (F5/F9) und autosave.sav (Intervall: Einstellungen). Alles andere sind
    // seit M22 frei benannte Staende im selben Verzeichnis.
    // `displayName` landet als SaveMeta::name im Stand (M22); leer = fester Stand (quick/autosave).
    void requestSave(const std::string& path, std::string displayName = {}) {
        pendingSavePath_ = path;
        pendingSaveName_ = std::move(displayName);
    }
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
        const char* label;
        const char* file;
        bool writable; // Autosave schreibt die Sim, nicht der Knopf
    };
    static constexpr SaveSlot kFixedSlots[2] = {{"Quick (F5/F9)", kQuickSaveFile, true}, {"Autosave", kAutosaveFile, false}};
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
    bool restartRequested_ = false; // main.cpp startet den Prozess nach dem Herunterfahren neu
    bool restartAsk_ = false;       // Neustart-Knopf wartet auf den zweiten Klick

    // HUD (game_hud.cpp): einmal pro Frame in prepare(), Aktionen wirken direkt (Commands, BuildMode, Auswahl).
    void buildHud(const gfx::Frame& f);
    void hudTopBar();
    void hudSidebar();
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
    void hudSettingsDisplay(); // Gruppe "Anzeige" (M22) — Fenstergroesse, Vollbild, VSync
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
    CartRenderer carts_;
    ShipRenderer ships_;
    ShipRenderer::Sprites shipSprites_;
    u16 selectedShip_ = 0; // ausgewaehltes Schiff (Nr. + 1), exklusiv zu selected_

    gfx::RasterWorker raster_; // vor sprites_: der Worker liefert ihr Bitmaps und muss sie ueberleben (M23.2)
    gfx::SpriteLibrary sprites_;
    gfx::SpriteBatch batch_;
    gfx::Font font_;
    gfx::Camera cam_;
    gfx::SpriteId tileSprite_[sim::kTerrainCount]{}; // Index = sim::Terrain
    gfx::SpriteId cursorSprite_ = gfx::kInvalidSprite;
    std::vector<gfx::RotatedSprite> buildingSprite_; // Index = Def-Index; vier Blickvarianten je Def (Kartendrehung)
    gfx::SpriteId roadArm_[4]{};                // +x, -x, +y, -y
    gfx::SpriteId bridgeBase_ = gfx::kInvalidSprite; // buildings/bridge_base: Strasse auf Fluss (Devlog 029), Arme wie Strasse
    gfx::SpriteId foamSprite_[4]{};             // tiles/foam_{px,nx,py,ny}: Kuestenschaum an der Kante zum Land-Nachbarn (M9)
    gfx::SpriteId iconWarn_ = gfx::kInvalidSprite;  // ui/status_warn (Rohstoff fehlt, Lager voll)
    gfx::SpriteId iconError_ = gfx::kInvalidSprite; // ui/status_error (nicht verbunden, kein Rohstoff)
    CartRenderer::Sprites cartSprites_;                 // units/cart_0..3 und units/walker_0..3 mit Bildfolgen (Devlog 045)
    std::vector<gfx::RotatedSprite> tierSprite_;       // Index = Bevoelkerungsstufe (Wohnhaus-Sprite je Stufe)
    // Animation (Devlog 045), Index = Def-Index, immer so lang wie defs_.buildings():
    std::vector<AnimBinding> buildingClip_;    // Bildfolge *statt* des Basis-Sprites — heute definiert keine Def eine
    std::vector<BuildingOverlay> buildingOverlay_; // zusaetzliches Sprite darueber (Muehlenfluegel)
    // Bau-Menue-Kachel: <sprite>_icon.svg, falls vorhanden, sonst das Basis-Sprite. Ein Gebaeude, dessen Bild
    // ohne sein Overlay unvollstaendig waere (die Muehle ohne Fluegel), liefert so ein statisches Menuebild.
    std::vector<gfx::SpriteId> buildingIcon_;
    gfx::SpriteId overlaySprite_ = gfx::kInvalidSprite; // ui/tile_overlay (Radius-Flaechen)
    std::vector<gfx::SpriteId> goodIcon_;              // Index = Ware (assets/svg/goods/<id>.svg), kInvalidSprite = Text

    // HUD
    ui::Hud hud_;
    ui::HudSprites hudSprites_;
    Tab tab_ = Tab::Build;
    Tab tabBeforeInfo_ = Tab::Build;
    u8 stickyIsland_ = 0;      // zuletzt gehoverte Insel (Info-Tab flackert nicht beim Wechsel auf die Leiste)
    IVec2 stickyTile_{-1, -1};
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
    bool prewarmLogged_ = false; // die "alle Stufen vorgewaermt"-Zeile kommt genau einmal je Lauf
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
    u32 visibleRoads_ = 0;                      // Strassen-Tiles im Sichtfenster (M19: Boden, nicht Gebaeude)
    u32 visibleTiles_ = 0;
    u32 iteratedTiles_ = 0; // von der Kachelschleife besuchte View-Tiles, inkl. der vom Cull verworfenen (M23.3)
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
    bool settingsDirty_ = false; // Regler bewegt: beim naechsten frame() schreiben
    bool vsyncPending_ = false;  // VSync-Haken geaendert: in frame() vor dem GPU-Frame umschalten (Devlog 048)
    bool textInputOn_ = false;   // SDL_StartTextInput ist aktiv (nur solange ein HUD-Textfeld den Fokus hat, M22)
    f64 frameDt_ = 0.0;            // Echtzeit-dt aus frame(), in prepare() fuer den Ton gebraucht
    f64 levelUpMute_ = 0.0;                      // vor dieser Echtzeit kein weiterer Aufstiegs-Jingle
    static constexpr f64 kLevelUpCooldown = 6.0;
};

} // namespace anno
