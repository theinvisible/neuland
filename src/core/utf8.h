#pragma once
#include "core/types.h"

#include <string>
#include <string_view>

// UTF-8 ohne Abhaengigkeiten: Dekoder fuer das HUD-Font (gfx/font) und ASCII-Faltung fuer ImGui/Log.
namespace neuland {

constexpr u32 kReplacementChar = 0xFFFD;

// Naechstes Zeichen ab s[i]; i wird weitergesetzt. Ungueltige/abgeschnittene Folgen -> U+FFFD, ein Byte weiter.
inline u32 utf8Next(std::string_view s, usize& i) {
    if (i >= s.size()) return 0;
    const u8 c0 = static_cast<u8>(s[i]);
    if (c0 < 0x80) { ++i; return c0; }
    int len = 0;
    u32 cp = 0;
    if ((c0 & 0xE0) == 0xC0) { len = 2; cp = c0 & 0x1F; }
    else if ((c0 & 0xF0) == 0xE0) { len = 3; cp = c0 & 0x0F; }
    else if ((c0 & 0xF8) == 0xF0) { len = 4; cp = c0 & 0x07; }
    else { ++i; return kReplacementChar; } // Fortsetzungsbyte oder ungueltiger Start
    if (i + static_cast<usize>(len) > s.size()) { ++i; return kReplacementChar; }
    for (int k = 1; k < len; ++k) {
        const u8 c = static_cast<u8>(s[i + static_cast<usize>(k)]);
        if ((c & 0xC0) != 0x80) { ++i; return kReplacementChar; }
        cp = (cp << 6) | (c & 0x3F);
    }
    // Overlong / Surrogate / ausserhalb -> Ersatzzeichen (Laenge trotzdem konsumieren)
    const bool bad = (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF ||
                     (cp >= 0xD800 && cp <= 0xDFFF);
    i += static_cast<usize>(len);
    return bad ? kReplacementChar : cp;
}

// Ein Zeichen zurueck: setzt `i` auf den Anfang des Zeichens vor `i` (Fortsetzungsbytes 10xxxxxx
// werden uebersprungen) und liefert dessen Codepoint. Bei i == 0 bleibt i stehen und 0 kommt zurueck.
// Gegenstueck zu utf8Next fuer das Texteingabe-Widget (M22) — der Caret darf nie mitten in einer Folge landen.
inline u32 utf8Prev(std::string_view s, usize& i) {
    if (i == 0 || i > s.size()) return 0;
    const usize start = i;
    usize k = start - 1;
    // hoechstens 3 Fortsetzungsbytes zurueck (laenger ist keine gueltige Folge)
    while (k > 0 && (static_cast<u8>(s[k]) & 0xC0) == 0x80 && start - k < 4) --k;
    usize probe = k;
    const u32 cp = utf8Next(s, probe);
    if (probe == start) { // die Folge ab k endet genau da, wo wir waren
        i = k;
        return cp;
    }
    // Kaputt (verirrte Fortsetzungsbytes): genau ein Byte zurueck, damit man sich nie festhaengt
    i = start - 1;
    usize p = i;
    return utf8Next(s, p);
}

// Deutsche Umlaute/ß nach ASCII (ae, oe, ue, ss), andere Nicht-ASCII-Zeichen -> '?'. Fuer ImGui-Default-Font und Konsole.
inline std::string asciiFold(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    usize i = 0;
    while (i < utf8.size()) {
        const u32 cp = utf8Next(utf8, i);
        switch (cp) {
        case 0xE4: out += "ae"; break; // ä
        case 0xF6: out += "oe"; break; // ö
        case 0xFC: out += "ue"; break; // ü
        case 0xC4: out += "Ae"; break; // Ä
        case 0xD6: out += "Oe"; break; // Ö
        case 0xDC: out += "Ue"; break; // Ü
        case 0xDF: out += "ss"; break; // ß
        case 0x2013: case 0x2014: out += '-'; break; // Gedankenstriche
        case 0x2192: out += "->"; break;             // Pfeil
        case 0xD7: out += 'x'; break;                // ×
        default: out += cp < 0x80 ? static_cast<char>(cp) : '?'; break;
        }
    }
    return out;
}

} // namespace neuland
