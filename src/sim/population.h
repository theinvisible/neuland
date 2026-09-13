#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/production.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

// Bevoelkerung (M5): Haeuser (BuildingDef::residence) haben eine Stufe (Building::tier), Einwohner und einen
// Hausvorrat je Bedarf (Building::inStock[k], Slot k = PopulationDef::Tier::needs[k]). Der Einwohner ist ein Karren
// (World::carts, home = Haus), der beim aktiven Kontor/Markthaus im Radius Waren aus dem Insel-Lager holt
// (sim/logistics.h). Verbrauch, Zuzug/Abwanderung, Auf-/Abstieg laufen hier, Steuern in sim/economy.h.
// Alles Integer: Raten in Tausendsteln pro Einwohner und Minute, Akkumulatoren in kNeedScale.
namespace anno::sim {

// Eine Ware ist verbraucht, wenn needAcc (+= residents * rateM pro Tick) kNeedScale erreicht.
constexpr u32 kNeedScale = 1000 * kTicksPerMinute; // Tausendstel * Ticks pro Minute = 600000

struct PopulationDef {
    struct Need {
        std::vector<i32> goods; // Alternativen (Good-Indizes): die erste vorraetige wird geholt (Buerger: Alkohol oder Tabak)
        i32 rateM = 0;          // Verbrauch in Tausendstel Ware pro Einwohner und Minute (0,001er-Schritte in population.json)
        bool forAdvance = false; // zaehlt nicht zur Grundzufriedenheit, aber zum Aufstieg
    };
    struct Tier {
        std::string id, name, sprite;
        i32 maxResidents = 8;
        i32 taxH = 100;          // Steuer in Hundertstel Gold pro Einwohner und Minute bei 100 %
        std::vector<Need> needs; // Slot-Reihenfolge ueber die Stufen stabil halten (Vorrat bleibt beim Aufstieg)
    };
    std::vector<Tier> tiers;     // Index = Building::tier
    i64 startMoney = 0;
    std::vector<GoodAmount> startStock; // Startpaket je Partei (M20): kommt beim Startkontor ins Lager der Startinsel
    i32 moveInTicks = 100;       // +1 Einwohner, wenn Grundbeduerfnisse erfuellt und Steuer <= growthMaxTax
    i32 moveOutTicks = 200;      // -1 Einwohner, wenn ein Grundbeduerfnis fehlt oder Steuer > stayMaxTax
    i32 advanceTicks = 900;      // alle Beduerfnisse erfuellt bei vollem Haus -> naechste Stufe
    i32 declineTicks = 1200;     // Grundbeduerfnis so lange unerfuellt -> eine Stufe zurueck
    i32 houseBuffer = 4;         // Hausvorrat je Bedarf (Einheiten): Nachbestellschwelle **und** Obergrenze — der
                                 // Einwohner geht darunter los und laedt nur, was noch hineinpasst (Devlog 040)
    i32 growthMaxTax = 120;      // Prozent
    i32 stayMaxTax = 160;        // Prozent
    // Warenverteilung (Devlog 043). Beide 0 = aus, also exakt das Verhalten davor — alte Def-Saetze und die
    // Test-Bevoelkerung bleiben dadurch unveraendert.
    i32 houseReorder = 0;        // Nachbestellschwelle: der Einwohner geht erst los, wenn der Vorrat **darunter**
                                 // liegt. 0 = houseBuffer (kein Hysterese-Abstand)
    i32 houseShareStep = 0;      // Stufenplan je Insel: erlaubter Vorsprung vor dem aermsten bedienbaren Haus
                                 // derselben Stadt, in Einheiten. Deckelt zugleich die Lademenge je Fahrt und ist
                                 // damit ein Durchsatz-Limit — 1 waere woertlich "keiner die zweite, bevor nicht
                                 // jeder die erste hat", erwuergt aber ferne Haeuser (Devlog 043).
    i32 reorderPoint() const { return houseReorder > 0 ? std::min(houseReorder, houseBuffer) : houseBuffer; }
    bool active() const { return !tiers.empty(); }
};

// Alles, was die Sim pro Tick braucht. `population == nullptr` = keine Bevoelkerung (Haeuser inert, alte Tests).
struct AiDef; // sim/ai.h — nur als Zeiger gebraucht

struct TradeDef;
struct SimDefs {
    BuildingDefs buildings;
    const PopulationDef* population = nullptr;
    ShipDefs ships;                       // leer = keine Schiffe (alte Tests)
    const NavDef* nav = nullptr;          // nullptr = Default-NavDef
    const AiDef* ai = nullptr;            // nullptr = keine KI (M14)
    const TradeDef* trade = nullptr;      // nullptr = keine Preise, kein Handel (M21)
    const NavDef& navDef() const;
    const PopulationDef& pop() const;
};
extern const PopulationDef kNoPopulation;
inline const PopulationDef& SimDefs::pop() const { return population ? *population : kNoPopulation; }
extern const NavDef kDefaultNav;
inline const NavDef& SimDefs::navDef() const { return nav ? *nav : kDefaultNav; }

// Ein Bevoelkerungsschritt (nach runCarts): Verbrauch aus dem Hausvorrat, Zufriedenheit, Zuzug/Abwanderung,
// Auf-/Abstieg, Status (Working / MissingInput / NotConnected / NoRoad). Erwartet s.roads aus produce().
void updatePopulation(World& w, const SimDefs& defs, ProduceScratch& s);

struct TierStats {
    i32 houses = 0, residents = 0, satisfied = 0; // satisfied = Haeuser mit erfuellten Grundbeduerfnissen
};
// island = 0: alle Inseln, sonst nur die Haeuser dieser Insel / Stadt. player = 0: alle Parteien, sonst nur
// die Haeuser dieser Partei (Signatur wie taxPerMinuteH) — die obere Leiste zaehlt sonst fremde Einwohner mit.
void tierStats(const World& w, const SimDefs& defs, std::array<TierStats, kMaxTiers>& out, u8 island = 0, u8 player = 0);

// Ist Bedarf k des Hauses erfuellt (Vorrat > 0 oder keine Einwohner)?
bool needMet(const Building& b, usize slot);

} // namespace anno::sim
