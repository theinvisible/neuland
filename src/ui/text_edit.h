#pragma once
#include "core/types.h"
#include "core/utf8.h"

#include <algorithm>
#include <string>
#include <string_view>

// Texteingabe-Kern (M22), header-only und SDL-frei — wie ui_layout.h in sim_tests pruefbar. Haelt nur
// Text, Caret und Auswahl in **Byte-Positionen**; Caret und Auswahlanker liegen immer auf einer
// UTF-8-Zeichengrenze (utf8Next/utf8Prev), damit "Baeckerei" mit Umlaut nicht zerschnitten wird.
// Alles Sichtbare (Caret-x, Rollen, Blinken) macht ui::Hud::textField — das braucht die Schrift.
namespace neuland::ui {

struct TextEdit {
    std::string text;
    usize caret = 0; // Byte-Position des Cursors
    usize sel = 0;   // Byte-Position des Auswahlankers; sel == caret => keine Auswahl
};

inline usize selMin(const TextEdit& t) { return std::min(t.caret, t.sel); }
inline usize selMax(const TextEdit& t) { return std::max(t.caret, t.sel); }
inline bool hasSelection(const TextEdit& t) { return t.caret != t.sel; }
inline std::string selectedText(const TextEdit& t) { return t.text.substr(selMin(t), selMax(t) - selMin(t)); }

// Caret/Anker in den Text klemmen und auf die naechste Zeichengrenze *nach unten* ruecken. Notwendig,
// weil `text` von aussen gesetzt wird (Panel gibt einen Namen vor).
inline void clampCaret(TextEdit& t) {
    t.caret = std::min(t.caret, t.text.size());
    t.sel = std::min(t.sel, t.text.size());
    auto snap = [&](usize& p) {
        while (p > 0 && p < t.text.size() && (static_cast<u8>(t.text[p]) & 0xC0) == 0x80) --p;
    };
    snap(t.caret);
    snap(t.sel);
}

inline void selectAll(TextEdit& t) {
    t.sel = 0;
    t.caret = t.text.size();
}

inline void deleteSelection(TextEdit& t) {
    if (!hasSelection(t)) return;
    const usize a = selMin(t), b = selMax(t);
    t.text.erase(a, b - a);
    t.caret = t.sel = a;
}

// Fuegt `utf8` an der Caret-Position ein (Auswahl wird ersetzt). `maxBytes` kappt an der
// Zeichengrenze, nie mitten in einer Folge; 0 = ohne Grenze.
inline void insert(TextEdit& t, std::string_view utf8, usize maxBytes = 0) {
    deleteSelection(t);
    std::string add(utf8);
    if (maxBytes > 0) {
        const usize room = t.text.size() >= maxBytes ? 0 : maxBytes - t.text.size();
        if (add.size() > room) {
            usize i = 0, last = 0;
            while (i < add.size()) { // letzte Grenze <= room suchen
                const usize prev = i;
                utf8Next(add, i);
                if (i > room) { last = prev; break; }
                last = i;
            }
            add.resize(last);
        }
    }
    if (add.empty()) return;
    t.text.insert(t.caret, add);
    t.caret += add.size();
    t.sel = t.caret;
}

// Ein Zeichen (bzw. die Auswahl) vor dem Caret loeschen.
inline void backspace(TextEdit& t) {
    if (hasSelection(t)) {
        deleteSelection(t);
        return;
    }
    if (t.caret == 0) return;
    usize p = t.caret;
    utf8Prev(t.text, p);
    t.text.erase(p, t.caret - p);
    t.caret = t.sel = p;
}

// Ein Zeichen (bzw. die Auswahl) hinter dem Caret loeschen.
inline void del(TextEdit& t) {
    if (hasSelection(t)) {
        deleteSelection(t);
        return;
    }
    if (t.caret >= t.text.size()) return;
    usize p = t.caret;
    utf8Next(t.text, p);
    t.text.erase(t.caret, p - t.caret);
    t.sel = t.caret;
}

namespace detail {
inline bool isWordByte(char c) {
    const u8 b = static_cast<u8>(c);
    return b >= 0x80 || (b >= '0' && b <= '9') || (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || b == '_';
}
// Nach einer Bewegung: ohne Shift faellt die Auswahl zusammen.
inline void afterMove(TextEdit& t, bool select) {
    if (!select) t.sel = t.caret;
}
} // namespace detail

inline void moveLeft(TextEdit& t, bool word, bool select) {
    if (!select && hasSelection(t)) { // ohne Shift springt der Caret an den Auswahlanfang
        t.caret = t.sel = selMin(t);
        return;
    }
    if (t.caret > 0) {
        utf8Prev(t.text, t.caret);
        if (word) {
            while (t.caret > 0 && !detail::isWordByte(t.text[t.caret])) utf8Prev(t.text, t.caret);
            while (t.caret > 0) {
                usize p = t.caret;
                utf8Prev(t.text, p);
                if (!detail::isWordByte(t.text[p])) break;
                t.caret = p;
            }
        }
    }
    detail::afterMove(t, select);
}

inline void moveRight(TextEdit& t, bool word, bool select) {
    if (!select && hasSelection(t)) {
        t.caret = t.sel = selMax(t);
        return;
    }
    if (t.caret < t.text.size()) {
        utf8Next(t.text, t.caret);
        if (word) {
            while (t.caret < t.text.size() && detail::isWordByte(t.text[t.caret])) utf8Next(t.text, t.caret);
            while (t.caret < t.text.size() && !detail::isWordByte(t.text[t.caret])) utf8Next(t.text, t.caret);
        }
    }
    detail::afterMove(t, select);
}

inline void moveHome(TextEdit& t, bool select) {
    t.caret = 0;
    detail::afterMove(t, select);
}

inline void moveEnd(TextEdit& t, bool select) {
    t.caret = t.text.size();
    detail::afterMove(t, select);
}

} // namespace neuland::ui
