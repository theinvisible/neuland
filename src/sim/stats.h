#pragma once
#include "core/types.h"
#include "sim/world.h"

#include <array>

// Sim-Zaehler (M18.1): wie viel Arbeit die Suchen und Scans je Lauf tun. Reine Messung — liegt **nie** in der
// World, geht weder in worldHash noch ins Save und ist damit hash- und save-neutral. Zaehler statt Zeiten,
// weil sie deterministisch und plattformneutral sind und das B²-Verhalten von dispatch() direkt zeigen.
//
// thread_local, weil Sim- und KI-Threads eigene Laeufe haben (THREADING.md R7); wer misst, liest auf dem Thread,
// der gerechnet hat (sim_headless, Tests). Kein <atomic>, keine Summe ueber Threads. Im Spiel zaehlt deshalb
// jeder Planer-Thread seine Partei selbst; sim_headless sieht alle, weil dort alles auf einem Thread laeuft.
namespace neuland::sim {

// Arbeit einer KI-Partei (M20), Index = Partei - 1.
struct AiPartyStats {
    u64 rounds = 0;      // Planungsrunden (aiCommands nach nextThink)
    u64 commands = 0;    // abgesetzte Commands
    u64 placeTries = 0;  // in findBuildSpot geprueft Tiles waehrend ihrer Runden
    u64 spotSamples = 0; // bewertete Kandidaten bei Bauplatzqualitaet > 1
    u64 demolishes = 0;  // Abriss-Commands
    u64 seaCommands = 0; // Schiffs-Commands (MoveShip/Transfer/FoundKontor/SetRoute)
    u64 forestSpared = 0; // Bauplaetze verworfen, weil sie Wald eines eigenen Holzfaellers gerodet haetten (keepForest)
    u64 chainSearches = 0; // Platzsuchen mit Kettenpartner (Devlog 037)
    u64 chainHits = 0;     // ... davon im Kettenfenster gesetzt
    u64 chainDirect = 0;   // ... davon mit direktem Strassenweg zum Partner im fetchRadius (der Karren holt direkt)
    u64 fieldCrossings = 0; // buildings whose road was led across own fields (Devlog 085)
};

struct SimStats {
    u64 roadReachCalls = 0;  // roadReach(): BFS ab allen Kontoren ueber die ganze Karte
    u64 roadPathCalls = 0;   // roadPath(): Karrenweg (erfolgreich oder nicht)
    u64 roadPathNodes = 0;   // dabei aus der Queue genommene Strassen-Tiles
    u64 navSearches = 0;     // findWaterPath(): A*-Suchen
    u64 navNodes = 0;        // dabei geschlossene Knoten (Heap-Pops)
    u64 navMaxNodes = 0;     // teuerste einzelne Suche (Spitze, nicht Durchsatz)
    u64 producerScans = 0;   // in pickProducer betrachtete Kandidaten
    u64 consumerScans = 0;   // in hasReachableConsumer betrachtete Kandidaten
    u64 hubScans = 0;        // in pickHub betrachtete Kandidaten
    u64 layoutTiles = 0;     // in findBuildSpot geprueft Tiles (Szenario und KI)
    u64 tradeBought = 0, tradeSold = 0; // M21: Einheiten, die Karren beim Dorf gekauft / ans Dorf verkauft haben
    // Warenverteilung (Devlog 043): wie oft das Insel-Lager als knappe Ressource durchschlaegt.
    u64 cartLoadsEmpty = 0;   // Karren am Hub angekommen und nichts bekommen (volle Rundfahrt umsonst)
    u64 cartLoadsShort = 0;   // weniger geladen als gewollt (rationiert oder Stufe erreicht)
    u64 cartBlockedShare = 0; // Dispatch unterblieben, weil das Haus dem aermsten schon voraus ist
    u64 forestSpared = 0; // findBuildSpot: Kandidaten mit keepForest verworfen (je Partei: AiPartyStats::forestSpared)
    std::array<u64, kMaxPlayers> declines{}; // houses that fell back a tier, per party (Devlog 086: settlers without bread)
    std::array<AiPartyStats, kMaxPlayers> ai{};
};

inline SimStats& simStats() {
    static thread_local SimStats s;
    return s;
}
inline void resetSimStats() { simStats() = {}; }

} // namespace neuland::sim
