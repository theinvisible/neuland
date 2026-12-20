#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/snapshot.h"
#include "sim/world.h"

#include <optional>
#include <vector>

namespace neuland {

namespace data { class Defs; }

// Sichtbare Drehstufen eines Gebaeude-Defs (M23.5). 1 = richtungslos (Strasse, Feld) — drehen waere ein
// Nullbild. 4 = jede Vierteldrehung sieht anders aus (`distinctViews`) **oder** der Footprint ist nicht
// quadratisch, weil die Drehung dann die belegte Flaeche aendert (Werft 3x2 <-> 2x3). Sonst 2.
// Seit Devlog 054 ist `distinctViews` immer wahr: ein 3D-Modell zeigt aus jeder Richtung eine andere Seite. Der
// Fall 2 stammt aus der Zeit der Sprites (ohne gezeichnete Drehvarianten gab es nur Basis und Spiegelung) und
// bleibt als Regel stehen, falls es je wieder ein drehsymmetrisches Modell gibt.
constexpr u8 buildRotSteps(bool distinctViews, IVec2 fp, bool directionless) {
    return directionless ? u8{1} : ((distinctViews || fp.x != fp.y) ? u8{4} : u8{2});
}

// Bau-Interaktion: Auswahl im Baumenue, Ghost unter der Maus (gruen/rot), Strassen-Drag (L-Linie), Felder/Wald
// als Mal-Drag (alle ueberfahrenen Tiles), Roden (Wald -> Gras, Mal-Drag), Abriss. Veraendert die Welt nie direkt — erzeugt nur sim::Commands.
class BuildMode {
public:
    enum class Mode { None, Place, Demolish, Plant, Clear, Found }; // Plant = Wald pflanzen · Clear = Roden · Found = Kontor gruenden (Schiff)

    void select(u16 def);
    // Gebaeude drehen (M23.5). `steps` aus buildRotSteps — bei 2 pendelt es zwischen 0 und 1, nicht 0 und 2.
    // Reine Arithmetik und deshalb hier im Header — so prueft sim_tests den Zyklus, ohne den Renderpfad
    // dazuzulinken.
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

    // `tile` = Bodenkachel unter der Maus, (-1,-1) = ausserhalb der Karte. `building` = Ursprungs-Tile des
    // Gebaeudes, dessen *Modell* unter der Maus liegt (Devlog 038), (-1,-1) = keins — nur der Abriss nutzt es:
    // gebaut wird auf den Boden, abgerissen wird, was man sieht.
    void hover(IVec2 tile, IVec2 building = {-1, -1});
    void leftDown(IVec2 tile, sim::BuildingDefs defs);
    void leftUp(IVec2 tile, IVec2 building, const sim::Snapshot& snap, sim::BuildingDefs defs, std::vector<sim::Command>& out);

    // Was der Ghost gerade zeigt, unabhaengig davon, *wie* es gezeichnet wird (Game::prepareWorld3d macht daraus
    // eingefaerbte Modelle und Kachelflaechen). Tiles sind Welt-Tiles; Def und Drehung stehen in selectedDef()/rot().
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

    // The build menu (Devlog 098): per group of Defs::menuGroups() the buildable defs without fields, by category, then by def
    // index. Keys 1..9 pick from the open group.
    static std::vector<std::vector<u16>> menuGroups(const data::Defs& defs);
    // The field laid out for a farm (BuildingDef::fieldFor), -1 = none.
    static i32 fieldOf(sim::BuildingDefs defs, u16 farm);

private:
    void updateDragLine(IVec2 to);
    void addPaintTile(IVec2 t);
    bool paintDrag(sim::BuildingDefs defs) const; // Mal-Drag statt L-Linie (Felder, Wald pflanzen, Roden)

    Mode mode_ = Mode::None;
    u16 def_ = 0;
    u8 rot_ = 0; // Drehung des Ghosts 0..3; bleibt ueber select() hinweg stehen (Haeuserzeile in einer Ausrichtung)
    u16 ship_ = 0; // Mode::Found: Schiff, das das Kontor gruendet
    IVec2 hover_{-1, -1};
    IVec2 hoverBuilding_{-1, -1}; // Gebaeude unter der Maus (Abriss-Markierung)
    std::optional<IVec2> dragStart_; // Strassen (L-Linie), Felder/Wald (Malen)
    std::vector<IVec2> dragTiles_;
    bool paint_ = false;             // aktueller Drag ist Malen (Felder/Wald) statt L-Linie
};

} // namespace neuland
