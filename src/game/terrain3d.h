#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/mesh_builder.h"
#include "sim/world.h"

#include <span>

// Gelaendenetz der 3D-Szene (Devlog 052, Kueste seit Devlog 058): aus dem Tile-Gitter der Sim wird ein Hoehenfeld.
// Die Sim kennt keine Hoehen — alles hier ist reine Darstellung, abgeleitet aus Terrain-Typ und Nachbarschaft,
// und deshalb eine Funktion der Welt allein (kein Zustand, kein Zufall ausser einem Hash der Tile-Koordinate).
// SDL-frei und in sim_tests geprueft.
//
// Die Uferlinie folgt nicht den Kachelkanten. "Land oder Wasser" wird als Feld gelesen: 1 bzw. 0 in jeder
// Kachelmitte, dazwischen bilinear interpoliert — die Uferlinie ist die Linie, auf der dieses Feld 0.5 ist.
//   * An gerader Kueste liegt sie genau auf der Kachelkante; Aussenecken werden rund abgeschnitten, Innenecken
//     aufgefuellt, eine Treppe wird zur Schraege.
//   * Die Mitte einer Landkachel ist immer trocken, die einer Wasserkachel immer nass. Ein Fluss bleibt eine Kachel breit.
// Hoehe = Profil(Landanteil) + Relief: ab kPlateau Landanteil eben auf 0 (plus Vorberge und Berge), darunter faellt
// der Strand bis zur Wasserlinie bei 0.5, dann der Meeresboden bis zur Tiefe der Wasserkacheln — die ist genauso
// zwischen den Kachelmitten interpoliert, flach und tief gehen also weich ineinander ueber.
//
// Netz: Kacheln, deren 3x3-Umgebung nicht einheitlich ist (Land / flach / tief / Fluss gemischt), bekommen ein
// Raster aus kFine x kFine Feldern; alle anderen sind dort eben bzw. ein Faecher aus vier Dreiecken um ihre Mitte
// (Berge) und bleiben es. Jeder Punkt beider Netze ist ein Knoten eines weltweiten Rasters mit kFine Knoten je
// Kachel und haengt nur an diesem Knoten — Nachbarkacheln schliessen deshalb bitgleich aneinander an.
// Ueber allem liegt eine einzige halbtransparente Wasserebene (kWaterY).
namespace neuland::terrain3d {

constexpr i32 kChunk = 32;            // Kacheln je Chunk-Kante
constexpr i32 kFine = 4;              // Felder je Kante einer fein vernetzten Kachel (gerade: die Mitte ist ein Knoten)
constexpr f32 kWaterY = -0.12f;       // Hoehe der Wasserebene — und der Uferlinie
constexpr f32 kPlateau = 0.8f;        // Landanteil, ab dem das Land eben ist (0.5 = Uferlinie)
constexpr f32 kShallowY = -0.42f;     // Boden im flachen Wasser
constexpr f32 kRiverY = -0.34f;       // Flussbett
constexpr f32 kDeepY = -0.90f;        // Boden im tiefen Wasser
constexpr f32 kSeaFloorY = -0.93f;    // grosse Bodenebene unter allem (ersetzt die Netze reiner Tiefsee)
constexpr f32 kMaxY = 3.0f;           // obere Schranke fuer alles, was im Chunk steht (Culling-Box)
constexpr f32 kRoadLift = 0.03f;      // so weit liegt eine Strasse ueber dem Boden
constexpr f32 kBridgeY = 0.05f;       // Deck einer Bruecke
// Der Meeresboden ist ueberall derselbe helle Sand; dunkel macht ihn allein das Wasser darueber (mesh.frag schluckt
// Licht mit der Tiefe). Eine eigene dunkle Farbe fuer die Tiefsee zoege eine zweite Kante durch den Uebergang.
constexpr u32 kSeaFloorColor = gfx::rgb3(204, 194, 148);

// Die Flaeche einer Kachel, so wie sie gezeichnet wird — die eine Quelle fuer Netz (buildChunk), Fahrhoehe
// (groundHeight) und Mausstrahl (rayHit).
struct TileSurface {
    bool fine = false;
    f32 corner[4] = {0, 0, 0, 0}; // Ecken (0,0), (1,0), (1,1), (0,1) (lokal x, z)
    f32 center = 0.f;             // !fine: Mitte des Faechers
    f32 grid[(kFine + 1) * (kFine + 1)] = {}; // fine: Knoten, grid[j * (kFine + 1) + i] bei lokal (i / kFine, j / kFine)
};
TileSurface tileSurface(const sim::World& w, i32 tx, i32 ty);
// Hoehe an der lokalen Stelle (lx, lz) in [0, 1]^2 — auf den Dreiecken des Netzes, nicht auf dem glatten Feld dahinter.
f32 heightAt(const TileSurface& s, f32 lx, f32 lz);
// Welche Diagonale ein Feld des feinen Rasters teilt: true = (0,0)-(1,1). Die mit dem kleineren Hoehenunterschied,
// damit Uferlinie und Strand moeglichst wenig zacken. Netz, heightAt und rayHit fragen alle hier.
constexpr bool splitsMainDiagonal(f32 h00, f32 h10, f32 h11, f32 h01) {
    const f32 a = h00 > h11 ? h00 - h11 : h11 - h00, b = h10 > h01 ? h10 - h01 : h01 - h10;
    return a <= b;
}
// Gelaendehoehe an einer kontinuierlichen Welt-Tile-Position. Ausserhalb der Karte: Meeresboden.
f32 groundHeight(const sim::World& w, Vec2 tile);
// Hoehe, auf der Karren und Laeufer dort unterwegs sind: auf der Strasse (die nie unter Null sinkt) bzw. dem
// Brueckendeck, sonst knapp ueber dem Boden.
f32 walkHeight(const sim::World& w, Vec2 tile);

// Wo ein Strahl (Ursprung `o`, Richtung `d`, nicht normiert, muss nach unten zeigen) zuerst auf die Welt trifft: auf
// das Gelaende oder — wo der Boden darunter liegt — auf die Wasserflaeche. Liefert die kontinuierliche
// Welt-Tile-Position; sie kann ausserhalb der Karte liegen (offenes Meer). false nur, wenn der Strahl nicht faellt.
// Das ist der Bodentreffer der Maus (Devlog 055): gegen die flache Ebene y = 0 laege er an Bergen und ueber Wasser
// sichtbar daneben.
bool rayHit(const sim::World& w, gfx::Vec3 o, gfx::Vec3 d, Vec2& out);

// Chunk (cx, cy) deckt die Kacheln [cx*kChunk, (cx+1)*kChunk) x [cy*kChunk, (cy+1)*kChunk) ab.
// Pruefsumme ueber alles, wovon sein Netz abhaengt (Terrain und Strassen, mit zwei Kacheln Rand: die Form einer
// Kachel haengt an ihren Nachbarn, und ob die fein vernetzt sind, an deren Nachbarn) — aendert sie sich, muss das
// Netz neu gebaut werden (Wald pflanzen/roden, Strassenbau).
u64 chunkHash(const sim::World& w, i32 cx, i32 cy);
// Haengt das Netz des Chunks an `out` an: Boden, Waldbaeume, Berge, Strassen und Bruecken. Tiefsee ohne Kueste in
// der Naehe laesst es aus (die Bodenebene deckt sie) — ein Chunk mitten im Meer liefert ein leeres Netz.
// `trees`: Baumvarianten (Netze um den Ursprung, Fuss auf y = 0, aus models.json), die je Waldkachel gedreht,
// skaliert und leicht umgefaerbt eingebacken werden. Leer = ein schlichter Kegel je Baum.
// Texturen (Devlog 056): der Boden traegt je Ecke die Gewichte der vier Gelaende-Schichten (gfx::matSplat) — aus
// denselben vier Kacheln gemittelt wie seine Farbe, die Texturen gehen also mit der Farbe ineinander ueber.
// Strassen und Bruecken bekommen die Schichten aus `tex` (0 = keine).
struct ChunkTextures {
    u8 road = 0, bridge = 0;
};
void buildChunk(const sim::World& w, i32 cx, i32 cy, gfx::MeshBuilder& out, std::span<const gfx::MeshBuilder> trees = {}, ChunkTextures tex = {});

} // namespace neuland::terrain3d
