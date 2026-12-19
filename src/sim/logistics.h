#pragma once
#include "core/types.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/world.h"

// Pull-Logistik: Karren (World::carts, Sim-Zustand) holen Waren ab, nichts wird "geliefert".
//
//  Hub-Karren (Kontor/Markthaus, BuildingDef::carts): waehlt unter den Betrieben derselben Insel im Hub-Radius
//    mit Strassenzugang den mit dem groessten verfuegbaren Ausgangspuffer (outStock - outReserved; Gleichstand:
//    der naechstgelegene, dann der kleinere Handle — Devlog 059), sofern das Insel-Lager fuer diese Ware noch Platz hat. Verarbeiter haben Vorrang: erreicht ein
//    Verarbeiter dieser Ware den Betrieb direkt per Strasse (im eigenen fetchRadius), holt der Hub dort erst ab,
//    wenn der Puffer des Betriebs voll ist. Reserviert min(verfuegbar, cartCapacity),
//    faehrt den Strassenpfad hin (roadPath), laedt, faehrt zurueck, legt ins Insel-Lager. Was nicht mehr hineinpasst
//    (Lager inzwischen voll), verfaellt — ein wartender Karren wuerde die ganze Abholung der Insel blockieren.
//    Fuehrt zum gewaehlten Betrieb kein Strassenweg, geht der Karren zum **naechstbesten** weiter (Devlog 044,
//    Cursor in pickProducer). Vorher gab er auf — und weil die Wahl deterministisch ist, traf er im naechsten
//    Versuch dieselbe: ein einziger unerreichbarer Betrieb legte die ganze Abholung eines Hubs still, waehrend
//    daneben Ware verdarb. "Angebunden" ist dafuer kein Schutz: roadReach kettet ueber Hub-Footprints, roadPath
//    laeuft nicht darueber, der Betrieb meldet also "Aktiv" und ist trotzdem fuer keinen Karren erreichbar.
//  Verarbeiter-Karren (production.inputs nicht leer): fuer den Input-Slot mit dem niedrigsten Fuellstand
//    (< inputBuffer) sucht er einen Produzenten dieser Ware im fetchRadius (Strassenzugang, verfuegbar > 0),
//    ersatzweise einen aktiven Hub im Hub-Radius mit Bestand im Insel-Lager (kein Reservieren, geladen wird bei
//    Ankunft). Geladen wird hoechstens, was noch in den Puffer passt (Devlog 040) — sonst stuenden nach 5 + 4 am
//    Ende 9 in einem Puffer, der 6 fasst. Ankunft zu Hause: inStock[slot] += Menge.
//  Einwohner (Haus mit BuildingDef::residence, carts 1): wie ein Verarbeiter-Karren, aber Slots = Beduerfnisse der
//    Stufe (PopulationDef) und Quelle ein aktiver Hub mit Bestand einer der Alternativ-Waren;
//    Kapazitaet/Tempo = walkerCapacity/walkerSpeed (in cartCapacity/cartSpeed des Haus-Defs).
//  Das Insel-Lager ist eine **geteilte, knappe** Ressource, und daran haengen alle eigenen Hubs der Stadt gleich
//    (World::city je (Insel, Partei)). Drei Regeln halten die Verteilung fair (Devlog 043):
//    * **Anspruch:** ein Lager-Karren bucht beim Losfahren, was er nehmen wird, in `Cart::reserved`; `pickFor*`
//      pruefen gegen den *freien* Bestand statt gegen `stock > 0`. Ohne das fahren N Karren auf dieselbe Einheit
//      und N-1 kommen leer heim. Der Index dazu liegt im ProduceScratch, je Tick neu — kein Save, kein Hash.
//    * **Rationierung:** reicht der Bestand nicht fuer alle Ansprueche, teilt `load()` integer-proportional auf,
//      mindestens 1 je Karren. Bei nur einem Karren ist das bitgleich zum alten min(want, stock).
//    * **Stufenplan** (`houseShareStep`): kein Haus laeuft dem aermsten *bedienbaren* Haus derselben Stadt um mehr
//      als eine Stufe voraus — der Boden ist das Minimum aus Hausvorrat + schon Unterwegs. The advance good of a house's
//      tier (NeedRole::Advance, Devlog 089) is exempt: spreading it evenly would mean that **nobody** advances.
//    Hub-Wahl: `pickHub` nimmt den naechsten im Radius, aber "im Radius" heisst nicht "auf demselben Strassennetz"
//    (roadReach kettet ueber Markthaus-Footprints, roadPath nicht). dispatch geht deshalb zum naechsten Hub
//    weiter und faellt zuletzt auf den naechsten per Strasse erreichbaren zurueck — sonst hungert ein Haus bei
//    vollem Lager.
//  Idle-Karren suchen nur alle retryTicks Ticks (gestaffelt nach Karren-Index) — BFS nur bei echtem Dispatch.
//  Fahrzeit: progress += cartStep(...) pro Tick, Weglaenge (path.size()+1)*100. Alles Integer, deterministisch. The step is
//    cartSpeed scaled by the surface of the road tile under the cart (Devlog 071): stone roads are faster than dirt.
//  Quelle waehrend der Fahrt abgerissen/ersetzt (alive/sourceOrigin/Ware) -> Karren faehrt leer zurueck.
namespace neuland::sim {

// Ein Logistik-Schritt; erwartet `s.roads` (Reach + hubActive) und `s.capacity` aus produce() desselben Ticks.
void runCarts(World& w, const SimDefs& defs, ProduceScratch& s);

const char* cartStateName(CartState s);

// Cursor-Vorgabe fuer pickProducer: nichts ausgeschlossen, Ergebnis wie vor Devlog 044.
inline constexpr i32 kNoCursor = 1 << 30;

// Nur fuer sim_tests (M18.4): die Auswahlfunktionen gegen ein Orakel (den alten linearen Vollscan) pruefen.
// Kein oeffentlicher Vertrag — Signaturen folgen logistics.cpp.
namespace logistics_detail {
BuildingHandle pickProducer(const World& w, BuildingDefs defs, ProduceScratch& s, const Building& home,
                            i32 radius, i32 wantGood, bool forHub, i32 afterAvail = kNoCursor, i32 afterDist = 0,
                            BuildingHandle afterHandle = 0);
BuildingHandle pickHub(const World& w, BuildingDefs defs, const ProduceScratch& s, const Building& home);
} // namespace logistics_detail

} // namespace neuland::sim
