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
// im Pref-Pfad (%APPDATA%\anno-poc\settings.json), NICHT im Savegame — Lautstaerke und
// Bedienung gehoeren zum Rechner, nicht zum Spielstand. Bearbeitet wird alles im
// Einstellungen-Fenster (Game::hudSettingsPanel, Taste O).
namespace anno::settings {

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

// Gruppe "Anzeige" im Einstellungen-Fenster (M22). Wirkt sofort (SDL_SetWindowSize /
// GpuDevice::setVsync) und wird beim Start **vor** dem Fenster gelesen (main.cpp), damit die
// Groesse nicht erst nachtraeglich springt. --size / --novsync haben Vorrang.
inline constexpr IVec2 kWindowSizes[] = {{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
inline constexpr int kWindowSizeCount = static_cast<int>(std::size(kWindowSizes));

struct Display {
    int width = 1600, height = 900;
    bool fullscreen = false;
    bool vsync = true;
    // Hybrid-Grafik (Notebook mit iGPU + dedizierter GPU): die integrierte GPU bevorzugen. Wie VSync eine
    // Start-Einstellung — das GPU-Geraet entsteht einmal beim Start (gfx/gpu_device.cpp).
    bool preferLowPowerGpu = false;
};

struct Settings {
    // true, sobald settings.json einen "volumes"-Block hatte. Sonst gelten die Vorgaben aus audio.json —
    // die kennt erst Game::init (die Defs sind beim Lesen der Einstellungen noch nicht geladen, M22).
    bool volumesFromFile = false;
    audio::Volumes volumes;
    Gameplay gameplay;
    Display display;
    keymap::Keymap keys = keymap::defaults();
    NewGame newGame;
};

// Liest settings.json. Fehlt sie oder ist sie kaputt, bleiben die uebergebenen
// Vorgabewerte (aus audio.json bzw. den Feld-Vorgaben oben) stehen.
void load(Settings& s);

// Schreibt settings.json. Fehler werden nur geloggt — sie duerfen das Spiel nicht stoeren.
void save(const Settings& s);

} // namespace anno::settings
