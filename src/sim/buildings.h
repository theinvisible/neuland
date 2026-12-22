#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/world.h"

#include <algorithm>
#include <span>
#include <string>
#include <utility>
#include <vector>

// Gebaeude-Regeln der Sim. Plain-Data wie IslandGenDef: data/Defs befuellt BuildingDef aus
// assets/defs/buildings.json, die Sim bekommt die Liste explizit als Span (World bleibt reiner Zustand).
namespace neuland::sim {

// GoodAmount = std::pair<i32, i32> (Good-Index, Menge) liegt in world.h (auch von TradeRoute genutzt).

struct BuildingDef {
    std::string id;     // stabiler Bezeichner, z.B. "fisher"
    std::string name;   // Anzeigename (ASCII, ImGui-Default-Font)
    u8 category = 0;    // Index in Defs::categories()
    IVec2 footprint{1, 1};
    u32 terrainMask = 0;        // Bit = static_cast<u32>(Terrain); darauf darf gebaut werden
    bool coast = false;         // at least one footprint tile needs a water 4-neighbour
    bool river = false;         // Devlog 092: at least one footprint tile needs a river 4-neighbour (paper mill); turns towards it
    bool road = false;          // Strasse (M19): keine Instanz, sondern Tile::roadOwner. Die Def traegt nur Kosten,
                                // Terrain, Sprite, Kategorie. Regel (data::loadBuildings erzwingt sie): Footprint 1x1,
                                // keine Produktion, keine Karren, kein Unterhalt, keine Puffer, kein Hub/Kontor/Anleger/Feld/Haus.
    u8 roadLevel = kRoadDirt;   // road only (Devlog 071): surface it lays (Tile::roadType). A higher level may be built over an own lower one.
    i32 roadSpeed = 100;        // road only: speed of carts and residents on it, percent of their cartSpeed
    bool kontor = false;        // setzt IslandCity::kontor
    bool pier = false;          // Anleger: Schiffe docken im Chebyshev-Abstand <= 1 an (sim/ship.h)
    bool hub = false;           // Kontor/Markthaus: bindet Gebaeude in `radius` an, `storage` = Lagerkapazitaet
    bool indestructible = false;
    bool buildable = true;      // im Baumenue / per Command setzbar
    i32 fertilityGood = -1;     // Index in goods, -1 = keine Fruchtbarkeit noetig
    i32 radius = 0;             // Hub: Reichweite der Anbindung (Chebyshev, Footprint zu Footprint)
    struct Resource {
        u32 terrainMask = 0;            // Terrain-Bits, die im Radius gezaehlt werden (Holzfaeller: Wald, Fischer: Wasser)
        std::vector<u16> buildingDefs;  // Def-Indizes, deren lebende Gebaeude im Radius zaehlen (Farm: Felder/Weiden)
        i32 radius = 0;
        i32 tiles = 1;                  // ab so vielen Tiles 100 % Effizienz; 0 Tiles = NoResource
        bool active() const { return (terrainMask != 0 || !buildingDefs.empty()) && radius > 0; }
    } resource;
    i32 depositGood = -1; // mine (Devlog 082): digs out a deposit of this good beside it (sim/deposits.h), -1 = none needed
    // Eingeborenendorf (M21, sim/trade.h): Warenprofil aus trade.json. Ein Dorf ist ein Hub (eigenes Baugebiet `radius`),
    // aber kein Kontor; sein Vorrat ist IslandCity::stock der neutralen Partei. `roads` = Laenge der vier Dorfstrassen-
    // Arme beim Setup (>= radius + 1, damit man ausserhalb des Dorfgebiets anschliessen kann).
    struct Village {
        bool active = false;
        i32 roads = 0;
        struct Good {
            i32 good = -1;
            i32 limit = 0;      // sell: Vorrat waechst bis limit; buy: Dorf nimmt bis limit an
            i32 cycleTicks = 0; // je so viele Ticks +1 (sell) bzw. -1 (buy), 0 = statisch
            bool sell = false;
        };
        std::vector<Good> goods;
        const Good* find(i32 g, bool sellSide) const {
            for (const Good& x : goods)
                if (x.good == g && x.sell == sellSide) return &x;
            return nullptr;
        }
    } village;
    bool field = false;   // flaches 1x1-Nutztile (Feld/Weide): zaehlt fuer resource.buildingDefs eines Hofs, Szenario ohne Abstand/Strasse
    i32 fieldFor = -1;    // Def-Index des Hofs, in dessen resource.radius das Feld liegen muss (-1 = keine Bindung)
    bool residence = false; // Wohnhaus: Stufen/Beduerfnisse aus population.json (sim/population.h), Einwohner = Karren
    i32 upkeepH = 0;        // Unterhalt in Hundertstel Gold pro Minute (sim/economy.h)
    i32 storage = 0;            // Hub: Lagerkapazitaet pro Ware, die dieses Gebaeude der Insel gibt
    struct Cost {
        i32 money = 0;
        std::vector<GoodAmount> materials; // z.B. {wood, 3}
    } cost;                     // ab M5 aktiv
    // Unlocked once the party has ever had `reqResidents` residents in houses of tier `reqTier` or higher (Devlog 081), all islands
    // together. reqTier = index into PopulationDef::tiers, -1 = free from the start. Ask `unlocked` below.
    i32 reqTier = -1;
    i32 reqResidents = 0;
    // Bruecke (Devlog 029): eine Strassen-Def mit "bridge" in buildings.json darf auch auf Terrain::River (der Loader setzt
    // das River-Bit in terrainMask) und kostet dort bridgeCost statt cost. Eine Bruecke ist kein eigener Def und kein
    // eigener Zustand — sie ist eine Strasse (Tile::roadOwner) auf einem Fluss-Tile; Ufer-Regel: hasBank.
    bool bridge = false;
    Cost bridgeCost;
    // Ausbaustufen (Devlog 065): Stufe k (Building::level, 1-basiert) ist upgrades[k-1] und **ersetzt** Lager, Karren und
    // Unterhalt der Grundstufe — der Loader fuellt fehlende Werte aus der Stufe davor. Bauradius und Gebiet bleiben auf
    // allen Stufen gleich (wie im Vorbild): ein Ausbau verschiebt keine Grenze. Zugriff nur ueber storageAt/cartsAt/
    // upkeepAt unten, nie ueber `storage`/`carts`/`upkeepH` direkt, sonst zaehlt ein ausgebautes Kontor wie ein neues.
    struct Upgrade {
        std::string name;      // Anzeigename der Stufe, z. B. "Kontor II"
        Cost cost;             // Geld + Material aus dem Lager der eigenen Stadt auf der Insel des Gebaeudes
        i32 storage = 0;       // Lagerkapazitaet je Ware, die das Gebaeude auf dieser Stufe der Insel gibt
        i32 carts = 0;         // Karren auf dieser Stufe
        i32 upkeepH = 0;       // Unterhalt in Hundertstel Gold pro Minute
        i32 reqTier = -1;      // Index in PopulationDef::tiers; -1 = keine Bedingung
        i32 reqResidents = 0;  // so viele Einwohner der Partei (alle Inseln) in Haeusern dieser oder einer hoeheren Stufe
    };
    std::vector<Upgrade> upgrades;
    struct Production {
        std::vector<GoodAmount> inputs; // pro Zyklus aus dem eigenen Eingangspuffer (max kMaxInputs Eintraege)
        i32 outputGood = -1;            // -1 = keine Produktion
        i32 outputAmount = 0;
        i32 cycleTicks = 0;             // Ticks pro Zyklus (0,1 s je Tick)
        i32 ship = -1;                  // Werft (M21): Index in den ShipDefs statt einer Ware; Auftraege in Building::residents
        bool active() const { return (outputGood >= 0 || ship >= 0) && cycleTicks > 0 && (outputAmount > 0 || ship >= 0); }
        bool processor() const { return active() && !inputs.empty(); }
    } production;
    // Pull-Logistik (sim/logistics.h). Defaults aus dem "logistics"-Block in buildings.json, per Def ueberschreibbar.
    i32 carts = 0;        // Karren dieses Gebaeudes (Hub: holt bei Betrieben im `radius`; Verarbeiter: holt Inputs)
    i32 buffer = 4;       // Ausgangspuffer (Einheiten); voll => StorageFull
    i32 inputBuffer = 4;  // Eingangspuffer je Input: Schwelle **und** Obergrenze (Verarbeiter holt nach, solange
                          // darunter, und laedt nur, was noch hineinpasst — Devlog 040). Nie kleiner als der
                          // Bedarf eines Zyklus; der Loader hebt sonst an.
    i32 fetchRadius = 10; // Verarbeiter: Chebyshev-Radius, in dem er bei Produzenten abholt
    i32 cartSpeed = 20;   // Hundertstel-Tiles pro Tick (2 Tiles/s)
    i32 cartCapacity = 2; // Einheiten pro Fahrt
    i32 retryTicks = 10;  // Idle-Karren suchen alle N Ticks ein Ziel (gestaffelt nach Karren-Index)
};

using BuildingDefs = std::span<const BuildingDef>;

// --- Ausbaustufen (Devlog 065) -------------------------------------------------------------------------
// Steht `level` hoeher als die Def Stufen hat (Def nachtraeglich gekuerzt), gilt die hoechste vorhandene.
inline i32 maxLevel(const BuildingDef& d) { return static_cast<i32>(std::min<usize>(d.upgrades.size(), 255)); }
inline const BuildingDef::Upgrade* upgradeAt(const BuildingDef& d, u8 level) {
    const usize k = std::min<usize>(level, d.upgrades.size());
    return k ? &d.upgrades[k - 1] : nullptr;
}
// Die Stufe nach `level`, nullptr auf der hoechsten.
inline const BuildingDef::Upgrade* nextUpgrade(const BuildingDef& d, u8 level) {
    return static_cast<usize>(level) < d.upgrades.size() ? &d.upgrades[level] : nullptr;
}
inline i32 storageAt(const BuildingDef& d, u8 level) {
    const BuildingDef::Upgrade* u = upgradeAt(d, level);
    return u ? u->storage : d.storage;
}
inline i32 cartsAt(const BuildingDef& d, u8 level) {
    const BuildingDef::Upgrade* u = upgradeAt(d, level);
    return u ? u->carts : d.carts;
}
inline i32 upkeepAt(const BuildingDef& d, u8 level) {
    const BuildingDef::Upgrade* u = upgradeAt(d, level);
    return u ? u->upkeepH : d.upkeepH;
}
inline const std::string& levelName(const BuildingDef& d, u8 level) {
    const BuildingDef::Upgrade* u = upgradeAt(d, level);
    return u && !u->name.empty() ? u->name : d.name;
}

constexpr u32 terrainBit(Terrain t) { return 1u << static_cast<u32>(t); }

enum class PlaceError : u8 {
    None,
    BadDef,       // Def-Index ausserhalb der Liste
    NotBuildable, // Def ist nicht vom Spieler setzbar (Kontor, Anleger)
    OutOfBounds,
    BadTerrain,   // Terrain nicht in terrainMask (Wasser, Wald, Berg ...)
    Occupied,
    MixedIsland,  // Footprint liegt auf mehreren Inseln
    NoIsland,     // Wasser-Gebaeude ohne angrenzendes Land
    NoFertility,
    NoCoast,
    OutOfReach,   // kein *eigener* Hub (Kontor/Markthaus), in dessen Bauradius der Footprint liegt
    ForeignTerritory, // Footprint liegt im Bauradius einer anderen Partei (M12)
    NoResourceOwner,  // Feld/Weide ausserhalb des Radius eines passenden eigenen Hofs; Wald pflanzen dito
    NoMaterials,      // Baumaterial (cost.materials) fehlt im eigenen Insel-Lager (Kontor gruenden: im Laderaum)
    IslandSettled,    // Kontor gruenden: diese Partei hat auf der Insel schon ein Kontor
    ShipTooFar,       // Kontor gruenden: Schiff nicht in NavDef::foundRadius (oder unterwegs)
    NotOwner,         // Command betrifft fremdes Eigentum (Abriss, Schiff, Steuersatz)
    NoBank,           // Bruecke (Devlog 029): Fluss-Tile ohne Ufer in Reichweite (hasBank)
    NoDeposit,        // a mine needs a deposit of its good along one of its edges (Devlog 082)
    DepositTaken,     // ... which no other mine works yet
    DepositEmpty,     // ... and which still holds something
    Locked,           // the party has never had enough residents for it (Devlog 081, `unlocked`)
    NoRiver,          // a `river` building needs a river tile beside its footprint (Devlog 092)
};
const char* placeErrorName(PlaceError e);

// May the party build this at all, as far as its residents are concerned (Devlog 081)?
inline bool unlocked(const World& w, const BuildingDef& d, u8 player) {
    if (d.reqTier < 0 || static_cast<usize>(d.reqTier) >= kMaxTiers || d.reqResidents <= 0 || !validPlayer(player)) return true;
    return w.player(player).peakResidents[static_cast<usize>(d.reqTier)] >= d.reqResidents;
}
// Unlocks what a party already has: every building that stands raises the peaks to what it requires. For savegames from before
// a building had a requirement (data/save.cpp). `count` also takes the residents of the world into account.
void unlockFromWorld(World& w, BuildingDefs defs, bool count);

// Ergebnis der Gebietspruefung (M12). `Foreign` blockiert auch dann, wenn zusaetzlich ein eigener Hub
// in Reichweite ist — ueberlappende Baugebiete sind fuer beide Parteien gesperrt.
enum class Territory : u8 { Ok, NoOwnHub, Foreign };

// --- Gebaeude-Drehung (M23.5) -----------------------------------------------------------------------
//
// `Building::rot` 0..3 zaehlt Vierteldrehungen. Eine *ungerade* Drehung transponiert den Footprint
// (Werft 3x2 -> 2x3); `origin` bleibt dabei die obere linke Ecke des belegten Rechtecks (die Darstellung
// dazu: gfx::Xform::footprint). Alle Defs ausser der Werft sind heute
// quadratisch — fuer sie ist die Transposition ein No-op, und genau das haelt den worldHash.
constexpr IVec2 rotFootprint(IVec2 fp, u8 rot) { return (rot & 1) ? IVec2{fp.y, fp.x} : fp; }

// Belegte Flaeche eines *gesetzten* Gebaeudes. Die eine Naht: wer `defs[b.def].footprint` roh liest,
// vergisst die Drehung — deshalb fragt jeder Leser eines lebenden Gebaeudes hier.
inline IVec2 footprintOf(BuildingDefs defs, const Building& b) { return rotFootprint(defs[b.def].footprint, b.rot); }

// Prueft, ob Def `def` mit Ursprung `origin` fuer `player` (1-basiert) gesetzt werden kann.
// `islandOut` erhaelt die ermittelte Insel (bei Wasser-Gebaeuden die des angrenzenden Landes).
// Bauradius: jede *baubare* Def (auch Strasse und Markthaus) muss im `radius` eines lebenden, aktiven Hubs
// **derselben Partei** auf derselben Insel liegen (Territory::NoOwnHub -> OutOfReach). Zusaetzlich blockiert
// das Baugebiet jeder *fremden* Partei (Territory::Foreign -> ForeignTerritory) — auch fuer Kontor und
// Anleger, die vom positiven Radius ausgenommen sind (buildable=false).
// `rot` (M23.5) dreht den Footprint mit — geprueft wird das Rechteck, das gleich belegt wird.
PlaceError canPlace(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, bool allowUnbuildable = false,
                    u8* islandOut = nullptr, u8 rot = 0);
// Wie oben, aber mit bereits berechneter Strassen-Erreichbarkeit (roadReach -> hubActive). Der Ghost prueft
// je gezogenem Tile — ohne diese Ueberladung liefe je Tile ein kartenweiter BFS.
PlaceError canPlace(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, std::span<const u8> hubActive,
                    bool allowUnbuildable = false, u8* islandOut = nullptr, u8 rot = 0);

// Chebyshev-Abstand zweier Footprint-Rechtecke (0 = beruehren/ueberlappen).
i32 footprintDistance(IVec2 aOrigin, IVec2 aSize, IVec2 bOrigin, IVec2 bSize);

// Rechteck aller Tiles im Chebyshev-Radius `radius` um den Footprint (inkl. Footprint, ungeclippt).
constexpr IRect reachRect(IVec2 origin, IVec2 fp, i32 radius) {
    return {origin.x - radius, origin.y - radius, fp.x + 2 * radius, fp.y + 2 * radius};
}

// Liegt der Footprint im Radius eines *aktiven eigenen* Hubs der Insel? (Bauradius = Anbindungsradius.)
// Aktiv = Kontor, oder Markthaus mit Strassenverbindung zum eigenen Kontor (sim/roads.h: roadReach -> hubActive).
// Fremde Hubs werden hier ignoriert — fuer die *Anbindung* eines Betriebs (production.h) zaehlt nur der
// eigene Hub; blockiert wird erst beim Bauen, siehe territoryCheck.
// Die Variante ohne `hubActive` berechnet die Strassen-Erreichbarkeit selbst (Ghost, canPlace, Tests);
// produce()/Game reichen ihr pro Tick/Frame berechnetes `hubActive` durch.
bool inHubReach(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp);
bool inHubReach(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp, std::span<const u8> hubActive);

// Eigener Hub in Reichweite **und** kein fremder — die Bauregel in einem Durchlauf ueber die Hubs.
Territory territoryCheck(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp);
Territory territoryCheck(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2 origin, IVec2 fp,
                         std::span<const u8> hubActive);

// --- Was braechte ein neuer Hub? (KI-Erweiterung, Devlog 033) ---------------------------------------
//
// "Bauland" heisst hier: ein Tile der Insel auf Gras, Strand oder Wald (Wald zaehlt als Gras — canPlaceDef
// rodet ihn), ohne Gebaeude und ohne Strasse. Berg, Fluss und Wasser zaehlen nie mit. Der Zaehler laeuft
// nur ueber das `reachRect` des geplanten Hubs, nie ueber die Insel, und benutzt dieselbe Alters-Rangfolge
// wie `territoryCheck` (aeltester deckender Hub gewinnt das Gebiet).

// Landgewinn: wie viele Bautiles ein Hub der Def `def` an `origin` **neu** erschliessen wuerde.
// Gezaehlt wird, was heute in *niemandes* Gebiet liegt — ein neuer Hub ist immer der juengste, also
// gewinnt jeder bereits deckende Hub (eigener wie fremder) das Tile weiter. Genau deshalb braucht die
// Funktion keinen `player`: eigenes Gebiet ist kein Gewinn, fremdes ist keins zu holen. Nebenwirkung
// im Guten: die KI erweitert damit von selbst vom Gegner weg statt in eine tote Zone.
i32 hubGain(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, std::span<const u8> hubActive);

// Abholnot: wie viele eigene Betriebe ein Hub der Def `def` an `origin` aus dem **Transportstau** holen
// wuerde. Gezaehlt wird ein Betrieb der Insel im Radius, der auf WorkStatus::StorageFull steht (sein
// Ausgangspuffer ist voll, production.cpp: "niemand holt ab"), Strassenzugang hat — und dessen Ware im
// Insel-Lager **noch Platz** haette. Diese letzte Bedingung trennt die beiden Ursachen, die "Lager voll"
// zusammenwirft: steht das Lager auf Kapazitaet, ist der Puffer wegen **Ueberproduktion** voll, und dann
// sperrt pickProducer die Abholung ohnehin — ein weiterer Hub aendert daran nichts, er bringt storage 0.
// Das logistische Gegenstueck zu hubGain: dort zaehlt neues Land, hier gestaute Ware. `islandCap` ist die
// Lagerkapazitaet je Ware (production.h: islandCapacity) — als Parameter, damit dieser Uebersetzungspfad
// nicht an der Produktion haengt.
// Wann ein Hub als **ueberlastet** gilt (Devlog 059): seine Karren sind fast immer unterwegs (world.h: hubCartLoad
// >= minLoad) **und** in seinem Radius warten mindestens `minJam` eigene Betriebe mit vollem Puffer, obwohl das
// Insel-Lager Platz haette (dieselbe Zaehlung wie hubRelief). Die Auslastung allein reicht nicht: ein Hub-Karren
// faehrt auch fuer eine einzelne Einheit los, ein gut versorgter Hub steht deshalb ebenfalls bei 90 %. Erst beides
// zusammen heisst, dass Arbeit liegen bleibt.
struct HubLoadRule {
    u32 minLoad = 0;   // 0 = aus
    i32 minJam = 1;
    i32 islandCap = 0; // Lagerkapazitaet je Ware (production.h: islandCapacity)
};
// Wie viele eigene Betriebe im Radius des Hubs `hub` im Transportstau stehen (StorageFull, Strassenzugang, Lager hat Platz).
i32 hubJam(const World& w, BuildingDefs defs, const Building& hub, const std::vector<u8>& roadReach, i32 islandCap);
// Hat `player` auf `island` einen aktiven, ueberlasteten Hub?
bool hubOverloaded(const World& w, BuildingDefs defs, u8 island, u8 player, const std::vector<u8>& roadReach,
                   std::span<const u8> hubActive, const HubLoadRule& rule);
// Entlastung: wie viele eigene Betriebe ein Hub der Def `def` an `origin` einem ueberlasteten Hub abnehmen wuerde.
// Gezaehlt wird ein Betrieb der Insel im Radius des neuen Hubs, mit Strassenzugang, den heute mindestens ein eigener
// aktiver Hub bedient — und **nur** ueberlastete. Steht ein Betrieb auch im Radius eines Hubs mit Luft, braucht er
// keinen weiteren. Der Unterschied zu hubRelief: dort zaehlen nur die Betriebe, bei denen sich die Ware gerade staut;
// hier alle, die an dem Hub haengen, an dem es liegt — der neue Hub soll ihm die Arbeit teilen, nicht nur drei
// Puffer leeren. Deckelt sich selbst: der neue Hub beginnt bei Auslastung 0, seine Betriebe zaehlen ab dann nicht mehr.
i32 hubLoadRelief(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 player,
                  const std::vector<u8>& roadReach, std::span<const u8> hubActive, const HubLoadRule& rule);

i32 hubRelief(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 player,
              const std::vector<u8>& roadReach, i32 islandCap);

// "Setze, was die Def sagt" (M19): Strassen-Defs werden zu Tile::roadOwner (roads.h: placeRoad), alles andere zu
// einem Building. Der eine Dispatcher fuer Command, KI-Sandkasten und Szenario — placeBuilding selbst lehnt
// Strassen-Defs ab. false, wenn nichts gesetzt wurde (voller Handle-Raum, belegtes Tile).
bool placeAny(World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 owner, u8 rot = 0);

// Setzt ohne weitere Pruefung (vorher canPlace!). Berechnet resourceOk. Wald unter dem Footprint wird Gras (Rodung). Gibt Handle zurueck, 0 bei vollem Handle-Raum
// oder Strassen-Def (Strassen sind keine Gebaeude, siehe placeAny/roads.h).
BuildingHandle placeBuilding(World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 island, u8 owner, u8 rot = 0);

// Entfernt ein Gebaeude (samt seiner Karren), gibt Footprint-Tiles frei, Slot wandert in die Free-List.
// false bei indestructible. Die Eigentumspruefung sitzt im Command (sim/commands.cpp), nicht hier —
// Tests und Startaufbau reissen bewusst ohne Absender ab.
bool demolish(World& w, BuildingDefs defs, BuildingHandle handle);

// Gibt die Reservierung eines Karrens an seiner Quelle frei (wenn er auf dem Hinweg zu einem Produzenten ist).
void releaseCartReservation(World& w, const Cart& c);

// Startzustand: Kontor an der Kueste der Insel (Beach-Tile mit Wasser-Nachbar, moeglichst nah an der
// BBox-Mitte), Anleger auf einem angrenzenden Wasser-Tile. Deterministisch. false, wenn kein Platz.
bool placeStartKontor(World& w, BuildingDefs defs, u16 kontorDef, u16 pierDef, u8 island, u8 owner);

// Def-Index des (ersten) Kontors bzw. Anlegers in den Defs, -1 wenn keiner.
i32 kontorDefIndex(BuildingDefs defs);
i32 pierDefIndex(BuildingDefs defs);

// Bester Kontor-Platz einer Insel fuer `player` (Kuestenpflicht wie die Def, Fallback ohne; naechst zur
// BBox-Mitte) und das Wasser-Tile des Anlegers daneben (pier = (-1,-1), wenn keiner passt). Ohne die Welt
// zu aendern — fuer placeStartKontor und die Szenario-Zeitleiste. false, wenn kein Platz.
// `minLand` > 0 (Devlog 101, the colonies of the AI): only a site on the coast with room for a pier whose building area gives the
// party at least that much free ground of its own (hubGain). The area of an older hub stays with that hub.
// Water connected to the edge of the map, 1 per tile (row by row). The buffer belongs to the thread and lives until the next call.
std::span<const u8> openSea(const World& w);
bool kontorSpot(const World& w, BuildingDefs defs, u8 island, u8 player, IVec2& origin, IVec2& pier, i32 minLand = 0);
// Dasselbe fuer eine beliebige Hub-Def (M21: Eingeborenendorf ohne Kuestenpflicht) — kontorSpot ruft es mit der Kontor-Def.
bool hubSpot(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, IVec2& origin, IVec2& pier, i32 minLand = 0);

// Anleger auf ein Wasser-Tile 4-adjazent zum Footprint setzen (erstes passendes). Handle, 0 wenn kein Platz.
BuildingHandle placePierNextTo(World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u16 pierDef, u8 owner);

// Anzahl Tiles im Chebyshev-Radius um den Footprint (Footprint selbst ausgenommen), die fuer `res` zaehlen:
// Terrain in terrainMask oder ein lebendes Gebaeude **von `player`**, dessen Def in buildingDefs steht
// (Felder/Weiden) — fremde Felder zaehlen nicht.
i32 countResourceTiles(const World& w, BuildingDefs defs, IVec2 origin, IVec2 footprint, const BuildingDef::Resource& res,
                       u8 player);

// Der Arbeitsradius ist **unteilbar**: ein Ressourcen-Tile zaehlt nur fuer *einen* Betrieb, und zwar fuer den, der
// **zuerst gebaut** hat — Rangfolge (Building::builtTick, Handle), dieselbe, mit der territoryCheck ueberlappende
// Baugebiete entscheidet. Es konkurriert, wer dieselben Tiles zaehlt (Fischer gegen Fischer, seit Devlog 084 auch
// Holzfaeller gegen Koehlerei), und jeder belegt nur so viele Tiles, wie er fuer 100 % braucht (resource.tiles) — der Ueberschuss bleibt fuer den Nachbarn frei. Wald und Wasser
// gehoeren niemandem, hier zaehlt also auch ein fremder Betrieb; eigene Felder/Weiden sieht ohnehin nur ihr Besitzer.
//
// Loest die Ansprueche **aller** Betriebe mit resource-Block in einem Durchgang und schreibt Building::efficiency.
// Einmal pro Tick aus produce() — Felder kommen und gehen, Wald wird gepflanzt und gerodet, und ein Abriss gibt die
// Tiles des Aelteren im naechsten Tick von selbst frei.
void resolveResourceClaims(World& w, BuildingDefs defs);

// Wie viele Tiles koennte ein Betrieb der Def `def` an `origin` beanspruchen? `self` ist sein Handle bzw. **0 fuer
// einen Neubau** (der ist immer der juengste und bekommt genau die freien Tiles) — das ist die Ghost-Vorschau.
i32 claimableResourceTiles(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, BuildingHandle self, u8 rot = 0);

// How many tiles in the radius of the standing workshop `h` older workshops hold (panel, Devlog 092). Not those it leaves free
// because it has enough: a woodcutter in a large forest takes 20 trees and leaves the rest to nobody.
i32 takenResourceTiles(const World& w, BuildingDefs defs, BuildingHandle h);

// Wie viele Tiles beansprucht der bestehende Betrieb `h`? Fuer das Panel, damit die angezeigte Tile-Zahl zur
// Effizienz daneben passt. Aendert die Welt nicht.
i32 claimedResourceTiles(const World& w, BuildingDefs defs, BuildingHandle h);

// Dieselbe Frage mit den Tiles selbst — fuer das Radius-Overlay, das nur gruen toenen darf, was der Betrieb
// wirklich bekommt. `self` 0 = Neubau an `origin` (Ghost).
void claimedResourceTileList(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, BuildingHandle self,
                             std::vector<IVec2>& out, u8 rot = 0);

// Effizienz in % fuer einen **Neubau** der Def `def` an `origin`: 100 ohne resource, sonst
// clamp(beanspruchte*100/tiles, 1, 100), 0 wenn kein Tile mehr frei ist (-> WorkStatus::NoResource).
u8 resourceEfficiency(const World& w, BuildingDefs defs, u16 def, IVec2 origin, u8 player, u8 rot = 0);

// Effizienz des **bestehenden** Betriebs `h` (Panel, placeBuilding): wie resourceEfficiency, aber mit seinem eigenen
// Rang in der Reihenfolge — juengere Nachbarn nehmen ihm nichts weg.
u8 resourceEfficiencyOf(const World& w, BuildingDefs defs, BuildingHandle h);

// Liegt `tile` im resource-Radius eines lebenden Gebaeudes **von `player`** auf der Insel, das als "Besitzer"
// passt: Def == ownerDef (Felder: der Hof) oder resource.terrainMask & ownerTerrain != 0 (Wald pflanzen:
// jeder eigene Holzfaeller)?
bool coveredByResourceOwner(const World& w, BuildingDefs defs, IVec2 tile, u8 island, u8 player, i32 ownerDef,
                            u32 ownerTerrain);

// Liegt unter dem Footprint mindestens ein Tile mit Terrain `t`? Rodung (Devlog 027): Bauplatz- und Kontorsuche meiden
// Wald, solange es ohne geht.
bool footprintHasTerrain(const World& w, IVec2 origin, IVec2 fp, Terrain t);
// Ufer-Regel (Devlog 029): eine Bruecke (Strasse auf River) darf nur auf ein Fluss-Tile, das ein Land-4-Nachbar-Tile
// derselben Insel hat (weder River noch Wasser) — oder dessen River-4-Nachbar so ein Ufer hat. Rein terrainbasiert, damit
// Ghost und Sim unabhaengig von der Setzreihenfolge einer gezogenen Linie gleich urteilen; bei Flussbreite <= 2 ist damit
// jedes Fluss-Tile brueckbar, mitten in breiterem Wasser aber nichts.
bool hasBank(const World& w, IVec2 p, u8 island);

// Liegt unter dem Footprint Wald, der im resource-Radius eines eigenen Betriebs liegt, der Wald zaehlt (Holzfaeller)?
// Rodung (Devlog 027): die KI mit keepForest nimmt solche Plaetze nicht (layout.h: findBuildSpot).
bool footprintOnOwnForest(const World& w, BuildingDefs defs, IVec2 origin, IVec2 fp, u8 island, u8 player);

// Wald pflanzen (Command PlantForest): freies Gras-Tile im resource-Radius eines eigenen Betriebs, der Wald zaehlt.
PlaceError canPlantForest(const World& w, BuildingDefs defs, IVec2 tile, u8 player);

// Roden (Command ClearForest): Wald-Tile im eigenen Baugebiet (territoryCheck == Ok, dieselbe Regel wie Bauen) -> Gras.
// Fremdes Gebiet -> ForeignTerritory, ohne eigenen Hub -> OutOfReach. Die Variante ohne `hubActive` rechnet die
// Strassen-Erreichbarkeit selbst (O(Karte), Command/Tests); Ghost-Drag und KI reichen ihr `hubActive` durch.
PlaceError canClearForest(const World& w, BuildingDefs defs, IVec2 tile, u8 player);
PlaceError canClearForest(const World& w, BuildingDefs defs, IVec2 tile, u8 player, std::span<const u8> hubActive);

// Baukosten: Material (cost.materials) muss im Lager der Partei auf dieser Insel liegen, Geld (cost.money)
// darf ins Minus gehen. canPlace prueft hasMaterials fuer baubare Defs; bezahlt wird nur ueber den
// PlaceBuilding-Command (commands.cpp) und im Szenario auf der Scratch-Welt — direktes placeBuilding
// (Tests, Startkontor) ist kostenlos. `origin` (Devlog 029): auf einem Fluss-Tile kostet eine Strasse mit `bridge`
// ihren bridgeCost — costAt waehlt; ohne Ursprung (oder ausserhalb) gilt cost.
const BuildingDef::Cost& costAt(const World& w, const BuildingDef& d, IVec2 origin);
bool hasMaterials(const World& w, const BuildingDef& d, u8 island, u8 player, IVec2 origin = {-1, -1});
void payCost(World& w, const BuildingDef& d, u8 island, u8 player, IVec2 origin = {-1, -1});
// Dieselben Regeln fuer einen beliebigen Kostensatz (Ausbaustufe).
bool hasMaterials(const World& w, const BuildingDef::Cost& cost, u8 island, u8 player);
void payCost(World& w, const BuildingDef::Cost& cost, u8 island, u8 player);

// --- Ausbau (Devlog 065) -----------------------------------------------------------------------------------
//
// Ein Gebaeude mit `upgrades` (Kontor, Markthaus) laesst sich Stufe fuer Stufe ausbauen: Command UpgradeBuilding.
// Die Regel steht hier, damit Command, HUD-Knopf und KI dieselbe Antwort bekommen. Bezahlt wird wie beim Bauen:
// Material muss im Lager der eigenen Stadt auf der Insel des Gebaeudes liegen, Geld darf ins Minus gehen.
enum class UpgradeError : u8 {
    None,
    BadBuilding, // kein lebendes Gebaeude oder Def ohne Stufen
    NotOwner,
    MaxLevel,    // schon auf der hoechsten Stufe
    NeedsTier,   // Upgrade::reqResidents in Upgrade::reqTier (oder hoeher) fehlen
    NoMaterials,
};
const char* upgradeErrorName(UpgradeError e);
// Einwohner von `player` (alle Inseln) in Wohnhaeusern der Stufe `tier` oder hoeher.
i32 residentsAtLeast(const World& w, BuildingDefs defs, u8 player, i32 tier);
UpgradeError canUpgrade(const World& w, BuildingDefs defs, BuildingHandle h, u8 player);
// Setzt ohne Pruefung (vorher canUpgrade + payCost): level + 1, die zusaetzlichen Karren hinten an World::carts.
void applyUpgrade(World& w, BuildingDefs defs, BuildingHandle h);

} // namespace neuland::sim
