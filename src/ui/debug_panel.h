#pragma once
#include "core/math.h"
#include "core/types.h"
#include "ui/info_model.h"

#include <string>
#include <vector>

// Das eine ImGui-Debug-Fenster hinter F1 (M8): Frametime, Render-/Atlas-Statistik, Sim-Tick/Tempo, Kamera,
// Zusammenfassung von Tile/Insel/Gebaeude unter der Maus, Platzierungstext. ASCII-only (ImGui-Default-Font) —
// Zeilen aus dem Textmodell laufen durch asciiFold.
namespace anno {
class App;

namespace ui {

struct DebugInfo {
    const App* app = nullptr;
    u64 tick = 0;
    f32 timeScale = 1.f;
    f32 uiScale = 1.f;
    // 3D-Kamera und Szene (Devlog 052-054)
    f32 cam3dYaw = 0, cam3dPitch = 0, cam3dDist = 0; // Grad, Grad, Tiles
    Vec2 cam3dTarget;
    u32 chunks3d = 0, meshVerts3d = 0, meshTris3d = 0; // sichtbare Gelaende-Chunks; dynamische Geometrie je Frame
    u32 models3d = 0, instances3d = 0, drawCalls3d = 0; // Modelle im Netz; Instanzen und Draw-Calls des Szene-Passes
    f32 meshStaticMb = 0;                              // Gelaendenetze im VRAM
    // Schatten und Texturen (Devlog 056): Kantenlaenge der Schattenkarte (0 = aus), wie fein sie den Ausschnitt
    // gerade aufloest, was hineingezeichnet wird, und der Stand der beiden Schalter.
    u32 shadowSize = 0, shadowChunks = 0, shadowCasters = 0, texLayers = 0;
    f32 shadowTexelsPerTile = 0;
    bool shadowsOn = true, texturesOn = true;
    u32 visibleTiles = 0, visibleBuildings = 0, carts = 0, ships = 0; // visibleTiles = Kacheln der sichtbaren Gelaende-Chunks
    u32 batchSprites = 0, drawCalls = 0, dropped = 0, hudWidgets = 0;
    f64 prepareMs = 0; // ganzes Game::prepare(), gleich gemittelt wie die Zeilen darunter — sonst nicht vergleichbar
    // Aufschluesselung der CPU-Zeit (gleitender Mittelwert). tick = Sim-Schritt (publish ist darin enthalten
    // und separat ausgewiesen), overlay = buildOverlayMask, tiles = Kachel-/Gebaeude-Schleife, hud = buildHud,
    // audio = Soundscape, sort = Radix im SpriteBatch, upload = ganzes SpriteBatch::upload() inkl. Sammeln + Map
    // (sort und upload roh je Frame, nicht gemittelt).
    f64 tickMs = 0, publishMs = 0, overlayMs = 0, tilesMs = 0, hudMs = 0, audioMs = 0, sortMs = 0, uploadMs = 0;
    // Sim-Thread (M15): laeuft die Sim nebenlaeufig, wie weit haengt ihre Uhr zurueck, und wie oft fand
    // sie keinen freien Snapshot-Puffer (dann tickt die Welt weiter, der Leser sieht sie einen Tick spaeter).
    bool simThreaded = false;
    f64 simLagMs = 0;
    u64 simSkippedPublishes = 0;
    // KI-Threads (M16): Denkzeit der langsamsten Partei, Wartezeit des Sim-Threads an der Barriere
    // (muss ~0 sein) und wie viele Planer-Threads laufen (0 = --sync-ai).
    f64 aiThinkMs = 0, barrierMs = 0;
    u32 aiThreads = 0;
    // M20: je KI-Partei eine Zeile — Denkzeit (EMA je Planer), Ziel und See-Phase (ASCII-Namen aus sim/ai.h),
    // Inseln mit Kontor, Profil (Voreinstellung oder die drei Achsen).
    struct AiParty {
        u8 player = 0;
        f64 thinkMs = 0;
        const char* goal = "";
        const char* sea = "";
        int islands = 0;
        sim::AiProfile profile;
        std::string preset; // leer = frei eingestellt (laeuft durch asciiFold)
    };
    std::vector<AiParty> aiParties;
    // Command-Journal: damit laesst sich auch eine live gespielte Sitzung nachfahren und gegen den
    // laufenden Stand pruefen.
    u64 journalTicks = 0, journalCommands = 0;
    std::string replayText; // Ergebnis der letzten Replay-Pruefung (leer = noch keine)
    u32 libSprites = 0, libLevels = 0, libRasterized = 0, libCacheHits = 0, atlasPages = 0, fontGlyphs = 0, fontPages = 0;
    u32 atlasPagesTotal = 0; // ueber *alle* Stufen — daran haengt das Speicherbudget, nicht an atlasPages
    u32 atlasGpuMb = 0;      // GPU-Texturen aller Seiten (RGBA, 4x so gross)
    bool prewarmDone = false;
    // Optionale Pipelines (die Shader-Blobs liegen eingecheckt in shaders/compiled). Fehlt eine, faellt sie
    // still zurueck — Wasser wird statisch, die Auswahl zeigt nur die Grundriss-Rauten statt der Kontur.
    // Rasterizer-Thread (M23.2): laeuft der Worker nebenlaeufig, wie viele Jobs warten (davon dringend = sichtbar
    // gebraucht), wie viele Sprites endgueltig fehlgeschlagen sind, Arbeitszeit des letzten Jobs.
    bool rasterThreaded = false;
    u32 rasterThreads = 0;  // Groesse des Pools (0 = inline)
    u32 rasterDone = 0;     // fertige Jobs — der Fortschritt des Vorwaermens
    u32 rasterQueued = 0, rasterUrgent = 0, rasterFailed = 0;
    f64 rasterLastMs = 0;
    IVec2 hoverTile{-1, -1};
    InfoLines hoverLines;    // Insel + Gebaeude unter der Maus
    std::string placeText;   // Platzierungs-Feedback im Baumodus (leer = keins)
    std::string modeText;    // aktueller Baumodus
    // Ton (M10): Pegel der Ambiente-Layer, zum Abstimmen der Kurven in audio.json.
    // Layer-IDs sind ASCII, laufen also nicht durch asciiFold.
    struct AudioLayer {
        const char* id = "";
        f32 gain = 0.f;
        f32 pan = 0.f;
    };
    std::vector<AudioLayer> audioLayers;
    bool audioReady = false;
    f32 audioZoomVolume = 1.f; // Gesamtpegel des Ambientes bei der aktuellen Zoomstufe
    u64 worldHash = 0;         // zum Abgleich mit sim_headless (--minutes N gibt denselben Wert aus)
    // Szenarien aus assets/scenarios (Anzeigename ohne .json). Fuer manuelle Tests: Welt neu aufbauen,
    // statt jedes Mal eine Siedlung von Hand zu setzen.
    std::vector<std::string> scenarios;
};

// Rueckgabe des Panels. Es aendert selbst nichts am Spiel — Game wertet die Aktion aus.
struct DebugAction {
    int scenario = -1;    // Index in DebugInfo::scenarios, -1 = nichts angeklickt
    int skipMinutes = 0;  // Spielminuten, die nach dem Laden vorgespult werden
    bool verifyReplay = false; // Journal nachfahren und die Hashes vergleichen (M15)
    bool reloadModels = false; // models.json neu lesen und die Modellnetze neu bauen (Devlog 053)
    bool toggleShadows = false, toggleTextures = false; // zum Vergleichen an- und abschalten (Devlog 056)
};

DebugAction drawDebugPanel(const DebugInfo& info);

} // namespace ui
} // namespace anno
