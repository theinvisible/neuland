#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/ship.h"
#include "sim/world.h"

// Wo eine bewegte Einheit *zwischen* zwei Sim-Ticks steht. Reine Ansichtsrechnung ohne eigenen Zustand: die Sim
// bestimmt alles, `alpha` (0..1, Anteil des laufenden 10-Hz-Ticks) schiebt nur vor, damit die Bewegung bei hoher
// Bildrate glatt statt in 10-Hz-Spruengen erscheint. SDL-frei. Bis Devlog 054 lagen diese Funktionen als
// CartRenderer::position / ShipRenderer::position neben dem Sprite-Zeichencode.
namespace neuland {

// Lage eines Karrens (oder Einwohners) auf seinem Weg.
struct CartPose {
    Vec2 pos{};          // kontinuierliche Welt-Tile-Position (Fusspunkt)
    Vec2 dir{};          // Richtung des aktiven Wegsegments in Welt-Tiles, unnormiert; {0,0}, wenn er steht
    f32 travelled = 0.f; // Bogenlaenge seit Fahrtbeginn in Tiles -> Antrieb der Raeder (game/anim.h distancePhase)
};
// Position = Bogenlaenge entlang Home-Mitte -> Strassen-Mitten -> Ziel-Mitte, skaliert mit progress/total (Rueckweg
// umgekehrt), am Wegende geklemmt. false, wenn der Karren nicht unterwegs ist. Bei Pause steht `progress` still —
// und damit auch alles, was an `travelled` haengt.
bool cartPose(const sim::World& w, sim::BuildingDefs defs, const sim::Cart& c, f32 alpha, CartPose& out);

// Interpolierte Tile-Position (kontinuierlich) eines Schiffs: in Richtung des naechsten Wegpunkts weitergeschoben
// (alpha * speedQ, gekappt auf die Restdistanz).
Vec2 shipPosition(const sim::Ship& s, sim::ShipDefs defs, f32 alpha);

} // namespace neuland
