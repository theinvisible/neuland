#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <vector>

// Sichtbare Arbeiter (Devlog 067): ein Holzfaeller geht zu einem Baum in seinem Arbeitsradius, faellt ihn und traegt
// den Stamm heim; ein Fischer rudert hinaus, angelt und rudert zurueck. Genau bei Phase 1 ist er wieder da — dann
// zaehlt die Sim den Ausgangspuffer hoch (production.cpp, progress erreicht das Ziel). Die Animation passt also
// per Konstruktion zur Produktionsrate: sie *ist* der Produktionsfortschritt.
//
// Wie game/anim.h ohne jeden Zustand: Ziel-Tile, Weg und Lage sind Funktionen des Snapshots. SDL-frei, damit die
// Tests es pruefen koennen.
namespace neuland {

// Weg eines Zyklus in Welt-Tile-Koordinaten (x, y der Karte; die Szene macht daraus x, z).
struct WorkerTrip {
    Vec2 home{};        // hier geht er los und kommt an: Rand des Footprints, auf dem Wasser das Tile am naechsten am Haus
    Vec2 spot{};        // Ressource, an der er arbeitet (Baum, Fischgrund): nahe der Mitte des Tiles
    bool water = false; // Fischgrund: das Boot faehrt auf der Wasserflaeche
};

// Nummer des laufenden Produktionszyklus: der Tick, an dem er begann. progress waechst je Arbeits-Tick um
// `efficiency`, also ist tick - progress / efficiency innerhalb eines Zyklus fest und springt erst, wenn progress
// wieder bei 0 beginnt. Steht der Betrieb still, verschiebt sich der Wert — dann ist auch kein Arbeiter zu sehen.
u32 workerCycle(u32 tick, const sim::Building& b);

// Ziel dieses Zyklus: eines der Tiles, die der Betrieb beansprucht (sim::claimedResourceTileList), je Zyklus ein
// anderes. `scratch` ist Arbeitsspeicher des Aufrufers. false, wenn er keine Tiles hat.
bool workerTrip(const sim::World& w, sim::BuildingDefs defs, const sim::Building& b, sim::BuildingHandle h, std::vector<IVec2>& scratch,
                WorkerTrip& out);

// Wo der Arbeiter zur Phase `phase` (0..1 eines Zyklus) steht. Bis `out` geht er hin, bis `back` arbeitet er, danach
// kehrt er zurueck. Am Ziel bleibt er `reach` Tiles vor dem Spot stehen (der Baum steht vor ihm).
struct WorkerPose {
    Vec2 pos{};
    Vec2 dir{1.f, 0.f}; // Blickrichtung (normiert)
    f32 stride = 0.f;   // Phase des Geh-/Ruder-Clips: ganze Umlaeufe je Weg, also 0 beim Losgehen und beim Ankommen
    bool atSpot = false;
};
WorkerPose workerPose(const WorkerTrip& t, f32 phase, f32 out, f32 back, f32 reach, f32 stridePeriod);

} // namespace neuland
