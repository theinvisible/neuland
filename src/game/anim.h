#pragma once
#include "core/types.h"
#include "data/anim_defs.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <cmath>

// Antriebe der Animation (Devlog 045, seit Devlog 053 fuer die Rotoren der 3D-Modelle): woher die Phase 0..1
// einer Drehung kommt.
//
// Kein Zustand, nirgends. Das ist der Kern des Entwurfs und der Grund, warum Animationen den Determinismus
// nicht anfassen koennen: jede Phase ist eine *Funktion* des Snapshots (bzw. der Echtzeituhr), keine Variable,
// die jemand fortschreibt. Damit gibt es kein Zuruecksetzen beim Laden, keine Handle-Wiederverwendung, keinen
// Sonderfall bei --skip und keinen Eintrag im worldHash oder im Speicherformat.
namespace neuland {

// Phase 0..1 aus einem fortlaufenden Wert (Sekunden, Tiles, Fortschritt) und einer Periode.
// Nur inline, nicht constexpr: std::floor ist erst in C++23 constexpr.
inline f32 animPhase(f32 value, f32 period) {
    if (!(period > 0.f)) return 0.f; // auch NaN faellt hierher
    const f32 t = value / period;
    const f32 f = t - std::floor(t);
    return f < 0.f || f >= 1.f ? 0.f : f; // floor() rettet negative Werte, der Clamp die Rundung bei |t| gross
}

// Arbeitsphase aus dem Produktionsfortschritt. Die Sim zaehlt bereits: production.cpp rechnet je Tick
// `b.progress += b.efficiency` gegen `cycleTicks * kProgressScale` und macht in jedem Fehlerfall `continue`
// *vor* der Addition. Damit steht der Zaehler still, sobald nicht gearbeitet wird, skaliert mit der Effizienz,
// friert bei Pause ein und laeuft bei Tempo 4 vierfach — genau das Verhalten, das die Fluegel brauchen.
//
// `cycles` = Umlaeufe je Produktionszyklus. Ganzzahlig gewaehlt ist der Sprung am Zyklusende
// (progress faellt auf 0) per Konstruktion nahtlos. `alpha` glaettet innerhalb des 10-Hz-Ticks.
inline f32 workPhase(const sim::Building& b, i32 cycleTicks, f32 cycles, f32 alpha) {
    const f32 goal = static_cast<f32>(cycleTicks) * static_cast<f32>(sim::kProgressScale);
    if (!(goal > 0.f)) return 0.f;
    const bool working = b.status == sim::WorkStatus::Working;
    const f32 p = static_cast<f32>(b.progress) + (working ? alpha * static_cast<f32>(b.efficiency) : 0.f);
    return animPhase(p * cycles, goal);
}

// Wegphase einer Einheit: `tilesPerCycle` ist die Strecke, nach der ein Umlauf durch ist. Stetig in
// der Geschwindigkeit und bildratenunabhaengig — und weil die Strecke aus Cart::progress stammt, steht die
// Animation bei Pause automatisch still.
inline f32 distancePhase(f32 travelledTiles, f32 tilesPerCycle) { return animPhase(travelledTiles, tilesPerCycle); }

// Freilaufende Phase mit Versatz je Objekt, damit nicht alles im Gleichtakt laeuft. Der Versatz
// ist der goldene Schnitt, der streut auch bei wenigen Objekten gut.
inline f32 timePhase(f64 realTime, f32 seconds, usize index) {
    if (!(seconds > 0.f)) return 0.f;
    const f64 t = realTime / static_cast<f64>(seconds) + 0.6180339887498949 * static_cast<f64>(index);
    return animPhase(static_cast<f32>(t - std::floor(t)), 1.f);
}

// The same, but ahead by a fixed share per tile in place of the random start (data::ModelClip::sweep): the motion runs across
// neighbouring tiles as one wave.
inline f32 sweepPhase(f64 realTime, f32 seconds, IVec2 tile, const f32 (&sweep)[2]) {
    if (!(seconds > 0.f)) return 0.f;
    const f64 t = realTime / static_cast<f64>(seconds) + static_cast<f64>(sweep[0]) * tile.x + static_cast<f64>(sweep[1]) * tile.y;
    return animPhase(static_cast<f32>(t - std::floor(t)), 1.f);
}

// Phase eines Gebaeude-Rotors nach seinem Antrieb. `index` streut den Time-Antrieb, `alpha` glaettet Work.
inline f32 buildingPhase(data::AnimDriveDef drive, f32 cycles, f32 period, const sim::Building& b, const sim::BuildingDef& d, usize index,
                         f32 alpha, f64 realTime) {
    switch (drive) {
    case data::AnimDriveDef::Work: return workPhase(b, d.production.cycleTicks, cycles, alpha);
    case data::AnimDriveDef::Time: return timePhase(realTime, period, index);
    case data::AnimDriveDef::Distance: break; // ergibt fuer ein Gebaeude keinen Sinn: es bewegt sich nicht
    }
    return 0.f;
}

} // namespace neuland
