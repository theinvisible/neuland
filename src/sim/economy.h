#pragma once
#include "core/types.h"
#include "sim/population.h"
#include "sim/world.h"

// Geld (M5): Steuern je Einwohner und Stufe (World::taxRate[tier] in Prozent), Unterhalt je Gebaeude
// (BuildingDef::upkeepH), Baukosten beim PlaceBuilding-Command (buildings.h: payCost). Geld darf negativ werden.
// World::moneyAcc sammelt in 1/kMoneyScale Gold: pro Tick += residents * taxH * taxRate, -= upkeepH * 100.
namespace anno::sim {

constexpr i64 kMoneyScale = static_cast<i64>(kTicksPerMinute) * 100 * 100; // Ticks/Minute * Hundertstel * Prozent

// Startzustand: Geld aus PopulationDef, alle Steuersaetze 100 %.
void initEconomy(World& w, const PopulationDef& pop);

// Ein Wirtschaftsschritt (nach updatePopulation): Steuern einnehmen, Unterhalt zahlen, Uebertrag nach World::money.
void updateEconomy(World& w, const SimDefs& defs);

// Einnahmen/Ausgaben in Hundertstel Gold pro Minute (HUD, Tests).
i64 taxPerMinuteH(const World& w, const SimDefs& defs);
i64 upkeepPerMinuteH(const World& w, BuildingDefs defs);

} // namespace anno::sim
