#pragma once
#include "core/types.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/world.h"

// Pull-Logistik: Karren (World::carts, Sim-Zustand) holen Waren ab, nichts wird "geliefert".
//
//  Hub-Karren (Kontor/Markthaus, BuildingDef::carts): waehlt unter den Betrieben derselben Insel im Hub-Radius
//    mit Strassenzugang den mit dem groessten verfuegbaren Ausgangspuffer (outStock - outReserved; Tie: kleinster
//    Handle), sofern das Insel-Lager fuer diese Ware noch Platz hat. Verarbeiter haben Vorrang: erreicht ein
//    Verarbeiter dieser Ware den Betrieb direkt per Strasse (im eigenen fetchRadius), holt der Hub dort erst ab,
//    wenn der Puffer des Betriebs voll ist. Reserviert min(verfuegbar, cartCapacity),
//    faehrt den Strassenpfad hin (roadPath), laedt, faehrt zurueck, legt ins Insel-Lager. Was nicht mehr hineinpasst
//    (Lager inzwischen voll), verfaellt — ein wartender Karren wuerde die ganze Abholung der Insel blockieren.
//  Verarbeiter-Karren (production.inputs nicht leer): fuer den Input-Slot mit dem niedrigsten Fuellstand
//    (< inputBuffer) sucht er einen Produzenten dieser Ware im fetchRadius (Strassenzugang, verfuegbar > 0),
//    ersatzweise einen aktiven Hub im Hub-Radius mit Bestand im Insel-Lager (kein Reservieren, geladen wird bei
//    Ankunft). Geladen wird hoechstens, was noch in den Puffer passt (Devlog 040) — sonst stuenden nach 5 + 4 am
//    Ende 9 in einem Puffer, der 6 fasst. Ankunft zu Hause: inStock[slot] += Menge.
//  Einwohner (Haus mit BuildingDef::residence, carts 1): wie ein Verarbeiter-Karren, aber Slots = Beduerfnisse der
//    Stufe (PopulationDef) und Quelle **nur** ein aktiver Hub im Radius mit Bestand einer der Alternativ-Waren;
//    Kapazitaet/Tempo = walkerCapacity/walkerSpeed (in cartCapacity/cartSpeed des Haus-Defs).
//  Idle-Karren suchen nur alle retryTicks Ticks (gestaffelt nach Karren-Index) — BFS nur bei echtem Dispatch.
//  Fahrzeit: progress += cartSpeed pro Tick, Weglaenge (path.size()+1)*100. Alles Integer, deterministisch.
//  Quelle waehrend der Fahrt abgerissen/ersetzt (alive/sourceOrigin/Ware) -> Karren faehrt leer zurueck.
namespace anno::sim {

// Ein Logistik-Schritt; erwartet `s.roads` (Reach + hubActive) und `s.capacity` aus produce() desselben Ticks.
void runCarts(World& w, const SimDefs& defs, ProduceScratch& s);

const char* cartStateName(CartState s);

// Nur fuer sim_tests (M18.4): die Auswahlfunktionen gegen ein Orakel (den alten linearen Vollscan) pruefen.
// Kein oeffentlicher Vertrag — Signaturen folgen logistics.cpp.
namespace logistics_detail {
BuildingHandle pickProducer(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home,
                            i32 radius, i32 wantGood, bool forHub);
BuildingHandle pickHub(const World& w, BuildingDefs defs, const ProduceScratch& s, const Building& home);
} // namespace logistics_detail

} // namespace anno::sim
