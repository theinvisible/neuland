#pragma once
#include "core/types.h"
#include "sim/population.h"
#include "sim/world.h"

#include <span>
#include <vector>

// Partie-Setup (M20): **eine** Startsequenz fuer Spiel (SimHost::reset), sim_headless und Tests. Vorher stand sie
// dreimal da — mit gegenlaeufiger Reihenfolge von Startschiff und Gegnern, was nur deshalb nicht auffiel, weil
// die KI kein Schiff hatte. Sobald mehrere Parteien Schiffe bekommen, entscheidet die Reihenfolge ueber
// Schiffsnummern und damit ueber den Hash: hier steht sie genau einmal.
namespace anno::sim {

struct OpponentSetup {
    u8 island = 0;       // Island::id, 0 = ungueltig (uebersprungen)
    AiProfile profile{}; // Stufen je Achse; Default = normal
};

struct MatchSetup {
    u8 humanIsland = 1;
    u8 humanPlayer = 1;
    std::vector<OpponentSetup> opponents; // leer = keine Gegner; Reihenfolge egal (wird nach Insel sortiert)
    // Startpaket je Partei, kommt beim Startkontor ins Lager der Startinsel. Leer = PopulationDef::startStock;
    // eine Karte darf es ueberschreiben (MapGenConfig::startStock) — fuer alle Parteien gleich.
    std::vector<GoodAmount> startStock;
    bool ships = true;   // Startschiffe ueberhaupt (false: alte Tests ohne ShipDefs)
    bool aiShips = true; // Startschiff auch fuer die KI-Parteien (M20: ja, wie der Mensch)
    u16 shipDef = 0;     // Index in den ShipDefs
};

// Die Default-Partie: Mensch auf Insel 1, ein Gegner je Insel aus ai.json `opponents` mit dem Preset "normal"
// (oder ohne Gegner, wenn `ai` false ist bzw. keine KI-Def geladen wurde). `mapStock` = MapGenConfig::startStock.
MatchSetup defaultMatch(const SimDefs& d, bool ai, std::span<const GoodAmount> mapStock = {});

// Nach generateWorld + initEconomy: Kontor + Anleger + Startpaket + Startschiff (Schiff Nr. 1) des Menschen, dann je
// Gegner — Insel-ID aufsteigend — Partei (erster freier Slot), Profil, Startpaket, Kontor + Anleger, Schiff.
// Ungueltige, doppelte oder schon besiedelte Inseln werden mit Warnung uebersprungen; scheitert das Kontor,
// wird die Partei zurueckgerollt. Rueckgabe: Zahl der aufgesetzten Gegner, -1 wenn der Mensch kein Kontor bekam.
int setupMatch(World& w, const SimDefs& d, const MatchSetup& m, u16 kontorDef, u16 pierDef);

// Heimatinsel einer Partei: die erste Insel (ID aufsteigend) mit eigenem Kontor, 0 = keine.
u8 homeIslandOf(const World& w, u8 player);

// Startpaket ins Lager buchen (ueberschreibt die Bestaende der genannten Waren).
void giveStartStock(World& w, u8 island, u8 player, std::span<const GoodAmount> stock);

} // namespace anno::sim
