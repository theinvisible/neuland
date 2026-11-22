#include "platform/keymap.h"

#include "core/utf8.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>

using nlohmann::json;

namespace neuland::keymap {

namespace {

struct Entry {
    const char* id;    // JSON-Schluessel
    const char* label; // Anzeige (deutsch; das Sprite-HUD darf Umlaute, nur ImGui nicht — CLAUDE.md Regel 6)
    u32 primary;
    u32 secondary;
};

// Die Vorgabe ist genau die Belegung, die bis M22 hart im Code stand (game_hud.cpp / game.cpp).
constexpr Entry kEntries[kActionCount] = {
    {"cameraUp", "Kamera hoch", SDLK_W, SDLK_UP},
    {"cameraDown", "Kamera runter", SDLK_S, SDLK_DOWN},
    {"cameraLeft", "Kamera links", SDLK_A, SDLK_LEFT},
    {"cameraRight", "Kamera rechts", SDLK_D, SDLK_RIGHT},
    {"cameraFast", "Kamera schnell", SDLK_LSHIFT, SDLK_RSHIFT},
    {"zoomIn", "Näher heran", SDLK_PLUS, SDLK_KP_PLUS},
    {"zoomOut", "Weiter weg", SDLK_MINUS, SDLK_KP_MINUS},
    {"rotateLeft", "Ansicht links drehen", SDLK_Q, 0},   // Kartendrehung (Devlog 034)
    {"rotateRight", "Ansicht rechts drehen", SDLK_E, 0},
    // Gebaeude-Drehung (M23.5) erbt `,`/`.` von Schneller/Langsamer, die dafuer auf Bild hoch/runter ziehen —
    // dort war bis dahin die Zweitbelegung der Kartendrehung, die mit Q/E auskommt.
    {"buildRotateLeft", "Gebäude links drehen", SDLK_COMMA, 0},
    {"buildRotateRight", "Gebäude rechts drehen", SDLK_PERIOD, 0},
    {"pause", "Pause", SDLK_SPACE, 0},
    {"faster", "Schneller", SDLK_PAGEUP, 0},
    {"slower", "Langsamer", SDLK_PAGEDOWN, 0},
    {"nextShip", "Nächstes Schiff", SDLK_TAB, 0},
    {"nextIsland", "Nächste Insel", SDLK_N, 0},
    {"demolish", "Abreißen", SDLK_X, 0},
    {"quickSave", "Quick-Save", SDLK_F5, 0},
    {"quickLoad", "Quick-Load", SDLK_F9, 0},
    {"saves", "Spielstände", SDLK_F3, 0},
    {"settings", "Einstellungen", SDLK_O, 0},
    {"help", "Tastenübersicht", SDLK_H, 0},
    {"build1", "Gebäude 1", SDLK_1, SDLK_KP_1},
    {"build2", "Gebäude 2", SDLK_2, SDLK_KP_2},
    {"build3", "Gebäude 3", SDLK_3, SDLK_KP_3},
    {"build4", "Gebäude 4", SDLK_4, SDLK_KP_4},
    {"build5", "Gebäude 5", SDLK_5, SDLK_KP_5},
    {"build6", "Gebäude 6", SDLK_6, SDLK_KP_6},
    {"build7", "Gebäude 7", SDLK_7, SDLK_KP_7},
    {"build8", "Gebäude 8", SDLK_8, SDLK_KP_8},
    {"build9", "Gebäude 9", SDLK_9, SDLK_KP_9},
};

// Namen fuer Tasten ohne druckbares Zeichen. Eigene Tabelle statt SDL_GetScancodeName: der Name landet
// in settings.json und muss stabil und deutsch sein, nicht von Layout und SDL-Version abhaengig.
struct KeyName {
    u32 key;
    const char* name;
};
constexpr KeyName kKeyNames[] = {
    {SDLK_SPACE, "Leertaste"},
    {SDLK_TAB, "Tab"},
    {SDLK_RETURN, "Eingabe"},
    {SDLK_KP_ENTER, "Eingabe (Num)"},
    {SDLK_ESCAPE, "Esc"},
    {SDLK_BACKSPACE, "Rückschritt"},
    {SDLK_DELETE, "Entf"},
    {SDLK_INSERT, "Einfg"},
    {SDLK_HOME, "Pos1"},
    {SDLK_END, "Ende"},
    {SDLK_PAGEUP, "Bild hoch"},
    {SDLK_PAGEDOWN, "Bild runter"},
    {SDLK_UP, "Pfeil hoch"},
    {SDLK_DOWN, "Pfeil runter"},
    {SDLK_LEFT, "Pfeil links"},
    {SDLK_RIGHT, "Pfeil rechts"},
    {SDLK_LSHIFT, "Shift links"},
    {SDLK_RSHIFT, "Shift rechts"},
    {SDLK_LCTRL, "Strg links"},
    {SDLK_RCTRL, "Strg rechts"},
    {SDLK_LALT, "Alt"},
    {SDLK_RALT, "Alt Gr"},
    {SDLK_F1, "F1"},   {SDLK_F2, "F2"},   {SDLK_F3, "F3"},   {SDLK_F4, "F4"},
    {SDLK_F5, "F5"},   {SDLK_F6, "F6"},   {SDLK_F7, "F7"},   {SDLK_F8, "F8"},
    {SDLK_F9, "F9"},   {SDLK_F10, "F10"}, {SDLK_F11, "F11"}, {SDLK_F12, "F12"},
    {SDLK_KP_PLUS, "+ (Num)"},
    {SDLK_KP_MINUS, "- (Num)"},
    {SDLK_KP_MULTIPLY, "* (Num)"},
    {SDLK_KP_DIVIDE, "/ (Num)"},
    {SDLK_KP_PERIOD, ", (Num)"},
    {SDLK_KP_0, "0 (Num)"}, {SDLK_KP_1, "1 (Num)"}, {SDLK_KP_2, "2 (Num)"},
    {SDLK_KP_3, "3 (Num)"}, {SDLK_KP_4, "4 (Num)"}, {SDLK_KP_5, "5 (Num)"},
    {SDLK_KP_6, "6 (Num)"}, {SDLK_KP_7, "7 (Num)"}, {SDLK_KP_8, "8 (Num)"},
    {SDLK_KP_9, "9 (Num)"},
};

} // namespace

Keymap defaults() {
    Keymap km;
    for (usize i = 0; i < kActionCount; ++i) {
        km.key[0][i] = kEntries[i].primary;
        km.key[1][i] = kEntries[i].secondary;
    }
    return km;
}

Action actionFor(const Keymap& km, u32 keycode) {
    if (keycode == 0) return Action::Count;
    for (usize i = 0; i < kActionCount; ++i)
        for (int s = 0; s < kSlots; ++s)
            if (km.key[s][i] == keycode) return static_cast<Action>(i);
    return Action::Count;
}

bool bound(const Keymap& km, Action a, u32 keycode) {
    if (keycode == 0 || a == Action::Count) return false;
    for (int s = 0; s < kSlots; ++s)
        if (km.at(s, a) == keycode) return true;
    return false;
}

std::vector<Action> conflicts(const Keymap& km, u32 keycode, Action except) {
    std::vector<Action> out;
    if (keycode == 0) return out;
    for (usize i = 0; i < kActionCount; ++i) {
        const Action a = static_cast<Action>(i);
        if (a == except) continue;
        if (bound(km, a, keycode)) out.push_back(a);
    }
    return out;
}

void bind(Keymap& km, int slot, Action a, u32 keycode) {
    if (slot < 0 || slot >= kSlots || a == Action::Count) return;
    if (keycode != 0) // dieselbe Taste darf nicht zweimal wirken
        for (usize i = 0; i < kActionCount; ++i)
            for (int s = 0; s < kSlots; ++s)
                if (km.key[s][i] == keycode) km.key[s][i] = 0;
    km.at(slot, a) = keycode;
}

const char* actionLabel(Action a) { return a == Action::Count ? "" : kEntries[static_cast<usize>(a)].label; }
const char* actionId(Action a) { return a == Action::Count ? "" : kEntries[static_cast<usize>(a)].id; }

namespace {
// Latin-1-Zeichen (deutsche Tastatur: ä ö ü ß, dazu ´ ° ...): SDL meldet den Codepunkt des Kleinbuchstabens.
// Angezeigt wird das Zeichen selbst als UTF-8 (das Sprite-HUD hat Umlaute), Buchstaben gross wie bei ASCII.
constexpr bool latin1Key(u32 k) { return k >= 0xA1 && k <= 0xFF; }
constexpr u32 latin1Upper(u32 k) { return k >= 0xE0 && k <= 0xFE && k != 0xF7 ? k - 0x20 : k; } // ß/ÿ haben keins
constexpr u32 latin1Lower(u32 k) { return k >= 0xC0 && k <= 0xDE && k != 0xD7 ? k + 0x20 : k; }
// Alles andere (kyrillische Belegung, Sondertasten ohne Namen) als Zahl — und die muss auch zurueck lesbar sein,
// sonst ginge die Belegung beim naechsten Start still verloren.
constexpr std::string_view kNumericPrefix = "Taste ";
} // namespace

std::string keyName(u32 keycode) {
    if (keycode == 0) return {};
    for (const KeyName& k : kKeyNames)
        if (k.key == keycode) return k.name;
    // Druckbares ASCII: der Buchstabe selbst, gross geschrieben ("w" -> "W", "+" -> "+")
    if (keycode >= 0x21 && keycode <= 0x7E) {
        const char c = static_cast<char>(keycode);
        return std::string(1, c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
    }
    if (latin1Key(keycode)) { // zwei UTF-8-Bytes
        const u32 cp = latin1Upper(keycode);
        return {static_cast<char>(0xC0 | (cp >> 6)), static_cast<char>(0x80 | (cp & 0x3F))};
    }
    return std::string(kNumericPrefix) + std::to_string(keycode);
}

u32 keyFromName(std::string_view name) {
    if (name.empty()) return 0;
    for (const KeyName& k : kKeyNames)
        if (name == k.name) return k.key;
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 0x21 && c <= 0x7E) return static_cast<u32>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    if (name.size() == 2) { // ein Latin-1-Zeichen als UTF-8 ("Ä" -> ä)
        usize i = 0;
        const u32 cp = utf8Next(name, i);
        if (i == 2 && latin1Key(cp)) return latin1Lower(cp);
    }
    if (name.starts_with(kNumericPrefix)) {
        const std::string_view digits = name.substr(kNumericPrefix.size());
        u32 k = 0;
        const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), k);
        if (ec == std::errc{} && end == digits.data() + digits.size()) return k;
    }
    return 0;
}

json toJson(const Keymap& km) {
    json out = json::object();
    for (usize i = 0; i < kActionCount; ++i) {
        json slots = json::array();
        for (int s = 0; s < kSlots; ++s) slots.push_back(keyName(km.key[s][i]));
        out[kEntries[i].id] = slots;
    }
    return out;
}

// Eine settings.json von *vor* M23.5 kennt buildRotate* nicht: dort halten Schneller/Langsamer noch `.`/`,`,
// die jetzt die Vorgabe der Gebaeude-Drehung sind. Ohne diesen Schritt waere die Taste doppelt belegt und das
// Tempo stumm (actionFor nimmt die erste Aktion). Umgezogen wird nur, was noch auf der alten Vorgabe steht —
// wer selbst umbelegt hat, behaelt seine Wahl. bind() raeumt die neue Taste zugleich aus der Kartendrehung.
namespace {
void migrateBuildRotate(const json& j, Keymap& km) {
    if (j.contains("buildRotateLeft") || j.contains("buildRotateRight")) return; // schon neu
    const Keymap def = defaults();
    const u32 rotL = def.at(0, Action::BuildRotateLeft), rotR = def.at(0, Action::BuildRotateRight);
    for (const Action a : {Action::Faster, Action::Slower})
        for (int s = 0; s < kSlots; ++s)
            if (km.at(s, a) == rotL || km.at(s, a) == rotR) km.at(s, a) = 0;
    if (km.at(0, Action::Faster) == 0) bind(km, 0, Action::Faster, def.at(0, Action::Faster));
    if (km.at(0, Action::Slower) == 0) bind(km, 0, Action::Slower, def.at(0, Action::Slower));
}
} // namespace

void fromJson(const json& j, Keymap& km) {
    if (!j.is_object()) return;
    for (usize i = 0; i < kActionCount; ++i) {
        if (!j.contains(kEntries[i].id) || !j[kEntries[i].id].is_array()) continue;
        const json& slots = j[kEntries[i].id];
        for (int s = 0; s < kSlots && static_cast<usize>(s) < slots.size(); ++s) {
            if (!slots[static_cast<usize>(s)].is_string()) continue;
            const std::string name = slots[static_cast<usize>(s)].get<std::string>();
            // Leerer Name = absichtlich frei; unbekannter Name laesst die Vorgabe stehen
            if (name.empty()) km.key[s][i] = 0;
            else if (const u32 k = keyFromName(name); k != 0) km.key[s][i] = k;
        }
    }
    migrateBuildRotate(j, km);
}

} // namespace neuland::keymap
