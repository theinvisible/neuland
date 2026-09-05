#pragma once
#include "core/math.h"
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

// Bau-Interaktion: Auswahl im Baumenue, Ghost unter der Maus (gruen/rot), Strassen-Drag (L-Linie), Felder/Wald
// als Mal-Drag (alle ueberfahrenen Tiles), Roden (Wald -> Gras, Mal-Drag), Abriss. Veraendert die Welt nie direkt — erzeugt nur sim::Commands.
class BuildMode {
public:
    enum class Mode { None, Place, Demolish, Plant, Clear, Found }; // Plant = Wald pflanzen · Clear = Roden · Found = Kontor gruenden (Schiff)

    struct Sprites {
        const std::vector<gfx::RotatedSprite>* buildings = nullptr; // Index = Def-Index, vier Blickvarianten (Kartendrehung)
        gfx::SpriteId cursor = gfx::kInvalidSprite;                 // ui/tile_cursor
    };

    void select(u16 def);
    void demolishMode();
    void plantMode();
    void clearMode(); // Roden: Wald -> Gras im eigenen Baugebiet, Mal-Drag wie Plant (Devlog 027)
    // Kontor gruenden: Ghost = Kontor-Def, Gueltigkeit ueber sim::canFoundKontor fuer Schiff `ship` (Nr. + 1).
    void foundMode(u16 kontorDef, u16 ship);
    u16 foundShip() const { return ship_; }
    void cancel();
    Mode mode() const { return mode_; }
    bool active() const { return mode_ != Mode::None; }
    u16 selectedDef() const { return def_; }

    void hover(IVec2 tile); // (-1,-1) = ausserhalb der Karte
    void leftDown(IVec2 tile, sim::BuildingDefs defs);
    void leftUp(IVec2 tile, const sim::Snapshot& snap, sim::BuildingDefs defs, std::vector<sim::Command>& out);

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
    u16 ship_ = 0; // Mode::Found: Schiff, das das Kontor gruendet
    IVec2 hover_{-1, -1};
    std::optional<IVec2> dragStart_; // Strassen (L-Linie), Felder/Wald (Malen)
    std::vector<IVec2> dragTiles_;
    bool paint_ = false;             // aktueller Drag ist Malen (Felder/Wald) statt L-Linie
};

} // namespace anno
