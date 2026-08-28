#pragma once
#include "core/math.h"
#include "core/types.h"

#include <vector>

namespace anno {
namespace data { class Defs; }
namespace sim { struct World; }

namespace ui {

struct ShipPanelAction {
    bool close = false;
    bool stop = false;      // Game reiht MoveShip auf das eigene Tile ein (anhalten)
    bool toPier = false;    // MoveShip zum Anleger des Heimat-Kontors (Insel 1)
    bool found = false;     // "Kontor gruenden" -> BuildMode::foundMode
    struct Move { i32 good; i32 amount; }; // Transfer-Commands (+ = Lager -> Schiff, - = Schiff -> Lager)
    std::vector<Move> transfers;
};

// Fenster "Schiff" (unten links) fuer das ausgewaehlte Schiff (Nr. + 1): Zustand, Laderaum, Umladen am Kontor-Anleger,
// Kontor gruenden (wenn eine unbesiedelte Insel im foundRadius liegt). Zeichnet nichts bei ungueltiger Nr.
ShipPanelAction drawShipPanel(const data::Defs& defs, const sim::World& world, u16 ship);

} // namespace ui
} // namespace anno
