#pragma once
#include "audio/audio.h"

// Spielereinstellungen, die einen Neustart ueberleben sollen. Liegt als kleines JSON
// im Pref-Pfad (%APPDATA%\anno-poc\settings.json), NICHT im Savegame — die
// Lautstaerke gehoert zum Rechner, nicht zum Spielstand.
namespace anno::settings {

struct Settings {
    audio::Volumes volumes;
};

// Liest settings.json. Fehlt sie oder ist sie kaputt, bleiben die uebergebenen
// Vorgabewerte (aus audio.json) stehen.
void load(Settings& s);

// Schreibt settings.json. Fehler werden nur geloggt — sie duerfen das Spiel nicht stoeren.
void save(const Settings& s);

} // namespace anno::settings
