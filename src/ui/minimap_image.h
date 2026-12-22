#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/world.h"

#include <vector>

// Minimap-Basisbild als Klassen je Bildpunkt (M18.2) — SDL-frei, in sim_tests mitkompiliert (Muster ui/info_model.cpp).
//
// Bis M17 war die Minimap 1 Pixel je Tile und fiel ueber 256 Tiles still aus (game/minimap.cpp). Jetzt wird die Karte
// auf hoechstens `texSize` Bildpunkte je Achse heruntergerechnet: ein Bildpunkt fasst einen Block von block x block
// Tiles. Statt Punktabtastung oder reiner Mehrheit gilt eine **zweistufige Dominanzregel**, damit schmale Inseln
// und einzelne Gebaeude nicht verschwinden (ein 1-Tile-Landstreifen verloere die Mehrheitswahl im 4x4-Block 1:15):
//   (1) Ist im Block etwas gebaut, gewinnt das Gebaute — Prioritaet Kontor > Gebaeude > Strasse > Feld.
//   (2) Sonst die haeufigste **Land**klasse; Gleichstand River > Mountain > Forest > Grass > Beach (ein
//       Flusstile im Block bleibt sichtbar, Devlog 029).
//   (3) Sonst die haeufigste Wasserklasse; Gleichstand Water (Flachwasser) vor DeepWater.
// Bei block == 1 ist das Ergebnis bitgleich zur alten Direktabtastung (ein Tile hat genau eine Klasse).
namespace neuland::ui {

// Reihenfolge = Prioritaet innerhalb ihrer Stufe (aufsteigend), Terrain-Klassen in sim::Terrain-Reihenfolge.
enum class MinimapClass : u8 { DeepWater, Water, Beach, Grass, Forest, Mountain, River, Field, Road, Building, Kontor, Count };

struct MinimapImage {
    IVec2 size{};                   // Bildpunkte
    i32 block = 1;                  // Tiles je Bildpunkt und Achse
    std::vector<MinimapClass> cls;  // size.x * size.y, zeilenweise
    std::vector<u8> warm;           // same layout: 1 = land of a warm island (Devlog 104); empty = none
};

struct MinimapRgb { u8 r, g, b; };
// Farbe einer Klasse (die Werte aus game/minimap.cpp vor M18).
// `warm`: beach, grass, forest and mountains in the parched colours of the warm islands (Devlog 104).
MinimapRgb minimapColor(MinimapClass c, bool warm = false);

// Tiles je Bildpunkt, damit die Karte in texSize x texSize passt: ceil(max(size) / texSize), mindestens 1.
i32 minimapBlock(IVec2 worldSize, i32 texSize = 256);
// Klasse eines einzelnen Tiles (Stufe 1 fuer bebaute Tiles, sonst Terrain).
MinimapClass minimapTileClass(const sim::World& w, sim::BuildingDefs bd, i32 x, i32 y);
// Bild aus der Welt: `out.cls` wird wiederverwendet (assign), keine Neuanlage je Aufruf.
// `warmGoods` (data::Defs::warmGoods): islands with one of these fertilities are warm. It does not influence the classes.
void minimapClasses(const sim::World& w, sim::BuildingDefs bd, i32 block, MinimapImage& out, u32 warmGoods = 0);
// RGBA8 (deckend, Alpha 255), Zeilen ohne Padding; `rgba` wird auf size.x * size.y * 4 gebracht.
void minimapPaint(const MinimapImage& img, std::vector<u8>& rgba);

} // namespace neuland::ui
