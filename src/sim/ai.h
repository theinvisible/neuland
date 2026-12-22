#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/world.h"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Gegner-KI (M14, Threads ab M16, Tiefe ab M20). Am Sim-Rand ist sie von einem Menschen **nicht zu unterscheiden**:
// sie erzeugt `sim::Command`, die durch dasselbe `applyCommands` mit `canPlace`, `payCost` und `territoryCheck`
// laufen. Es gibt keinen zweiten Schreibpfad, also ist "die KI darf nicht cheaten" strukturell
// erzwungen und keine Disziplinfrage (THREADING.md §6, R3/R9).
//
// M14 war eine **Aufbau-KI an Land**: Produktionsketten, Haeuser, Strassen, Felder, Wald, Steuersatz.
// M20 gibt ihr ein Profil (drei Achsen, drei Stufen), mehrere Inseln, Abriss und einen Weg zur See.
// Schwierigkeit heisst dabei **nie** Cheating oder Wuerfeln: eine leichte KI baut langsamer und trifft
// deterministisch schlechtere Entscheidungen, deren Zahlen alle in assets/defs/ai.json stehen (Grundsatz 4).
namespace neuland::sim {

// Eine Zeile der Prioritaetsliste aus assets/defs/ai.json (Grundsatz 5: Balancing ist Daten).
// Zielzahl = atLeast + (perHouses ? Wohnhaeuser / perHouses : 0), gedeckelt auf atMost — je Insel gezaehlt.
// On a colony the houses of the home island count (Devlog 097): it has none of its own, and its farms work for the town.
// Die M20-Felder sind Bedingungen, ohne die die Regel uebersprungen wird; alle Defaults = altes Verhalten.
struct AiRule {
    u16 def = 0;       // Index in den BuildingDefs (KEIN Handle)
    i32 atLeast = 0;
    i32 perHouses = 0; // 0 = aus
    i32 atMost = 0;    // 0 = kein Deckel
    // --- M20 ---
    i32 belowGood = -1;   // nur wenn das Insel-Lager dieser Ware unter belowAmount liegt (-1 = immer)
    i32 belowAmount = 0;
    u8 minEconomy = 1;    // gilt ab dieser Wirtschaftsstufe (1..3)
    enum class Where : u8 { Any, Home, Colony };
    Where where = Where::Any;         // nur auf der Heimatinsel / nur auf Kolonien
    bool needsInputOnIsland = false;  // Verarbeiter nur, wo ein eigener Betrieb einen seiner Inputs erzeugt
    // Devlog 065: Betrieb mit Terrain-Ressource (Steinmetz: Berg) nur auf einer Insel, die dieses Terrain hat. Ohne die
    // Bedingung scheitert die Platzsuche dort jede Runde (resourceCheck) und haelt die Wachstumsphase fest.
    bool needsResourceOnIsland = false;
    // --- Markthaeuser (Devlog 033) ---
    // Diese Regel erweitert das Baugebiet. Sie laeuft in Phase 2c statt in der Wachstumsphase: gesetzt wird
    // nach **Landgewinn** (an die Grenze, nicht ans Kontor), und ein erfolgloser Versuch zaehlt nicht als
    // Fehlschlag. Die Zielzahl kommt weiter aus atLeast/perHouses; die Obergrenze aber aus der Insel — ohne
    // genug neu erschlossenes Land wird nicht gebaut, `atMost` braucht es dafuer nicht.
    bool expand = false;
    // Wie viel Bauland ein Hub dieser Regel mindestens neu erschliessen muss (sim/buildings.h: hubGain).
    // Das ist die **Obergrenze**: holt kein Platz mehr so viel Land, ist die Insel ausgereizt und es entsteht
    // kein weiterer Hub. Die Zahl steht in der Regel und nicht auf einer Profil-Achse — die *Menge* der
    // Markthaeuser soll an der Insel haengen, nicht an der Schwierigkeitsstufe. Aggressiver ist eine schwere
    // KI ueber ihren Takt: sie erreicht jede Siedlungsgroesse frueher und erweitert entsprechend frueher.
    i32 minGain = 40;
    // Expand beyond the target from the houses while less free grass than this is left in the own area of the island and the
    // list still wants a building there (Devlog 097), 0 = off. The target counts houses; the workshops of the longer chains
    // took the land before that many houses stood, and then there was no place left for the market house either.
    i32 minFree = 0;
    // Wie viele gestaute eigene Betriebe ein Hub dieser Regel mindestens aus dem Transportstau holen muss
    // (sim/buildings.h: hubRelief), damit er **auch ohne Landgewinn** entsteht. 0 = aus, dann gilt allein
    // minGain wie bis Devlog 043. Der Grund fuer den zweiten Baugrund: minGain misst neu erschlossenes
    // Land, und innerhalb des eigenen Kontorradius ist das 0 — ein Markthaus, das nur die Abholung
    // verbessern wuerde (mehr Karren, kuerzere Wege), war damit strukturell unbaubar, egal wie viel Ware
    // liegenblieb. Die Zahl deckelt sich selbst: sobald der neue Hub abholt, stehen die Betriebe nicht mehr
    // auf StorageFull und hubRelief faellt unter minRelief.
    i32 minRelief = 0;
    // Was ein aus dem Stau geholter Betrieb bei der Platzwahl wiegt, in derselben Waehrung wie hubGain
    // (Tiles Bauland; ein neues Strassentile wiegt 20). 0 = Platzwahl allein nach Landgewinn.
    i32 reliefWeight = 0;
    // Entlastung ueberlasteter Hubs (Devlog 059). `maxHubLoad` ist die Karren-Auslastung in Prozent (world.h:
    // hubCartLoad), ab der ein eigener Hub als ueberlastet gilt; 0 = aus. Ist einer ueberlastet, darf ein Hub dieser
    // Regel auch **ueber die Zielzahl aus perHouses hinaus** entstehen — die misst Wohnhaeuser, die Karren aber fahren
    // fuer Betriebe —, sofern er dem ueberlasteten Hub mindestens `minLoadRelief` Betriebe abnimmt
    // (sim/buildings.h: hubLoadRelief). Bei der Platzwahl wiegt ein solcher Betrieb wie ein gestauter (reliefWeight).
    i32 maxHubLoad = 0;
    i32 minHubJam = 3; // ... und in seinem Radius mindestens so viele Betriebe mit vollem Puffer warten (buildings.h: HubLoadRule)
    i32 minLoadRelief = 0;
    // Steht der Platz fuer einen solchen Entlastungs-Hub fest und fehlt nur Geld oder Material, setzt die
    // Wachstumsphase aus — sonst verbaut sie genau das Holz, auf das gewartet wird, und laedt dem ueberlasteten Hub
    // weitere Betriebe auf. Gespart wird nur in den ersten `holdRounds` Runden jedes Zyklus von `holdCycle` Runden:
    // das Wachstum steht hoechstens diesen Anteil der Zeit, auch wenn das Holz nie kommt. holdRounds 0 = nicht sparen;
    // holdCycle kleiner als holdRounds = ohne Pause (nur fuer Tests sinnvoll).
    i32 holdRounds = 0;
    i32 holdCycle = 0;
    // From this many houses on, houses wait while this hub is due and only lacks material (Devlog 085), -1 = never.
    i32 saveHouses = -1;
    // --- Tool chain (Devlog 085) ---
    i32 aboveGood = -1;   // only with at least aboveAmount of this good on the island (-1 = always)
    i32 aboveAmount = 0;
    i32 with = -1;        // only with an own building of this def on the island that still has something to do (-1 = always)
    i32 forMine = -1;     // only while a mine of this def could be built here: the charcoal burner goes first, good forest is harder to
                          // find than the ore. Once the partner of either kind is gone for good, the building goes too (chainDead).
    // --- Bread (Devlog 086) ---
    i32 fromTier = -1;    // only once the party has or had residents of this tier (Player::peakResidents, -1 = always)
    // --- Chains across the sea (Devlog 097) ---
    // Only while the party can make this good (-1 = always): its islands have the fertilities for the whole chain, and a workshop
    // by a river in it has a place at home, one that stands or a free site a road can reach. A party that sails and may still
    // found a colony counts the islands it could settle: it builds the chain as soon as it is unlocked and fetches the missing
    // raw material later. An AI that does not sail never gets the safflower for kites, so it never starts. Such a rule also
    // waits differently, see phaseGrowth: without tools or bricks it lets the houses behind it go on.
    i32 forGood = -1;
    // The target grows with the own buildings of this def, counted over all islands: one more per `perOwn` of them, on top of
    // what atLeast, perHouses and atMost give. A dye works per paper mill, a safflower farm overseas for each of them.
    i32 perOwnDef = -1;
    i32 perOwn = 1;
    // No site where the workshop gets less than this share of the terrain it lives on, in percent (0 = any site that gives it
    // something). A stonemason with one mountain tile of six made a brick every two minutes, and it was the only one.
    i32 minEfficiency = 0;
};

// Wirtschafts-Achse: was die KI je Runde darf und wie gut sie plant. Stufe 2 sind die M14-Werte.
struct AiEconomyDef {
    u32 thinkTicks = 40;       // Denkintervall; dazwischen tut die KI nichts
    u32 maxPlaceTries = 400;   // geprueft Tiles je Platzsuche — Arbeitseinheiten, nie die Uhr (R5, §7)
    u32 maxCommands = 14;      // Commands je Denk-Tick (Felder zaehlen nicht mit, die haben fieldsPerRound)
    u32 maxPackage = 0;        // a building with a longer road may take this many if the round does nothing else (Devlog 085), 0 = off
    i64 reserveMoney = 150;    // darunter wird nicht gebaut
    u16 failsBeforeGiveUp = 3;
    u16 essentialPatience = 3; // the same for a rule that has not reached its atLeast yet (Devlog 085)
    u16 lastResortAfter = 1;   // rounds without a building before roads cross own fields and may be as long as maxPackage
    u8 fieldTarget = 100;      // Felder nachlegen, bis die Hof-Effizienz das erreicht (leicht: "zu wenige Felder je Hof")
    // Ressourcenfelder (Devlog 041): Felder haben ein **eigenes** Rundenbudget und zaehlen nicht gegen
    // `maxCommands` — ein frisch gesetzter Hof soll seinen Feldkranz bekommen, ohne dass dafuer Haeuser,
    // Muehlen oder Markthaeuser ausfallen (und umgekehrt). Vorher lag hier faktisch "ein Feld je Hof und
    // Runde", ein Hof brauchte also 12 Runden bis zum Vollausstoss. Die Stufe steckt in dieser Zahl.
    u8 fieldsPerRound = 6;
    // Hofsuche (Devlog 041): unter den Kandidaten schlaegt die freie **Feldflaeche** jedes andere Kriterium —
    // ein Hof, um den keine Felder mehr passen, bleibt sonst fuer immer unter Vollausstoss. Kein hartes Verbot:
    // reicht es nirgends, wird trotzdem gebaut, sonst friert eine zugebaute Insel die Partei ein (dieselbe
    // Lehre wie keepForest, rene22). Die Zahl der geprueften Kandidaten bleibt bewusst `spotSamples` — sie ist
    // die vorhandene Qualitaetsachse (1/2/6), und wer sie fuer Hoefe heimlich anhebt, verschiebt damit auch die
    // Ketten-Platzwahl (gemessen: schwer bekam mehr Verarbeiter, stellte sie aber weiter weg). Damit wirkt der
    // Knopf von allein erst ab "normal": mit einem einzigen Kandidaten gibt es nichts zu vergleichen.
    bool fieldRoom = true;
    u8 spotSamples = 1;        // Bauplatzqualitaet: beste von N Kandidaten (kuerzester Strassenweg); 1 = erster Treffer
    // Produktionsketten (Devlog 037): Suchfenster um den Kettenpartner (eigener Produzent eines Inputs oder Verbraucher
    // des Outputs), je Eintrag ein Radius, engster zuerst; erst danach das ganze Baugebiet. Leer = aus (Platzwahl wie
    // M20, bitgleich). Mit Partner bewertet findSpot den **Transportweg** (neue Strasse + bestehender Strassenweg zum
    // Partner) statt der Kontornaehe. Die Stufe steckt in den Radien und in spotSamples, nicht in einem Bonus.
    std::vector<i32> chainRadii;
    bool resourceCheck = false; // sites must reach the rule's minEfficiency; without it only empty sites are refused (Devlog 099)
    bool keepForest = false;    // Rodung (Devlog 027): keinen Bauplatz auf Wald im Radius eines eigenen Holzfaellers nehmen
    bool demolish = false;      // Abriss-Phase aktiv
    u32 demolishAfterTicks = 3000; // Karenz ab Bauzeit, bevor ein nutzloser Betrieb faellt
    u32 demolishCooldown = 6000;   // so lange wird dieselbe Def nach einem Abriss nicht neu gebaut
    u8 demolishPerRound = 1;
    u8 pavePerRound = 0;        // upgrade at most this many dirt road tiles to stone per round (Devlog 071), 0 = never
};

// Expansions-Achse: ob und wie die KI zur See geht.
struct AiExpansionDef {
    bool sea = false;
    // Below this many houses on the home island the party plays as if it did not sail (Devlog 109): what is kept for the voyage
    // and for the chains behind it costs a slow party a quarter of its residents in the first hour. 0 = from the start.
    i32 seaHouses = 0;
    u8 maxColonies = 0;
    i32 triggerHouses = 2;               // so viele volle Haeuser der hoechsten Stufe, deren Aufstiegsware fehlt
    i32 saveHouses = 0;                  // from this many houses on the home island growth pauses until the cargo is complete, 0 = never (Devlog 085)
    std::vector<GoodAmount> cargo;       // Ladung fuer die Gruendung (Kontor-Material + Aufbau)
    i32 routeAmount = 50;                // je Ware laden/entladen auf der Handelsroute
    u32 phaseTimeoutTicks = 6000;
    u8 maxTries = 2;
    // Free ground of its own a trading post overseas must open (Devlog 101), 0 = any site. Whoever has the older hub keeps the
    // ground: a colony founded in the area of another party had none, not one building ever stood there, and with
    // maxColonies 1 there was no second try.
    i32 minColonyLand = 0;
    bool trade = false;      // M21: beim Eingeborenendorf kaufen (Anschlussstrasse bauen, SetTrade setzen) statt nur Kolonie
    i32 tradeTarget = 50;    // Kaufauftrag: Lager bis dahin fuellen
    // Shipyard and more ships (Devlog 108), 0 = never. A route needs another ship when at least this much of an import lies in
    // the colony beyond what the ships on their way there will take, while the home has less than shipShort of it.
    i32 shipBacklog = 0;
    i32 shipShort = 10;
};

// Ausbau von Kontor und Markthaus (Devlog 065), fuer alle Stufen gleich — die Schwierigkeit steckt wie beim Bauen im
// Takt und in reserveMoney. Ein Hub wird ausgebaut, wenn die naechste Stufe etwas bringt, das gerade fehlt:
//  * Karren: der Hub ist ueberlastet (dieselbe Zaehlung wie fuer ein Entlastungs-Markthaus, buildings.h: HubLoadRule —
//    Auslastung >= maxHubLoad % und >= minHubJam wartende Betriebe in seinem Radius). Ausbau geht dann **vor** einem
//    neuen Markthaus: er kostet kein Land und keine Strasse.
//  * Lager: eine Ware steht bei mindestens fillPercent % der Kapazitaet der Insel.
struct AiUpgradeDef {
    bool on = false;
    i32 maxHubLoad = 85;  // 0 = Karren-Ausloeser aus
    i32 minHubJam = 3;    // 0 = die Auslastung allein reicht (ein Ausbau kostet kein Land, anders als ein Markthaus)
    i32 fillPercent = 90; // 0 = Lager-Ausloeser aus
};

// Upgrading busy dirt roads to stone (Devlog 071), the same for all levels; how much per round is AiEconomyDef::pavePerRound.
// Busy = at least `minTraffic` own carts and residents have the tile on their current way. Paving comes last: it only
// spends what is left above both reserves, so it never competes with the upgrade of a trading post for its bricks.
struct AiPaveDef {
    bool on = false;
    i32 minTraffic = 2;
    i64 reserveMoney = 800;
    i32 reserveMaterial = 30; // of every material the stone road costs, per island
};

// Kampf-Achse: M20 nur Platzhalter — geparst, gespeichert, angezeigt, ohne Wirkung.
struct AiCombatDef {};

struct AiDef {
    std::vector<AiRule> rules;
    std::vector<u8> opponents; // Insel-IDs, auf denen beim Weltbau je eine KI-Partei entsteht (Default-Partie)
    AiUpgradeDef upgrade;      // Devlog 065
    AiPaveDef pave;            // Devlog 071

    // M20: je Achse drei Stufen (Index = Stufe - 1) und benannte Voreinstellungen. Die Werte von M14 (thinkTicks,
    // maxCommands, ...) stehen nur noch hier — in ai.json auf oberster Ebene als Grundlage aller drei Stufen.
    std::array<AiEconomyDef, 3> economy{};
    std::array<AiExpansionDef, 3> expansion{};
    std::array<AiCombatDef, 3> combat{};
    struct Preset {
        std::string id, name; // "normal", "Normal"
        AiProfile profile;
    };
    std::vector<Preset> presets;

    static usize level(u8 l) { return l >= 1 && l <= 3 ? l - 1 : 1; } // 0/ungueltig -> Stufe 2
    const AiEconomyDef& eco(AiProfile p) const { return economy[level(p.economy)]; }
    const AiExpansionDef& exp(AiProfile p) const { return expansion[level(p.expansion)]; }
    // Voreinstellung zu einem Profil ("Normal"), nullptr wenn keine passt (frei eingestellte Achsen).
    const Preset* presetFor(AiProfile p) const;
    const Preset* preset(std::string_view id) const;
};

// Namen fuer Panel und Headless (ASCII).
const char* aiGoalName(AiGoal g);
const char* aiSeaPhaseName(AiSeaPhase p);

// Eine Planungsrunde einer Partei.
//
// Liest die Welt ausschliesslich `const`. Der Zustand kommt **per Wert** herein und als Folgezustand
// wieder heraus: damit steht im Typ, dass gleicher Weltzustand + gleicher KI-Zustand dieselben Commands
// *und* denselben Folgezustand ergeben — in zwei Zeilen testbar. Genau die Form, die M16 braucht, wo ein
// KI-Thread aus einem Snapshot ein Paar {Commands, Zustand} liefert.
//
// Vor `st.nextThink` passiert nichts; danach werden hoechstens `AiEconomyDef::maxCommands` Commands angehaengt —
// dazu hoechstens `AiEconomyDef::fieldsPerRound` Felder, die seit Devlog 041 ein eigenes Budget haben.
AiState aiCommands(const World& w, const SimDefs& d, u8 player, AiState st, std::vector<Command>& out);

// Gilt die Regel auf dieser Insel fuer diese Partei? (M20: Lagerbedingung, Fruchtbarkeit, Heimat/Kolonie,
// Wirtschaftsstufe, Input vor Ort.) Reine Leserei; oeffentlich, damit Tests sie einzeln pruefen koennen.
// `moreFertility` (Devlog 097): fertilities of islands the party could still settle, for AiRule::forGood. The planner passes
// those of all islands without a trading post of the party while it sails and may found another colony.
bool ruleApplies(const World& w, BuildingDefs defs, const AiRule& r, u8 island, u8 player, bool homeIsland, AiProfile prof, u32 moreFertility = 0);

// What the colony has to send home (Devlog 097), in the order of the needs. For every good the houses want: nothing if the
// rules build its whole chain at home; the good itself if the rules of the colony make it there alone (alcohol; cloth and bread
// for a home without wool and grain); otherwise the inputs of the workshop the home builds for it, down to the raw material
// (kites -> dyed cloth -> safflower, cigars -> tobacco). A good the village of the colony sells comes along as well (`trade`).
// "Can make" asks the rules and the fertilities, not what stands: the route is known before the first farm is built.
void aiImports(const World& w, const SimDefs& d, u8 player, u8 home, u8 colony, bool trade, std::vector<i32>& out);

// The route the AI wants for its ship between home (stop 0) and colony right now (Devlog 097): the imports home, out what the
// buildings due on the colony still lack in material, and ashore at home whatever is in the hold and on neither list.
// Computed from the world alone, so the AI needs no memory for it: it sets the route whenever this differs from the ship's.
TradeRoute aiRoute(const World& w, const SimDefs& d, u8 player, u8 home, u8 colony, u16 ship);

// The ground a party keeps free right now, for its mines, its mill and the first workshops of a chain (Devlog 085, 097), and the
// def it is kept for (LayoutScratch::kKeepForNobody for a mine). Worked out from the world in every round; here for the tests.
struct AiKept {
    IRect area{};
    u16 forDef = 0;
};
void aiKeptGround(const World& w, const SimDefs& d, u8 player, std::vector<AiKept>& out);

// Gegner der Default-Partie aufsetzen (M14): fuer jede Insel-ID aus `AiDef::opponents` eine KI-Partei —
// `Player::kind = Ai`, Startgeld wie der Mensch, Kontor + Anleger, Startlager der Insel. Kein Schiff.
// Seit M20 ist das ein Sonderfall von `setupMatch` (sim/match.h), dort steht die ganze Startsequenz.
int setupOpponents(World& w, const SimDefs& d, u16 kontorDef, u16 pierDef);

// --- Die KI-Phase des Ticks, in drei Bausteine zerlegt (M16) -----------------------------------------
//
// Der Grund fuer die Zerlegung: seit M16 rechnet jede Partei auf einem **eigenen Thread**. Damit der
// einthreadige Pfad (sim_headless, Tests, --sync-ai) und der Thread-Pfad garantiert dasselbe tun,
// teilen sie sich diese Bausteine — Gleichheit ist Konstruktion, nicht Zufall. Threading-Primitive
// stehen ausschliesslich im Runner (game/sim_runner.h), nie hier (THREADING.md R1).

// Was eine Partei in einer Planungsrunde abliefert: Folgezustand plus Commands.
struct AiPlan {
    u8 player = 0;
    AiState state;
    std::vector<Command> cmds;
};

// Parteien, die in **diesem** Tick planen — aufsteigend nach Slot. Wessen `nextThink` noch nicht
// erreicht ist, faellt hier schon heraus: `aiCommands` gaebe fuer sie nur den unveraenderten Zustand
// und eine leere Liste zurueck. Bei `thinkTicks` 80 ist die Liste in 79 von 80 Ticks leer, es wird also
// fast nie ein Thread geweckt.
void aiSlots(const World& w, const SimDefs& d, std::vector<u8>& out);

// Eine Partei planen. Reine Leserei auf `w` — genau das, was ein KI-Thread aus einem Snapshot rechnet.
void aiPlanFor(const World& w, const SimDefs& d, u8 player, AiPlan& out);

// Fertige Plaene uebernehmen: Folgezustaende schreiben und die Commands in **Slot-Reihenfolge** an `out`
// anhaengen (`seq` zaehlt je Slot). Der Mensch steht dort bereits vorn, also ist die Liste danach in der
// Ordnung `(tick, slot, seq)` (R4). Schreibt an der Welt nur `World::ai`.
void aiApply(World& w, std::span<const AiPlan> plans, std::vector<PlayerCommand>& out);

// Die drei Bausteine hintereinander — der einthreadige Pfad.
void aiThink(World& w, const SimDefs& d, std::vector<PlayerCommand>& out);

} // namespace neuland::sim
