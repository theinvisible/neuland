#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/population.h"
#include "sim/world.h"

#include <span>
#include <variant>
#include <vector>

// Spieler-Input erreicht die Sim ausschliesslich ueber Commands, angewendet am Tick-Anfang.
// Commands referenzieren Tiles statt Handles, damit Replays trotz Handle-Wiederverwendung stabil sind.
// Der Absender steht seit M12 nicht in den Alternativen, sondern in der Huelle PlayerCommand — Mensch, KI
// und (spaeter) Netzwerkspieler nutzen denselben Weg und dieselben Pruefungen (THREADING.md).
namespace neuland::sim {

struct PlaceBuilding {
    u16 def = 0; // Index in den BuildingDefs (KEIN Handle)
    IVec2 origin{};
    // Drehung 0..3 (M23.5, Building::rot). Steht *hinter* origin, damit die vorhandenen
    // `PlaceBuilding{def, origin}` gueltig bleiben. Ungerade Drehung transponiert den Footprint
    // (sim/buildings.h: rotFootprint) — `origin` ist immer oben-links des belegten Rechtecks.
    u8 rot = 0;
};

struct Demolish {
    IVec2 tile{};
};

// Wald pflanzen: Gras -> Wald auf einem freien Tile im Radius eines eigenen Holzfaellers (buildings.h: canPlantForest).
struct PlantForest {
    IVec2 tile{};
};

// Roden: Wald -> Gras auf einem Tile im eigenen Baugebiet (buildings.h: canClearForest). Kostenlos, keine Gutschrift.
// Bauen auf Wald rodet implizit (placeBuilding/placeRoad) — dieser Command ist fuer Flaeche ohne Bauabsicht.
struct ClearForest {
    IVec2 tile{};
};

// Steuersatz einer Bevoelkerungsstufe in Prozent (0..200) fuer die eigene Stadt auf einer Insel,
// IslandCity::taxRate[tier].
struct SetTax {
    u8 island = 0; // Island::id, 0 = ungueltig (ignoriert)
    u8 tier = 0;
    u8 percent = 100;
};

// Schiff (Nr. + 1, World::ships) zu einem Tile fahren; Land -> naechstes Wasser; eigenes Tile = anhalten (sim/ship.h).
struct MoveShip {
    u16 ship = 0;
    IVec2 target{};
};

// Umladen am Anleger einer eigenen Insel-Niederlassung: amount > 0 = Lager -> Laderaum, < 0 = Laderaum -> Lager.
// Teilmengen werden ausgefuehrt (Bestand, Laderaum-Platz, Lagerkapazitaet), der Rest verfaellt (sim/ship.h).
struct Transfer {
    u16 ship = 0;
    i32 good = -1;
    i32 amount = 0;
};

// Kontor auf einer Insel gruenden, auf der die Partei noch keins hat: Schiff im NavDef::foundRadius,
// Kontor-cost.materials an Bord (sim/ship.h canFoundKontor). Setzt Kontor + Anleger; die Partei bekommt
// dort ein eigenes Lager (IslandCity). Fremdes Baugebiet blockiert (ForeignTerritory).
struct FoundKontor {
    u16 ship = 0;
    IVec2 origin{};
    u8 rot = 0; // Drehung des Kontors (3x3, quadratisch — reine Optik: das Tor wandert)
};

// Handelsroute setzen (sim/route.h): route.active startet/stoppt, die Konfiguration bleibt beim Stoppen erhalten.
// Ungueltig (validateRoute) -> ignoriert. Ein manueller MoveShip/FoundKontor deaktiviert die Route.
struct SetRoute {
    u16 ship = 0;
    TradeRoute route;
};
// Route komplett loeschen (TradeRoute{}).
struct ClearRoute {
    u16 ship = 0;
};

// Handelsauftrag gegen das Eingeborenendorf einer Insel (M21, sim/trade.h): schreibt IslandCity::trade[good] der eigenen
// Stadt (0 loescht). Braucht ein eigenes Kontor auf der Insel; ob ein Dorf da ist und die Strasse anschliesst, entscheidet
// erst die Logistik — der Auftrag darf vorher stehen.
struct SetTrade {
    u8 island = 0;
    i32 good = -1;
    i32 trade = 0;
};
// Schiffsauftrag an einer eigenen Werft (BuildingDef::production.ship): ein Auftrag mehr (Building::residents), Geld
// ShipDef::costMoney sofort (darf ins Minus wie jeder Bau), Material holen die Werft-Karren, der Stapellauf folgt nach
// cycleTicks (sim/trade.h updateTrade). Hoechstens kMaxShipOrders offen.
struct BuildShip {
    IVec2 origin{}; // ein Tile der Werft
};
constexpr u16 kMaxShipOrders = 9;

// Ausbau (Devlog 065): ein eigenes Kontor/Markthaus um eine Stufe ausbauen (sim/buildings.h: canUpgrade). Bezahlt wie ein
// Bau (Geld sofort, Material aus dem Lager der Stadt), wirkt sofort: mehr Lager, mehr Karren, Unterhalt der neuen Stufe.
struct UpgradeBuilding {
    IVec2 tile{}; // ein Tile des Gebaeudes
};

using Command = std::variant<PlaceBuilding, Demolish, PlantForest, ClearForest, SetTax, MoveShip, Transfer, FoundKontor, SetRoute, ClearRoute,
                             SetTrade, BuildShip, UpgradeBuilding>;

// Leere Command-Liste. `{}` waere zwischen den Span-Ueberladungen von step() mehrdeutig.
inline constexpr std::span<const Command> kNoCommands{};

// Command mit Absender. Eine Huelle statt eines `player`-Feldes in jeder Alternative — so nimmt sie seit
// M16 die Lockstep-Ordnung `(tick, slot, seq)` auf, ohne die Alternativen anzufassen (THREADING.md R4).
//
// **Der Slot ist heute die Partei.** Ein Netzwerk-Peer in M17 ist genau das: eine weitere Partei, die
// Commands schickt. Erst wenn ein Slot einmal *nicht* mit einer Partei zusammenfaellt, kommt hier ein
// eigenes Feld dazu. `seq` zaehlt innerhalb eines Slots und macht die Ordnung total — damit ist sie
// pruefbar statt nur "so, wie es zufaellig eingefuegt wurde".
//
// `seq` steht hinter `cmd`, damit die vorhandenen Aggregat-Initialisierungen `{player, cmd}` gueltig
// bleiben; wer die Reihenfolge braucht, setzt es ausdruecklich.
struct PlayerCommand {
    u8 player = 1; // 1-basiert, wie Building::owner — zugleich der Lockstep-Slot
    Command cmd;
    u32 seq = 0; // Reihenfolge innerhalb des Slots in diesem Tick
};

// Die Ordnung aus R4: erst Slot, dann Sequenz. Niemals Ankunftszeit, niemals Thread-ID.
inline bool lockstepBefore(const PlayerCommand& a, const PlayerCommand& b) {
    return a.player != b.player ? a.player < b.player : a.seq < b.seq;
}
// Bringt eine zusammengefuehrte Liste in die Lockstep-Ordnung. Stabil, damit gleiche (slot, seq) ihre
// Einfuegereihenfolge behalten. Wer seine Liste bereits in dieser Ordnung baut, fuer den ist das ein
// No-op — genau das prueft ein Test. `sim::step` ohne KI-Def sortiert *nicht* selbst: dort ist die Liste
// Eingabe, und Tests bauen sie absichtlich verdreht, um zu zeigen, dass die Reihenfolge zaehlt. Mit KI-Def
// sortiert es nach dem Einmischen der KI-Commands (wie der Thread-Pfad).
void lockstepSort(std::vector<PlayerCommand>& cmds);

// Wendet alle Commands in Reihenfolge an; ungueltige werden ignoriert (Debug-Log). PlaceBuilding bezahlt (payCost).
// Jeder Handler prueft das Eigentum des Absenders — es gibt keinen zweiten Schreibpfad.
void applyCommands(World& w, const SimDefs& defs, std::span<const PlayerCommand> cmds);
void applyCommands(World& w, BuildingDefs defs, std::span<const PlayerCommand> cmds);

// Ein Simulationsschritt: Commands -> Produktion -> Karren -> Bevoelkerung -> Wirtschaft -> Schiffe -> Routen -> tick++.
void step(World& w, const SimDefs& defs, std::span<const PlayerCommand> cmds);
// Ohne Bevoelkerungs-Defs (Haeuser inert, kein Geldfluss ausser Baukosten) — fuer Tests der Produktion/Logistik.
void step(World& w, BuildingDefs defs, std::span<const PlayerCommand> cmds);

// Bequemlichkeit fuer Einspieler-Aufrufer (Tests, Szenario, sim_headless): taggt alle Commands mit `player`.
void applyCommands(World& w, const SimDefs& defs, std::span<const Command> cmds, u8 player);
void applyCommands(World& w, BuildingDefs defs, std::span<const Command> cmds, u8 player);
void step(World& w, const SimDefs& defs, std::span<const Command> cmds, u8 player = 1);
void step(World& w, BuildingDefs defs, std::span<const Command> cmds, u8 player = 1);

} // namespace neuland::sim
