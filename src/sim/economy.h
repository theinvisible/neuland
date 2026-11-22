#pragma once
#include "core/types.h"
#include "sim/population.h"
#include "sim/world.h"

// Geld (M5): Steuern je Einwohner und Stufe (IslandCity::taxRate[tier] in Prozent, je Insel *und Partei*),
// Unterhalt je Gebaeude (BuildingDef::upkeepH), Baukosten beim PlaceBuilding-Command (buildings.h: payCost).
// Geld darf negativ werden. Gebucht wird seit M12 auf die Partei des Gebaeudes (Player::moneyAcc, in
// 1/kMoneyScale Gold): pro Tick += residents * taxH * taxRate, -= upkeepH * 100. Neutrale Parteien
// (Eingeborene) nehmen an der Wirtschaft nicht teil.
namespace neuland::sim {

constexpr i64 kMoneyScale = static_cast<i64>(kTicksPerMinute) * 100 * 100; // Ticks/Minute * Hundertstel * Prozent

// Startzustand: Geld aus PopulationDef fuer jede wirtschaftende Partei, alle Steuersaetze jeder Stadt 100 %.
// Ist noch keine Partei gesetzt, wird Partei 1 zum Menschen (Einspieler-Default).
void initEconomy(World& w, const PopulationDef& pop);

// Ein Wirtschaftsschritt (nach updatePopulation): Steuern einnehmen, Unterhalt zahlen, Uebertrag nach Player::money.
void updateEconomy(World& w, const SimDefs& defs);

// Einnahmen/Ausgaben in Hundertstel Gold pro Minute (HUD, Tests).
// player = 0: alle Parteien, sonst nur diese. island = 0: alle Inseln, sonst nur diese.
i64 taxPerMinuteH(const World& w, const SimDefs& defs, u8 player = 0, u8 island = 0);
i64 upkeepPerMinuteH(const World& w, BuildingDefs defs, u8 player = 0);

} // namespace neuland::sim
