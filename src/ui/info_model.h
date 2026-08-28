#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <array>
#include <string>
#include <vector>

// Textmodell des HUD (M8): welche Zeilen ein Gebaeude, ein Schiff, eine Insel oder ein Bauplatz beschreibt —
// ohne Zeichnen. Das Sprite-HUD rendert die Zeilen mit dem TTF-Font (Umlaute erlaubt), das Debug-Panel per
// asciiFold. Nur sim/data, kein SDL/ImGui -> in sim_tests pruefbar.
namespace anno {
namespace data { class Defs; }

namespace ui {

enum class Tone : u8 { Normal, Dim, Ok, Warn, Title };

struct InfoLine {
    std::string text;
    Tone tone = Tone::Normal;
    f32 progress = -1.f; // >= 0: zusaetzlich ein Fortschrittsbalken (0..1)
};
using InfoLines = std::vector<InfoLine>;

// Ausgewaehltes / gehovertes Gebaeude: Name, Footprint, Hub-Radius/Lager, Produktion + Fortschritt, Puffer,
// Wohnhaus (Stufe, Beduerfnisse, Aufstieg), Karren/Einwohner. Leer, wenn die Def ungueltig ist.
InfoLines buildingInfoLines(const data::Defs& defs, const sim::World& world, const sim::Building& b, u16 handle);

// Datenblatt einer Def fuer den Baumenue-Tooltip: Kosten, Unterhalt, Produktion, Radius, Rohstoffbindung, Auflagen.
InfoLines buildingDatasheetLines(const data::Defs& defs, u16 def);

// Schiff: Typ, Zustand, Position/Heading, Ziel, Tempo. (Laderaum und Umladen zeichnet das HUD strukturiert.)
InfoLines shipInfoLines(const data::Defs& defs, const sim::World& world, u16 ship);

// Insel unter der Maus: Tile/Terrain, Name, Land, Fruchtbarkeit, Status, Kapazitaet, Lager. "offenes Meer" ohne Insel.
InfoLines islandInfoLines(const data::Defs& defs, const sim::World& world, IVec2 tile);

// Platzierungs-Feedback im Baumodus (eine Zeile, Ok/Warn): Bauplatz + Effizienz, Wald pflanzen, Kontor gruenden.
InfoLine placeLine(const data::Defs& defs, const sim::World& world, u16 def, IVec2 tile);
InfoLine plantLine(const data::Defs& defs, const sim::World& world, IVec2 tile);
InfoLine foundLine(const data::Defs& defs, const sim::World& world, u16 ship, IVec2 tile);

// Unbesiedelte Insel im Chebyshev-Radius um `tile` (Kontor gruenden), 0 wenn keine.
u8 unsettledIslandNear(const sim::World& world, IVec2 tile, i32 radius);

// Lager-Tab: relevante Waren (Bestand oder Produzent/Verbraucher auf der Insel), Betriebe aktiv/wartend, Kapazitaet.
struct StockSummary {
    std::array<bool, sim::kMaxGoods> relevant{};
    int working = 0, idle = 0;
    i32 capacity = 0;
};
StockSummary stockSummary(const data::Defs& defs, const sim::World& world, u8 island);

// Erste besiedelte Insel, wenn `island` keine (mehr) ist; 0 wenn gar keine besiedelt.
u8 settledIslandOr(const sim::World& world, u8 island);

// Anzeige der Spielzeit "mm:ss" aus Ticks.
std::string clockText(u64 tick);

} // namespace ui
} // namespace anno
