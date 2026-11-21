#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/mesh_builder.h"
#include "sim/world.h"

#include <span>

// Gelaendenetz der 3D-Szene (Devlog 052): aus dem Tile-Gitter der Sim wird ein Hoehenfeld.
// Die Sim kennt keine Hoehen — alles hier ist reine Darstellung, abgeleitet aus Terrain-Typ und Nachbarschaft,
// und deshalb eine Funktion der Welt allein (kein Zustand, kein Zufall ausser einem Hash der Tile-Koordinate).
// SDL-frei und in sim_tests geprueft.
//
// Form: jede Kachel ist ein Faecher aus vier Dreiecken um ihren Mittelpunkt. Die Hoehe einer *Ecke* haengt nur an
// den vier Kacheln, die sie teilen — Nachbarkacheln schliessen also lueckenlos an. Der Mittelpunkt ist das Mittel
// der Ecken (die Kachel ist dann nahezu eben, Ufer- und Tiefenlinien laufen gerade statt gezackt); Ausnahmen sind
// Berge (Gipfel) und Landkacheln, die fast ganz von Wasser umgeben sind (ihre Mitte bleibt trocken).
// Land liegt auf y = 0 und faellt nur an Ecken ab, die Wasser beruehren; Wasserkacheln bilden den Meeresboden,
// ueber dem eine einzige halbtransparente Wasserebene liegt (kWaterY). Fluesse sind damit Rinnen im Gelaende.
namespace anno::terrain3d {

constexpr i32 kChunk = 32;            // Kacheln je Chunk-Kante
constexpr f32 kWaterY = -0.12f;       // Hoehe der Wasserebene
constexpr f32 kShoreY = -0.17f;       // Ecke zwischen Land und Wasser: knapp unter der Wasserlinie
constexpr f32 kDryY = -0.09f;         // tiefer sinkt die Mitte einer Landkachel nie: ueber der Wasserlinie
constexpr f32 kShallowY = -0.42f;     // Boden im flachen Wasser
constexpr f32 kRiverY = -0.34f;       // Flussbett
constexpr f32 kDeepY = -0.90f;        // Boden im tiefen Wasser
constexpr f32 kSeaFloorY = -0.93f;    // grosse Bodenebene unter allem (ersetzt die Netze reiner Tiefsee)
constexpr f32 kMaxY = 3.0f;           // obere Schranke fuer alles, was im Chunk steht (Culling-Box)
constexpr u32 kSeaFloorColor = gfx::rgb3(20, 50, 90);

// Hoehen einer Kachel: Ecken in der Reihenfolge (0,0), (1,0), (1,1), (0,1) (lokal x, z) und der Mittelpunkt.
struct TileShape {
    f32 corner[4];
    f32 center;
};
TileShape tileShape(const sim::World& w, i32 tx, i32 ty);
// Hoehe im Faecher an der lokalen Stelle (lx, lz) in [0, 1]^2.
f32 heightAt(const TileShape& s, f32 lx, f32 lz);
// Gelaendehoehe an einer kontinuierlichen Welt-Tile-Position (Karren, Laeufer). Ausserhalb der Karte: Meeresboden.
f32 groundHeight(const sim::World& w, Vec2 tile);

// Wo ein Strahl (Ursprung `o`, Richtung `d`, nicht normiert, muss nach unten zeigen) zuerst auf die Welt trifft: auf
// das Gelaende oder — wo der Boden darunter liegt — auf die Wasserflaeche. Liefert die kontinuierliche
// Welt-Tile-Position; sie kann ausserhalb der Karte liegen (offenes Meer). false nur, wenn der Strahl nicht faellt.
// Das ist der Bodentreffer der Maus (Devlog 055): gegen die flache Ebene y = 0 laege er an Bergen und ueber Wasser
// sichtbar daneben.
bool rayHit(const sim::World& w, gfx::Vec3 o, gfx::Vec3 d, Vec2& out);

// Chunk (cx, cy) deckt die Kacheln [cx*kChunk, (cx+1)*kChunk) x [cy*kChunk, (cy+1)*kChunk) ab.
// Pruefsumme ueber alles, wovon sein Netz abhaengt (Terrain und Strassen, mit einer Kachel Rand) — aendert sie
// sich, muss das Netz neu gebaut werden (Wald pflanzen/roden, Strassenbau).
u64 chunkHash(const sim::World& w, i32 cx, i32 cy);
// Haengt das Netz des Chunks an `out` an: Boden, Waldbaeume, Berge, Strassen und Bruecken. Reine Tiefsee laesst
// es aus (die Bodenebene deckt sie) — ein Chunk mitten im Meer liefert ein leeres Netz.
// `trees`: Baumvarianten (Netze um den Ursprung, Fuss auf y = 0, aus models.json), die je Waldkachel gedreht,
// skaliert und leicht umgefaerbt eingebacken werden. Leer = ein schlichter Kegel je Baum.
// Texturen (Devlog 056): der Boden traegt je Ecke die Gewichte der vier Gelaende-Schichten (gfx::matSplat) — aus
// denselben vier Kacheln gemittelt wie seine Farbe, die Texturen gehen also mit der Farbe ineinander ueber.
// Strassen und Bruecken bekommen die Schichten aus `tex` (0 = keine).
struct ChunkTextures {
    u8 road = 0, bridge = 0;
};
void buildChunk(const sim::World& w, i32 cx, i32 cy, gfx::MeshBuilder& out, std::span<const gfx::MeshBuilder> trees = {}, ChunkTextures tex = {});

} // namespace anno::terrain3d
