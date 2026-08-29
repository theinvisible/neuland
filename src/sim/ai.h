#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/world.h"

#include <vector>

// Gegner-KI (M14). Am Sim-Rand ist sie von einem Menschen **nicht zu unterscheiden**: sie erzeugt
// `sim::Command`, die durch dasselbe `applyCommands` mit `canPlace`, `payCost` und `territoryCheck`
// laufen. Es gibt keinen zweiten Schreibpfad, also ist "die KI darf nicht cheaten" strukturell
// erzwungen und keine Disziplinfrage (THREADING.md §6, R3/R9).
//
// M14 ist eine **Aufbau-KI an Land**: Produktionsketten, Haeuser, Strassen, Felder, Wald, Steuersatz.
// Keine Schiffe — der Gegner bleibt auf seiner Insel und plateaut bei Siedlern, weil Buerger Tabak
// oder Alkohol brauchen und die nur ueber See zu bekommen sind (Design-Anker aus M5/M7).
namespace anno::sim {

// Eine Zeile der Prioritaetsliste aus assets/defs/ai.json (Grundsatz 5: Balancing ist Daten).
// Zielzahl = atLeast + (perHouses ? Wohnhaeuser / perHouses : 0), gedeckelt auf atMost.
struct AiRule {
    u16 def = 0;       // Index in den BuildingDefs (KEIN Handle)
    i32 atLeast = 0;
    i32 perHouses = 0; // 0 = aus
    i32 atMost = 0;    // 0 = kein Deckel
};

struct AiDef {
    u32 thinkTicks = 50;      // Denkintervall; dazwischen tut die KI nichts
    u32 maxPlaceTries = 400;  // geprueft Tiles je Platzsuche — Arbeitseinheiten, nie die Uhr (R5, §7)
    u32 maxCommands = 4;      // Commands je Denk-Tick
    i64 reserveMoney = 200;   // darunter wird nicht gebaut
    u16 failsBeforeGiveUp = 3;
    i32 buildRange = 11;      // halbe Kantenlaenge des Suchfensters um das eigene Kontor
    std::vector<AiRule> rules;
    std::vector<u8> opponents; // Insel-IDs, auf denen beim Weltbau je eine KI-Partei entsteht
};

// Eine Planungsrunde einer Partei.
//
// Liest die Welt ausschliesslich `const`. Der Zustand kommt **per Wert** herein und als Folgezustand
// wieder heraus: damit steht im Typ, dass gleicher Weltzustand + gleicher KI-Zustand dieselben Commands
// *und* denselben Folgezustand ergeben — in zwei Zeilen testbar. Genau die Form, die M16 braucht, wo ein
// KI-Thread aus einem Snapshot ein Paar {Commands, Zustand} liefert.
//
// Vor `st.nextThink` passiert nichts; danach werden hoechstens `AiDef::maxCommands` Commands angehaengt.
AiState aiCommands(const World& w, const SimDefs& d, u8 player, AiState st, std::vector<Command>& out);

// Gegner aufsetzen (M14): fuer jede Insel-ID aus `AiDef::opponents` eine KI-Partei — `Player::kind = Ai`,
// Startgeld wie der Mensch (PopulationDef::startMoney), Kontor + Anleger auf der Insel, und das Startlager
// der Insel geht an sie (die Insel-Defs kennen keine Parteien, also bekommt es, wer dort anfaengt).
// Nach `initEconomy` und nach dem Kontor des Menschen aufrufen. Gibt die Zahl der aufgesetzten Gegner zurueck.
int setupOpponents(World& w, const SimDefs& d, u16 kontorDef, u16 pierDef);

// Die KI-Phase des Ticks: laeuft ueber alle KI-Parteien in aufsteigender Slot-Reihenfolge und haengt ihre
// Commands an `out` an. Der Mensch steht dort bereits vorn — damit ist die Reihenfolge `(tick, slot, seq)`
// (R4), auf der M16 die Lockstep-Ordnung aufsetzt. Schreibt an der Welt nur `World::ai`.
void aiThink(World& w, const SimDefs& d, std::vector<PlayerCommand>& out);

} // namespace anno::sim
