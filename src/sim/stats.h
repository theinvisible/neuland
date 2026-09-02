#pragma once
#include "core/types.h"

// Sim-Zaehler (M18.1): wie viel Arbeit die Suchen und Scans je Lauf tun. Reine Messung — liegt **nie** in der
// World, geht weder in worldHash noch ins Save und ist damit hash- und save-neutral. Zaehler statt Zeiten,
// weil sie deterministisch und plattformneutral sind und das B²-Verhalten von dispatch() direkt zeigen.
//
// thread_local, weil Sim- und KI-Threads eigene Laeufe haben (THREADING.md R7); wer misst, liest auf dem Thread,
// der gerechnet hat (sim_headless, Tests). Kein <atomic>, keine Summe ueber Threads.
namespace anno::sim {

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
};

inline SimStats& simStats() {
    static thread_local SimStats s;
    return s;
}
inline void resetSimStats() { simStats() = {}; }

} // namespace anno::sim
