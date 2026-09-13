#pragma once
#include "core/types.h"
#include "gfx/anim.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <cmath>

// Antriebe der Sprite-Animation (Devlog 045): woher die Phase 0..1 eines Clips kommt.
//
// Kein Zustand, nirgends. Das ist der Kern des Entwurfs und der Grund, warum Animationen den Determinismus
// nicht anfassen koennen: jede Phase ist eine *Funktion* des Snapshots (bzw. der Echtzeituhr), keine Variable,
// die jemand fortschreibt. Damit gibt es kein Zuruecksetzen beim Laden, keine Handle-Wiederverwendung, keinen
// Sonderfall bei --skip und keinen Eintrag im worldHash oder im Speicherformat.
namespace anno {

enum class AnimDrive : u8 {
    Work,     // Produktionsfortschritt des Gebaeudes (Muehlenfluegel, Saegeblatt)
    Distance, // zurueckgelegte Strecke einer Einheit (Karrenrad, Schrittfolge)
    Time,     // freilaufende Echtzeit mit Versatz je Objekt (Rauch, Flagge)
};

// Arbeitsphase aus dem Produktionsfortschritt. Die Sim zaehlt bereits: production.cpp rechnet je Tick
// `b.progress += b.efficiency` gegen `cycleTicks * kProgressScale` und macht in jedem Fehlerfall `continue`
// *vor* der Addition. Damit steht der Zaehler still, sobald nicht gearbeitet wird, skaliert mit der Effizienz,
// friert bei Pause ein und laeuft bei Tempo 4 vierfach — genau das Verhalten, das die Fluegel brauchen.
//
// `cycles` = Animationsumlaeufe je Produktionszyklus. Ganzzahlig gewaehlt ist der Sprung am Zyklusende
// (progress faellt auf 0) per Konstruktion nahtlos. `alpha` glaettet innerhalb des 10-Hz-Ticks.
inline f32 workPhase(const sim::Building& b, i32 cycleTicks, f32 cycles, f32 alpha) {
    const f32 goal = static_cast<f32>(cycleTicks) * static_cast<f32>(sim::kProgressScale);
    if (!(goal > 0.f)) return 0.f;
    const bool working = b.status == sim::WorkStatus::Working;
    const f32 p = static_cast<f32>(b.progress) + (working ? alpha * static_cast<f32>(b.efficiency) : 0.f);
    return gfx::animPhase(p * cycles, goal);
}

// Wegphase einer Einheit: `tilesPerCycle` ist die Strecke, nach der die Bildfolge einmal durch ist. Stetig in
// der Geschwindigkeit und bildratenunabhaengig — und weil die Strecke aus Cart::progress stammt, steht die
// Animation bei Pause automatisch still.
inline f32 distancePhase(f32 travelledTiles, f32 tilesPerCycle) { return gfx::animPhase(travelledTiles, tilesPerCycle); }

// Freilaufende Phase mit Versatz je Objekt, damit nicht alle Schornsteine im Gleichtakt rauchen. Der Versatz
// ist der goldene Schnitt, der streut auch bei wenigen Objekten gut. Muster: der Status-Icon-Bob in game.cpp.
inline f32 timePhase(f64 realTime, f32 seconds, usize index) {
    if (!(seconds > 0.f)) return 0.f;
    const f64 t = realTime / static_cast<f64>(seconds) + 0.6180339887498949 * static_cast<f64>(index);
    return gfx::animPhase(static_cast<f32>(t - std::floor(t)), 1.f);
}

// Eine aufgeloeste Bildfolge samt Antrieb — das, was aus einer data::AnimClipDef plus den gefundenen
// Sprite-Dateien wird. Game::init baut sie, der Renderer liest sie.
struct AnimBinding {
    gfx::AnimClip clip;
    AnimDrive drive = AnimDrive::Work;
    f32 cycles = 1.f; // Work: Umlaeufe je Produktionszyklus
    f32 period = 1.f; // Distance: Tiles je Umlauf · Time: Sekunden je Umlauf
    bool valid() const { return clip.valid(); }
};

// Ein animierter Anbau ueber einem Gebaeude (Muehlenfluegel heute; Rauch, Saegeblatt, Flagge spaeter).
struct BuildingOverlay : AnimBinding {
    gfx::AnimAnchor anchor;
};

// Phase eines Gebaeude-Clips nach seinem Antrieb. `index` streut den Time-Antrieb, `alpha` glaettet Work.
inline f32 buildingPhase(const AnimBinding& a, const sim::Building& b, const sim::BuildingDef& d, usize index, f32 alpha,
                         f64 realTime) {
    switch (a.drive) {
    case AnimDrive::Work: return workPhase(b, d.production.cycleTicks, a.cycles, alpha);
    case AnimDrive::Time: return timePhase(realTime, a.period, index);
    case AnimDrive::Distance: break; // ergibt fuer ein Gebaeude keinen Sinn: es bewegt sich nicht
    }
    return 0.f;
}

// Bild eines Gebaeude-Clips. Ein ungueltiger Clip liefert 0 — der Aufrufer nimmt dann sein Basis-Sprite.
inline u32 buildingFrameOf(const AnimBinding& a, const sim::Building& b, const sim::BuildingDef& d, usize index, f32 alpha,
                           f64 realTime) {
    return a.valid() ? gfx::animFrameAt(a.clip.count(), buildingPhase(a, b, d, index, alpha, realTime)) : 0u;
}

} // namespace anno
