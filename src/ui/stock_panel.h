#pragma once
#include "core/types.h"
#include "sim/buildings.h"

namespace anno {
namespace data { class Defs; }
namespace sim { struct World; }

namespace ui {

// Fenster "Lager": Bestand/Kapazitaet der Insel (Waren mit Bestand oder mit Produzent/Verbraucher auf der Insel).
// `island` ist die angezeigte Insel; gibt es mehrere besiedelte Inseln, waehlt eine Combo (aendert `island`).
void drawStockPanel(const data::Defs& defs, const sim::World& world, sim::BuildingDefs bd, u8& island);

} // namespace ui
} // namespace anno
