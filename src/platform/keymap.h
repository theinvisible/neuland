#pragma once
#include "core/types.h"

#include <SDL3/SDL_keycode.h>
#include <nlohmann/json_fwd.hpp>

#include <string>
#include <string_view>
#include <vector>

// Tastenbelegung (M22): eine Tabelle Aktion -> Taste statt verstreuter `switch (e.key.key)`-Zweige in
// game_hud.cpp und `keys[SDL_SCANCODE_W]`-Abfragen in game.cpp. Damit ist Umbelegen ueberhaupt erst
// moeglich, und die Hilfe-Uebersicht (H) wird erzeugt statt getippt.
//
// Gespeichert werden **Keycodes** (SDL_Keycode), nicht Scancodes: auf einer deutschen Tastatur liegt
// "+" physisch dort, wo US "]" hat — mit Scancodes waere Zoom auf QWERTZ falsch belegt. Fuer die
// gehaltenen Kameratasten rechnet der Aufrufer per SDL_GetScancodeFromKey um (das ist die einzige
// Stelle, die eine SDL-*Funktion* braucht; diese Datei kommt mit dem Keycode-Header aus und laeuft
// deshalb auch in sim_tests).
namespace neuland::keymap {

// Reihenfolge = Anzeigereihenfolge in den Einstellungen und in der Hilfe.
// Nicht belegbar und darum nicht hier: Esc (Abbrechen/Zurueck, mehrschichtig), F1/F2 (Entwicklerwerkzeuge).
enum class Action : u8 {
    CameraUp, CameraDown, CameraLeft, CameraRight, CameraFast,
    ZoomIn, ZoomOut,
    RotateLeft, RotateRight,           // Kartendrehung in 90-Grad-Schritten (Devlog 034)
    BuildRotateLeft, BuildRotateRight, // Gebaeude-Drehung im Baumodus (M23.5)
    Pause, Faster, Slower,
    NextShip, NextIsland, Demolish,
    QuickSave, QuickLoad, Saves, Settings, Help,
    Build1, Build2, Build3, Build4, Build5, Build6, Build7, Build8, Build9,
    Count
};
inline constexpr usize kActionCount = static_cast<usize>(Action::Count);
inline constexpr int kSlots = 2; // Primaer- und Zweitbelegung; 0 = nicht belegt

struct Keymap {
    u32 key[kSlots][kActionCount]{};
    u32& at(int slot, Action a) { return key[slot][static_cast<usize>(a)]; }
    u32 at(int slot, Action a) const { return key[slot][static_cast<usize>(a)]; }
};

Keymap defaults();

// Keycode -> Aktion (erste Aktion, die ihn belegt hat). Nicht belegt => Action::Count.
Action actionFor(const Keymap& km, u32 keycode);
// Belegt eine Aktion diesen Keycode (in einem der Slots)?
bool bound(const Keymap& km, Action a, u32 keycode);
// Aktionen (ausser `except`), die `keycode` schon belegen — fuer die Konfliktwarnung beim Umbelegen.
std::vector<Action> conflicts(const Keymap& km, u32 keycode, Action except);
// Belegt (slot, a) mit `keycode` und raeumt den Keycode aus allen anderen Aktionen; 0 = loeschen.
void bind(Keymap& km, int slot, Action a, u32 keycode);

const char* actionLabel(Action a);         // English ("Camera up", "Faster"), for trName
std::string keyName(u32 keycode);          // "W", "Space", "Arrow Left", "F5", "+"; empty for 0. Goes into settings.json
std::string keyLabel(u32 keycode);         // the same for display, in the current language
u32 keyFromName(std::string_view name);    // inverse of keyName, also knows the German names of old files; 0 if unknown

// settings.json-Block "keys": {"cameraUp": ["W", "Pfeil hoch"], ...}. Unbekannte Namen und fehlende
// Aktionen lassen die Vorgabe stehen, damit eine von Hand editierte Datei nie das Spiel unbedienbar macht.
const char* actionId(Action a);            // stabiler JSON-Schluessel ("cameraUp")
nlohmann::json toJson(const Keymap& km);
void fromJson(const nlohmann::json& j, Keymap& km);

} // namespace neuland::keymap
