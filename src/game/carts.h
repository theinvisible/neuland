#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/anim.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <vector>

namespace anno {

// Zeichnet die Sim-Karren (sim::World::carts): Position = Bogenlaenge entlang Home-Mitte -> Strassen-Mitten ->
// Ziel-Mitte, skaliert mit progress/total (Rueckweg umgekehrt). Kein eigener Zustand — die Sim bestimmt alles.
// `alpha` (0..1, Anteil des laufenden 10-Hz-Ticks) schiebt den Fortschritt um alpha*cartSpeed vor, damit die
// Bewegung bei hoher Framerate glatt statt in 10-Hz-Spruengen erscheint (am Wegende geclampt).
//
// Seit Devlog 045 haben Karren und Laeufer vier Blickrichtungen und eine Bildfolge. Beides faellt aus derselben
// Positionsrechnung ab und braucht keinen Zustand: die Richtung ist die des aktiven Wegsegments, das Bild
// ergibt sich aus der zurueckgelegten Strecke. Bei Pause steht `progress` still — und damit auch die Animation,
// ganz ohne Sonderfall.
class CartRenderer {
public:
    // Eine Bildfolge je View-Richtung (gfx::ViewRot::heading4). Muster: ShipRenderer::Sprites.
    struct Clips {
        gfx::AnimClip dir[4];
        f32 tilesPerCycle = 1.f; // Strecke, nach der die Bildfolge einmal durch ist
        bool valid() const { return dir[0].valid(); }
    };
    struct Sprites {
        Clips cart;   // Hub- und Verarbeiter-Karren
        Clips walker; // Einwohner (Karren von Wohnhaeusern); ungueltig -> es wird der Karren gezeichnet
    };

    // Lage eines Karrens auf seinem Weg. `dir` ist unnormiert und {0,0}, wenn er steht.
    struct Pose {
        Vec2 pos{};          // kontinuierliche Welt-Tile-Position (Fusspunkt)
        Vec2 dir{};          // Richtung des aktiven Segments in Welt-Tiles
        f32 travelled = 0.f; // Bogenlaenge seit Fahrtbeginn in Tiles -> Antrieb der Bildfolge
    };

    // `visible` = sichtbarer Kachelbereich in *Welt*-Tiles; alles ausserhalb wird vor der Positionsrechnung verworfen.
    // `view` = Kartendrehung (Devlog 034): Positionen werden erst fuer Projektion und Tiefe in View-Tiles gedreht,
    // die Blickrichtung laeuft ueber ViewRot::heading4 — der Sim-Zustand bleibt unangetastet.
    void draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, const Sprites& sp, const gfx::Camera& cam, Vec2 org,
              gfx::ViewRot view, const sim::World& w, sim::BuildingDefs defs, f32 alpha, IRect visible) const;

    // Lage eines Karrens (fuer Tests/Panel), false wenn er nicht unterwegs ist.
    static bool position(const sim::World& w, sim::BuildingDefs defs, const sim::Cart& c, f32 alpha, Pose& out);
};

} // namespace anno
