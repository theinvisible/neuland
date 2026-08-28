#pragma once
#include "core/types.h"
#include "sim/buildings.h"

namespace anno {
namespace data { class Defs; }
namespace sim { struct World; struct Building; }

namespace ui {

struct BuildingPanelAction {
    bool close = false;
    bool demolish = false; // Game reiht sim::Demolish ein
    bool plant = false;    // Holzfaeller: "Wald pflanzen" -> BuildMode::plantMode()
    int selectDef = -1;    // Hof: "<Feld> anlegen" -> BuildMode::select(def)
};

// Infoblock eines Gebaeudes: Name, Footprint, Hub-Bauradius/Lager, Produktion, Status, Effizienz, Fortschritt.
// Wird vom Fenster "Gebaeude" und vom Debug-Insel-Panel (Hover) benutzt.
void drawBuildingInfo(const data::Defs& defs, const sim::World& world, sim::BuildingDefs bd, const sim::Building& b, u16 handle);

// Fenster "Gebaeude" (unten links) fuer das ausgewaehlte Gebaeude. Zeichnet nichts, wenn `handle` nicht lebt.
BuildingPanelAction drawBuildingPanel(const data::Defs& defs, const sim::World& world, sim::BuildingDefs bd, u16 handle);

} // namespace ui
} // namespace anno
