#include "sim/ai.h"

#include "sim/economy.h"
#include "sim/layout.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/route.h"
#include "sim/ship.h"
#include "sim/trade.h"
#include "sim/stats.h"

#include <algorithm>
#include <bit>

namespace neuland::sim {

namespace {

// Arbeitsspeicher einer Planungsrunde. Thread-gebunden (THREADING.md R7); wird je Aufruf gefuellt, das
// Ergebnis haengt also nur von den Argumenten ab.
struct AiScratch {
    World sandbox;               // Kopie, auf der Folgebauten geprueft werden (Muster aus buildSettlement)
    LayoutScratch layout;
    std::vector<i32> count;      // lebende eigene Gebaeude je Def auf der gerade geplanten Insel
    std::vector<IVec2> route;
    std::vector<IVec2> bestRoute;
    std::vector<u8> islands;     // eigene Inseln dieser Runde, in Planungsreihenfolge
    std::vector<i32> goods;      // Waren fuer die Handelsroute der Kolonie
    // Suchfenster dieser Insel: je aktivem eigenem Hub sein Baugebiet (reachRect), sortiert nach dem
    // Alter des Hubs. Ersetzt das eine feste Fenster um das Kontor — erst damit ist ein Markthaus
    // fuer die KI etwas wert.
    struct HubWin {
        u32 builtTick = 0;
        IRect rect{};
    };
    std::vector<HubWin> hubWins;
    // Produktionsketten (Devlog 037): Fenster um den Kettenpartner der laufenden Platzsuche (je Radius aus
    // eco.chainRadii, geschnitten mit den Hub-Fenstern), und der Strassenweg, den findSpot je Kandidat misst.
    std::vector<IRect> chainWins;
    std::vector<IVec2> tmpPath;
    std::vector<IVec2> fieldSpots; // Kandidaten fuer die Felder *eines* Hofs, ringweise von innen nach aussen
    std::vector<u32> traffic;                  // phasePave: tile index per cart and road tile on its way
    std::vector<std::pair<u32, u32>> busy;     // ... counted: (carts, tile index)
};
AiScratch& scratch() {
    static thread_local AiScratch s;
    return s;
}

// Feld-Def, die zu diesem Hof gehoert (BuildingDef::fieldFor), -1 wenn keine.
i32 fieldDefFor(BuildingDefs defs, u16 farmDef) {
    for (usize i = 0; i < defs.size(); ++i)
        if (defs[i].field && defs[i].fieldFor == static_cast<i32>(farmDef)) return static_cast<i32>(i);
    return -1;
}

// Kandidaten fuer die Felder eines Hofs (Devlog 041): alle Tiles im Arbeitsradius, **ringweise** von innen nach
// aussen (Chebyshev-Abstand zum Footprint), darin zeilenweise. Ring 1 um einen 2x2-Hof sind genau zwoelf Tiles —
// also exakt das, was `resource.tiles` fuer den Vollausstoss verlangt. Die KI legt damit denselben geschlossenen
// Feldkranz an, den ein Mensch von Hand zieht, statt die Felder ueber den Radius zu streuen. Deterministisch und
// ohne RNG; `limit` deckelt die Liste auf die Arbeitsgrenze der Stufe (R5, §7).
void fieldCandidates(IVec2 origin, IVec2 fp, i32 radius, u32 limit, std::vector<IVec2>& out) {
    out.clear();
    const IRect area = reachRect(origin, fp, radius);
    // Die acht Tiles, die den Footprint **4-adjazent** beruehren, kommen zuletzt: sie sind der Strassenkragen des
    // Hofs. Ein geschlossener Ring mauert ihn sonst ein — die Muehle findet dann keinen Karrenweg mehr zu ihm,
    // und jede Strasse, die am Hof vorbei will, muss aussen herum.
    for (int pass = 0; pass < 2; ++pass)
        for (i32 ring = 1; ring <= radius && out.size() < static_cast<usize>(limit); ++ring)
            for (i32 y = area.y; y < area.bottom() && out.size() < static_cast<usize>(limit); ++y)
                for (i32 x = area.x; x < area.right() && out.size() < static_cast<usize>(limit); ++x) {
                    if (footprintDistance({x, y}, {1, 1}, origin, fp) != ring) continue;
                    const bool collar = ring == 1 && (x >= origin.x && x < origin.x + fp.x) != (y >= origin.y && y < origin.y + fp.y);
                    if (collar == (pass == 0)) continue;
                    out.push_back({x, y});
                }
}

// Wie viele Tiles im Arbeitsradius eines **kuenftigen** Hofs koennten dessen Felder aufnehmen (Devlog 041)?
// Gezaehlt wird gegen die echte Bauprobe: `None` heisst "geht schon jetzt" (ein Nachbarhof derselben Def deckt
// das Tile), `NoResourceOwner` heisst "geht, sobald dieser Hof steht" — beides ist Platz. Alles andere (belegt,
// falsches Terrain, fremdes Gebiet, ausserhalb des eigenen Hub-Radius) ist keiner. Der Footprint des Hofs selbst
// zaehlt nie mit, er wird ja gleich bebaut. `need` bricht ab, sobald genug Platz gefunden ist.
i32 freeFieldTiles(const World& w, BuildingDefs defs, u16 fieldDef, IVec2 origin, IVec2 fp, i32 radius, u8 island,
                   u8 player, std::span<const u8> hubActive, i32 need) {
    const IRect area = reachRect(origin, fp, radius);
    i32 free = 0;
    for (i32 y = area.y; y < area.bottom() && free < need; ++y)
        for (i32 x = area.x; x < area.right() && free < need; ++x) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) continue;
            if (!w.inBounds(x, y) || w.at(x, y).island != island) continue; // canPlace setzt islandOut nur bei None
            ++simStats().layoutTiles;
            const PlaceError e = canPlace(w, defs, fieldDef, {x, y}, player, hubActive, false, nullptr);
            if (e == PlaceError::None || e == PlaceError::NoResourceOwner) ++free;
        }
    return free;
}

// Kann sich die Partei das leisten? Geld nach Abzug der Reserve, Material im Insel-Lager.
bool affordable(const World& w, const BuildingDef& d, u8 island, u8 player, i64 reserve, IVec2 origin = {-1, -1}) {
    const BuildingDef::Cost& cost = costAt(w, d, origin); // Bruecke (Devlog 029): auf dem Fluss-Tile gilt bridgeCost
    return w.player(player).money - cost.money >= reserve && hasMaterials(w, d, island, player, origin);
}

// Laesst sich `good` mit den Fruchtbarkeiten `mask` (Vereinigung ueber Inseln) ueberhaupt herstellen? Rohstoff:
// irgendeine Def mit passender (oder keiner) Fruchtbarkeit; Verarbeiter: alle Inputs herstellbar (Tiefe begrenzt).
// Dorf auf der Insel (M21), das `good` verkauft? nullptr, wenn kein Dorf oder die Ware nicht im Angebot.
const BuildingDef* villageSelling(const World& w, BuildingDefs defs, u8 island, i32 good) {
    const BuildingHandle vh = villageOf(w, defs, island);
    if (vh == 0) return nullptr;
    const BuildingDef& vd = defs[w.buildings[vh].def];
    return vd.village.find(good, true) ? &vd : nullptr;
}

bool producibleWith(BuildingDefs defs, u32 mask, i32 good, int depth = 0) {
    if (good < 0 || depth > 4) return false;
    for (const BuildingDef& d : defs) {
        if (!d.production.active() || d.production.outputGood != good) continue;
        if (d.fertilityGood >= 0 && d.fertilityGood < static_cast<i32>(kMaxGoods) && !(mask & (1u << static_cast<u32>(d.fertilityGood)))) continue;
        bool inputsOk = true;
        for (const GoodAmount& in : d.production.inputs)
            if (!producibleWith(defs, mask, in.first, depth + 1)) { inputsOk = false; break; }
        if (inputsOk) return true;
    }
    return false;
}

i64 bboxDist2(const IRect& a, const IRect& b) {
    const i64 dx = (2 * a.x + a.w) - (2 * b.x + b.w), dy = (2 * a.y + a.h) - (2 * b.y + b.h);
    return dx * dx + dy * dy;
}

// Kettenpartner (Devlog 037) fuer Def `def` auf der Insel: ein eigener lebender Betrieb, der einen Input von `def`
// erzeugt oder den Output von `def` verbraucht. `fetchOut` ist der fetchRadius des Verarbeiters in diesem Paar — nur
// bis dahin holt sein Karren direkt beim Produzenten (sim/logistics.h), also ist das der Abstand, der zaehlt.
// Gewaehlt wird der Partner mit den **wenigsten** Gebaeuden der Def `def` in diesem Radius (die zweite Muehle geht
// zum Hof ohne Muehle, der dritte Hof zur Muehle mit den wenigsten Hoefen), Tiebreak aeltester (builtTick), dann
// kleinster Handle — dieselbe Rangfolge wie territoryCheck. 0 = kein Partner (Fischer, Holzfaeller, Haus, der erste
// Hof): dann gilt die Platzwahl von M20 unveraendert. Gelesen wird der Sandkasten, damit ein in dieser Runde
// gesetztes Gebaeude schon zaehlt. Aufwand O(Partner x Gebaeude der Def) — beides kleine Teilmengen.
BuildingHandle chainPartner(const World& w, BuildingDefs defs, u16 def, u8 island, u8 player, i32& fetchOut) {
    if (def >= defs.size() || !defs[def].production.active()) return 0;
    const BuildingDef::Production& mine = defs[def].production;
    BuildingHandle best = 0;
    i32 bestCount = 0;
    u32 bestTick = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const Building& p = w.buildings[i];
        if (!p.alive || p.owner != player || p.island != island || p.def >= defs.size()) continue;
        const BuildingDef& pd = defs[p.def];
        if (!pd.production.active()) continue;
        i32 fetch = -1;
        for (const GoodAmount& in : mine.inputs)
            if (in.first == pd.production.outputGood) fetch = std::max(fetch, defs[def].fetchRadius); // p liefert mir
        for (const GoodAmount& in : pd.production.inputs)
            if (in.first == mine.outputGood) fetch = std::max(fetch, pd.fetchRadius); // p verbraucht, was ich mache
        if (fetch < 0) continue;
        const IVec2 pfp = footprintOf(defs, p);
        i32 count = 0;
        for (usize j = 1; j < w.buildings.size(); ++j) {
            const Building& c = w.buildings[j];
            if (!c.alive || c.owner != player || c.island != island || c.def != def) continue;
            if (footprintDistance(c.origin, footprintOf(defs, c), p.origin, pfp) <= fetch) ++count;
        }
        if (best == 0 || count < bestCount || (count == bestCount && p.builtTick < bestTick)) {
            best = static_cast<BuildingHandle>(i);
            bestCount = count;
            bestTick = p.builtTick;
            fetchOut = fetch;
        }
    }
    return best;
}

} // namespace

const char* aiGoalName(AiGoal g) {
    switch (g) {
    case AiGoal::None: return "none";
    case AiGoal::Connect: return "connect";
    case AiGoal::Efficiency: return "efficiency";
    case AiGoal::Supply: return "supply";
    case AiGoal::Housing: return "housing";
    case AiGoal::Taxes: return "taxes";
    case AiGoal::Demolish: return "demolish";
    case AiGoal::Sea: return "sea";
    case AiGoal::Trade: return "trade";
    case AiGoal::Expand: return "expand";
    }
    return "?";
}

const char* aiSeaPhaseName(AiSeaPhase p) {
    switch (p) {
    case AiSeaPhase::Idle: return "idle";
    case AiSeaPhase::Loading: return "loading";
    case AiSeaPhase::Sailing: return "sailing";
    case AiSeaPhase::Founding: return "founding";
    case AiSeaPhase::Unloading: return "unloading";
    case AiSeaPhase::Colonizing: return "colonizing";
    case AiSeaPhase::Trading: return "trading";
    case AiSeaPhase::Failed: return "failed";
    }
    return "?";
}

const AiDef::Preset* AiDef::presetFor(AiProfile p) const {
    for (const Preset& pr : presets)
        if (pr.profile == p) return &pr;
    return nullptr;
}

const AiDef::Preset* AiDef::preset(std::string_view id) const {
    for (const Preset& pr : presets)
        if (pr.id == id) return &pr;
    return nullptr;
}

bool ruleApplies(const World& w, BuildingDefs defs, const AiRule& r, u8 island, u8 player, bool homeIsland, AiProfile prof) {
    if (r.def >= defs.size() || island == 0 || island > w.islands.size() || !validPlayer(player)) return false;
    if (static_cast<u8>(AiDef::level(prof.economy) + 1) < r.minEconomy) return false;
    if (r.where == AiRule::Where::Home && !homeIsland) return false;
    if (r.where == AiRule::Where::Colony && homeIsland) return false;
    const BuildingDef& d = defs[r.def];
    if (!unlocked(w, d, player)) return false; // not yet (Devlog 081): no failed attempt, the next rule gets its turn
    // Fruchtbarkeit: eine Regel fuer einen Hof (oder sein Feld) gilt nur, wo die Insel sie hat — sonst wuerde
    // place() nur NoFertility kassieren und die Regel als "gescheitert" zaehlen.
    i32 fertility = d.fertilityGood;
    if (fertility < 0 && d.field && d.fieldFor >= 0 && static_cast<usize>(d.fieldFor) < defs.size())
        fertility = defs[static_cast<usize>(d.fieldFor)].fertilityGood;
    if (fertility >= 0 && fertility < static_cast<i32>(kMaxGoods) &&
        !(w.islands[island - 1].fertilityMask & (1u << static_cast<u32>(fertility))))
        return false;
    if (r.belowGood >= 0 && r.belowGood < static_cast<i32>(kMaxGoods) &&
        w.city(island, player).stock[static_cast<usize>(r.belowGood)] >= r.belowAmount)
        return false;
    // Devlog 065: Betrieb mit Terrain-Ressource (Steinmetz: Berg) nur, wenn das Terrain in Reichweite des eigenen Gebiets
    // liegt — Baugebiet eines eigenen Hubs plus Ressourcenradius. Liegt der Berg weiter weg, koennte kein Bauplatz ihn
    // erreichen; die Platzsuche scheiterte jede Runde und hielte die Wachstumsphase fest (fails/failsBeforeGiveUp).
    if (r.needsResourceOnIsland && d.resource.terrainMask != 0) {
        bool found = false;
        for (usize i = 1; i < w.buildings.size() && !found; ++i) {
            const Building& h = w.buildings[i];
            if (!h.alive || h.owner != player || h.island != island || h.def >= defs.size() || !defs[h.def].hub) continue;
            const IRect area = reachRect(h.origin, footprintOf(defs, h), defs[h.def].radius + d.resource.radius);
            for (i32 y = std::max(0, area.y); y < std::min(w.size.y, area.bottom()) && !found; ++y)
                for (i32 x = std::max(0, area.x); x < std::min(w.size.x, area.right()) && !found; ++x)
                    if (w.at(x, y).island == island && (d.resource.terrainMask & terrainBit(w.at(x, y).terrain))) found = true;
        }
        if (!found) return false;
    }
    if (r.needsInputOnIsland && d.production.processor()) {
        bool found = false;
        for (usize i = 1; i < w.buildings.size() && !found; ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
            const BuildingDef::Production& p = defs[b.def].production;
            if (!p.active()) continue;
            for (const GoodAmount& in : d.production.inputs)
                if (in.first == p.outputGood) { found = true; break; }
        }
        if (!found) return false;
    }
    return true;
}

namespace {

// Eine Denkrunde einer KI-Partei. Bis zum Review 2026-09 war das *eine* Funktion (aiCommands) mit rund 900 Zeilen:
// ein Dutzend Lambdas, die sich ueber [&] zwanzig lokale Variablen teilten, und acht Phasen hintereinander. Jetzt
// sind die geteilten Werte Member, die Lambdas Methoden und die Phasen je eine Methode — gleiche Namen, gleicher
// Rechenweg, gleiche Reihenfolge (run()). Das ist bewusst ein mechanischer Umbau: jede Phase laesst sich so fuer
// sich lesen und testen, und die Golden-Hashes muessen dabei bitgleich bleiben.
struct AiRound {
    // --- Eingaben der Runde ----------------------------------------------------------------------------------
    const World& w;
    const SimDefs& d;
    const u8 player;
    AiState& st; // die Kopie in aiCommands; die Runde schreibt RNG, Ziel und See-Automat hinein
    std::vector<Command>& out;
    const AiDef& ai;
    const AiProfile prof;
    const AiEconomyDef& eco;
    const AiExpansionDef& exp;
    const BuildingDefs defs;
    AiScratch& s;
    const u8 home;
    AiPartyStats& ps;
    const i32 roadDef;
    const u16 road;
    static constexpr u16 kNoDef = 0xFFFF; // "kein Gebaeude" fuer packageAffordable (Phase 1/1b binden nur an)

    // --- Zustand der Runde, geteilt zwischen den Phasen ------------------------------------------------------
    u32 emitted = 0; // Commands dieser Runde, gegen eco.maxCommands
    // Kettenpartner der laufenden Platzsuche (Devlog 037). Setzt placeInTerritory, wenn `eco.chainRadii` nicht leer
    // ist und chainPartner einen findet; solange `on` gilt, bewertet findSpot den Transportweg zu diesem Gebaeude
    // statt der Kontornaehe. `spotDirect` merkt sich, ob der Sieger den Partner direkt per Strasse erreicht (Statistik).
    struct Chain {
        bool on = false;
        IVec2 origin{}, fp{1, 1};
        i32 fetch = 0;
    } chain;
    // Abholnot der laufenden Hub-Platzsuche (Devlog 044). Phase 2c setzt `weight` und `cap` aus der Regel,
    // bevor sie findSpot ruft; solange `weight > 0` ist, zaehlt fuer einen Hub neben dem Landgewinn auch,
    // wie viele gestaute eigene Betriebe er aus dem Transportstau holt. `cap` ist die Lagerkapazitaet je
    // Ware (einmal je Phase statt je Kandidat).
    // `minLoad` > 0 (Devlog 059): auf der Insel ist ein eigener Hub ueberlastet — dann wiegt bei der Platzwahl auch
    // jeder Betrieb, den der neue Hub ihm abnimmt (hubLoadRelief), mit demselben Gewicht.
    struct Relief {
        i32 weight = 0;
        i32 cap = 0;
        HubLoadRule load; // minLoad 0 = aus
    } relief;
    bool holdGrowth = false; // diese Runde: Phase 2c spart auf einen Entlastungs-Hub, die Wachstumsphase setzt aus (Devlog 059)
    u64 upgradedForLoad = 0; // Bit = Insel-ID: dort hat Phase 2b' in dieser Runde einen ueberlasteten Hub ausgebaut (Devlog 065)
    bool spotDirect = false;
    IVec2 lastPlaced{-1, -1}; // Ursprung des zuletzt von place() gesetzten Gebaeudes (Devlog 041)
    u32 fieldsLeft = 0;       // Feldbudget der Runde: gesetzt in Phase 2, auch Phase 3 zehrt davon (Devlog 041)

    // --- Werkzeuge der Phasen -------------------------------------------------------------------------------


    // Suchfenster: **je aktivem eigenem Hub sein Baugebiet**, nicht mehr ein festes Quadrat um das Kontor.
    // Bis hierher war das Fenster `kontor->origin ± eco.buildRange` (10/11) und damit sogar kleiner als der
    // Kontorradius (12) — ein Markthaus konnte die KI also gar nicht bezahlt machen, weil sie die Flaeche,
    // die es oeffnet, nie durchsucht hat. Jetzt *ist* das Fenster das Baugebiet: Kontor 12, Markthaus 10.
    //
    // Reihenfolge **aeltester Hub zuerst** (builtTick, Tiebreak Handle — dieselbe Rangfolge wie
    // territoryCheck und resolveResourceClaims): das Kontor ist immer der aelteste, die Siedlung waechst
    // also weiter von innen nach aussen, und das Markthausgebiet kommt erst dran, wenn innen nichts mehr
    // geht. `newestFirst` dreht das um — fuer die Erweiterungsphase, deren Kandidaten an der Grenze liegen.
    //
    // Damit haengt die Baugebietsgroesse an der Insel und nicht mehr an der Schwierigkeitsstufe;
    // `eco.buildRange` ist ersatzlos entfallen.
    // Bewusst **ohne** `hubActive`: ob ein Markthaus per Strasse am Kontor haengt, kostet einen kartenweiten
    // BFS (roadReach) — auf 512x512 sind das 262 144 Tiles je Denkrunde und Partei, und die Antwort waere nur
    // eine Optimierung. Im Gebiet eines abgehaengten Hubs lehnt `canPlace` ohnehin jedes Tile ab; es geht also
    // hoechstens ein Fensterbudget verloren, und Phase 1 haengt den Hub in der naechsten Runde wieder an.
    void hubWindows(u8 island, bool newestFirst) {
        s.hubWins.clear();
        const IRect isl = w.islands[island - 1].bbox;
        for (usize i = 1; i < w.buildings.size(); ++i) {
            const Building& h = w.buildings[i];
            if (!h.alive || h.island != island || h.owner != player || h.def >= defs.size() || !defs[h.def].hub) continue;
            const IRect r = reachRect(h.origin, footprintOf(defs, h), defs[h.def].radius);
            const i32 x0 = std::max(r.x, isl.x), y0 = std::max(r.y, isl.y);
            const i32 x1 = std::min(r.right(), isl.right()), y1 = std::min(r.bottom(), isl.bottom());
            if (x1 > x0 && y1 > y0) s.hubWins.push_back({h.builtTick, {x0, y0, x1 - x0, y1 - y0}});
        }
        // Die Schleife laeuft in Handle-Reihenfolge; stable_sort nach builtTick macht daraus genau die
        // Rangfolge (builtTick, Handle) von territoryCheck. Handles werden wiederverwendet, das Alter
        // steht also nicht schon in der Reihenfolge.
        std::stable_sort(s.hubWins.begin(), s.hubWins.end(),
                         [](const AiScratch::HubWin& a, const AiScratch::HubWin& b) { return a.builtTick < b.builtTick; });
        if (newestFirst) std::reverse(s.hubWins.begin(), s.hubWins.end());
    }


    // Kettenfenster: je Radius aus eco.chainRadii das reachRect um den Partner (jeder Ursprung darin hat
    // footprintDistance <= r zum Partner), geschnitten mit jedem Hub-Fenster — ausserhalb des Baugebiets lehnt
    // canPlace ohnehin ab, die Tries waeren verschenkt. Reihenfolge: engster Radius zuerst, darin aeltester Hub
    // zuerst; leere Schnitte und Duplikate (kleiner Radius ganz in einem Hub) fallen weg.
    void chainWindows() {
        s.chainWins.clear();
        for (const i32 r : eco.chainRadii) {
            const IRect cr = reachRect(chain.origin, chain.fp, r);
            for (const AiScratch::HubWin& hw : s.hubWins) {
                const i32 x0 = std::max(cr.x, hw.rect.x), y0 = std::max(cr.y, hw.rect.y);
                const i32 x1 = std::min(cr.right(), hw.rect.right()), y1 = std::min(cr.bottom(), hw.rect.bottom());
                if (x1 <= x0 || y1 <= y0) continue;
                const IRect win{x0, y0, x1 - x0, y1 - y0};
                bool dup = false;
                for (const IRect& o : s.chainWins) dup = dup || (o.x == win.x && o.y == win.y && o.w == win.w && o.h == win.h);
                if (!dup) s.chainWins.push_back(win);
            }
        }
    }


    // Bauplatz suchen — mit Qualitaet (M20): `spotSamples` gueltige Kandidaten ab zufaelligem Offset einsammeln
    // (jeder weitere ab dem Tile hinter dem letzten Treffer, wie buildSettlement) und den mit dem kuerzesten
    // Strassenweg nehmen, Tiebreak Chebyshev-Abstand zum Kontor der Insel. `spotSamples 1` ist der erste
    // Treffer, bitgleich zu M14. `resourceCheck` verwirft Plaetze, an denen der Betrieb Effizienz 0 haette
    // (Holzfaeller ohne Wald) — die leichte KI hat beides aus und baut dann eben Unsinn, den sie nie abreisst.
    //
    // Hoefe (Devlog 041): fuer eine Def mit Feldern (`resource.buildingDefs`) greift `resourceCheck` bewusst nicht —
    // ein Hof hat ohne seine Felder immer 0. Stattdessen entscheidet mit `fieldRoom` die **freie Feldflaeche** vor
    // jedem anderen Kriterium. Kein hartes Verbot: hat kein Kandidat Platz, gewinnt der beste unter ihnen — sonst
    // friert eine zugebaute Insel die Partei ein (Lehre aus keepForest). Die *Zahl* der Kandidaten bleibt
    // `spotSamples`; damit wirkt der Knopf erst ab "normal", und die Ketten-Platzwahl bleibt unverschoben.
    bool findSpot(u16 def, u8 island, IRect win, bool withRoads, IVec2& origin, u32 tries) {
        const auto winCells = static_cast<u32>(win.w) * static_cast<u32>(win.h);
        if (winCells == 0) return false;
        u32 offset = static_cast<u32>(st.rng.next() % winCells); // sonst waechst jede Siedlung von links oben
        const bool farmSpot = eco.fieldRoom && withRoads && !defs[def].resource.buildingDefs.empty();
        const i32 farmField = farmSpot ? fieldDefFor(defs, def) : -1;
        const i32 farmNeed = farmField >= 0 ? (defs[def].resource.tiles * eco.fieldTarget + 99) / 100 : 0;
        const u8 samples = withRoads ? std::max<u8>(1, eco.spotSamples) : u8{1};
        const Building* kontor = w.building(w.city(island, player).kontor);
        const IVec2 kOrigin = kontor ? kontor->origin : IVec2{win.x, win.y};
        const IVec2 kFp = kontor && kontor->def < defs.size() ? footprintOf(defs, *kontor) : IVec2{1, 1};
        bool found = false, bestDirect = false;
        IVec2 first{-1, -1};
        i64 bestScore = 0;
        const u32 maxCalls = static_cast<u32>(samples) * 2; // resourceCheck-Verwerfungen begrenzen die Arbeit
        for (u32 calls = 0, taken = 0; calls < maxCalls && taken < samples; ++calls) {
            IVec2 cand{};
            // Rodung (Devlog 027): findBuildSpot nimmt Wald nur, wenn es ohne ihn keinen Platz gibt; mit keepForest bleibt
            // Wald stehen, der einen eigenen Holzfaeller speist — die leichte KI rodet ihn zu und pflanzt spaeter nach.
            // `keepForest` gilt **nicht** fuer Hubs: ein Markthaus, dessen ganzer Zweck die Grenzverschiebung ist,
            // darf den Wald eines eigenen Holzfaellers roden. Sonst friert eine zugebaute Insel die Partei ein —
            // rene22, Insel 3: alle 9 verbliebenen Bauplaetze lagen auf eigenem Holzfaellerwald, die normale KI
            // verwarf sie ausnahmslos und baute gar nichts mehr. Die Kaskade in findBuildSpot probiert ohnehin erst
            // jeden waldfreien Platz; gerodet wird nur, wenn es keinen anderen gibt.
            if (!findBuildSpot(s.sandbox, defs, def, island, player, win, offset, tries, withRoads, road,
                               s.layout, cand, s.route, eco.keepForest && !defs[def].hub))
                break;
            if (found && cand == first) break; // einmal herum
            if (!found) first = cand;
            offset = static_cast<u32>((cand.y - win.y) * win.w + (cand.x - win.x)) + 1;
            // Nur Terrain-Ressourcen (Wald, Wasser): ein Hof hat ohne seine Felder immer 0 und bekommt sie erst danach.
            if (eco.resourceCheck && defs[def].resource.terrainMask != 0 && resourceEfficiency(s.sandbox, defs, def, cand, player) == 0)
                continue;
            ++taken;
            ++ps.spotSamples;
            // Bewertung: kurzer Weg zuerst. Der zweite Summand entscheidet unter gleich langen Wegen und
            // bleibt immer unter 1000, damit er den ersten nie ueberstimmt.
            //  - normal: Chebyshev-Abstand zum Kontor, klein ist gut (kompakte Siedlung).
            //  - Hub (Markthaus): **Landgewinn**, gross ist gut. Ein Gebaeude, dessen Zweck die
            //    Grenzverschiebung ist, gehoert an den Rand — die Kontornaehe waere hier genau falsch.
            //    hubGain zaehlt hoechstens (2*radius + fp)^2 Tiles, bei Radius 10 also 484 < 1000.
            i64 score = 0;
            bool direct = false;
            if (defs[def].hub) {
                // Hub (Markthaus, Devlog 037): Landgewinn und Strassenlaenge in **einer** Waehrung — ein neues
                // Strassentile wiegt 20 Tiles Bauland. Bis dahin stand der Weg mit Faktor 1000 vorn, und ein einziges
                // gespartes Strassentile schlug 100 Tiles Land: die normale KI setzte ihr erstes Markthaus fuer
                // Gewinn 57 statt 166, die Insel war mit 11 Haeusern "ausgereizt", und die Wachstumsphase stand.
                i64 worth = hubGain(s.sandbox, defs, def, cand, island, s.layout.roads.hubActive);
                // Abholnot in derselben Waehrung (Devlog 044): ein aus dem Stau geholter Betrieb wiegt
                // `reliefWeight` Tiles Bauland. Nur in Phase 2c gesetzt, sonst 0 und damit wirkungslos.
                if (relief.weight > 0)
                    worth += static_cast<i64>(relief.weight) *
                             hubRelief(s.sandbox, defs, def, cand, island, player, s.layout.roads.reach, relief.cap);
                if (relief.weight > 0 && relief.load.minLoad > 0)
                    worth += static_cast<i64>(relief.weight) * hubLoadRelief(s.sandbox, defs, def, cand, island, player, s.layout.roads.reach,
                                                                              s.layout.roads.hubActive, relief.load);
                score = static_cast<i64>(s.route.size()) * 20 - worth;
            } else {
            i64 primary = static_cast<i64>(s.route.size());
            i64 tie = footprintDistance(cand, defs[def].footprint, kOrigin, kFp);
            if (chain.on) {
                // Produktionskette (Devlog 037): erstes Kriterium ist der **Transportweg** zum Partner, so wie ihn der
                // Karren faehrt — die neue Strasse plus der bestehende Strassenweg von ihrem Ende zum Partner. Den
                // misst roadPath ab dem letzten Routen-Tile (Pseudo-Footprint 1x1; Route leer: ab dem Kandidaten selbst),
                // nur ueber erreichbare eigene Strassen und nicht durch Hub-Footprints — exakt die Karrenlogik. Kein Weg
                // oder Partner ausserhalb des fetchRadius heisst "geht ueber das Lager": Strafe 200 plus Luftlinie, damit
                // unter solchen Plaetzen wenigstens der naechste gewinnt. Kontornaehe und neue Strassen werden zum Tiebreak.
                const IVec2 fp = defs[def].footprint;
                const i32 cheb = footprintDistance(cand, fp, chain.origin, chain.fp);
                const IVec2 fromO = s.route.empty() ? cand : s.route.back();
                const IVec2 fromFp = s.route.empty() ? fp : IVec2{1, 1};
                if (cheb <= chain.fetch &&
                    roadPath(s.sandbox, defs, fromO, fromFp, chain.origin, chain.fp, island, player, s.layout.roads, s.tmpPath)) {
                    primary += static_cast<i64>(s.tmpPath.size());
                    direct = true;
                } else {
                    primary += 200 + cheb;
                }
                tie = std::min<i64>(999, static_cast<i64>(s.route.size()) * 20 + tie);
            }
            score = primary * 1000 + tie;
            // Hof (Devlog 041): fehlende Feldflaeche schlaegt alles andere. `primary * 1000 + tie` bleibt unter
            // einer Million, ein Kandidat mit Platz gewinnt also immer gegen jeden ohne — aber nur unter denen,
            // die die Suche ohnehin gefunden hat.
            if (farmField >= 0) {
                const i32 free = freeFieldTiles(s.sandbox, defs, static_cast<u16>(farmField), cand, defs[def].footprint,
                                                defs[def].resource.radius, island, player, s.layout.roads.hubActive, farmNeed);
                score += static_cast<i64>(std::max(0, farmNeed - free)) * 1'000'000;
            }
            }
            if (!found || score < bestScore) {
                found = true;
                bestScore = score;
                bestDirect = direct;
                origin = cand;
                s.bestRoute = s.route;
            }
        }
        if (found) {
            s.route = s.bestRoute;
            spotDirect = bestDirect;
        }
        return found;
    }


    // Kostet das **Paket** aus Gebaeude und Strassenweg mehr, als Partei und Insel hergeben? Eine Bruecke
    // kostet Holz (Devlog 029, bridgeCost), eine Strasse nur Geld. `payCost` klemmt das Insel-Lager bei 0, der
    // Sandkasten merkt einen Fehlbetrag also nicht — in der echten Welt lehnt canPlace das Bruecken-Tile mangels
    // Material ab, und uebrig bleibt ein Gebaeude mit einer Strasse, die am Ufer endet (rene22, Insel 5).
    // Deshalb wird das ganze Paket **vorher** gerechnet: entweder alles oder gar nichts. Gerechnet wird gegen den
    // Sandkasten, damit frueher Gebautes derselben Runde mitzaehlt.
    // `def >= defs.size()` (kNoDef) heisst "nur der Weg" — Phase 1 und 1b binden an, ohne etwas zu bauen.
    bool packageAffordable(u16 def, IVec2 origin, u8 island, bool withRoads) {
        std::array<i32, kMaxGoods> need{};
        auto add = [&](const BuildingDef::Cost& c, i64& money) {
            money += c.money;
            for (const GoodAmount& m : c.materials)
                if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods) need[static_cast<usize>(m.first)] += m.second;
        };
        i64 money = 0;
        if (def < defs.size()) add(costAt(s.sandbox, defs[def], origin), money);
        if (withRoads && road < defs.size())
            for (const IVec2 t : s.route) add(costAt(s.sandbox, defs[road], t), money);
        if (s.sandbox.player(player).money - money < eco.reserveMoney) return false;
        const IslandCity& city = s.sandbox.city(island, player);
        for (usize g = 0; g < kMaxGoods; ++g)
            if (need[g] > city.stock[g]) return false;
        return true;
    }


    // Ein Gebaeude setzen: im Sandkasten pruefen und buchen, damit die naechste Entscheidung derselben
    // Runde den Platz und die Kosten schon sieht. Nach aussen geht nur der Command.
    // Gebaeude und Strassenweg sind ein *Paket*: passt der Weg nicht mehr ins Command-Budget, wird gar nicht
    // gebaut. Sonst stuende der Betrieb da und der halbe Weg dazu — Status NoRoad, und die naechste Runde
    // faengt von vorn an.
    bool place(u16 def, u8 island, IRect win, bool withRoads, u32 tries) {
        if (emitted >= eco.maxCommands || def >= defs.size()) return false;
        if (!affordable(s.sandbox, defs[def], island, player, eco.reserveMoney)) return false;
        IVec2 origin{};
        if (!findSpot(def, island, win, withRoads, origin, tries)) return false;
        const usize needed = 1 + (withRoads ? s.route.size() : 0);
        if (emitted + needed > eco.maxCommands) return false;
        if (!packageAffordable(def, origin, island, withRoads)) return false; // ganzer Weg bezahlt oder gar nicht
        placeAny(s.sandbox, defs, def, origin, island, player);
        payCost(s.sandbox, defs[def], island, player, origin);
        out.push_back(PlaceBuilding{def, origin});
        lastPlaced = origin; // Devlog 041: die Wachstumsphase haengt dem neuen Hof gleich seine Felder an
        ++emitted;
        if (withRoads)
            for (const IVec2 t : s.route) {
                placeRoad(s.sandbox, t, player);
                payCost(s.sandbox, defs[static_cast<usize>(road)], island, player, t);
                out.push_back(PlaceBuilding{road, t});
                ++emitted;
            }
        return true;
    }


    // Ein Feld setzen (Devlog 041): der naechste Kandidat aus `s.fieldSpots` ab `cursor`, den `canPlace` nimmt.
    // Bewusst **ohne** findSpot/findBuildSpot — das ruft je Feld einen kartenweiten roadReach-BFS und sucht ab
    // zufaelligem Offset. Felder brauchen aber weder Strasse noch Abstand (sim/layout.cpp), und gestreute Felder
    // sind kein Ziel: die Liste steht ringweise um den Hof. Der Cursor macht das Fuellen eines Hofs zu **einem**
    // Durchlauf durch die Liste statt zu einem je Feld. Kein Strassenpaket, also auch kein packageAffordable.
    //
    // Rodung (Devlog 027) gilt hier genauso wie in findBuildSpot: `allowForest` false ist der erste Durchgang,
    // der Wald stehen laesst; nur wenn er nichts findet, kommt der zweite. `keepForest` schont dabei den Wald
    // eines eigenen Holzfaellers — sonst brennt jeder Hof den Radius seines Nachbarn nieder.
    bool placeField(u16 def, u8 island, usize& cursor, bool allowForest) {
        if (def >= defs.size() || !affordable(s.sandbox, defs[def], island, player, eco.reserveMoney)) return false;
        for (; cursor < s.fieldSpots.size(); ++cursor) {
            const IVec2 t = s.fieldSpots[cursor];
            ++simStats().layoutTiles; // Arbeitseinheiten wie findBuildSpot (R5, §7)
            if (footprintHasTerrain(s.sandbox, t, {1, 1}, Terrain::Forest)) {
                if (!allowForest) continue;
                if (eco.keepForest && footprintOnOwnForest(s.sandbox, defs, t, {1, 1}, island, player)) {
                    ++simStats().forestSpared;
                    continue;
                }
            }
            u8 isl = 0;
            if (canPlace(s.sandbox, defs, def, t, player, s.layout.roads.hubActive, false, &isl) != PlaceError::None ||
                isl != island)
                continue;
            if (!placeAny(s.sandbox, defs, def, t, island, player)) continue; // Handle-Raum voll
            payCost(s.sandbox, defs[def], island, player, t);
            out.push_back(PlaceBuilding{def, t});
            ++cursor;
            return true;
        }
        return false;
    }


    // Einen Hof mit Feldern auffuellen, bis `eco.fieldTarget` erreicht oder das Feldbudget der Runde leer ist
    // (Devlog 041). Zwei Durchgaenge wegen der Rodung: erst ohne Wald, und nur was dann noch fehlt, notfalls mit.
    // Wird aus Phase 2 (bestehende Hoefe) **und** aus Phase 3 (der Hof, der gerade entstanden ist) aufgerufen —
    // ein frisch gesetzter Hof soll seine Felder gleich mitbringen und nicht eine Runde lang bei 0 % stehen.
    void topUpFields(BuildingHandle h, u32& budget) {
        const Building* b = s.sandbox.building(h);
        if (!b || budget == 0 || b->def >= defs.size()) return;
        const BuildingDef& bd = defs[b->def];
        if (bd.resource.buildingDefs.empty()) return;
        const i32 fd = fieldDefFor(defs, b->def);
        if (fd < 0) return;
        const IVec2 fp = footprintOf(defs, *b);
        const u8 island = b->island;
        fieldCandidates(b->origin, fp, bd.resource.radius, eco.maxPlaceTries, s.fieldSpots);
        u8 eff = resourceEfficiencyOf(s.sandbox, defs, h);
        for (int pass = 0; pass < 2 && eff < eco.fieldTarget && budget > 0; ++pass) {
            usize cursor = 0;
            while (eff < eco.fieldTarget && budget > 0 && placeField(static_cast<u16>(fd), island, cursor, pass == 1)) {
                --budget;
                st.goal = AiGoal::Efficiency;
                // Nachrechnen statt hochzaehlen: das frische Feld kann an einen **aelteren** Hof derselben Def gehen
                // (resolveResourceClaims, sim/buildings.cpp). Steigt die eigene Effizienz nicht, waere jedes weitere
                // Feld hier verschenktes Geld — dann ist dieser Hof fuer diese Runde fertig.
                const u8 next = resourceEfficiencyOf(s.sandbox, defs, h);
                if (next <= eff) return;
                eff = next;
            }
        }
    }


    // `eco.maxPlaceTries` ist die Arbeitseinheit **einer Platzsuche**, nicht die je Fenster (R5, §7). Mit
    // mehreren Hubs wird das Budget deshalb aufgeteilt, sonst waechst die Denkzeit einer Runde mit jedem
    // Markthaus. Ein Mindestbudget je Fenster bleibt, damit ein kleines Stueck Gebiet nicht ungeprueft
    // bleibt; ueber die Runden wandert der Startoffset ohnehin zufaellig durch das Fenster.
    // Das Mindestbudget darf den eingestellten Wert nie *ueberschreiten* — sonst waere `maxPlaceTries` als
    // Arbeitsgrenze wirkungslos, sobald jemand sie klein setzt (Test "abgebrochen wird nach Arbeitseinheiten").
    u32 windowTries() {
        const auto n = static_cast<u32>(std::max<usize>(1, s.hubWins.size() + s.chainWins.size()));
        return std::min(eco.maxPlaceTries, std::max(64u, eco.maxPlaceTries / n));
    }


    // Bauen im ganzen eigenen Baugebiet der Insel: Fenster fuer Fenster, in der Reihenfolge, die
    // `hubWindows` gesetzt hat. Das erste Fenster, das einen Platz hergibt, gewinnt — beim Aufbau ist das
    // das Kontorgebiet, und erst wenn das voll ist, wird im Markthausgebiet gebaut.
    //
    // Produktionsketten (Devlog 037): hat das Gebaeude einen Kettenpartner auf der Insel und ist die Stufe
    // kettenbewusst (eco.chainRadii nicht leer), kommen **zuerst** die Fenster um den Partner dran — engster Radius
    // zuerst —, und findSpot bewertet nach Transportweg. Erst wenn dort nichts geht, das ganze Baugebiet wie
    // bisher (weiter mit Partner-Bewertung: auch dann soll der naechste Platz gewinnen). Nur fuer Gebaeude mit
    // Strasse; Felder (withRoads false) haengen ohnehin an ihrem Hof.
    bool placeInTerritory(u16 def, u8 island, bool withRoads) {
        s.chainWins.clear();
        chain.on = false;
        if (emitted >= eco.maxCommands || def >= defs.size() || !affordable(s.sandbox, defs[def], island, player, eco.reserveMoney))
            return false; // dieselbe Vorpruefung wie place(); spart die Partnersuche, wenn ohnehin kein Geld da ist
        if (withRoads && !eco.chainRadii.empty()) {
            i32 fetch = 0;
            if (const BuildingHandle ph = chainPartner(s.sandbox, defs, def, island, player, fetch)) {
                const Building& p = s.sandbox.buildings[ph];
                chain = {true, p.origin, footprintOf(defs, p), fetch};
                chainWindows();
                ++ps.chainSearches;
            }
        }
        const u32 tries = windowTries();
        bool ok = false;
        for (const IRect& r : s.chainWins)
            if (place(def, island, r, withRoads, tries)) { ok = true; ++ps.chainHits; break; }
        if (!ok)
            for (const AiScratch::HubWin& hw : s.hubWins)
                if (place(def, island, hw.rect, withRoads, tries)) { ok = true; break; }
        if (ok && chain.on && spotDirect) ++ps.chainDirect;
        chain.on = false;
        s.chainWins.clear();
        return ok;
    }

    // --- Phasen, in der Reihenfolge von run() -----------------------------------------------------------------

    // --- 0. Umplanen: nutzlose Betriebe abreissen (M20, nur mit eco.demolish) -----------------------------------
    // Kandidat ist ein eigener Betrieb, der seit der Karenz (ab Bauzeit, Building::builtTick) ohne Ressource steht
    // — ein Holzfaeller ohne Wald, ein Hof ohne Felder — sowie Felder, deren Hof weg ist. Kein Rueckkanal, keine
    // Zaehler je Gebaeude: die Karenz ersetzt "seit N Ticks". Nur NoResource, nicht NotConnected — Letzteres ist
    // meist eine unterbrochene Strasse, die Phase 1 repariert. Der Sandkasten bucht den Abriss mit, damit die
    // Bauphase derselben Runde den Platz sieht; erstattet wird nichts (wie der Command).
    void phaseDemolish() {
        if (eco.demolish) {
            u32 demolished = 0;
            for (usize i = 1; i < w.buildings.size() && emitted < eco.maxCommands && demolished < eco.demolishPerRound; ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.def >= defs.size()) continue;
                if (!w.building(w.city(b.island, player).kontor)) continue;
                const BuildingDef& bd = defs[b.def];
                bool useless = false;
                if (bd.production.active() && !bd.hub && !bd.field && !bd.residence && bd.resource.active() &&
                    b.status == WorkStatus::NoResource && w.tick - b.builtTick >= eco.demolishAfterTicks)
                    useless = true;
                else if (bd.field && bd.fieldFor >= 0 && static_cast<usize>(bd.fieldFor) < defs.size()) {
                    const BuildingDef& farm = defs[static_cast<usize>(bd.fieldFor)];
                    bool hasFarm = false;
                    for (usize k = 1; k < w.buildings.size() && !hasFarm; ++k) {
                        const Building& f = w.buildings[k];
                        if (!f.alive || f.owner != player || f.island != b.island || f.def != static_cast<u16>(bd.fieldFor)) continue;
                        if (footprintDistance(b.origin, footprintOf(defs, b), f.origin, footprintOf(defs, f)) <= farm.resource.radius) hasFarm = true;
                    }
                    useless = !hasFarm;
                }
                if (!useless) continue;
                demolish(s.sandbox, defs, static_cast<BuildingHandle>(i));
                out.push_back(Demolish{b.origin});
                ++emitted;
                ++demolished;
                ++ps.demolishes;
                st.goal = AiGoal::Demolish;
                st.lastDemolishTick = static_cast<u32>(w.tick);
                st.lastDemolishDef = b.def;
            }
        }
    }

    // --- 1. Anbindung: eigene Betriebe ohne Strasse ans Netz holen (alle Inseln) -------------------------
    void phaseConnect() {
        if (roadDef >= 0)
            for (usize i = 1; i < w.buildings.size() && emitted < eco.maxCommands; ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.status != WorkStatus::NoRoad) continue;
                if (b.def >= defs.size() || !w.building(w.city(b.island, player).kontor)) continue;
                if (!s.sandbox.building(static_cast<BuildingHandle>(i))) continue; // in dieser Runde abgerissen
                if (!findRoadRoute(s.sandbox, defs, road, b.origin, footprintOf(defs, b), b.island, player, s.layout, s.route))
                    continue;
                // Leere Route heisst "nichts zu tun" — das darf hier nicht vorkommen: das Gebaeude steht auf NoRoad,
                // also hat es keinen Anschluss (findRoadRoute zielt seit dem Fix auf ein *erreichbares* Netz). Der Guard
                // haelt fest, dass eine leere Route nie als Anbindung durchgeht (Muster wie in 1b).
                if (s.route.empty() || emitted + s.route.size() > eco.maxCommands) continue; // ganzer Weg oder keiner
                // ... und "ganzer Weg oder keiner" gilt auch fuers Geld. Vorher lief die Schleife tileweise mit
                // `affordable` und brach beim ersten unbezahlbaren Tile ab — bei einer Bruecke (40 Gold + Holz) endete
                // die neue Strasse dann genau am Ufer, und der Betrieb blieb ohne Anschluss.
                if (!packageAffordable(kNoDef, {}, b.island, true)) continue;
                for (const IVec2 t : s.route) {
                    placeRoad(s.sandbox, t, player);
                    payCost(s.sandbox, defs[static_cast<usize>(road)], b.island, player, t);
                    out.push_back(PlaceBuilding{road, t});
                    ++emitted;
                }
                st.goal = AiGoal::Connect;
            }
    }

    // --- 1b. Dorfanschluss und Kaufauftraege (M21, nur mit exp.trade): je eigene Insel mit Dorf erst die Strasse
    // vom Dorfarm zum eigenen Netz (ganzer Weg oder keiner), dann je Aufstiegsware, die das Dorf verkauft und die
    // eigene Inselwelt nicht herstellen kann, ein Kaufauftrag. Alles ueber Commands — dieselben wie beim Menschen.
    void phaseVillageTrade() {
        if (exp.trade && roadDef >= 0 && d.trade && d.population) {
            u32 ownMask = 0;
            for (const Island& isl : w.islands)
                if (isl.city(player).kontor != 0) ownMask |= isl.fertilityMask;
            for (const u8 isl : s.islands) {
                if (emitted >= eco.maxCommands) break;
                const BuildingHandle vh = villageOf(w, defs, isl);
                if (vh == 0 || !w.building(w.city(isl, player).kontor)) continue;
                const Building& village = w.buildings[vh];
                const BuildingDef& vd = defs[village.def];
                if (!villageLinked(s.sandbox, defs, village, player)) {
                    if (!findRoadRoute(s.sandbox, defs, road, village.origin, footprintOf(defs, village), isl, player, s.layout, s.route, village.owner)) continue;
                    if (s.route.empty() || emitted + s.route.size() > eco.maxCommands) continue;
                    if (!packageAffordable(kNoDef, {}, isl, true)) continue; // ganzer Weg oder keiner, auch beim Geld
                    for (const IVec2 t : s.route) {
                        placeRoad(s.sandbox, t, player);
                        payCost(s.sandbox, defs[static_cast<usize>(road)], isl, player, t);
                        out.push_back(PlaceBuilding{road, t});
                        ++emitted;
                    }
                    st.goal = AiGoal::Trade;
                    continue; // Auftraege erst, wenn die Strasse steht
                }
                if (w.player(player).money < eco.reserveMoney) continue;
                const IslandCity& city = w.city(isl, player);
                for (const BuildingDef::Village::Good& g : vd.village.goods) {
                    if (emitted >= eco.maxCommands) break;
                    if (!g.sell || g.good < 0 || g.good >= static_cast<i32>(kMaxGoods) || city.trade[static_cast<usize>(g.good)] != 0) continue;
                    if (tradePrice(d, g.good) <= 0 || producibleWith(defs, ownMask, g.good)) continue;
                    bool needed = false;
                    for (const PopulationDef::Tier& tier : d.pop().tiers)
                        for (const PopulationDef::Need& need : tier.needs)
                            for (const i32 ng : need.goods) needed = needed || ng == g.good;
                    if (!needed) continue;
                    out.push_back(SetTrade{isl, g.good, exp.tradeTarget});
                    ++emitted;
                    st.goal = AiGoal::Trade;
                }
            }
        }
    }

    // --- 2. Effizienz: Felder nachlegen, Wald pflanzen (alle Inseln) ----------------------------------------
    // Felder haben ein **eigenes** Rundenbudget (Devlog 041): `fieldsLeft` zaehlt getrennt von `emitted`, ein frisch
    // gesetzter Hof bekommt seinen Feldkranz also, ohne dass dafuer Haeuser oder Markthaeuser ausfallen — und
    // umgekehrt. Vorher stand hier ein Feld je Hof und Runde: bei zwoelf Tiles fuer den Vollausstoss zwoelf Runden,
    // in denen der Hof mit 8 % produziert und in Phase 0 schon als "nutzlos" (NoResource) zum Abriss ansteht.
    void phaseEfficiency() {
        fieldsLeft = eco.fieldsPerRound;
        // canPlace je Feld braucht die Hub-Erreichbarkeit. Einmal je Runde und **nach** Phase 1 (die legt Strassen im
        // Sandkasten); der Scratch ist thread_local und kann sonst noch von der vorigen Runde stammen.
        if (fieldsLeft > 0) roadReach(s.sandbox, defs, s.layout.roads);
        for (usize i = 1; i < w.buildings.size() && (emitted < eco.maxCommands || fieldsLeft > 0); ++i) {
            const Building& b = w.buildings[i];
            if (!b.alive || b.owner != player || b.def >= defs.size()) continue;
            if (!w.building(w.city(b.island, player).kontor) || !s.sandbox.building(static_cast<BuildingHandle>(i))) continue;
            const BuildingDef& bd = defs[b.def];
            if (!bd.resource.active() || b.efficiency >= eco.fieldTarget) continue;
            const IRect area = reachRect(b.origin, footprintOf(defs, b), bd.resource.radius);
            if (!bd.resource.buildingDefs.empty()) {
                if (fieldsLeft > 0) topUpFields(static_cast<BuildingHandle>(i), fieldsLeft);
            } else if (bd.resource.terrainMask & terrainBit(Terrain::Forest)) {
                // Wald pflanzen: erstes freies Gras-Tile im Radius. Kein Bauplatz, deshalb ohne findBuildSpot.
                for (i32 y = area.y; y < area.bottom() && emitted < eco.maxCommands; ++y)
                    for (i32 x = area.x; x < area.right() && emitted < eco.maxCommands; ++x)
                        if (canPlantForest(s.sandbox, defs, {x, y}, player) == PlaceError::None) {
                            s.sandbox.at(x, y).terrain = Terrain::Forest; // im Sandkasten, damit das naechste Tile weiterrueckt
                            out.push_back(PlantForest{{x, y}});
                            ++emitted;
                            st.goal = AiGoal::Efficiency;
                        }
            }
        }
    }

    // --- 2b. Zur See (M20, nur mit exp.sea): Zustandsautomat in AiState::sea -----------------------------------
    // Laeuft vor der Versorgung, damit er am Command-Budget nicht verhungert (je Runde hoechstens eine Handvoll
    // Befehle). Uebergaenge werden am Weltzustand der naechsten Runde geprueft, es gibt keinen Rueckkanal.
    // Auslöser: ein Aufstiegsbedarf der hoechsten bewohnten Stufe ist auf keiner eigenen Insel herstellbar und nicht
    // vorraetig — auf der Getreideinsel fehlt Alkohol/Tabak, auf der Tabakinsel fehlt Stoff.
    void phaseSea() {
        if (exp.sea && !d.ships.empty() && d.population) {
            u16 shipNo = 0;
            for (usize i = 0; i < w.ships.size() && shipNo == 0; ++i)
                if (w.ships[i].owner == player) shipNo = static_cast<u16>(i + 1);
            if (shipNo != 0 && w.ships[shipNo - 1].def < d.ships.size()) {
                const Ship& ship = w.ships[shipNo - 1];
                AiSea& sea = st.sea;
                const PopulationDef& pop = d.pop();
                const i32 kontorDef = kontorDefIndex(defs);
                const IVec2 kontorFp = kontorDef >= 0 ? defs[static_cast<usize>(kontorDef)].footprint : IVec2{3, 3};
                u32 ownMask = 0;
                for (const Island& isl : w.islands)
                    if (isl.city(player).kontor != 0) ownMask |= isl.fertilityMask;
                // Fehlende Aufstiegswaren der hoechsten bewohnten Stufe (Heimat)
                std::array<TierStats, kMaxTiers> tiers{};
                tierStats(w, d, tiers, home, player);
                int topTier = -1;
                for (usize t = 0; t < pop.tiers.size() && t < kMaxTiers; ++t)
                    if (tiers[t].houses > 0) topTier = static_cast<int>(t);
                s.goods.clear(); // Waren, die eine Kolonie liefern muesste
                i32 fullHouses = 0;
                if (topTier >= 0) {
                    const PopulationDef::Tier& tier = pop.tiers[static_cast<usize>(topTier)];
                    for (const PopulationDef::Need& need : tier.needs) {
                        if (!need.forAdvance) continue;
                        bool ok = false;
                        for (const i32 g : need.goods) {
                            if (producibleWith(defs, ownMask, g) || (g >= 0 && g < static_cast<i32>(kMaxGoods) && w.city(home, player).stock[static_cast<usize>(g)] > 0)) ok = true;
                            if (exp.trade) // M21: ein Dorf auf einer eigenen Insel verkauft die Ware -> kaufen statt segeln
                                for (const u8 isl : s.islands) ok = ok || villageSelling(w, defs, isl, g) != nullptr;
                        }
                        if (!ok)
                            for (const i32 g : need.goods) s.goods.push_back(g);
                    }
                    for (usize i = 1; i < w.buildings.size(); ++i) {
                        const Building& b = w.buildings[i];
                        if (b.alive && b.owner == player && b.island == home && b.def < defs.size() && defs[b.def].residence &&
                            b.tier == static_cast<u8>(topTier) && b.residents >= tier.maxResidents)
                            ++fullHouses;
                    }
                }
                auto emitSea = [&](Command c) {
                    out.push_back(std::move(c));
                    ++emitted;
                    ++ps.seaCommands;
                    st.goal = AiGoal::Sea;
                };
                auto failIsland = [&](u8 island) {
                    if (island >= 1 && island <= 63) sea.failedMask |= (u64{1} << island);
                };
                const bool timedOut = w.tick - sea.since > exp.phaseTimeoutTicks;
                const usize colonies = s.islands.size() - 1;
                switch (sea.phase) {
                case AiSeaPhase::Idle: {
                    if (colonies >= exp.maxColonies || s.goods.empty() || fullHouses < exp.triggerHouses) break;
                    if (kontorDef < 0 || ship.state != ShipState::Docked || dockedIsland(w, defs, ship) != home) break;
                    if (w.player(player).money < defs[static_cast<usize>(kontorDef)].cost.money + eco.reserveMoney) break;
                    bool cargoOk = true;
                    for (const GoodAmount& g : exp.cargo)
                        if (g.first < 0 || g.first >= static_cast<i32>(kMaxGoods) ||
                            w.city(home, player).stock[static_cast<usize>(g.first)] + holdTotal(ship, g.first) < g.second)
                            cargoOk = false;
                    if (!cargoOk) break;
                    // Zielinsel: ohne eigenes Kontor, nicht als gescheitert markiert, macht die fehlenden Waren herstellbar;
                    // bevorzugt die mit den meisten neuen Fruchtbarkeiten, dann die naechste, dann die kleinste ID.
                    u8 best = 0;
                    int bestScore = 0;
                    i64 bestDist = 0;
                    const IRect& homeBox = w.islands[home - 1].bbox;
                    for (const Island& isl : w.islands) {
                        if (isl.city(player).kontor != 0 || isl.id == 0) continue;
                        if (isl.id <= 63 && (sea.failedMask & (u64{1} << isl.id))) continue;
                        bool helps = false, sells = false;
                        for (const i32 g : s.goods) {
                            if (producibleWith(defs, ownMask | isl.fertilityMask, g)) helps = true;
                            if (exp.trade && villageSelling(w, defs, isl.id, g)) helps = sells = true; // M21: kaufen statt anbauen
                        }
                        if (!helps) continue;
                        const int score = std::popcount(isl.fertilityMask & ~ownMask) + (sells ? 100 : 0);
                        const i64 dist = bboxDist2(isl.bbox, homeBox);
                        if (best == 0 || score > bestScore || (score == bestScore && dist < bestDist)) {
                            best = isl.id;
                            bestScore = score;
                            bestDist = dist;
                        }
                    }
                    if (best == 0) break;
                    sea.island = best;
                    sea.origin = {-1, -1};
                    sea.tries = 0;
                    sea.since = w.tick;
                    sea.phase = AiSeaPhase::Loading;
                    st.goal = AiGoal::Sea;
                    break;
                }
                case AiSeaPhase::Loading: {
                    if (ship.state != ShipState::Docked || dockedIsland(w, defs, ship) != home || timedOut) { sea.phase = AiSeaPhase::Idle; break; }
                    if (holdHas(ship, exp.cargo)) {
                        IVec2 origin, pier;
                        if (!kontorSpot(w, defs, sea.island, player, origin, pier)) {
                            failIsland(sea.island);
                            sea.phase = AiSeaPhase::Idle; // Ladung bleibt an Bord und zaehlt beim naechsten Versuch
                            break;
                        }
                        sea.origin = origin;
                        sea.since = w.tick;
                        sea.phase = AiSeaPhase::Sailing;
                        emitSea(MoveShip{shipNo, pier.x >= 0 ? pier : origin});
                        break;
                    }
                    for (const GoodAmount& g : exp.cargo) {
                        if (emitted >= eco.maxCommands) break;
                        const i32 missing = g.second - holdTotal(ship, g.first);
                        if (missing > 0) emitSea(Transfer{shipNo, g.first, missing});
                    }
                    break;
                }
                case AiSeaPhase::Sailing: {
                    if (ship.noPath || timedOut) { failIsland(sea.island); sea.phase = AiSeaPhase::Idle; break; }
                    if (ship.state == ShipState::Moving) break;
                    if (footprintDistance(posTile(ship.pos), {1, 1}, sea.origin, kontorFp) <= d.navDef().foundRadius) {
                        sea.since = w.tick;
                        sea.phase = AiSeaPhase::Founding;
                        emitSea(FoundKontor{shipNo, sea.origin});
                    } else if (++sea.tries > exp.maxTries) {
                        failIsland(sea.island);
                        sea.phase = AiSeaPhase::Failed;
                        sea.since = w.tick;
                    } else {
                        emitSea(MoveShip{shipNo, sea.origin}); // angehalten, aber zu weit: noch einmal
                    }
                    break;
                }
                case AiSeaPhase::Founding: {
                    if (w.city(sea.island, player).kontor != 0) {
                        sea.since = w.tick;
                        sea.phase = AiSeaPhase::Unloading;
                        break;
                    }
                    if (++sea.tries > exp.maxTries || timedOut) { failIsland(sea.island); sea.phase = AiSeaPhase::Failed; sea.since = w.tick; break; }
                    IVec2 origin, pier;
                    if (!kontorSpot(w, defs, sea.island, player, origin, pier)) { failIsland(sea.island); sea.phase = AiSeaPhase::Failed; sea.since = w.tick; break; }
                    sea.origin = origin;
                    if (footprintDistance(posTile(ship.pos), {1, 1}, origin, kontorFp) <= d.navDef().foundRadius) emitSea(FoundKontor{shipNo, origin});
                    else { sea.phase = AiSeaPhase::Sailing; emitSea(MoveShip{shipNo, pier.x >= 0 ? pier : origin}); }
                    break;
                }
                case AiSeaPhase::Unloading: {
                    bool empty = true;
                    for (const HoldSlot& hs : ship.hold)
                        if (hs.good >= 0 && hs.amount > 0) {
                            empty = false;
                            if (emitted < eco.maxCommands && dockedIsland(w, defs, ship) == sea.island) emitSea(Transfer{shipNo, hs.good, -hs.amount});
                        }
                    if (empty) { sea.since = w.tick; sea.phase = AiSeaPhase::Colonizing; }
                    else if (ship.state != ShipState::Docked || dockedIsland(w, defs, ship) != sea.island) {
                        if (const BuildingHandle pier = islandPier(w, defs, sea.island, player)) emitSea(MoveShip{shipNo, w.buildings[pier].origin});
                    }
                    break;
                }
                case AiSeaPhase::Colonizing:
                case AiSeaPhase::Trading: {
                    if (sea.phase == AiSeaPhase::Trading && ship.route.active) break;
                    if (w.city(sea.island, player).kontor == 0) { sea.phase = AiSeaPhase::Idle; break; }
                    // Route setzen, sobald die Kolonie eine der Waren erzeugt oder vorraetig hat (die Kolonie baut ueber die
                    // where:colony-Regeln). Waren = Aufstiegsbedarf der Heimat, den die Kolonie herstellen kann.
                    const u32 colonyMask = w.islands[sea.island - 1].fertilityMask;
                    u32 homeMask = 0;
                    for (const Island& isl : w.islands)
                        if (isl.id != sea.island && isl.city(player).kontor != 0) homeMask |= isl.fertilityMask;
                    TradeRoute route;
                    route.active = true;
                    route.stops[0].island = sea.island;
                    route.stops[1].island = home;
                    bool ready = false;
                    for (usize t = 0; t < pop.tiers.size() && t < kMaxTiers; ++t)
                        for (const PopulationDef::Need& need : pop.tiers[t].needs)
                            for (const i32 g : need.goods) {
                                if (g < 0 || g >= static_cast<i32>(kMaxGoods)) continue;
                                const bool colonyHas = producibleWith(defs, colonyMask, g) || (exp.trade && villageSelling(w, defs, sea.island, g));
                                if (!colonyHas || producibleWith(defs, homeMask, g)) continue;
                                bool dup = false;
                                for (const GoodAmount& ga : route.stops[0].goods) dup = dup || ga.first == g;
                                if (dup) continue;
                                route.stops[0].goods.push_back({g, exp.routeAmount});
                                route.stops[1].goods.push_back({g, -exp.routeAmount});
                                if (w.city(sea.island, player).stock[static_cast<usize>(g)] > 0) ready = true;
                                for (usize i = 1; i < w.buildings.size() && !ready; ++i) {
                                    const Building& b = w.buildings[i];
                                    if (b.alive && b.owner == player && b.island == sea.island && b.def < defs.size() && defs[b.def].production.outputGood == g) ready = true;
                                }
                            }
                    if (!ready || route.stops[0].goods.empty()) break;
                    if (validateRoute(w, d, shipNo, route)) {
                        sea.phase = AiSeaPhase::Trading;
                        sea.since = w.tick;
                        emitSea(SetRoute{shipNo, route});
                    }
                    break;
                }
                case AiSeaPhase::Failed:
                    if (timedOut) { sea.phase = AiSeaPhase::Idle; sea.failedMask = 0; }
                    break;
                }
            }
        }
    }

    // Gaebe es fuer einen Hub der Regel `r` einen Platz, der einem ueberlasteten Hub genug Betriebe abnimmt — wenn
    // er bezahlbar waere? Die Platzsuche lehnt mangels Material jeden Kandidaten ab (canPlace prueft die Kosten),
    // deshalb bekommt der Sandkasten fuer die Dauer der Suche geliehen, was fehlt, und danach genau das wieder
    // abgezogen. Der Sandkasten ist die private Kopie dieser Planungsrunde; nach aussen geht davon nichts.
    bool reliefSpotExists(const AiRule& r, u8 island, const HubLoadRule& load) {
        IslandCity& city = s.sandbox.city(island, player);
        Player& pl = s.sandbox.player(player);
        const BuildingDef::Cost& cost = defs[r.def].cost;
        const std::array<i32, kMaxGoods> stockBefore = city.stock;
        const i64 moneyBefore = pl.money;
        for (const GoodAmount& m : cost.materials)
            if (m.first >= 0 && static_cast<usize>(m.first) < kMaxGoods) city.stock[static_cast<usize>(m.first)] += m.second;
        pl.money += cost.money + eco.reserveMoney;
        hubWindows(island, true);
        relief.weight = r.reliefWeight;
        relief.load = load;
        relief.cap = load.islandCap;
        const u32 tries = std::max(32u, windowTries() / 4);
        bool found = false;
        IVec2 origin{};
        for (const AiScratch::HubWin& hw : s.hubWins) {
            if (!findSpot(r.def, island, hw.rect, true, origin, tries)) continue;
            if (hubLoadRelief(s.sandbox, defs, r.def, origin, island, player, s.layout.roads.reach, s.layout.roads.hubActive, load) < r.minLoadRelief) continue;
            found = true;
            break;
        }
        relief.weight = 0;
        relief.load = {};
        city.stock = stockBefore;
        pl.money = moneyBefore;
        return found;
    }

    // --- 2b'. Ausbau von Kontor und Markthaus (Devlog 065) -------------------------------------------------------
    // Je Insel hoechstens ein Ausbau pro Runde, aeltester Hub (kleinster Handle) zuerst. Ausgebaut wird, wenn die naechste
    // Stufe etwas bringt, das gerade fehlt (ai.h: AiUpgradeDef) — mehr Karren fuer einen ueberlasteten Hub, mehr Lager fuer
    // eine Ware am Anschlag. Bezahlbar heisst wie beim Bauen: Material im Lager, Geld ueber reserveMoney. Der Ausbau
    // laeuft im Sandkasten mit, damit Phase 2c und 3 das ausgegebene Geld und Material schon nicht mehr sehen.
    // Hat er einen ueberlasteten Hub entlastet, setzt Phase 2c auf dieser Insel in dieser Runde kein Entlastungs-
    // Markthaus — die gleitende Auslastung braucht eine knappe Minute, bis sie die neuen Karren zeigt.
    void phaseUpgrade() {
        const AiUpgradeDef& up = ai.upgrade;
        if (!up.on) return;
        for (const u8 island : s.islands) {
            if (emitted >= eco.maxCommands) break;
            if (!w.building(w.city(island, player).kontor)) continue;
            const i32 cap = islandCapacity(s.sandbox, defs, island, player, s.layout.roads.hubActive);
            bool full = false;
            if (up.fillPercent > 0 && cap > 0) {
                const IslandCity& c = s.sandbox.city(island, player);
                for (usize g = 0; g < kMaxGoods && !full; ++g) full = static_cast<i64>(c.stock[g]) * 100 >= static_cast<i64>(cap) * up.fillPercent;
            }
            for (usize i = 1; i < w.buildings.size(); ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
                const BuildingDef& bd = defs[b.def];
                const BuildingDef::Upgrade* next = nextUpgrade(bd, b.level);
                if (!next || !s.sandbox.building(static_cast<BuildingHandle>(i))) continue;
                const bool moreStorage = full && next->storage > storageAt(bd, b.level);
                bool moreCarts = false;
                if (up.maxHubLoad > 0 && next->carts > cartsAt(bd, b.level) && b.status != WorkStatus::NoRoad &&
                    hubCartLoad(b) >= cartLoadFromPercent(up.maxHubLoad))
                    moreCarts = up.minHubJam <= 0 || hubJam(s.sandbox, defs, b, s.layout.roads.reach, cap) >= up.minHubJam;
                if (!moreStorage && !moreCarts) continue;
                const BuildingHandle h = static_cast<BuildingHandle>(i);
                if (canUpgrade(s.sandbox, defs, h, player) != UpgradeError::None) continue;
                if (s.sandbox.player(player).money - next->cost.money < eco.reserveMoney) continue;
                out.push_back(UpgradeBuilding{b.origin});
                ++emitted;
                payCost(s.sandbox, next->cost, island, player);
                applyUpgrade(s.sandbox, defs, h);
                if (moreCarts && island < 64) upgradedForLoad |= u64{1} << island;
                break; // eine Stufe je Insel und Runde
            }
        }
    }

    // --- 2c. Baugebiet erweitern (Devlog 033): Markthaeuser --------------------------------------------------
    // Vor der Wachstumsphase, damit der Platz da ist, bevor er gebraucht wird. Regeln mit `expand` laufen
    // *nur* hier. Die Zielzahl kommt wie ueberall aus atLeast/perHouses (ein Markthaus je N Haeusern), die
    // **Obergrenze aber aus der Insel**: gesetzt wird nur, wo ein neuer Hub mindestens `r.minGain`
    // Bautiles neu erschliesst. Ist die Insel ausgereizt, findet die Phase nichts mehr und hoert von selbst
    // auf — dafuer braucht es kein `atMost` und keine Zahl, die an der Schwierigkeitsstufe haengt.
    //
    // Wichtig: ein erfolgloser Versuch zaehlt **nicht** als `st.fails`. In Phase 3 wuerde er das Ziel drei
    // Runden lang festhalten und die Wachstumsphase blockieren — hier ist "es lohnt sich gerade nicht" aber
    // der Normalfall und kein Fehlschlag. Genau deshalb ist das eine eigene Phase und keine normale Regel.
    //
    // Genau deshalb sucht sie mit einem **Viertel** des Budgets: ohne Fehlerzaehler wuerde sie auf einer
    // ausgereizten Insel sonst in jeder Runde das ganze Gebiet vergeblich absuchen und die Denkzeit
    // verdoppeln. Der Startoffset wandert ohnehin je Runde zufaellig durch das Fenster — ueber ein paar
    // Runden ist dieselbe Flaeche gesehen, nur verteilt.
    void phaseExpand() {
        for (const u8 island : s.islands) {
            if (emitted >= eco.maxCommands) break;
            if (!w.building(w.city(island, player).kontor)) continue;
            bool built = false;
            for (const AiRule& r : ai.rules) {
                if (built) break;
                if (!r.expand) continue;
                if (!ruleApplies(w, defs, r, island, player, island == home, prof)) continue;
                i32 have = 0, houses = 0;
                for (usize i = 1; i < w.buildings.size(); ++i) {
                    const Building& b = w.buildings[i];
                    if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
                    if (!s.sandbox.building(static_cast<BuildingHandle>(i))) continue; // in dieser Runde abgerissen
                    // Nur **aktive** Hubs zaehlen. Ein Markthaus ohne Strasse zum Kontor hat keinen Bauradius, es
                    // erweitert also nichts; zaehlte es mit, haelt sich die KI mit toten Hubs fuer fertig und hoert
                    // dauerhaft auf zu erweitern (rene22, Insel 5: 4 Markthaeuser, 2 davon abgehaengt).
                    // Building::status traegt genau das — production.cpp setzt fuer hub && !hubActive NoRoad.
                    if (b.def == r.def && !(defs[b.def].hub && b.status == WorkStatus::NoRoad)) ++have;
                    if (defs[b.def].residence) ++houses;
                }
                i32 target = r.atLeast + (r.perHouses > 0 ? houses / r.perHouses : 0);
                if (r.atMost > 0) target = std::min(target, r.atMost);
                // Ueberlasteter Hub (Devlog 059): die Zielzahl zaehlt Wohnhaeuser, die Karren fahren aber fuer Betriebe.
                // Kommt ein eigener Hub mit dem Abholen nicht nach, darf ein weiterer entstehen, auch wenn die Haeuser
                // noch keinen rechtfertigen — angenommen wird er unten nur, wenn er dem Hub wirklich Betriebe abnimmt.
                HubLoadRule load;
                if (r.maxHubLoad > 0 && r.minLoadRelief > 0) {
                    load.minLoad = cartLoadFromPercent(r.maxHubLoad);
                    load.minJam = r.minHubJam;
                    load.islandCap = islandCapacity(s.sandbox, defs, island, player, s.layout.roads.hubActive);
                }
                const bool upgraded = island < 64 && (upgradedForLoad >> island) & 1u; // Phase 2b' hat gerade Karren nachgelegt
                const bool loaded = !upgraded && load.minLoad > 0 &&
                                    hubOverloaded(s.sandbox, defs, island, player, s.layout.roads.reach, s.layout.roads.hubActive, load);
                if (have >= target && !(loaded && (r.atMost <= 0 || have < r.atMost))) continue;
                // Sparen (Devlog 059): ein Hub ist ueberlastet, und fuer die Entlastung fehlt nur Geld oder Holz. Dann
                // baut die Wachstumsphase nichts — sie wuerde genau das Holz verbauen, auf das hier gewartet wird, und
                // dem Hub noch mehr Betriebe aufladen. Der Zustand "es wird gespart" steht in den Feldern, in denen
                // die Wachstumsphase ihre Ziele fuehrt (goal/goalDef/fails): einmal festgestellt, dass es einen Platz
                // gaebe, bleibt es dabei, bis gebaut ist — die Platzsuche wuerfelt ihren Startpunkt, und wer jede Runde
                // neu fragt, spart mal und verbaut mal.
                // **Begrenzt**, und zwar ohne eigenes Gedaechtnis: gespart wird nur in den ersten `holdRounds` Runden
                // jedes Zyklus von `holdCycle` Runden (abgelesen am Tick). Kommt das Holz nie oder findet sich doch
                // kein Platz, steht das Wachstum also hoechstens diesen Anteil der Zeit — ohne die Grenze setzte eine
                // dauerhaft ueberlastete Insel fast jede Runde aus (gemessen: die normale KI erreichte in 90 Minuten
                // keine Buerger mehr).
                const u64 round = w.tick / std::max<u64>(1, eco.thinkTicks);
                const u64 cycle = static_cast<u64>(std::max(r.holdCycle, r.holdRounds));
                const bool mayHold = loaded && r.holdRounds > 0 && cycle > 0 && round % cycle < static_cast<u64>(r.holdRounds);
                const bool saving = mayHold && st.goal == AiGoal::Expand && st.goalDef == r.def && st.fails >= 1;
                auto keepSaving = [&] {
                    st.fails = saving ? static_cast<u16>(std::min<u32>(st.fails + 1u, 0xFFFFu)) : u16{1};
                    st.goal = AiGoal::Expand;
                    st.goalDef = r.def;
                    holdGrowth = true;
                };
                if (!affordable(s.sandbox, defs[r.def], island, player, eco.reserveMoney)) {
                    if (saving || (mayHold && reliefSpotExists(r, island, load))) keepSaving();
                    continue;
                }
                // Neueste Hubs zuerst: dort liegt die Grenze, und dort findet hubGain die groessten Zugewinne.
                hubWindows(island, true);
                // Gewicht und Lagerkapazitaet fuer die Platzbewertung in findSpot bereitstellen (Muster wie `chain`).
                // Ausserhalb dieser Phase bleibt relief.weight 0, und die Platzwahl ist bitgleich zu Devlog 043.
                relief.weight = r.reliefWeight;
                relief.load = loaded ? load : HubLoadRule{};
                relief.cap = (r.minRelief > 0 || r.reliefWeight > 0)
                                 ? islandCapacity(s.sandbox, defs, island, player, s.layout.roads.hubActive)
                                 : 0;
                const u32 tries = std::max(32u, windowTries() / 4);
                IVec2 origin{};
                for (const AiScratch::HubWin& hw : s.hubWins) {
                    if (!findSpot(r.def, island, hw.rect, true, origin, tries)) continue;
                    // Zwei Baugruende (Devlog 044): **Landgewinn** oder **Abholnot**. Bis hierher galt allein der
                    // Landgewinn — und der ist innerhalb des eigenen Kontorradius 0, weshalb ein Markthaus, das nur
                    // die Abholung verbessert haette, strukturell nie entstand (rene22, Suedast der Insel 3: sieben
                    // Betriebe haengen allein am Kontor, 9 von 26 mit vollem Puffer trotz Platz im Lager).
                    const i32 gain = hubGain(s.sandbox, defs, r.def, origin, island, s.layout.roads.hubActive);
                    const i32 rel = r.minRelief > 0
                                        ? hubRelief(s.sandbox, defs, r.def, origin, island, player, s.layout.roads.reach, relief.cap)
                                        : 0;
                    // Die Zielzahl aus den Haeusern gilt fuer Landgewinn und Stau; ueber sie hinaus traegt nur die Entlastung.
                    const bool byGain = have < target && gain >= r.minGain;
                    const bool byRelief = have < target && r.minRelief > 0 && rel >= r.minRelief;
                    const bool byLoad = loaded && hubLoadRelief(s.sandbox, defs, r.def, origin, island, player, s.layout.roads.reach,
                                                                 s.layout.roads.hubActive, load) >= r.minLoadRelief;
                    if (!byGain && !byRelief && !byLoad) continue;
                    const usize needed = 1 + s.route.size();
                    if (emitted + needed > eco.maxCommands) break;
                    if (!packageAffordable(r.def, origin, island, true)) continue; // Bruecke im Weg? dann lieber gar nicht
                    placeAny(s.sandbox, defs, r.def, origin, island, player);
                    payCost(s.sandbox, defs[r.def], island, player, origin);
                    out.push_back(PlaceBuilding{r.def, origin});
                    ++emitted;
                    for (const IVec2 t : s.route) {
                        placeRoad(s.sandbox, t, player);
                        payCost(s.sandbox, defs[static_cast<usize>(road)], island, player, t);
                        out.push_back(PlaceBuilding{road, t});
                        ++emitted;
                    }
                    st.goal = AiGoal::Expand;
                    st.goalDef = r.def;
                    st.fails = 0;
                    built = true;
                    break;
                }
                relief.weight = 0; // nur fuer die Platzsuche dieser Regel
                relief.load = {};
                // Bezahlbar, aber in dieser Runde kein passender Platz unter den gewuerfelten Kandidaten: weiter sparen,
                // die naechste Runde sucht woanders.
                if (!built && saving) keepSaving();
            }
            if (built) break;
        }
    }

    // --- 3. Versorgung und Wachstum: je Insel die erste Regel, deren Zielzahl ueber der Ist-Zahl liegt ------
    // Die erste Insel, die baut oder an einer Regel haengen bleibt, beendet die Phase (wie M14 mit einer Insel);
    // eine Insel, deren Regeln alle erfuellt oder aufgegeben sind, gibt an die naechste weiter.
    void phaseGrowth() {
        if (holdGrowth) return; // gespart wird auf ein Markthaus, das einen ueberlasteten Hub entlastet (Phase 2c)
        for (const u8 island : s.islands) {
            if (emitted >= eco.maxCommands) break;
            const Building* kontor = w.building(w.city(island, player).kontor);
            if (!kontor) continue;
            hubWindows(island, false); // aeltester Hub zuerst: die Siedlung waechst von innen nach aussen
            s.count.assign(defs.size(), 0);
            i32 houses = 0;
            for (usize i = 1; i < w.buildings.size(); ++i) {
                const Building& b = w.buildings[i];
                if (!b.alive || b.owner != player || b.island != island || b.def >= defs.size()) continue;
                if (!s.sandbox.building(static_cast<BuildingHandle>(i))) continue; // in dieser Runde abgerissen
                ++s.count[b.def];
                if (defs[b.def].residence) ++houses;
            }
            bool done = false; // gebaut oder haengen geblieben
            for (const AiRule& r : ai.rules) {
                if (r.expand) continue; // Erweiterungsregel, siehe Phase 2c
                if (!ruleApplies(w, defs, r, island, player, island == home, prof)) continue;
                // Schleifenschutz (M20): was gerade abgerissen wurde, wird eine Weile nicht wieder gebaut
                if (st.lastDemolishTick != 0 && r.def == st.lastDemolishDef && w.tick < static_cast<u64>(st.lastDemolishTick) + eco.demolishCooldown) continue;
                i32 target = r.atLeast + (r.perHouses > 0 ? houses / r.perHouses : 0);
                if (r.atMost > 0) target = std::min(target, r.atMost);
                if (s.count[r.def] >= target) continue; // Ziel erfuellt, naechste Regel

                if (placeInTerritory(r.def, island, true)) { // gebaut: Ziel erreicht, Runde vorbei
                    st.goal = defs[r.def].residence ? AiGoal::Housing : AiGoal::Supply;
                    st.goalDef = r.def;
                    st.fails = 0;
                    // Ein Hof bringt seine Felder gleich mit (Devlog 041). Sonst sieht ihn Phase 2 erst in der naechsten
                    // Runde — er stuende 6-12 s bei 0 % und damit schon in der Naehe des Abriss-Kriteriums NoResource.
                    // Die Reihenfolge in `out` stimmt: erst der Hof, dann seine Felder, und applyCommands arbeitet die
                    // Liste in dieser Reihenfolge ab — canPlace sieht den Hof also, wenn das Feld an die Reihe kommt.
                    if (fieldsLeft > 0 && !defs[r.def].resource.buildingDefs.empty() && lastPlaced.x >= 0)
                        topUpFields(s.sandbox.at(lastPlaced.x, lastPlaced.y).building, fieldsLeft);
                    done = true;
                    break;
                }
                // Fehlversuch — kein Geld, kein Material oder kein Platz. Kein Rueckkanal (THREADING.md §6):
                // die KI merkt sich nur, wie oft dasselbe Ziel scheiterte, und prueft naechste Runde am
                // Weltzustand nach, statt blind zu wiederholen.
                st.fails = (st.goalDef == r.def && st.goal != AiGoal::None) ? static_cast<u16>(st.fails + 1) : u16{1};
                st.goal = defs[r.def].residence ? AiGoal::Housing : AiGoal::Supply;
                st.goalDef = r.def;
                if (st.fails < eco.failsBeforeGiveUp) { done = true; break; } // erstmal dabei bleiben (fehlt nur noch Geld)
                st.goal = AiGoal::None;                                       // aufgegeben: in dieser Runde die naechste Regel
                st.goalDef = 0;
                st.fails = 0;
            }
            if (done) break;
        }
    }

    // --- 4. Steuern je Insel: wachsen lassen, solange Platz ist; sonst kassieren ----------------------------
    void phaseTaxes() {
        if (d.population) {
            const PopulationDef& pop = d.pop();
            for (const u8 island : s.islands) {
                std::array<TierStats, kMaxTiers> tiers{};
                tierStats(w, d, tiers, island, player);
                for (usize t = 0; t < pop.tiers.size() && t < kMaxTiers; ++t) {
                    if (tiers[t].houses == 0) continue;
                    // Achtung: ueber growthMaxTax waechst nicht nur niemand mehr zu, es steigt auch niemand mehr auf
                    // (population.cpp). Kassiert wird deshalb erst, wenn eine Stufe voll *und* die letzte ist.
                    const bool room = tiers[t].residents < tiers[t].houses * pop.tiers[t].maxResidents;
                    const bool canAdvance = t + 1 < pop.tiers.size();
                    const u8 want = static_cast<u8>(std::clamp(room || canAdvance ? pop.growthMaxTax : pop.stayMaxTax, 0, 200));
                    if (w.taxRateOf(island, player, static_cast<u8>(t)) == want) continue;
                    if (emitted >= eco.maxCommands) break;
                    out.push_back(SetTax{island, static_cast<u8>(t), want});
                    ++emitted;
                    st.goal = AiGoal::Taxes;
                }
            }
        }
    }

    // --- 5. Pave busy roads (Devlog 071) ------------------------------------------------------------------------
    // Where the carts are right now says where a faster road pays off: near hubs many ways overlap, so paving starts there
    // and grows outwards. Counted from the snapshot, no memory — the same world always gives the same tiles.
    void phasePave() {
        const AiPaveDef& pave = ai.pave;
        const i32 stone = roadDefIndex(defs, kRoadStone);
        if (!pave.on || eco.pavePerRound == 0 || stone < 0 || emitted >= eco.maxCommands) return;
        const BuildingDef& sd = defs[static_cast<usize>(stone)];
        s.traffic.clear();
        for (const Cart& c : w.carts) {
            if (c.state == CartState::Idle || c.home >= w.buildings.size() || w.buildings[c.home].owner != player) continue;
            for (const IVec2 t : c.path)
                if (isRoadOfAt(s.sandbox, t.x, t.y, player) && s.sandbox.at(t.x, t.y).roadType < sd.roadLevel)
                    s.traffic.push_back(static_cast<u32>(t.y) * static_cast<u32>(w.size.x) + static_cast<u32>(t.x));
        }
        if (s.traffic.empty()) return;
        // Count equal tiles, then the busiest first; ties: the smaller tile index.
        std::sort(s.traffic.begin(), s.traffic.end());
        s.busy.clear();
        for (usize i = 0; i < s.traffic.size();) {
            usize j = i;
            while (j < s.traffic.size() && s.traffic[j] == s.traffic[i]) ++j;
            if (static_cast<i32>(j - i) >= pave.minTraffic) s.busy.push_back({static_cast<u32>(j - i), s.traffic[i]});
            i = j;
        }
        if (s.busy.empty()) return;
        std::sort(s.busy.begin(), s.busy.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        roadReach(s.sandbox, defs, s.layout.roads); // the round has built in between
        u32 paved = 0;
        for (const auto& [count, idx] : s.busy) {
            if (paved >= eco.pavePerRound || emitted >= eco.maxCommands) break;
            const IVec2 t{static_cast<i32>(idx % static_cast<u32>(w.size.x)), static_cast<i32>(idx / static_cast<u32>(w.size.x))};
            const BuildingDef::Cost& cost = costAt(s.sandbox, sd, t);
            if (s.sandbox.player(player).money - cost.money < std::max(eco.reserveMoney, pave.reserveMoney)) continue;
            u8 island = 0;
            if (canPlace(s.sandbox, defs, static_cast<u16>(stone), t, player, s.layout.roads.hubActive, false, &island) != PlaceError::None) continue;
            const IslandCity& city = s.sandbox.city(island, player);
            bool spare = true;
            for (const GoodAmount& m : cost.materials)
                spare = spare && (m.first < 0 || city.stock[static_cast<usize>(m.first)] - m.second >= pave.reserveMaterial);
            if (!spare) continue;
            placeRoad(s.sandbox, t, player, sd.roadLevel);
            payCost(s.sandbox, cost, island, player);
            out.push_back(PlaceBuilding{static_cast<u16>(stone), t});
            ++emitted;
            ++paved;
        }
    }

    void run() {
        phaseDemolish();
        phaseConnect();
        phaseVillageTrade();
        phaseEfficiency();
        phaseSea();
        phaseUpgrade();
        phaseExpand();
        phaseGrowth();
        phaseTaxes();
        phasePave();
    }
};

} // namespace

AiState aiCommands(const World& w, const SimDefs& d, u8 player, AiState st, std::vector<Command>& out) {
    if (!d.ai || !validPlayer(player) || w.player(player).kind != PlayerKind::Ai) return st;
    if (w.tick < st.nextThink) return st;
    const AiDef& ai = *d.ai;
    const AiProfile prof = st.profile;
    const AiEconomyDef& eco = ai.eco(prof);
    const AiExpansionDef& exp = ai.exp(prof);
    const u32 thinkTicks = std::max(1u, eco.thinkTicks);
    st.nextThink = w.tick + thinkTicks;

    const BuildingDefs defs = d.buildings;
    AiScratch& s = scratch();
    // Eigene Inseln (M20: mehrere). Die Heimat ist die mit dem aeltesten Kontor (homeIslandOf) — nicht die kleinste
    // ID, sonst wuerde eine Kolonie auf einer niedrigeren Insel zur Heimat. Sie plant zuerst; damit eine Kolonie nicht
    // verhungert, kommt sie in jeder zweiten Runde zuerst dran — deterministisch aus dem Tick, kein RNG.
    const u8 home = homeIslandOf(w, player);
    if (home == 0) return st;
    s.islands.clear();
    s.islands.push_back(home);
    for (const Island& isl : w.islands)
        if (isl.id != home && w.building(isl.city(player).kontor)) s.islands.push_back(isl.id);
    if (s.islands.size() > 1 && ((w.tick / thinkTicks) % 2) == 1) std::rotate(s.islands.begin(), s.islands.begin() + 1, s.islands.end());

    AiPartyStats& ps = simStats().ai[player - 1];
    ++ps.rounds;
    const usize outBefore = out.size();
    const u64 triesBefore = simStats().layoutTiles;
    const u64 sparedBefore = simStats().forestSpared;

    s.sandbox = w; // Folgebauten duerfen sich innerhalb einer Runde nicht ueberlappen
    const i32 roadDef = roadDefIndex(defs);
    const u16 road = roadDef >= 0 ? static_cast<u16>(roadDef) : u16{0xFFFF};

    AiRound round{w, d, player, st, out, ai, prof, eco, exp, defs, s, home, ps, roadDef, road};
    round.run();

    ps.commands += out.size() - outBefore;
    ps.placeTries += simStats().layoutTiles - triesBefore;
    ps.forestSpared += simStats().forestSpared - sparedBefore;
    return st;
}

void aiSlots(const World& w, const SimDefs& d, std::vector<u8>& out) {
    out.clear();
    if (!d.ai) return;
    for (u8 p = 1; p <= kMaxPlayers; ++p) { // aufsteigende Slot-Reihenfolge (R4)
        if (w.player(p).kind != PlayerKind::Ai) continue;
        if (w.tick < w.aiState(p).nextThink) continue; // wuerde nur den unveraenderten Zustand liefern
        out.push_back(p);
    }
}

void aiPlanFor(const World& w, const SimDefs& d, u8 player, AiPlan& out) {
    out.player = player;
    out.cmds.clear();
    out.state = validPlayer(player) ? aiCommands(w, d, player, w.aiState(player), out.cmds) : AiState{};
}

void aiApply(World& w, std::span<const AiPlan> plans, std::vector<PlayerCommand>& out) {
    for (const AiPlan& p : plans) {
        if (!validPlayer(p.player)) continue;
        w.aiState(p.player) = p.state;
        u32 seq = 0;
        for (const Command& c : p.cmds) out.push_back(PlayerCommand{p.player, c, seq++});
    }
}

// Erst alle planen, dann alle uebernehmen. Vor M16 wurde der Folgezustand jeder Partei sofort in die Welt
// geschrieben, die naechste plante also gegen eine Welt mit dem schon aktualisierten `ai`-Eintrag der
// vorigen. Das ist gleichwertig, weil `aiCommands` fremde `ai`-Eintraege gar nicht liest (ihr eigener
// kommt als Parameter) — und genau diese Eigenschaft haelt ein Test fest. Ohne sie duerften die Parteien
// nicht alle auf **demselben** Snapshot planen, und M16 waere nicht bitgleich zu M15.
void aiThink(World& w, const SimDefs& d, std::vector<PlayerCommand>& out) {
    static thread_local std::vector<u8> slots;   // Scratch, R7
    static thread_local std::vector<AiPlan> plans;
    aiSlots(w, d, slots);
    if (slots.size() > plans.size()) plans.resize(slots.size());
    for (usize i = 0; i < slots.size(); ++i) aiPlanFor(w, d, slots[i], plans[i]);
    aiApply(w, std::span<const AiPlan>{plans.data(), slots.size()}, out);
}

} // namespace neuland::sim
