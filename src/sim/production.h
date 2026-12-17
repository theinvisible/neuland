#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/world.h"

#include <algorithm>
#include <span>
#include <vector>

// Produktion gegen das Insel-Lager. Ein Durchlauf pro Tick ueber alle lebenden Gebaeude, Handles
// aufsteigend — deterministisch. Zyklus-Regel pro Gebaeude mit aktiver Produktion:
//
//   if (!hub && !inRadius(hub))   status = NotConnected; return;     // progress bleibt stehen
//   if (!hub && !roadAccess)      status = NoRoad;       return;
//   if (efficiency == 0)          status = NoResource;   return;
//   if (mine)  { no deposit of its own: status = NoResource; deposit empty: status = Exhausted; return; }  // Devlog 082
//   if (progress == 0) { if (!alle Inputs im eigenen inStock) { status = MissingInput; return; } Inputs abziehen; }
//   progress += efficiency;                                             // in 1/kProgressScale Ticks
//   if (progress >= cycleTicks * kProgressScale) {
//       if (outStock + amount > def.buffer) { progress = goal; status = StorageFull; return; }   // Puffer voll
//       outStock += amount; progress = 0;
//   }
//   status = Working;
//
// Pull-Logistik (sim/logistics.h): das Insel-Lager fuellen/leeren ausschliesslich Karren — Hub-Karren holen
// outStock der Betriebe im Radius, Verarbeiter-Karren holen Inputs beim Produzenten (Fallback Insel-Lager).
//
// Bei 100 % Effizienz landet der Output am Ende von Tick Nr. cycleTicks nach dem Intake (N Ticks =>
// N / cycleTicks Outputs). Bei e % dauert ein Zyklus ceil(cycleTicks*100/e) Ticks; der Rest verfaellt, weil
// der naechste Intake progress == 0 braucht.
// Same-Tick-Sichtbarkeit: ein Gebaeude mit hoeherem Handle sieht den Output eines niedrigeren aus demselben
// Tick (Handles werden replay-stabil vergeben, also deterministisch).
//
// Anbindung = *aktiver* Hub derselben Insel im Chebyshev-Radius UND Strassenzugang (sim/roads.h). Ein Markthaus
// ist nur aktiv, wenn es ueber Strassen mit dem Kontor verbunden ist; inaktive Markthaeuser bekommen Status
// NoRoad. Alles wird pro Tick aus World + Defs berechnet, nichts davon ist Zustand.
namespace neuland::sim {

// Lagerkapazitaet pro Ware einer *Stadt* = Summe `storage` aller lebenden *aktiven* Hubs dieser Partei auf
// der Insel (roads.h). Seit M12 hat jede Partei auf einer Insel ihr eigenes Lager (world.h: IslandCity).
i32 islandCapacity(const World& w, BuildingDefs defs, u8 island, u8 player);
// Wie oben, aber mit bereits berechnetem hubActive (roadReach). Die Variante ohne Spanne rechnet je Aufruf
// einen kartenweiten BFS — HUD und Textmodell fragen pro Frame mehrfach und reichen deshalb den Snapshot durch.
i32 islandCapacity(const World& w, BuildingDefs defs, u8 island, u8 player, std::span<const u8> hubActive);

// Liegt ein aktiver Hub *derselben Partei* in Reichweite (buildings.h: inHubReach)? Fuer Hubs selbst: ist der Hub aktiv
// (Kontor immer, Markthaus nur mit Strasse zum Kontor)? Ohne Strassen-Pruefung des Gebaeudes selbst.
bool isConnected(const World& w, BuildingDefs defs, const Building& b);

// Wiederverwendbarer Arbeitsspeicher fuer produce() und runCarts() (keine Allokation im Tick nach dem Aufwaermen).
//
// Spatial Index (M18.4) — **im Scratch, je Tick neu**, nicht in der World: alles dort ist hash- und save-relevant,
// und ein inkrementell gepflegter Index waere ein zweiter Zustand mit eigener Invariante neben dem einen Schreiber.
// Neubau kostet O(B) gegen O(B^2) Ersparnis in dispatch() und hat keine Invariante, die brechen kann.
//  (1) Hub-Listen je (Insel, Partei), CSR: aktive Hubs (Kontor immer, Markthaus mit Strasse) mit Handle, innerhalb
//      eines Schluessels Handle aufsteigend — fuer connectedTo/inHubReach im Tick und pickHub.
//  (2) Uniformes Gitter ueber die Urspruenge aller **Betriebe** (production.active()), 16 Tiles je Zelle, CSR, Handles
//      je Zelle aufsteigend — fuer pickProducer und hasReachableConsumer. Abfrage: reachRect(...) um `maxFootprint-1`
//      auf der Min-Seite erweitert (queryRect), danach der unveraenderte exakte footprintDistance-Test.
//      Superset-Lemma: footprintDistance(A,B) <= r  <=>  rect(B) schneidet reachRect(A,r)  =>
//      B.origin in [R.x-(fpB.x-1), R.right-1] x [R.y-(fpB.y-1), R.bottom-1].
// Weil Zellen zeilenweise kommen, ist die Kandidatenreihenfolge nicht mehr global handle-aufsteigend — die Auswahl
// bricht Gleichstaende deshalb **explizit** ueber den kleineren Handle (wie bisher implizit der erste Treffer).
struct ProduceScratch {
    struct Hub {
        BuildingHandle handle;
        u8 island, owner;
        IVec2 origin, size;
        i32 radius;
    };
    std::vector<Hub> hubs;        // sortiert nach Schluessel (island, owner), dann Handle
    std::vector<u32> hubStart;    // CSR ueber hubKeys(w) + 1 Eintraege; Schluessel = island * (kMaxPlayers+1) + owner
    std::vector<Hub> hubsOther;   // Hubs ausserhalb des Schluesselraums (island > islands, owner > kMaxPlayers): linear
    std::vector<u32> hubFill;     // Arbeitsspeicher des Zaehlpasses
    usize hubIslands = 0;         // islands.size() beim Aufbau (bestimmt den Schluesselraum)
    // Alle aktiven Hubs von (island, owner) an f(const Hub&) — Handle aufsteigend. Ergebnisgleich zum alten Vollscan
    // ueber w.buildings mit hubActive-Filter.
    template <class F> void forEachHub(u8 island, u8 owner, F&& f) const {
        if (island <= hubIslands && owner <= kMaxPlayers && !hubStart.empty()) {
            const usize k = static_cast<usize>(island) * (kMaxPlayers + 1) + owner;
            for (u32 i = hubStart[k]; i < hubStart[k + 1]; ++i) f(hubs[i]);
        }
        for (const Hub& h : hubsOther)
            if (h.island == island && h.owner == owner) f(h);
    }

    struct Grid {
        static constexpr i32 kCell = 16;
        IVec2 worldSize{};
        i32 cellsX = 0, cellsY = 0;
        usize buildingsAtBuild = 0;            // Gueltigkeitsmarke fuer den runCarts-Guard (gleiche Staerke wie der reach-Guard)
        std::vector<u32> cellStart;            // cells + 1 (CSR)
        std::vector<BuildingHandle> items;     // je Zelle Handle aufsteigend
        std::vector<u32> fill;                 // Arbeitsspeicher des Zaehlpasses
        bool built(const World& w) const { return worldSize == w.size && buildingsAtBuild == w.buildings.size() && !cellStart.empty(); }
        // Alle Betriebe, deren Ursprung im (an die Karte geklemmten) Rechteck liegt, an f(BuildingHandle).
        template <class F> void forEachIn(IRect r, F&& f) const {
            if (cellStart.empty()) return;
            const i32 x0 = std::max(0, r.x) / kCell, y0 = std::max(0, r.y) / kCell;
            const i32 x1 = std::min(worldSize.x - 1, r.right() - 1) / kCell, y1 = std::min(worldSize.y - 1, r.bottom() - 1) / kCell;
            for (i32 cy = y0; cy <= y1; ++cy)
                for (i32 cx = x0; cx <= x1; ++cx) {
                    const usize c = static_cast<usize>(cy) * static_cast<usize>(cellsX) + static_cast<usize>(cx);
                    for (u32 i = cellStart[c]; i < cellStart[c + 1]; ++i) f(items[i]);
                }
        }
    } grid;
    i32 maxFootprint = 1;    // ueber alle Defs (Erweiterung des Abfragerechtecks)
    i32 maxFetchRadius = 0;  // ueber alle Verarbeiter mit Karren (hasReachableConsumer fragt mit dem Radius des Verbrauchers)
    // Abfragerechteck zu reachRect(origin, fp, radius): Nachbar-Urspruenge koennen bis fp-1 links/oben davon liegen.
    IRect queryRect(IRect reach) const {
        const i32 e = std::max(0, maxFootprint - 1);
        return {reach.x - e, reach.y - e, reach.w + e, reach.h + e};
    }

    // Lagerkapazitaet je (Insel, Partei): Index = island * kMaxPlayers + (player - 1).
    std::vector<i32> capacity;
    i32 cap(u8 island, u8 player) const {
        if (!validPlayer(player)) return 0;
        const usize i = static_cast<usize>(island) * kMaxPlayers + player - 1;
        return i < capacity.size() ? capacity[i] : 0;
    }
    // Handel (M21, sim/trade.h): Dorf je Insel (Index = Island::id, 0 = keins) und ob eine Partei ans Dorf angeschlossen
    // ist (Index wie capacity). Beides je Tick in buildIndex **bedingungslos** neu — der Scratch ist thread_local.
    std::vector<BuildingHandle> villages;
    std::vector<u8> villageLink;
    BuildingHandle village(u8 island) const { return island < villages.size() ? villages[island] : 0; }
    bool linked(u8 island, u8 player) const {
        if (!validPlayer(player)) return false;
        const usize i = static_cast<usize>(island) * kMaxPlayers + player - 1;
        return i < villageLink.size() && villageLink[i] != 0;
    }
    RoadScratch roads;
    std::vector<IVec2> tmpPath; // Logistik: Pfad-Puffer fuer Erreichbarkeits-Checks
    // Logistik (runCarts, M18.3): hat der Produzent mit diesem Handle einen per Strasse erreichbaren Verarbeiter?
    // 0 unbekannt / 1 ja / 2 nein. Reset **bedingungslos** am Anfang jedes runCarts — der Scratch ist thread_local
    // und wird von Welten mit gleichen Tick-Nummern geteilt (Sandbox, verifyReplay, Tests); ein Tick-Vergleich
    // waere die Falle aus Devlog 006/017.
    std::vector<u8> consumerMemo;
    std::vector<u16> cartBusy, cartTotal; // je Hub-Handle: Karren unterwegs / Karren gesamt, fuer die Auslastung (Devlog 059)

    // --- Warenverteilung (Devlog 043) -------------------------------------------------------------------
    // Das Insel-Lager ist eine knappe, geteilte Ressource: `city.stock > 0` ist ohne Anspruch ein wertloses
    // Versprechen, weil N Karren auf dieselbe Einheit losfahren und N-1 leer heimkommen. Alles hier ist
    // **abgeleitet** (Traeger des Anspruchs ist Cart::reserved) und wird je Tick in runCarts **bedingungslos**
    // neu aufgebaut — nie ueber einen Tick-Vergleich, der Scratch ist thread_local und wird von Welten mit
    // gleichen Tick-Nummern geteilt (Devlog 006/017). Kein Feld in Building/Cart, kein Save, keine Hash-Flaeche.
    static constexpr i32 kNoFloor = 1 << 30; // "kein bedienbares Haus" — Stufe unwirksam
    std::vector<i32> stockClaim; // Summe Cart::reserved der Lager-Karren je (Insel, Partei, Ware)
    std::vector<i32> stockCarts; // Zahl dieser Karren — das Dispatch-Gate ("eine Einheit bleibt fuer mich")
    std::vector<i32> needFloor;  // Stufenboden: niedrigster Fuellstand unter den bedienbaren Haeusern
    std::vector<i32> inbound;    // je (Handle, Slot) schon gebuchte Menge; Index = handle * kMaxNeeds + slot

    static usize goodKey(u8 island, u8 player, i32 good) {
        return (static_cast<usize>(island) * kMaxPlayers + player - 1) * kMaxGoods + static_cast<usize>(good);
    }
    bool goodOk(u8 island, u8 player, i32 good) const {
        return validPlayer(player) && good >= 0 && static_cast<usize>(good) < kMaxGoods &&
               goodKey(island, player, good) < stockClaim.size();
    }
    i32 claimCarts(u8 island, u8 player, i32 good) const {
        return goodOk(island, player, good) ? stockCarts[goodKey(island, player, good)] : 0;
    }
    i32 claimOf(u8 island, u8 player, i32 good) const {
        return goodOk(island, player, good) ? stockClaim[goodKey(island, player, good)] : 0;
    }
    i32 floorOf(u8 island, u8 player, i32 good) const {
        return goodOk(island, player, good) ? needFloor[goodKey(island, player, good)] : kNoFloor;
    }
    void bookStock(u8 island, u8 player, i32 good, i32 amount, i32 carts) {
        if (!goodOk(island, player, good)) return;
        const usize k = goodKey(island, player, good);
        stockClaim[k] = std::max(0, stockClaim[k] + amount);
        stockCarts[k] = std::max(0, stockCarts[k] + carts);
    }
    void lowerFloor(u8 island, u8 player, i32 good, i32 level) {
        if (!goodOk(island, player, good)) return;
        i32& f = needFloor[goodKey(island, player, good)];
        f = std::min(f, level);
    }
    static usize inKey(BuildingHandle h, i32 slot) { return static_cast<usize>(h) * kMaxNeeds + static_cast<usize>(slot); }
    bool inOk(BuildingHandle h, i32 slot) const {
        return h != 0 && slot >= 0 && static_cast<usize>(slot) < kMaxNeeds && inKey(h, slot) < inbound.size();
    }
    i32 inboundOf(BuildingHandle h, i32 slot) const { return inOk(h, slot) ? inbound[inKey(h, slot)] : 0; }
    void bookInbound(BuildingHandle h, i32 slot, i32 amount) {
        if (!inOk(h, slot)) return;
        i32& v = inbound[inKey(h, slot)];
        v = std::max(0, v + amount);
    }
};

// Index (Hub-Listen, Kapazitaeten, Gitter) fuer diesen Tick aufbauen — ein O(B)-Lauf. Erwartet s.roads passend zu w
// (roadReach). produce() ruft es; runCarts() nur, wenn produce() auf diesem Scratch nicht lief (gleicher Guard wie
// fuer s.roads.reach).
void buildIndex(const World& w, BuildingDefs defs, ProduceScratch& s);
// Liegt der Footprint im Radius eines aktiven eigenen Hubs der Insel? Ergebnisgleich zu inHubReach(..., hubActive)
// (buildings.h), aber ueber die Hub-Liste statt ueber alle Gebaeude.
bool hubConnected(const ProduceScratch& s, u8 island, u8 owner, IVec2 origin, IVec2 fp);

void produce(World& w, BuildingDefs defs, ProduceScratch& scratch);

const char* workStatusName(WorkStatus s);

} // namespace neuland::sim
