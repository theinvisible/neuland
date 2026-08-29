#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/world.h"

#include <span>
#include <vector>

// Produktion gegen das Insel-Lager. Ein Durchlauf pro Tick ueber alle lebenden Gebaeude, Handles
// aufsteigend — deterministisch. Zyklus-Regel pro Gebaeude mit aktiver Produktion:
//
//   if (!hub && !inRadius(hub))   status = NotConnected; return;     // progress bleibt stehen
//   if (!hub && !roadAccess)      status = NoRoad;       return;
//   if (efficiency == 0)          status = NoResource;   return;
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
namespace anno::sim {

// Lagerkapazitaet pro Ware einer *Stadt* = Summe `storage` aller lebenden *aktiven* Hubs dieser Partei auf
// der Insel (roads.h). Seit M12 hat jede Partei auf einer Insel ihr eigenes Lager (world.h: IslandCity).
i32 islandCapacity(const World& w, BuildingDefs defs, u8 island, u8 player);
// Wie oben, aber mit bereits berechnetem hubActive (roadReach). Die Variante ohne Spanne rechnet je Aufruf
// einen kartenweiten BFS — HUD und Textmodell fragen pro Frame mehrfach und reichen deshalb den Snapshot durch.
i32 islandCapacity(const World& w, BuildingDefs defs, u8 island, u8 player, std::span<const u8> hubActive);

// Liegt ein aktiver Hub *derselben Partei* in Reichweite (buildings.h: inHubReach)? Fuer Hubs selbst: ist der Hub aktiv
// (Kontor immer, Markthaus nur mit Strasse zum Kontor)? Ohne Strassen-Pruefung des Gebaeudes selbst.
bool isConnected(const World& w, BuildingDefs defs, const Building& b);

// Wiederverwendbarer Arbeitsspeicher fuer produce() (keine Allokation im Tick).
struct ProduceScratch {
    struct Hub {
        u8 island, owner;
        IVec2 origin, size;
        i32 radius;
    };
    std::vector<Hub> hubs;
    // Lagerkapazitaet je (Insel, Partei): Index = island * kMaxPlayers + (player - 1).
    std::vector<i32> capacity;
    i32 cap(u8 island, u8 player) const {
        if (!validPlayer(player)) return 0;
        const usize i = static_cast<usize>(island) * kMaxPlayers + player - 1;
        return i < capacity.size() ? capacity[i] : 0;
    }
    RoadScratch roads;
    std::vector<IVec2> tmpPath; // Logistik: Pfad-Puffer fuer Erreichbarkeits-Checks
};

void produce(World& w, BuildingDefs defs, ProduceScratch& scratch);

const char* workStatusName(WorkStatus s);

} // namespace anno::sim
