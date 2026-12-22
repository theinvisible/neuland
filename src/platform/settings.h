#pragma once
#include "audio/audio.h"
#include "core/math.h"
#include "platform/keymap.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

// Spielereinstellungen, die einen Neustart ueberleben sollen. Liegt als kleines JSON
// im Pref-Pfad (%APPDATA%\neuland\settings.json), NICHT im Savegame — Lautstaerke und
// Bedienung gehoeren zum Rechner, nicht zum Spielstand. Bearbeitet wird alles im
// Einstellungen-Fenster (Game::hudSettingsPanel, Taste O).
namespace neuland::settings {

// Feste Stufen fuer das Autosave-Intervall in Spielminuten; 0 = aus. Feste Stufen statt eines
// freien Reglers, damit man die sinnvollen Werte immer genau trifft.
inline constexpr int kAutosaveSteps[] = {0, 1, 2, 5, 10, 15, 30};
inline constexpr int kAutosaveStepCount = static_cast<int>(std::size(kAutosaveSteps));

// Minuten -> Stufenindex (naechstliegende Stufe, damit auch ein von Hand editierter
// settings.json-Wert wie 7 im Regler landet).
inline int autosaveIndex(int minutes) {
    int best = 0;
    for (int i = 1; i < kAutosaveStepCount; ++i)
        if (std::abs(kAutosaveSteps[i] - minutes) < std::abs(kAutosaveSteps[best] - minutes)) best = i;
    return best;
}
// Stufenindex -> Minuten (geklemmt).
inline int autosaveMinutes(int index) { return kAutosaveSteps[std::clamp(index, 0, kAutosaveStepCount - 1)]; }

inline constexpr int kScrollSpeedMin = 400, kScrollSpeedMax = 1600, kScrollSpeedStep = 100;
inline constexpr int kUiScaleMin = 100, kUiScaleMax = 200, kUiScaleStep = 25;

// Gruppe "Allgemein" im Einstellungen-Fenster.
struct Gameplay {
    int autosaveMinutes = 5; // 0 = aus, sonst eine Stufe aus kAutosaveSteps
    bool edgeScroll = true;  // Kamera scrollt, wenn die Maus an den Rand des Viewports faehrt
    int scrollSpeed = 800;   // Kamera-Tempo in px/s (Shift verdoppelt weiterhin)
    std::string language;    // code of a language file ("de"), "en", or empty: follow the operating system (devlog 069)
    int uiScalePct = 0;      // HUD-Groesse: 0 = der Anzeige folgen, sonst kUiScaleMin..kUiScaleMax
};

// Zuletzt gewaehlte Partie im Hauptmenue (M20): Karte (Dateistamm), Startinsel, Gegner je Insel mit den drei Achsen.
// Kein Spielstand — nur die Vorbelegung der Neues-Spiel-Seite.
struct NewGame {
    struct Opponent {
        int island = 0;
        int economy = 2, expansion = 2, combat = 2;
    };
    std::string map;         // leer = keine Vorbelegung (Default-Partie)
    int humanIsland = 1;
    std::vector<Opponent> opponents;
    std::vector<int> villages; // M21: Inseln mit Eingeborenendorf (Profil kommt aus der Karte)
};

// Gruppe "Anzeige" im Einstellungen-Fenster (M22). Wirkt sofort (SDL_SetWindowSize; GpuDevice::setVsync
// auf Vulkan, auf D3D12 erst nach Neustart) und wird beim Start **vor** dem Fenster gelesen (main.cpp),
// damit die Groesse nicht erst nachtraeglich springt. --size / --novsync haben Vorrang.
inline constexpr IVec2 kWindowSizes[] = {{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
inline constexpr int kWindowSizeCount = static_cast<int>(std::size(kWindowSizes));

// Videotreiber-Wahl (M23, nur Linux wirksam). Leerer Wert = Automatik, dann sucht SDL selbst.
// Reihenfolge ist die Reihenfolge im Auswahlfeld.
struct VideoDriverOption {
    const char* value;
    const char* label;
};
inline constexpr VideoDriverOption kVideoDrivers[] = {{"", "Automatic"}, {"wayland", "Wayland"}, {"x11", "X11 (XWayland)"}};
inline constexpr int kVideoDriverCount = static_cast<int>(std::size(kVideoDrivers));

// Frame rate limit while VSync is off (devlog 107). The upper end is the refresh rate of the display the window is on.
inline constexpr int kFpsLimitMin = 30, kFpsLimitDefault = 60;

// Highest limit on a display with this refresh rate; 0 = the system does not report one.
inline int fpsLimitMax(int refreshHz) { return refreshHz <= 0 ? kFpsLimitDefault : std::max(refreshHz, kFpsLimitMin); }
// The limit that applies there. The stored value stays as it is, so a faster display gets it back.
inline int effectiveFpsLimit(int stored, int refreshHz) { return std::clamp(stored, kFpsLimitMin, fpsLimitMax(refreshHz)); }

struct Display {
    int width = 1600, height = 900;
    bool fullscreen = false;
    bool vsync = true;
    int fpsLimit = kFpsLimitDefault; // only while VSync is off; see effectiveFpsLimit
    // Hybrid-Grafik (Notebook mit iGPU + dedizierter GPU): die integrierte GPU bevorzugen. Eine
    // Start-Einstellung — das GPU-Geraet entsteht einmal beim Start (gfx/gpu_device.cpp).
    bool preferLowPowerGpu = false;
    // Videotreiber, einer der Werte aus kVideoDrivers; leer = Automatik. Wirkt nur unter Linux (Wayland
    // gegen XWayland) und ist die strengste Start-Einstellung von allen: SDL waehlt den Treiber genau
    // einmal, beim ersten SDL_Init(SDL_INIT_VIDEO). Ein Wechsel braucht darum einen neuen Prozess
    // (Knopf "Jetzt neu starten" im Einstellungen-Fenster, ausgefuehrt in main.cpp).
    // Das Feld gibt es auf allen Plattformen, damit eine unter Linux geschriebene settings.json den
    // Schluessel nicht verliert, wenn sie unter Windows einmal neu geschrieben wird.
    std::string videoDriver;
};

// Gruppe "Grafik" im Einstellungen-Fenster (Devlog 057). Alles wirkt sofort (Game::applyGraphics3d). Feste Stufen
// wie beim Autosave: ein von Hand eingetragener Wert landet auf der naechsten. --shadows / --msaa haben Vorrang.
inline constexpr int kShadowSizes[] = {0, 2048, 4096}; // Kantenlaenge der Schattenkarte; 0 = keine Schatten
inline constexpr int kShadowSizeCount = static_cast<int>(std::size(kShadowSizes));
inline constexpr int kMsaaSteps[] = {1, 2, 4, 8};      // Abtastungen je Pixel; 1 = keine Kantenglaettung
inline constexpr int kMsaaStepCount = static_cast<int>(std::size(kMsaaSteps));

inline int shadowIndex(int size) {
    int best = 0;
    for (int i = 1; i < kShadowSizeCount; ++i)
        if (std::abs(kShadowSizes[i] - size) < std::abs(kShadowSizes[best] - size)) best = i;
    return best;
}
inline int shadowSizeAt(int index) { return kShadowSizes[std::clamp(index, 0, kShadowSizeCount - 1)]; }
inline int msaaIndex(int samples) {
    int best = 0;
    for (int i = 1; i < kMsaaStepCount; ++i)
        if (std::abs(kMsaaSteps[i] - samples) < std::abs(kMsaaSteps[best] - samples)) best = i;
    return best;
}
inline int msaaAt(int index) { return kMsaaSteps[std::clamp(index, 0, kMsaaStepCount - 1)]; }

struct Graphics {
    int shadowSize = 4096; // eine Stufe aus kShadowSizes
    int msaa = 4;          // eine Stufe aus kMsaaSteps; was die Grafikkarte nicht kann, faellt beim Anwenden zurueck
    bool textures = true;  // false: nur die Farben der Flaechen
};

struct Settings {
    // true, sobald settings.json einen "volumes"-Block hatte. Sonst gelten die Vorgaben aus audio.json —
    // die kennt erst Game::init (die Defs sind beim Lesen der Einstellungen noch nicht geladen, M22).
    bool volumesFromFile = false;
    audio::Volumes volumes;
    Gameplay gameplay;
    Display display;
    Graphics graphics;
    keymap::Keymap keys = keymap::defaults();
    NewGame newGame;
};

// Liest settings.json. Fehlt sie oder ist sie kaputt, bleiben die uebergebenen
// Vorgabewerte (aus audio.json bzw. den Feld-Vorgaben oben) stehen.
void load(Settings& s);

// Schreibt settings.json. Fehler werden nur geloggt — sie duerfen das Spiel nicht stoeren.
void save(const Settings& s);

} // namespace neuland::settings
