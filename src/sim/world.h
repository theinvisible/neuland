#pragma once
#include "core/math.h"
#include "core/rng.h"
#include "core/types.h"

#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Simulation. Darf nichts aus platform/, gfx/, ui/ oder SDL includen — laeuft headless in Tests.
namespace neuland::sim {

constexpr f64 kTickSeconds = 0.1; // 10 Hz fixed tick
constexpr u32 kTicksPerMinute = 600;

// Obergrenze fuer Waren: Fruchtbarkeits-Maske (u32) und Insel-Lager (array) haengen daran.
constexpr usize kMaxGoods = 32;

// River (Fluesse, Devlog 029): land-klassig (isLand true — traegt die Insel-ID, Territorium), aber kein Wasser (isWater
// false — kein Schiff, keine Kueste, kein Anleger). Bebaubar nur als Bruecke: Strassen-Tile auf River (buildings.h).
enum class Terrain : u8 { DeepWater, Water, Beach, Grass, Forest, Mountain, River };
constexpr int kTerrainCount = 7;

// Building::progress zaehlt in Hundertsteln eines Ticks: pro Tick += efficiency (0..100).
constexpr u32 kProgressScale = 100;

// Input buffers of a workshop (production.inputs) and goods a house can keep in stock (PopulationDef::needs). Loading
// limits the defs to them. Two numbers, because a house needs far more goods than a workshop has ingredients.
// kMaxNeeds may be raised at any time, here and nowhere else (Devlog 079): savegames store only the slots in use and load
// with any larger number, worldHash skips unused slots. It costs 6 bytes per slot and building.
constexpr usize kMaxInputs = 3;
constexpr usize kMaxNeeds = 12;
static_assert(kMaxNeeds >= kMaxInputs, "Cart::inputSlot and ProduceScratch::inbound use kMaxNeeds slots for both");
// Bevoelkerungsstufen (population.json "tiers"), Index = Building::tier; IslandCity::taxRate hat je Stufe einen Satz.
constexpr usize kMaxTiers = 4;

// Handle = Index in World::buildings, 0 = kein Gebaeude (Slot 0 ist reserviert).
// Seit M12 u32: Strassen sind 1x1-Gebaeude und belegen je einen vollen Slot — 65 534 Handles reichen auf
// grossen Karten mit mehreren Parteien nicht. **Nicht** fuer Def-Indizes (Building::def, PlaceBuilding::def)
// oder Schiffsnummern (Command::ship) verwenden, die bleiben u16.
using BuildingHandle = u32;

// Parteien (M12). owner / player sind 1-basiert wie Island::id — 0 heisst "niemand".
// Mensch, KI und (spaeter) Netzwerkspieler sind am Sim-Rand ununterscheidbar: gleiche Commands, gleiche
// Pruefungen, kein zweiter Schreibpfad (siehe THREADING.md). Neutrale (Eingeborene) besitzen Gebaeude und
// blockieren Baugebiet, betreiben aber keine Steuer-/Unterhaltswirtschaft.
constexpr usize kMaxPlayers = 8;
enum class PlayerKind : u8 { None, Human, Ai, Neutral };
constexpr int kPlayerKindCount = 4;
constexpr bool validPlayer(u8 p) { return p >= 1 && p <= kMaxPlayers; }

struct Player {
    PlayerKind kind = PlayerKind::None;
    // Gold der Partei (darf negativ werden), Akkumulator in 1/kMoneyScale Gold (sim/economy.h).
    i64 money = 0;
    i64 moneyAcc = 0;
    // Most residents the party ever had at once, over all islands: [t] = in houses of tier t or higher (Devlog 081). It decides
    // which buildings are unlocked (BuildingDef::reqTier) and never falls: what is unlocked stays unlocked.
    std::array<i32, kMaxTiers> peakResidents{};
    bool active() const { return kind != PlayerKind::None; }
    bool economic() const { return kind == PlayerKind::Human || kind == PlayerKind::Ai; }
};

// Profil einer KI-Partei (M20): drei Achsen, Stufen 1..3 (0 = unbestimmt, wirkt wie 2). Die Zahlen hinter
// einer Stufe stehen in assets/defs/ai.json (AiDef::economy/expansion); "leicht/normal/schwer" sind dort nur
// benannte Kombinationen. Kampf ist in M20 ein Platzhalter ohne Wirkung.
struct AiProfile {
    u8 economy = 2;
    u8 expansion = 2;
    u8 combat = 2;
    bool operator==(const AiProfile&) const = default;
};

// Gedaechtnis einer KI-Partei (M14). Liegt in der `World`, nicht im KI-Code: ohne den RNG-Zustand und das
// laufende Ziel liesse sich ein Spielstand nicht deterministisch fortsetzen (THREADING.md §5/§6). Die KI
// schreibt nur hier hinein — alles andere geht als Command durch dieselben Pruefungen wie beim Menschen.
enum class AiGoal : u8 { None, Connect, Efficiency, Supply, Housing, Taxes, Demolish, Sea, Trade, Expand };
constexpr int kAiGoalCount = 10;

// Zustandsautomat der Expansion zur See (M20, sim/ai.cpp Phase 5). Die Uebergaenge werden je Runde am Weltzustand
// geprueft, nicht an einem Rueckkanal — die Sim meldet der KI nichts (THREADING.md §6).
enum class AiSeaPhase : u8 { Idle, Loading, Sailing, Founding, Unloading, Colonizing, Trading, Failed };
constexpr int kAiSeaPhaseCount = 8;
struct AiSea {
    AiSeaPhase phase = AiSeaPhase::Idle;
    u8 island = 0;          // Zielinsel (Island::id)
    IVec2 origin{-1, -1};   // gecachter Kontorplatz fuer FoundKontor (Tile, kein Handle — R8)
    u64 since = 0;          // World::tick when the phase began (timeout); while Idle: when an island was last blocked (Devlog 101)
    u8 tries = 0;           // Anlaeufe auf diese Insel
    u64 failedMask = 0;     // bit = id of an island out of reach or without a site (islands up to 63); lapses after phaseTimeoutTicks
};

struct AiState {
    Rng rng;           // eigener Strom je Partei (THREADING.md R6)
    u64 nextThink = 0; // World::tick, ab dem wieder geplant wird — versetzt die Parteien gegeneinander
    AiGoal goal = AiGoal::None;
    u16 goalDef = 0;   // Def-Index des aktuellen Bauziels (KEIN Handle)
    u16 fails = 0;     // Fehlversuche in Folge; darueber wird das Ziel verworfen statt ewig wiederholt
    // --- M20, hinten angehaengt (positionale Initialisierungen in Tests bleiben gueltig) ---
    AiProfile profile;        // Schwierigkeit dieser Partei; gehoert in die Welt, damit ein Spielstand gleich weiterspielt
    AiSea sea;                // Expansion zur See
    u32 lastDemolishTick = 0; // Schleifenschutz Abriss/Neubau: diese Def wird bis lastDemolishTick + Cooldown nicht gebaut
    u16 lastDemolishDef = 0;
};

constexpr bool isLand(Terrain t) { return t >= Terrain::Beach; }
constexpr bool isWater(Terrain t) { return t <= Terrain::Water; }
constexpr bool isRiver(Terrain t) { return t == Terrain::River; }

// Road surfaces (Devlog 071). Speed and cost of each come from the road defs in buildings.json.
constexpr u8 kRoadDirt = 0, kRoadStone = 1;
constexpr usize kRoadTypes = 2;

struct Tile {
    Terrain terrain = Terrain::DeepWater;
    u8 island = 0;               // 0 = kein Land / niemandes Insel, sonst Island::id
    u8 roadOwner = 0;            // M19: 0 = keine Strasse, sonst Partei (1-basiert). Strasse und Gebaeude schliessen sich aus.
    u8 roadType = 0;             // surface of the road (Devlog 071): 0 = dirt, 1 = stone, see BuildingDef::roadLevel. 0 without a road.
    BuildingHandle building = 0; // 0 = frei, sonst Handle in World::buildings
};
// Both road bytes sit in the padding before the u32 handle: they cost no memory (M12: 8 bytes per tile).
static_assert(sizeof(Tile) == 8 && offsetof(Tile, building) == 4, "Tile: the road bytes must fit into the padding");

// Niederlassung einer Partei auf einer Insel (M12): eigenes Lager, eigene Steuersaetze, eigenes Kontor.
// Grundsatz 4 aus PLAN.md gilt damit als "Lager pro (Insel, Spieler)" — mehrere Parteien duerfen dieselbe
// Insel besiedeln, teilen sich aber nichts ausser dem Boden.
struct IslandCity {
    std::array<i32, kMaxGoods> stock{}; // Lager dieser Partei auf dieser Insel (Index = Good)
    // Steuersatz je Bevoelkerungsstufe in Prozent (Command SetTax).
    std::array<u8, kMaxTiers> taxRate{100, 100, 100, 100};
    BuildingHandle kontor = 0;          // Kontor dieser Partei auf dieser Insel, 0 = keins
    // Handelsauftrag je Ware gegen das Eingeborenendorf dieser Insel (M21, Command SetTrade, sim/trade.h):
    // 0 = keiner, > 0 = kaufen, bis das eigene Lager diesen Bestand hat, < 0 = verkaufen, bis (-t-1) bleiben.
    std::array<i32, kMaxGoods> trade{};
};

struct Island {
    u8 id = 0; // 1-basiert, 0 ist "keine Insel"
    std::string name;
    IRect bbox{};
    u32 fertilityMask = 0; // Bit = Index in den Goods-Defs
    u32 landTiles = 0;
    // Feste Groesse statt Vektor: synthetische Welten (Tests, mapgen) brauchen keine Initialisierung,
    // und der Hash laeuft ueber eine konstante Zahl Slots. ~1 KB je Insel.
    std::array<IslandCity, kMaxPlayers> cities{}; // Index = owner - 1

    IslandCity& city(u8 player) { return cities[player - 1]; }
    const IslandCity& city(u8 player) const { return cities[player - 1]; }
    // Hat irgendeine Partei hier ein Kontor?
    bool settled() const {
        for (const IslandCity& c : cities)
            if (c.kontor != 0) return true;
        return false;
    }
};

// Ore in the ground (Devlog 080, sim/deposits.h): a mountain tile with `amount` units of a good left. It never refills.
struct Deposit {
    IVec2 tile{};
    i32 good = -1;
    i32 amount = 0;
    i32 initial = 0; // what it held at first
};

// Produktionsstatus eines Gebaeudes, jeden Tick neu gesetzt (sim/production.h).
enum class WorkStatus : u8 {
    None,         // hat keine Produktion (Haus, Strasse, Hub ohne Output)
    Working,
    NotConnected, // kein Hub (Kontor/Markthaus) in Reichweite
    NoRoad,       // keine Strasse vom Gebaeude zu einem Hub
    NoResource,   // z.B. Holzfaeller ohne Wald im Radius
    MissingInput,
    StorageFull,
    NoOrder,      // Werft ohne Auftrag (M21)
    Exhausted,    // mine whose deposit is empty, for good (Devlog 082)
};
constexpr int kWorkStatusCount = 9;

// Gesetztes Gebaeude. Regeln (Footprint, Terrain, Produktion ...) stehen in sim::BuildingDef
// (sim/buildings.h), referenziert ueber `def`. Tile::building zeigt per Handle (Index in World::buildings) hierher.
struct Building {
    // Feldreihenfolge ist Packung, nicht Bedeutung (M20): die u8-Felder liegen zusammen, damit kein Padding
    // verschenkt wird — worldHash hasht feldweise, das Save per Schluessel, die Reihenfolge ist also frei.
    u16 def = 0;    // Index in den BuildingDefs (KEIN Handle)
    u8 island = 0;  // Island::id (bei Wasser-Gebaeuden die des angrenzenden Landes)
    u8 owner = 0;   // Partei, der das Gebaeude gehoert (1-basiert); 0 nur in toten Slots
    u8 rot = 0;     // Drehung 0..3 (M23.5, sim/buildings.h: rotFootprint)
    u8 tier = 0;    // Bevoelkerung (sim/population.h), nur fuer BuildingDef::residence: Index in PopulationDef::tiers
    bool alive = false;
    u8 efficiency = 100;     // Produktionseffizienz in % aus BuildingDef::resource (Terrain statisch -> beim Setzen berechnet)
    IVec2 origin{}; // oben-links des Footprints
    WorkStatus status = WorkStatus::None;
    u8 level = 0;            // Ausbaustufe (Devlog 065), 0 = Grundstufe; Index+1 in BuildingDef::upgrades. Lag vorher als
                             // Padding hinter `status` — das Feld kostet keinen Speicher.
    u16 residents = 0;       // Einwohner (residence); Zuzugs-/Abwanderungs-Timer laeuft in `progress`. Werft (M21): offene Auftraege
    u32 progress = 0;        // Produktionsfortschritt in 1/kProgressScale Ticks (0 = wartet auf Inputs)
    u32 builtTick = 0;       // World::tick beim Setzen (M20): entscheidet bei ueberlappenden Baugebieten ("wer zuerst da war")
                             // und ist die Karenz der KI vor einem Abriss. Migrierte Staende (< v8) tragen 0.
    // Pull-Logistik (sim/logistics.h): Output landet im eigenen Puffer, Karren holen ab.
    i32 outStock = 0;                      // Ausgangspuffer (Ware = production.outputGood), max BuildingDef::buffer
    i32 outReserved = 0;                   // davon fuer unterwegs befindliche Karren reserviert
    std::array<i32, kMaxInputs> inStock{}; // workshop: input buffer per production.inputs[k]; always 0 for a house
    u16 unmet = 0;                         // Ticks in Folge mit unerfuelltem Grundbeduerfnis (Abstieg bei declineTicks)
    u32 advance = 0;                       // Ticks in Folge mit allen Beduerfnissen erfuellt bei vollem Haus (Aufstieg)
    std::array<u32, kMaxNeeds> needAcc{};  // house: consumption so far per need (1 unit at kNeedScale); hub: see hubCartLoad
    std::array<u16, kMaxNeeds> needStock{}; // house: stock per need k; always 0 for everything else (worldHash relies on it)
    BuildingHandle next = 0;               // Free-List-Verkettung (nur wenn !alive)
};
// 60 bytes plus 6 per slot of a house (Devlog 079), padded to 4. 2 bytes are left behind `unmet`; `level` (Devlog 065)
// fills the byte behind `status`. A new field costs what it weighs — the assert makes that visible.
static_assert(sizeof(Building) == (60 + (sizeof(u32) + sizeof(u16)) * kMaxNeeds + 3) / 4 * 4, "Building: Feldreihenfolge verschenkt Padding");
static_assert(offsetof(Building, level) == offsetof(Building, status) + 1, "Building: level muss im Padding hinter status liegen");

// Auslastung der Karren eines Hubs (Kontor, Markthaus, Dorf; Devlog 059): welcher Anteil seiner Karren unterwegs ist,
// gleitend ueber knapp eine Spielminute gemittelt. 0 = alle warten, kCartLoadOne = alle fahren ununterbrochen.
// sim/logistics.cpp schreibt den Wert jeden Tick fort; das Info-Panel zeigt ihn, die KI baut danach Markthaeuser.
//
// Traeger ist `Building::needAcc[0]`. Das Feld ist der Verbrauchs-Akkumulator eines Wohnhauses und war bei einem
// Hub bisher immer 0 — gehasht (world.cpp) und gespeichert (save.cpp) wurde es schon. Deshalb kein neues Feld
// (sizeof(Building) ist oben festgenagelt), keine Save-Version, und ein aelterer Stand laedt mit "noch nicht
// gemessen" und misst ab dann. Dieselbe Bauform wie Cart::reserved fuer den Lager-Anspruch (Devlog 043).
// Zugriff nur ueber diese Funktionen, nie ueber needAcc.
constexpr u32 kCartLoadOne = 1u << 16;
constexpr int kCartLoadShift = 9; // Zeitkonstante des Mittels: 2^9 Ticks, knapp eine Spielminute
constexpr u32 hubCartLoad(const Building& hub) { return hub.needAcc[0]; }
constexpr i32 hubCartLoadPercent(const Building& hub) {
    return static_cast<i32>((static_cast<u64>(hub.needAcc[0]) * 100 + kCartLoadOne / 2) / kCartLoadOne);
}
constexpr u32 cartLoadFromPercent(i32 percent) { return static_cast<u32>(static_cast<u64>(percent > 0 ? percent : 0) * kCartLoadOne / 100); }

// Karren (Sim-Zustand, gehasht): gehoert einem Hub (holt bei Betrieben im Radius ab) oder einem Verarbeiter
// (holt Inputs direkt beim Produzenten, ersatzweise beim Insel-Lager eines Hubs). Faehrt den Strassenpfad
// Home -> Source und zurueck; Fahrzeit ist Sim-Zeit (BuildingDef::cartSpeed Hundertstel-Tiles pro Tick).
// Der Besitzer steht nicht hier — er ist der des `home`-Gebaeudes.
enum class CartState : u8 { Idle, ToSource, ToHome };
constexpr int kCartStateCount = 3;

struct Cart {
    BuildingHandle home = 0;   // Hub oder Verarbeiter, dem der Karren gehoert
    BuildingHandle source = 0; // Zielgebaeude der aktuellen Fahrt (Produzent oder Hub beim Lager-Fallback)
    IVec2 sourceOrigin{};      // erkennt Abriss/Handle-Reuse der Quelle waehrend der Fahrt
    CartState state = CartState::Idle;
    bool fromStock = false;  // Quelle ist das Insel-Lager eines Hubs (keine Reservierung)
    i32 good = -1;
    i32 amount = 0;          // geladene Menge
    i32 reserved = 0;        // ToSource: beim Produzenten reservierte Menge (outReserved) bzw. seit Devlog 043 der
                             // Anspruch ans Insel-Lager bei fromStock. Davor war das Feld dort immer 0 — gehasht
                             // und gespeichert wurde es schon, die Verteilung brauchte deshalb keine Save-Version.
    i32 inputSlot = -1;      // workshop: index into production.inputs; resident: index into the needs of the tier; -1 = cart of a hub
    std::vector<IVec2> path; // Strassen-Tiles Home -> Source (Rueckweg = umgekehrt)
    u32 progress = 0;        // Hundertstel-Tiles auf dem aktuellen Weg
    u32 total() const { return static_cast<u32>(path.size() + 1) * 100; } // Hops: Home-Mitte -> Strassen -> Ziel-Mitte
};

// Schiffe (M6, sim/ship.h): Festkomma-Position in 1/kPosScale Tile, Wegpunktpfad in 8 Richtungen, Heading = Sprite-Index.
constexpr i32 kPosScale = 1000;
enum class ShipState : u8 { Idle, Moving, Docked };
constexpr int kShipStateCount = 3;

// Laderaum (M7): je Slot eine Ware bis ShipDef::slotCapacity; ShipDef::holdSlots (<= kMaxHoldSlots) Slots nutzbar.
constexpr usize kMaxHoldSlots = 4;
struct HoldSlot {
    i32 good = -1; // -1 = leer
    i32 amount = 0;
};

using GoodAmount = std::pair<i32, i32>; // (Good-Index, Menge)

// Handelsroute (M9, sim/route.h): Rundkurs ueber 2..kMaxRouteStops Kontor-Anleger (M21: vorher fest zwei). goods wie
// Command Transfer: amount > 0 = "an Bord auffuellen bis amount", amount < 0 = "bis |amount| ins Insel-Lager entladen".
// Je Stop eine Wartebedingung: waitGood >= 0 heisst "liegen bleiben (und nachladen), bis waitAmount davon an Bord sind".
constexpr usize kRouteStops = 2;     // Default-Laenge einer neuen Route (Editor, KI, Tests)
constexpr usize kMaxRouteStops = 8;
constexpr u16 kRouteDwellTicks = 20; // Liegezeit am Anleger nach dem Umschlag (2 s)
constexpr u16 kRouteRetryTicks = 50; // Wartezeit nach erfolglosem Fahrbefehl (kein Weg)
struct RouteStop {
    u8 island = 0;                 // Island::id, 0 = nicht gesetzt
    std::vector<GoodAmount> goods; // je Ware hoechstens ein Eintrag
    i32 waitGood = -1;             // M21: -1 = keine Wartebedingung
    i32 waitAmount = 0;
};
struct TradeRoute {
    bool active = false;
    std::vector<RouteStop> stops = std::vector<RouteStop>(kRouteStops); // 2..kMaxRouteStops (validateRoute)
    u8 next = 0;   // Index des Stops, der als naechstes angefahren/abgefertigt wird
    u16 timer = 0; // Restticks Liegezeit (Docked) bzw. Retry-Wartezeit (Idle/noPath)
};

struct Ship {
    u16 def = 0;  // Index in den ShipDefs (KEIN Handle)
    u8 owner = 0; // Partei, der das Schiff gehoert (1-basiert)
    ShipState state = ShipState::Idle;
    IVec2 pos{};              // Mitte des Tiles t = t * kPosScale + kPosScale / 2
    u8 heading = 0;           // 0..7 (pathfind.h kDir8), dreht je turnTicks einen Schritt auf targetHeading zu
    u8 targetHeading = 0;
    u8 turnAcc = 0;
    bool noPath = false;      // letzter Fahrbefehl hatte kein Ziel auf dem Wasser erreichbar
    std::vector<IVec2> path;  // Wegpunkte (Tile-Koordinaten), path[pathIdx] = naechster
    u32 pathIdx = 0;
    IVec2 target{-1, -1};        // Ziel-Tile fuer Marker/Panel, (-1,-1) = keins
    BuildingHandle dockedAt = 0; // Handle des Anlegers, an dem das Schiff liegt (Docked), sonst 0
    std::array<HoldSlot, kMaxHoldSlots> hold{}; // Laderaum (Command Transfer, sim/ship.h)
    TradeRoute route;                           // Handelsroute (sim/route.h), Konfiguration bleibt auch inaktiv erhalten
};

struct World {
    IVec2 size{};
    std::vector<Tile> tiles;
    std::vector<Island> islands;        // Index = id - 1
    std::vector<Building> buildings{1}; // Slot 0 reserviert (Handle 0 = kein Gebaeude)
    std::vector<Cart> carts;            // Reihenfolge = Erzeugung (placeBuilding), Abriss entfernt per erase_if
    std::vector<Ship> ships;            // Index = Schiffs-Nr. (Commands: Nr. + 1); Schiffe werden im POC nicht entfernt
    std::vector<Deposit> deposits;      // in order of the islands; an empty one stays in the list (Devlog 080)
    BuildingHandle freeHead = 0;        // Kopf der Free-List, 0 = leer
    u64 tick = 0;
    // Parteien (M12), Index = owner - 1. Feste Groesse: kein Sizing beim Weltbau, konstanter Hash-Umfang.
    std::array<Player, kMaxPlayers> players{};
    // Gedaechtnis der KI-Parteien (M14), Index = owner - 1. Gehoert in die Welt, damit ein Spielstand
    // deterministisch fortsetzbar ist; wird nur in der KI-Phase von sim::step geschrieben.
    std::array<AiState, kMaxPlayers> ai{};

    bool inBounds(i32 x, i32 y) const { return x >= 0 && y >= 0 && x < size.x && y < size.y; }
    Tile& at(i32 x, i32 y) { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Tile& at(i32 x, i32 y) const { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Island* islandAt(i32 x, i32 y) const {
        if (!inBounds(x, y)) return nullptr;
        const u8 id = at(x, y).island;
        return id ? &islands[id - 1] : nullptr;
    }
    // Partei (1-basiert). Vorbedingung: validPlayer(p) — Commands pruefen das am Rand.
    Player& player(u8 p) { return players[p - 1]; }
    AiState& aiState(u8 p) { return ai[p - 1]; }
    const AiState& aiState(u8 p) const { return ai[p - 1]; }
    const Player& player(u8 p) const { return players[p - 1]; }
    // Niederlassung einer Partei auf einer Insel (beides 1-basiert).
    IslandCity& city(u8 island, u8 p) { return islands[island - 1].cities[p - 1]; }
    const IslandCity& city(u8 island, u8 p) const { return islands[island - 1].cities[p - 1]; }
    // Steuersatz einer Stadt je Bevoelkerungsstufe in Prozent; unbekannte Insel/Partei/Stufe -> 100 (Default).
    u8 taxRateOf(u8 island, u8 p, u8 tier) const {
        return island && island <= islands.size() && validPlayer(p) && tier < kMaxTiers ? city(island, p).taxRate[tier] : 100;
    }
    // Lebendes Gebaeude zu einem Handle, sonst nullptr.
    const Building* building(BuildingHandle handle) const {
        if (handle == 0 || handle >= buildings.size() || !buildings[handle].alive) return nullptr;
        return &buildings[handle];
    }
    // Gebaeude auf einem Tile, sonst nullptr.
    const Building* buildingAt(i32 x, i32 y) const { return inBounds(x, y) ? building(at(x, y).building) : nullptr; }};

// Hash ueber Terrain + Insel-IDs — fuer Mapgen-Determinismus-Tests.
u64 terrainHash(const World& w);

// Hash ueber den kompletten Sim-Zustand (Terrain, Parteien, Gebaeude inkl. Produktion, Lager, Kontore, Tick).
u64 worldHash(const World& w);

} // namespace neuland::sim
