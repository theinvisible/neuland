#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/snapshot.h"
#include "sim/world.h"

#include <array>
#include <string>
#include <vector>

// Textmodell des HUD (M8): welche Zeilen ein Gebaeude, ein Schiff, eine Insel oder ein Bauplatz beschreibt —
// ohne Zeichnen. Das Sprite-HUD rendert die Zeilen mit dem TTF-Font (Umlaute erlaubt), das Debug-Panel per
// asciiFold. Nur sim/data, kein SDL/ImGui -> in sim_tests pruefbar.
//
// Gelesen wird seit M13 der `sim::Snapshot` (nicht die lebende Welt): er bringt `hubActive` schon mit.
// Vorher rechneten islandCapacity() und canPlace() sich das je Aufruf selbst — ein kartenweiter Strassen-BFS,
// mehrfach je Frame, beim Strassen-Ghost sogar je gezogenem Tile.
namespace neuland {
namespace data { class Defs; }

namespace ui {

enum class Tone : u8 { Normal, Dim, Ok, Warn, Title };

struct InfoLine {
    std::string text;
    Tone tone = Tone::Normal;
    f32 progress = -1.f; // >= 0: a progress bar as well (0..1)
    i32 good = -1;       // >= 0: the icon of this good before the text (Devlog 090)
};
using InfoLines = std::vector<InfoLine>;

// Ausgewaehltes / gehovertes Gebaeude: Name, Footprint, Hub-Radius/Lager, Produktion + Fortschritt, Puffer,
// Wohnhaus (Stufe, Beduerfnisse, Aufstieg), Karren/Einwohner. Leer, wenn die Def ungueltig ist.
InfoLines buildingInfoLines(const data::Defs& defs, const sim::Snapshot& snap, const sim::Building& b, sim::BuildingHandle handle);

// Datenblatt einer Def fuer den Baumenue-Tooltip: Kosten, Unterhalt, Produktion, Radius, Rohstoffbindung, Auflagen.
// Own mines whose deposit has run dry since `seen` was last updated, for the message about it; like newlyUnlocked. Returns the good of each.
std::vector<i32> newlyExhausted(const data::Defs& defs, const sim::Snapshot& snap, std::vector<i32>& seen);

InfoLines buildingDatasheetLines(const data::Defs& defs, u16 def);

// Own houses that have come halfway to a decline since `seen` was last updated, for the warning about it (Devlog 090); like
// newlyExhausted. One flag per building handle, cleared once the house is safe again (unmet == 0), so a short gap warns nobody.
// The first call with an empty `seen` (new world) only takes note.
struct DeclineNews {
    int houses = 0;           // 0 = nothing new
    u8 island = 0;            // island of the first of them
    std::string missing;      // the basic goods missing in any of them, by name; empty = no road to a market
};
DeclineNews newlyDeclining(const data::Defs& defs, const sim::Snapshot& snap, std::vector<u8>& seen);

// What the player of an older savegame has to know (Devlog 095, 096): citizens need kites now, distilleries coal, and tobacco
// is rolled into cigars with paper. Empty if the game was written with these rules or the viewing party has nothing they touch.
std::string oldSaveNote(const data::Defs& defs, const sim::Snapshot& snap, int version);

// What a building still waits for that the viewing party has not unlocked yet (Devlog 081).
struct LockInfo {
    i32 have = 0, need = 0; // residents; need 0 = not locked
    std::string text;       // "Requires 50 Settlers (you have 23)"
    explicit operator bool() const { return need > 0; }
};
LockInfo lockInfo(const data::Defs& defs, const sim::Snapshot& snap, u16 def);

// Buildings of the menu that became available since `seen` was last updated, for the message about it. The first call with an
// empty `seen` (new world) only takes note. One flag per def.
std::vector<u16> newlyUnlocked(const data::Defs& defs, const sim::Snapshot& snap, std::vector<u8>& seen);

// Schiff: Typ, Zustand, Position/Heading, Ziel, Tempo. (Laderaum und Umladen zeichnet das HUD strukturiert.)
InfoLines shipInfoLines(const data::Defs& defs, const sim::Snapshot& snap, u16 ship);

// Insel unter der Maus: Tile/Terrain, Name, Land, Fruchtbarkeit, Status, Kapazitaet, Lager. "offenes Meer" ohne Insel.
InfoLines islandInfoLines(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player);

// Platzierungs-Feedback im Baumodus (eine Zeile, Ok/Warn): Bauplatz + Effizienz (+ "rodet N Wald-Tiles"), Wald pflanzen,
// Roden, Kontor gruenden.
InfoLine placeLine(const data::Defs& defs, const sim::Snapshot& snap, u16 def, IVec2 tile, u8 player, u8 rot = 0);
InfoLine plantLine(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player);
InfoLine clearLine(const data::Defs& defs, const sim::Snapshot& snap, IVec2 tile, u8 player);
InfoLine foundLine(const data::Defs& defs, const sim::Snapshot& snap, u16 ship, IVec2 tile);

// Schild ueber dem Bauplatz (Devlog 067) fuer Betriebe, deren Rohstoff im Gelaende liegt (Holzfaeller, Fischer,
// Steinmetz): Effizienz und wie viele der noetigen Tiles der Neubau bekaeme. Ton: Ok ab 100 %, Normal ab 50 %,
// sonst Warn. `show` = false fuer alle anderen Defs (Hoefe zaehlen ihre Felder, die es beim Setzen noch nicht gibt).
// For a mine (Devlog 082): what its deposit still holds.
struct GhostEfficiency {
    bool show = false;
    u8 efficiency = 0;
    i32 tiles = 0, need = 0;
    InfoLine title, detail;
};
GhostEfficiency ghostEfficiency(const data::Defs& defs, const sim::Snapshot& snap, u16 def, IVec2 origin, u8 player, u8 rot = 0);

// Insel im Chebyshev-Radius um `tile`, auf der `player` noch kein Kontor hat (Kontor gruenden), 0 wenn keine.
u8 unsettledIslandNear(const sim::Snapshot& snap, IVec2 tile, i32 radius, u8 player);

// Lager-Tab der eigenen Stadt: relevante Waren (Bestand oder eigener Produzent/Verbraucher auf der Insel), Betriebe aktiv/wartend, Kapazitaet.
struct StockSummary {
    std::array<bool, sim::kMaxGoods> relevant{};
    int working = 0, idle = 0;
    i32 capacity = 0;
};
StockSummary stockSummary(const data::Defs& defs, const sim::Snapshot& snap, u8 island, u8 player);

// Erste Insel mit eigenem Kontor, wenn `island` keine (mehr) ist; 0 wenn `player` nirgends siedelt.
u8 settledIslandOr(const sim::Snapshot& snap, u8 island, u8 player);

// Anzeige der Spielzeit "mm:ss" aus Ticks.
std::string clockText(u64 tick);

} // namespace ui
} // namespace neuland
