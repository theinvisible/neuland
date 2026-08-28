#pragma once
#include "core/math.h"
#include "core/types.h"

namespace anno {
namespace data { class Defs; }
namespace sim { struct World; }

namespace ui {

struct ShipPanelAction {
    bool close = false;
    bool stop = false;      // Game reiht MoveShip auf das eigene Tile ein (anhalten)
    bool toPier = false;    // MoveShip zum Anleger des Heimat-Kontors (Insel 1)
};

// Fenster "Schiff" (unten links) fuer das ausgewaehlte Schiff (Nr. + 1). Zeichnet nichts bei ungueltiger Nr.
ShipPanelAction drawShipPanel(const data::Defs& defs, const sim::World& world, u16 ship);

} // namespace ui
} // namespace anno
