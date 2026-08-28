#pragma once
#include "core/types.h"

namespace anno {
namespace data { class Defs; }
namespace sim { struct World; }

namespace ui {

struct CityPanelAction {
    int taxTier = -1;    // >= 0: Steuersatz dieser Stufe wurde geaendert -> Game reiht sim::SetTax ein
    int taxPercent = 100;
};

// HUD "Stadt" (oben Mitte): Gold, Einnahmen/Ausgaben je Minute, Einwohner je Stufe, Steuerregler je Stufe.
CityPanelAction drawCityPanel(const data::Defs& defs, const sim::World& world);

} // namespace ui
} // namespace anno
