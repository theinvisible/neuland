#pragma once
#include "core/types.h"
#include "sim/world.h"

#include <array>

// Parteifarben (M20): eine Farbe je Slot, damit Minimap, Schiffe und Auswahl mehrere Gegner unterscheiden — bis M19
// gab es nur "eigen" (gold) und "fremd" (rot). Slot 1 ist das bisherige Gold, Slot 2 das bisherige Rot, damit
// bestehende Screenshots und Gewohnheiten stimmen bleiben. Byte-Layout wie gfx::rgba (R | G<<8 | B<<16 | A<<24),
// hier eigenstaendig gepackt, damit die Datei ohne SDL in sim_tests pruefbar bleibt.
namespace neuland::ui {

constexpr u32 packRgba(u8 r, u8 g, u8 b, u8 a = 255) {
    return static_cast<u32>(r) | (static_cast<u32>(g) << 8) | (static_cast<u32>(b) << 16) | (static_cast<u32>(a) << 24);
}

inline constexpr std::array<u32, sim::kMaxPlayers> kPartyColors{
    packRgba(255, 210, 90),  // 1 gold (bisher col::gold)
    packRgba(225, 110, 95),  // 2 rot (bisher col::rival)
    packRgba(90, 160, 235),  // 3 blau
    packRgba(110, 200, 110), // 4 gruen
    packRgba(190, 120, 220), // 5 violett
    packRgba(240, 160, 60),  // 6 orange
    packRgba(80, 200, 200),  // 7 tuerkis
    packRgba(235, 235, 235), // 8 weiss
};

// Farbe einer Partei (1-basiert); ungueltige Slots bekommen das Rot fuer "fremd".
constexpr u32 partyColor(u8 player) {
    return sim::validPlayer(player) ? kPartyColors[player - 1] : kPartyColors[1];
}

// Dieselbe Farbe als vormultipliziertes Overlay mit Alpha (fuer Tile-Overlays, siehe gfx::rgbaPremul).
constexpr u32 partyOverlay(u8 player, u8 alpha) {
    const u32 c = partyColor(player);
    const u32 r = (c & 0xFF) * alpha / 255, g = ((c >> 8) & 0xFF) * alpha / 255, b = ((c >> 16) & 0xFF) * alpha / 255;
    return r | (g << 8) | (b << 16) | (static_cast<u32>(alpha) << 24);
}

} // namespace neuland::ui
