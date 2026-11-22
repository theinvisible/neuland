#pragma once
#include <string>

// printf-Formatierung fuer HUD-Texte, gemeinsam fuer die Game-Dateien (game_hud, game_input, game_settings ...).
// Kurz und ohne Allokation fuer den Formatstring; Texte ueber 255 Zeichen werden abgeschnitten.
namespace neuland::game_detail {
std::string fmt(const char* f, ...);
} // namespace neuland::game_detail
