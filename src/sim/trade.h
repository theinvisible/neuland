#pragma once
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/world.h"

#include <array>
#include <limits>

// Handel mit Eingeborenendoerfern (M21). Ein Dorf ist ein Gebaeude mit BuildingDef::village einer **neutralen** Partei
// (PlayerKind::Neutral): kein Steuer-/Unterhaltsfluss, Geld wird fuer sie nie gebucht. Sein Warenvorrat liegt im
// vorhandenen IslandCity::stock der neutralen Partei auf der Dorfinsel; er waechst (sell) bzw. schwindet (buy) je
// `cycleTicks` um eins bis zum Limit — kein neuer Zustand, nur World::tick.
//
// Handel laeuft **nur ueber Land und physisch**: Wer auf der Dorfinsel ein Kontor hat und dessen eigene Strasse an eine
// Dorfstrasse grenzt (villageLinked), setzt je Ware einen Auftrag (IslandCity::trade, Command SetTrade). Kauf: die
// eigenen Hub-Karren holen die Ware am Dorf ab und zahlen beim Aufladen. Verkauf: die Dorf-Karren holen beim Kontor
// des Verkaeufers ab, der Verkaeufer bekommt das Geld beim Aufladen (sim/logistics.h). Kein Schiffshandel am Dorf.
// Preise sind statisch (goods.json `price`, trade.json `sellPercent`) — dynamische Preise waeren Sim-Zustand je
// (Insel, Ware) und ein weiterer Hash-/Save-Bruch.
namespace neuland::sim {

struct SimDefs;

struct TradeDef {
    std::array<i32, kMaxGoods> price{}; // Kaufpreis je Einheit beim Dorf, 0 = nicht handelbar
    i32 sellPercent = 50;               // Verkauf ans Dorf bringt price * sellPercent / 100 je Einheit (Summe abgerundet)
};

// Kodierung von IslandCity::trade[good]: 0 = kein Auftrag; > 0 = kaufen, bis das eigene Lager diesen Bestand hat;
// < 0 = verkaufen, bis nur noch (-t - 1) bleiben (-1 = alles verkaufen).
constexpr i32 buyTargetOf(i32 t) { return t > 0 ? t : 0; }
constexpr i32 sellKeepOf(i32 t) { return t < 0 ? -t - 1 : -1; } // -1 = kein Verkaufsauftrag
constexpr i32 encodeSell(i32 keep) { return -(keep + 1); }
// Jeder i32 ausser INT_MIN ist ein gueltiger Auftrag: dort liefe sellKeepOf (-t - 1) ueber (UB). Command SetTrade und
// das Laden (data/save.cpp) lehnen ihn deshalb gleichermassen ab.
constexpr bool validTrade(i32 t) { return t != std::numeric_limits<i32>::min(); }

// Preis je Einheit, 0 wenn keine TradeDef oder Ware nicht handelbar.
i64 tradePrice(const SimDefs& d, i32 good);
// Geld buchen — nur wirtschaftende Parteien (Player::economic()); Neutrale haben unbegrenzt und ungebucht.
void bookTrade(World& w, u8 payer, u8 payee, i64 gold);

// Die neutrale Partei (Slot mit kind == Neutral), 0 wenn keine.
u8 nativePlayer(const World& w);
// Dorf-Gebaeude einer Insel (BuildingDef::village.active), 0 wenn keins. Linearer Scan wie islandPier — fuer KI, UI und
// Tests; im Tick steht dasselbe in ProduceScratch::villages.
BuildingHandle villageOf(const World& w, BuildingDefs defs, u8 island);
// Grenzt eine vom Kontor von `player` erreichbare eigene Strasse (rs.reach == island) 4-adjazent an eine erreichbare
// Dorfstrasse (roadOwner == village.owner)? Scan nur ueber das Rechteck der Dorfstrassen-Arme.
bool villageLinked(const World& w, BuildingDefs defs, const RoadScratch& rs, const Building& village, u8 player);
// Wie oben, rechnet roadReach selbst (UI/KI ausserhalb des Ticks).
bool villageLinked(const World& w, BuildingDefs defs, const Building& village, u8 player);

// Ein Handelsschritt (stepRest, nach updateEconomy): Dorf-Nachwuchs/-Verbrauch und Stapellaeufe der Werften
// (BuildingDef::production.ship, Auftraege in Building::residents).
void updateTrade(World& w, const SimDefs& d);

// The water tile beside a footprint where a shipyard launches its ship: the first navigable one in a fixed order, (-1,-1) without one.
IVec2 waterNextTo(const World& w, IVec2 origin, IVec2 fp);

} // namespace neuland::sim
