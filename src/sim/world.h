#pragma once
#include "core/math.h"
#include "core/types.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

// Simulation. Darf nichts aus platform/, gfx/, ui/ oder SDL includen — laeuft headless in Tests.
namespace anno::sim {

constexpr f64 kTickSeconds = 0.1; // 10 Hz fixed tick
constexpr u32 kTicksPerMinute = 600;

// Obergrenze fuer Waren: Fruchtbarkeits-Maske (u32) und Insel-Lager (array) haengen daran.
constexpr usize kMaxGoods = 32;

enum class Terrain : u8 { DeepWater, Water, Beach, Grass, Forest, Mountain };
constexpr int kTerrainCount = 6;

// Building::progress zaehlt in Hundertsteln eines Ticks: pro Tick += efficiency (0..100).
constexpr u32 kProgressScale = 100;

// Eingangspuffer je Verarbeiter (production.inputs) bzw. Hausvorrat je Bedarf (PopulationDef::Tier::needs);
// beides wird beim Laden darauf begrenzt.
constexpr usize kMaxInputs = 3;
// Bevoelkerungsstufen (population.json "tiers"), Index = Building::tier; Island::taxRate hat je Stufe einen Satz.
constexpr usize kMaxTiers = 4;

constexpr bool isLand(Terrain t) { return t >= Terrain::Beach; }
constexpr bool isWater(Terrain t) { return t <= Terrain::Water; }

struct Tile {
    Terrain terrain = Terrain::DeepWater;
    u8 island = 0;    // 0 = kein Land / niemandes Insel, sonst Island::id
    u16 building = 0; // 0 = frei, sonst Handle in World::buildings
};

struct Island {
    u8 id = 0; // 1-basiert, 0 ist "keine Insel"
    std::string name;
    IRect bbox{};
    u32 fertilityMask = 0; // Bit = Index in den Goods-Defs
    u16 kontor = 0;        // Handle des Kontors, 0 = unbesiedelt
    u32 landTiles = 0;
    std::array<i32, kMaxGoods> stock{}; // Lager pro Insel (Index = Good). Kapazitaet: production.h/islandCapacity
    // Steuersatz je Bevoelkerungsstufe in Prozent, pro Insel / Stadt (Command SetTax).
    std::array<u8, kMaxTiers> taxRate{100, 100, 100, 100};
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
};
constexpr int kWorkStatusCount = 7;

// Gesetztes Gebaeude. Regeln (Footprint, Terrain, Produktion ...) stehen in sim::BuildingDef
// (sim/buildings.h), referenziert ueber `def`. Tile::building zeigt per Handle (Index in World::buildings) hierher.
struct Building {
    u16 def = 0;    // Index in den BuildingDefs
    u8 island = 0;  // Island::id (bei Wasser-Gebaeuden die des angrenzenden Landes)
    u8 rot = 0;     // Rotation, ungenutzt
    IVec2 origin{}; // oben-links des Footprints
    bool alive = false;
    u8 efficiency = 100;     // Produktionseffizienz in % aus BuildingDef::resource (Terrain statisch -> beim Setzen berechnet)
    WorkStatus status = WorkStatus::None;
    u32 progress = 0;        // Produktionsfortschritt in 1/kProgressScale Ticks (0 = wartet auf Inputs)
    // Pull-Logistik (sim/logistics.h): Output landet im eigenen Puffer, Karren holen ab.
    i32 outStock = 0;                      // Ausgangspuffer (Ware = production.outputGood), max BuildingDef::buffer
    i32 outReserved = 0;                   // davon fuer unterwegs befindliche Karren reserviert
    std::array<i32, kMaxInputs> inStock{}; // Eingangspuffer je production.inputs[k] bzw. Hausvorrat je Bedarf k
    // Bevoelkerung (sim/population.h), nur fuer BuildingDef::residence. Zuzugs-/Abwanderungs-Timer laeuft in `progress`.
    u8 tier = 0;                           // Index in PopulationDef::tiers
    u16 residents = 0;
    u16 unmet = 0;                         // Ticks in Folge mit unerfuelltem Grundbeduerfnis (Abstieg bei declineTicks)
    u32 advance = 0;                       // Ticks in Folge mit allen Beduerfnissen erfuellt bei vollem Haus (Aufstieg)
    std::array<u32, kMaxInputs> needAcc{}; // Verbrauchs-Akkumulator je Bedarf (1 Ware bei kNeedScale)
    u16 next = 0;     // Free-List-Verkettung (nur wenn !alive)
};

// Karren (Sim-Zustand, gehasht): gehoert einem Hub (holt bei Betrieben im Radius ab) oder einem Verarbeiter
// (holt Inputs direkt beim Produzenten, ersatzweise beim Insel-Lager eines Hubs). Faehrt den Strassenpfad
// Home -> Source und zurueck; Fahrzeit ist Sim-Zeit (BuildingDef::cartSpeed Hundertstel-Tiles pro Tick).
enum class CartState : u8 { Idle, ToSource, ToHome };
constexpr int kCartStateCount = 3;

struct Cart {
    u16 home = 0;            // Hub oder Verarbeiter, dem der Karren gehoert
    u16 source = 0;          // Zielgebaeude der aktuellen Fahrt (Produzent oder Hub beim Lager-Fallback)
    IVec2 sourceOrigin{};    // erkennt Abriss/Handle-Reuse der Quelle waehrend der Fahrt
    CartState state = CartState::Idle;
    bool fromStock = false;  // Quelle ist das Insel-Lager eines Hubs (keine Reservierung)
    i32 good = -1;
    i32 amount = 0;          // geladene Menge
    i32 reserved = 0;        // beim Produzenten reservierte Menge (nur ToSource)
    i32 inputSlot = -1;      // Verarbeiter: Index in production.inputs; -1 = Hub-Karren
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

// Handelsroute (M9, sim/route.h): Pendelverkehr zwischen zwei Kontor-Anlegern. goods wie Command Transfer:
// amount > 0 = "an Bord auffuellen bis amount", amount < 0 = "bis |amount| ins Insel-Lager entladen".
constexpr usize kRouteStops = 2;
constexpr u16 kRouteDwellTicks = 20; // Liegezeit am Anleger nach dem Umschlag (2 s)
constexpr u16 kRouteRetryTicks = 50; // Wartezeit nach erfolglosem Fahrbefehl (kein Weg)
struct RouteStop {
    u8 island = 0;                 // Island::id, 0 = nicht gesetzt
    std::vector<GoodAmount> goods; // je Ware hoechstens ein Eintrag
};
struct TradeRoute {
    bool active = false;
    std::array<RouteStop, kRouteStops> stops{};
    u8 next = 0;   // Index des Stops, der als naechstes angefahren/abgefertigt wird
    u16 timer = 0; // Restticks Liegezeit (Docked) bzw. Retry-Wartezeit (Idle/noPath)
};

struct Ship {
    u16 def = 0;              // Index in den ShipDefs
    ShipState state = ShipState::Idle;
    IVec2 pos{};              // Mitte des Tiles t = t * kPosScale + kPosScale / 2
    u8 heading = 0;           // 0..7 (pathfind.h kDir8), dreht je turnTicks einen Schritt auf targetHeading zu
    u8 targetHeading = 0;
    u8 turnAcc = 0;
    bool noPath = false;      // letzter Fahrbefehl hatte kein Ziel auf dem Wasser erreichbar
    std::vector<IVec2> path;  // Wegpunkte (Tile-Koordinaten), path[pathIdx] = naechster
    u32 pathIdx = 0;
    IVec2 target{-1, -1};     // Ziel-Tile fuer Marker/Panel, (-1,-1) = keins
    u16 dockedAt = 0;         // Handle des Anlegers, an dem das Schiff liegt (Docked), sonst 0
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
    u16 freeHead = 0;                   // Kopf der Free-List, 0 = leer
    u64 tick = 0;
    // Wirtschaft (sim/economy.h): Gold des Spielers (darf negativ werden), Akkumulator in 1/kMoneyScale Gold.
    // Steuersaetze stehen pro Insel in Island::taxRate.
    i64 money = 0;
    i64 moneyAcc = 0;

    bool inBounds(i32 x, i32 y) const { return x >= 0 && y >= 0 && x < size.x && y < size.y; }
    Tile& at(i32 x, i32 y) { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Tile& at(i32 x, i32 y) const { return tiles[static_cast<usize>(y) * size.x + x]; }
    const Island* islandAt(i32 x, i32 y) const {
        if (!inBounds(x, y)) return nullptr;
        const u8 id = at(x, y).island;
        return id ? &islands[id - 1] : nullptr;
    }
    // Steuersatz einer Insel je Bevoelkerungsstufe in Prozent; unbekannte Insel oder Stufe -> 100 (Default).
    u8 taxRateOf(u8 island, u8 tier) const {
        return island && island <= islands.size() && tier < kMaxTiers ? islands[island - 1].taxRate[tier] : 100;
    }
    // Lebendes Gebaeude zu einem Handle, sonst nullptr.
    const Building* building(u16 handle) const {
        if (handle == 0 || handle >= buildings.size() || !buildings[handle].alive) return nullptr;
        return &buildings[handle];
    }
    // Gebaeude auf einem Tile, sonst nullptr.
    const Building* buildingAt(i32 x, i32 y) const { return inBounds(x, y) ? building(at(x, y).building) : nullptr; }
};

// Hash ueber Terrain + Insel-IDs — fuer Mapgen-Determinismus-Tests.
u64 terrainHash(const World& w);

// Hash ueber den kompletten Sim-Zustand (Terrain, Gebaeude inkl. Produktion, Lager, Kontore, Tick).
u64 worldHash(const World& w);

} // namespace anno::sim
