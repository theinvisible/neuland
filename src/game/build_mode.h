#pragma once
#include "core/math.h"
#include "game/anim.h"
#include "core/types.h"
#include "gfx/iso.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/snapshot.h"
#include "sim/world.h"

#include <optional>
#include <vector>

namespace anno {

namespace data { class Defs; }

// Sichtbare Drehstufen eines Gebaeude-Defs (M23.5). 1 = richtungslos (Strasse, Feld) — drehen waere ein
// Nullbild. 4 = es gibt gezeichnete Ansichten (`_r1.._r3.svg`, gfx::RotatedSprite::drawnViews) **oder** der
// Footprint ist nicht quadratisch, weil die Drehung dann die belegte Flaeche aendert (Werft 3x2 <-> 2x3).
// Sonst 2: ohne gezeichnete Ansichten liefert der Rueckfall bei 180 Grad wieder das Basis-Sprite, ein
// 4er-Zyklus zeigte also zweimal "nichts passiert". Zwei Stufen sind Basis und Spiegelung — beide sichtbar.
constexpr u8 buildRotSteps(bool drawnViews, IVec2 fp, bool directionless) {
    return directionless ? u8{1} : ((drawnViews || fp.x != fp.y) ? u8{4} : u8{2});
}

// Bau-Interaktion: Auswahl im Baumenue, Ghost unter der Maus (gruen/rot), Strassen-Drag (L-Linie), Felder/Wald
// als Mal-Drag (alle ueberfahrenen Tiles), Roden (Wald -> Gras, Mal-Drag), Abriss. Veraendert die Welt nie direkt — erzeugt nur sim::Commands.
class BuildMode {
public:
    enum class Mode { None, Place, Demolish, Plant, Clear, Found }; // Plant = Wald pflanzen · Clear = Roden · Found = Kontor gruenden (Schiff)

    struct Sprites {
        const std::vector<gfx::RotatedSprite>* buildings = nullptr; // Index = Def-Index, vier Blickvarianten (Kartendrehung)
        const std::vector<BuildingOverlay>* overlays = nullptr;     // Index = Def-Index, animierte Anbauten (Devlog 045)
        gfx::SpriteId cursor = gfx::kInvalidSprite;                 // ui/tile_cursor
    };

    void select(u16 def);
    // Gebaeude drehen (M23.5). `steps` aus buildRotSteps — bei 2 pendelt es zwischen 0 und 1, nicht 0 und 2:
    // rot 2 waere ohne gezeichnete Ansichten wieder das Basis-Sprite. Reine Arithmetik und deshalb hier im
    // Header — so prueft sim_tests den Zyklus, ohne den Renderpfad dazuzulinken.
    void rotate(int delta, u8 steps) {
        if (steps <= 1) return;
        const int n = steps;
        rot_ = static_cast<u8>(((rot_ + delta) % n + n) % n);
    }
    // Nach einem Def-Wechsel: die stehengebliebene Drehung auf den Zyklus des neuen Defs holen.
    void clampRot(u8 steps) { rot_ = steps <= 1 ? u8{0} : static_cast<u8>(rot_ % steps); }
    u8 rot() const { return rot_; }
    void demolishMode();
    void plantMode();
    void clearMode(); // Roden: Wald -> Gras im eigenen Baugebiet, Mal-Drag wie Plant (Devlog 027)
    // Kontor gruenden: Ghost = Kontor-Def, Gueltigkeit ueber sim::canFoundKontor fuer Schiff `ship` (Nr. + 1).
    void foundMode(u16 kontorDef, u16 ship);
    u16 foundShip() const { return ship_; }
    void cancel();
    // Laufenden Drag (Strasse, Felder, Wald, Roden) verwerfen, der Modus bleibt: Loslassen ueber dem HUD setzt nichts.
    void abortDrag();
    bool dragging() const { return dragStart_.has_value(); }
    Mode mode() const { return mode_; }
    bool active() const { return mode_ != Mode::None; }
    u16 selectedDef() const { return def_; }

    // `tile` = Boden-Raute unter der Maus, (-1,-1) = ausserhalb der Karte. `building` = Ursprungs-Tile des
    // Gebaeudes, dessen *Sprite* unter der Maus liegt (Devlog 038), (-1,-1) = keins — nur der Abriss nutzt es:
    // gebaut wird auf den Boden, abgerissen wird, was man sieht.
    void hover(IVec2 tile, IVec2 building = {-1, -1});
    void leftDown(IVec2 tile, sim::BuildingDefs defs);
    void leftUp(IVec2 tile, IVec2 building, const sim::Snapshot& snap, sim::BuildingDefs defs, std::vector<sim::Command>& out);

    // Was der Ghost gerade zeigt, unabhaengig davon, *wie* es gezeichnet wird — die eine Quelle fuer den Sprite-Ghost
    // (drawGhost) und den 3D-Pfad (Devlog 052). Tiles sind Welt-Tiles; Def und Drehung stehen in selectedDef()/rot().
    struct GhostItem {
        enum class Kind : u8 {
            Cursor,    // Markierung auf einem Tile (Abriss, Pflanzen, Roden)
            Tile,      // das gewaehlte 1x1-Def auf einem Tile (Strasse, Feld — auch entlang eines Drags)
            Footprint, // das gewaehlte Def mit ganzem Footprint, `tile` = Ursprung
        };
        enum class Tone : u8 { Ok, Bad, Blocked }; // Blocked = unzerstoerbar (grau)
        Kind kind = Kind::Cursor;
        Tone tone = Tone::Ok;
        IVec2 tile{};
    };
    void describeGhost(const sim::Snapshot& snap, const sim::SimDefs& sd, u8 player, std::vector<GhostItem>& out) const;

    // Ghost / Abriss-Markierung in den Batch zeichnen (nach Terrain und Gebaeuden). `sd` fuer Mode::Found (Schiffe/Nav).
    // `view` = Kartendrehung: hover_/Drag-Tiles sind Welt-Tiles, gezeichnet wird in View-Tiles (Devlog 034).
    void drawGhost(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, const gfx::Camera& cam, Vec2 org, gfx::ViewRot view,
                   const sim::Snapshot& snap, const sim::SimDefs& sd, const Sprites& sprites, u8 player) const;


    // Reihenfolge der baubaren Defs im Menue (Kategorie, dann Def-Index) — fuer Hotkeys 1..9.
    static std::vector<u16> menuOrder(const data::Defs& defs);

private:
    void updateDragLine(IVec2 to);
    void addPaintTile(IVec2 t);
    bool paintDrag(sim::BuildingDefs defs) const; // Mal-Drag statt L-Linie (Felder, Wald pflanzen, Roden)

    Mode mode_ = Mode::None;
    u16 def_ = 0;
    u8 rot_ = 0; // Drehung des Ghosts 0..3; bleibt ueber select() hinweg stehen (Haeuserzeile in einer Ausrichtung)
    u16 ship_ = 0; // Mode::Found: Schiff, das das Kontor gruendet
    IVec2 hover_{-1, -1};
    IVec2 hoverBuilding_{-1, -1}; // Sprite-Treffer unter der Maus (Abriss-Markierung)
    std::optional<IVec2> dragStart_; // Strassen (L-Linie), Felder/Wald (Malen)
    std::vector<IVec2> dragTiles_;
    bool paint_ = false;             // aktueller Drag ist Malen (Felder/Wald) statt L-Linie
};

} // namespace anno
