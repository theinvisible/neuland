#include "data/defs.h"

#include "sim/ai.h"

#include "core/log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

using nlohmann::json;

namespace neuland::data {

namespace {
bool parseFile(const std::string& file, json& out) {
    std::ifstream f(file);
    if (!f) {
        log::error("defs: kann {} nicht oeffnen", file);
        return false;
    }
    out = json::parse(f, nullptr, false); // kein Throw
    if (out.is_discarded()) {
        log::error("defs: {} ist kein gueltiges JSON", file);
        return false;
    }
    return true;
}

// Ein Typfehler in einer Def-Datei — "cycleTicks": "40" statt 40, ein Objekt, wo ein Array stehen muss — wirft
// json::type_error aus j.value()/get<>(). parseFile faengt nur Syntaxfehler ab; ungefangen endete ein Tippfehler
// beim Balancing in std::terminate. Dieser Rahmen macht daraus eine Logzeile mit Datei und "nicht geladen".
template <class F> bool guarded(const std::string& file, F&& body) {
    try {
        return body();
    } catch (const json::exception& e) {
        log::error("defs: {} — falscher Typ oder Aufbau: {}", file, e.what());
        return false;
    }
}

// Terrain-Namen (buildings.json, Savegames) <-> sim::Terrain
const char* const kTerrainNames[sim::kTerrainCount] = {"deep_water", "water", "beach", "grass", "forest", "mountain", "river"};
} // namespace

const char* terrainName(sim::Terrain t) {
    const int i = static_cast<int>(t);
    return i >= 0 && i < sim::kTerrainCount ? kTerrainNames[i] : "?";
}

int terrainByName(std::string_view name) {
    for (int i = 0; i < sim::kTerrainCount; ++i)
        if (name == kTerrainNames[i]) return i;
    return -1;
}

bool Defs::load(const std::string& defsDir) {
    // Pflichtdateien: ein Typfehler bricht das Laden ab wie eine fehlende Datei (guarded loggt, welche).
    const auto required = [&](bool (Defs::*fn)(const std::string&), const char* name) {
        const std::string file = defsDir + "/" + name;
        return guarded(file, [&] { return (this->*fn)(file); });
    };
    if (!(required(&Defs::loadGoods, "goods.json") && required(&Defs::loadIslandsFrom, "islands.json") &&
          required(&Defs::loadBuildings, "buildings.json") && required(&Defs::loadPopulation, "population.json") &&
          required(&Defs::loadShips, "ships.json")))
        return false;
    // Optionale Dateien: ein Typfehler wirkt wie eine fehlende Datei — der Loader wird auf seinen Leerzustand
    // zurueckgesetzt, statt halb gefuellt stehenzubleiben.
    const auto optional = [&](void (Defs::*fn)(const std::string&), const char* name, auto&& reset) {
        const std::string file = defsDir + "/" + name;
        if (!guarded(file, [&] { (this->*fn)(file); return true; })) reset();
    };
    // ohne KI-Def laeuft das Spiel ohne Gegner weiter, daher kein Abbruch
    optional(&Defs::loadAi, "ai.json", [&] { ai_ = {}; aiValid_ = false; });
    // ohne Handels-Def keine Doerfer, kein Handel — kein Abbruch (M21)
    optional(&Defs::loadTrade, "trade.json", [&] {
        trade_ = {};
        std::erase_if(buildings_, [](const sim::BuildingDef& d) { return d.village.active; }); // halb angehaengte Profile
    });
    resolveDefs();
    // ohne Ton laeuft das Spiel weiter, daher kein Abbruch
    optional(&Defs::loadAudio, "audio.json", [&] { audio_ = {}; });
    loadModels(defsDir + "/models.json"); // faengt alles selbst ab: ein kaputtes Modell kostet nur dieses Modell
    return true;
}

// models.json (Devlog 053): Text lesen, data::parseModels macht den Rest und meldet je uebersprungenem Teil eine Zeile.
void Defs::loadModels(const std::string& file) {
    models_ = {};
    std::ifstream f(file, std::ios::binary);
    if (!f) {
        log::warn("defs: {} fehlt — 3D-Modelle fallen auf Ersatzquader zurueck", file);
        return;
    }
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<std::string> warnings;
    // Netze aus Blender (Devlog 060) liegen neben den Defs: assets/defs/models.json -> assets/models/*.glb.
    const std::string::size_type cut = file.find_last_of("/\\");
    const std::string defsDir = cut == std::string::npos ? std::string(".") : file.substr(0, cut);
    parseModels(text, models_, warnings, meshLoaderFromDir(defsDir + "/../models"));
    for (const std::string& w : warnings) log::warn("defs: {}", w);
    log::info("defs: {} Modelle aus {}", models_.models.size(), file);
}

bool Defs::loadIslands(const std::string& file) {
    // Bei Fehlschlag bleibt die vorige Karte stehen: startMatch meldet dann nur einen Toast, und die laufende
    // Welt samt ihrer Defs bleibt gueltig. Frueher blieb eine halb gelesene (oder inselleere) Karte zurueck.
    sim::MapGenConfig before = mapgen_;
    if (guarded(file, [&] { return loadIslandsFrom(file); })) return true;
    mapgen_ = std::move(before);
    return false;
}

bool Defs::peekMap(const std::string& file, MapInfo& out) {
    // Kartenmenue: eine kaputte Kartendatei faellt aus der Liste, statt das Menue abzuschiessen
    MapInfo info;
    if (!guarded(file, [&] { return peekMapFrom(file, info); })) return false;
    out = std::move(info);
    return true;
}

bool Defs::loadScenario(const std::string& file, sim::Scenario& out) const {
    sim::Scenario sc;
    if (!guarded(file, [&] { return loadScenarioFrom(file, sc); })) return false;
    out = std::move(sc);
    return true;
}

// population.json: economy block, tiers[] and one list needs[] for all tiers (Devlog 089; goods = alternatives). Rates and taxes
// in hundredths and thousandths.

static void parseGoodAmounts(const json& obj, const Defs& defs, const char* what, const std::string& owner,
                             std::vector<sim::GoodAmount>& out, const char* skipKey = nullptr);

// ai.json: Denkintervall, Arbeitsgrenzen und die Prioritaetsliste der Gegner-KI (M14); seit M20 dazu je Achse
// (economy/expansion/combat) drei Stufen und benannte Voreinstellungen (presets). Fehlt die Datei, bleibt
// aiValid_ == false und es gibt schlicht keine Gegner — die KI ist nie eine Startbedingung.
// Muss nach loadBuildings und loadGoods laufen (loest Gebaeude- und Waren-IDs auf).
namespace {
u8 level3(const json& j, const char* key, int def) {
    return static_cast<u8>(std::clamp(j.value(key, def), 1, 3));
}
} // namespace

void Defs::loadAi(const std::string& file) {
    json j;
    ai_ = {};
    aiValid_ = false;
    if (!parseFile(file, j)) return;
    // Grundwerte (M14, oberste Ebene) — Basis aller drei Wirtschaftsstufen
    sim::AiEconomyDef base;
    base.thinkTicks = static_cast<u32>(std::max(1, j.value("thinkTicks", 40)));
    base.maxPlaceTries = static_cast<u32>(std::max(1, j.value("maxPlaceTries", 400)));
    base.maxCommands = static_cast<u32>(std::max(1, j.value("maxCommands", 4)));
    base.maxPackage = static_cast<u32>(std::max(0, j.value("maxPackage", 0)));
    base.essentialPatience = static_cast<u16>(std::clamp(j.value("essentialPatience", 3), 1, 1000));
    base.lastResortAfter = static_cast<u16>(std::clamp(j.value("lastResortAfter", 1), 0, 1000));
    base.reserveMoney = j.value("reserveMoney", 150ll);
    base.failsBeforeGiveUp = static_cast<u16>(std::max(1, j.value("failsBeforeGiveUp", 3)));
    for (const json& o : j.value("opponents", json::array())) {
        const int id = o.is_number_integer() ? o.get<int>() : 0;
        if (id >= 1 && id <= static_cast<int>(sim::kMaxPlayers)) ai_.opponents.push_back(static_cast<u8>(id));
    }
    for (const json& r : j.value("build", json::array())) {
        const int def = buildingIndex(r.value("id", ""));
        if (def < 0) {
            log::warn("ai.json: unbekanntes Gebaeude '{}'", r.value("id", ""));
            continue;
        }
        sim::AiRule rule;
        rule.def = static_cast<u16>(def);
        rule.atLeast = r.value("atLeast", 0);
        rule.perHouses = r.value("perHouses", 0);
        rule.atMost = r.value("atMost", 0);
        // M20: Bedingungen. belowStock {ware: menge} — nur der erste Eintrag zaehlt.
        if (r.contains("belowStock")) {
            std::vector<sim::GoodAmount> below;
            parseGoodAmounts(r["belowStock"], *this, "belowStock", r.value("id", ""), below);
            if (!below.empty()) { rule.belowGood = below[0].first; rule.belowAmount = below[0].second; }
        }
        if (r.contains("aboveStock")) { // Devlog 085
            std::vector<sim::GoodAmount> above;
            parseGoodAmounts(r["aboveStock"], *this, "aboveStock", r.value("id", ""), above);
            if (!above.empty()) { rule.aboveGood = above[0].first; rule.aboveAmount = above[0].second; }
        }
        for (const auto& [key, field] : {std::pair{"with", &sim::AiRule::with}, std::pair{"forMine", &sim::AiRule::forMine}}) {
            const std::string other = r.value(key, "");
            if (other.empty()) continue;
            rule.*field = buildingIndex(other);
            if (rule.*field < 0) log::warn("ai.json: unknown building '{}' in '{}' of '{}'", other, key, r.value("id", ""));
        }
        if (r.contains("fromTier") && r["fromTier"].is_string()) { // Devlog 086; population.json is loaded before ai.json
            const std::string tier = r["fromTier"].get<std::string>();
            for (usize t = 0; t < population_.tiers.size(); ++t)
                if (population_.tiers[t].id == tier) rule.fromTier = static_cast<i32>(t);
            if (rule.fromTier < 0) log::warn("ai.json: unknown tier '{}' in 'fromTier' of '{}'", tier, r.value("id", ""));
        }
        if (r.contains("forGood") && r["forGood"].is_string()) { // Devlog 097
            rule.forGood = goodIndex(r["forGood"].get<std::string>());
            if (rule.forGood < 0) log::warn("ai.json: unknown good '{}' in 'forGood' of '{}'", r["forGood"].get<std::string>(), r.value("id", ""));
        }
        if (r.contains("perOwn") && r["perOwn"].is_object()) { // Devlog 097: { building: one more per so many }, the first entry counts
            for (const auto& [other, per] : r["perOwn"].items()) {
                rule.perOwnDef = buildingIndex(other);
                rule.perOwn = std::max(1, per.is_number_integer() ? per.get<int>() : 1);
                if (rule.perOwnDef < 0) log::warn("ai.json: unknown building '{}' in 'perOwn' of '{}'", other, r.value("id", ""));
                break;
            }
        }
        rule.minEfficiency = std::clamp(r.value("minEfficiency", 0), 0, 100); // Devlog 097
        rule.minEconomy = level3(r, "minEconomy", 1);
        const std::string where = r.value("where", "any");
        if (where == "home") rule.where = sim::AiRule::Where::Home;
        else if (where == "colony") rule.where = sim::AiRule::Where::Colony;
        else if (where != "any") log::warn("ai.json: unbekanntes where '{}' bei '{}'", where, r.value("id", ""));
        rule.needsInputOnIsland = r.value("needsInputOnIsland", false);
        rule.needsResourceOnIsland = r.value("needsResourceOnIsland", false); // Devlog 065
        rule.expand = r.value("expand", false); // Devlog 033: Baugebiet erweitern (Phase 2c)
        rule.minGain = std::max(0, r.value("minGain", rule.minGain));
        rule.minFree = std::max(0, r.value("minFree", rule.minFree)); // Devlog 097
        rule.minRelief = std::max(0, r.value("minRelief", rule.minRelief));
        rule.reliefWeight = std::max(0, r.value("reliefWeight", rule.reliefWeight));
        rule.maxHubLoad = std::clamp(r.value("maxHubLoad", rule.maxHubLoad), 0, 100); // Devlog 059
        rule.minHubJam = std::max(1, r.value("minHubJam", rule.minHubJam));
        rule.minLoadRelief = std::max(0, r.value("minLoadRelief", rule.minLoadRelief));
        rule.holdRounds = std::max(0, r.value("holdRounds", rule.holdRounds));
        rule.holdCycle = std::max(0, r.value("holdCycle", rule.holdCycle));
        rule.saveHouses = r.value("saveHouses", -1);
        ai_.rules.push_back(rule);
    }

    // Ausbau von Kontor/Markthaus (Devlog 065). Ohne Block baut die KI nichts aus.
    if (j.contains("upgrade") && j["upgrade"].is_object()) {
        const json& u = j["upgrade"];
        ai_.upgrade.on = u.value("on", true);
        ai_.upgrade.maxHubLoad = std::clamp(u.value("maxHubLoad", ai_.upgrade.maxHubLoad), 0, 100);
        ai_.upgrade.minHubJam = std::max(0, u.value("minHubJam", ai_.upgrade.minHubJam)); // 0 = Auslastung allein reicht
        ai_.upgrade.fillPercent = std::clamp(u.value("fillPercent", ai_.upgrade.fillPercent), 0, 100);
    }

    // Paving busy roads (Devlog 071). Without the block the AI stays with dirt roads.
    if (j.contains("pave") && j["pave"].is_object()) {
        const json& p = j["pave"];
        ai_.pave.on = p.value("on", true);
        ai_.pave.minTraffic = std::max(1, p.value("minTraffic", ai_.pave.minTraffic));
        ai_.pave.reserveMoney = p.value("reserveMoney", ai_.pave.reserveMoney);
        ai_.pave.reserveMaterial = std::max(0, p.value("reserveMaterial", ai_.pave.reserveMaterial));
    }

    // Stufen: jede startet als Kopie der Grundwerte, der Block "economy": [{...},{...},{...}] ueberschreibt je Stufe.
    // Ohne Block sind die drei Stufen identisch — ai.json von M14 verhaelt sich also unveraendert.
    const json eco = j.value("economy", json::array());
    for (usize k = 0; k < 3; ++k) {
        sim::AiEconomyDef& e = ai_.economy[k];
        e = base;
        if (!eco.is_array() || k >= eco.size() || !eco[k].is_object()) continue;
        const json& o = eco[k];
        e.thinkTicks = static_cast<u32>(std::max(1, o.value("thinkTicks", static_cast<int>(e.thinkTicks))));
        e.maxPlaceTries = static_cast<u32>(std::max(1, o.value("maxPlaceTries", static_cast<int>(e.maxPlaceTries))));
        e.maxCommands = static_cast<u32>(std::max(1, o.value("maxCommands", static_cast<int>(e.maxCommands))));
        e.maxPackage = static_cast<u32>(std::max(0, o.value("maxPackage", static_cast<int>(e.maxPackage))));
        e.reserveMoney = o.value("reserveMoney", e.reserveMoney);
        e.failsBeforeGiveUp = static_cast<u16>(std::max(1, o.value("failsBeforeGiveUp", static_cast<int>(e.failsBeforeGiveUp))));
        e.fieldTarget = static_cast<u8>(std::clamp(o.value("fieldTarget", static_cast<int>(e.fieldTarget)), 1, 100));
        e.fieldsPerRound = static_cast<u8>(std::clamp(o.value("fieldsPerRound", static_cast<int>(e.fieldsPerRound)), 0, 64));
        e.fieldRoom = o.value("fieldRoom", e.fieldRoom);
        e.spotSamples = static_cast<u8>(std::clamp(o.value("spotSamples", static_cast<int>(e.spotSamples)), 1, 16));
        if (o.contains("chainRadii") && o["chainRadii"].is_array()) { // Devlog 037: Kettenfenster, leer = aus
            e.chainRadii.clear();
            for (const json& r : o["chainRadii"])
                if (r.is_number_integer() && r.get<int>() >= 1 && r.get<int>() <= 32) e.chainRadii.push_back(r.get<int>());
        }
        e.resourceCheck = o.value("resourceCheck", e.resourceCheck);
        e.keepForest = o.value("keepForest", e.keepForest);
        e.demolish = o.value("demolish", e.demolish);
        e.demolishAfterTicks = static_cast<u32>(std::max(0, o.value("demolishAfterTicks", static_cast<int>(e.demolishAfterTicks))));
        e.demolishCooldown = static_cast<u32>(std::max(0, o.value("demolishCooldown", static_cast<int>(e.demolishCooldown))));
        e.pavePerRound = static_cast<u8>(std::clamp(o.value("pavePerRound", static_cast<int>(e.pavePerRound)), 0, 64));
        e.demolishPerRound = static_cast<u8>(std::clamp(o.value("demolishPerRound", static_cast<int>(e.demolishPerRound)), 0, 8));
    }
    const json exp = j.value("expansion", json::array());
    for (usize k = 0; k < 3; ++k) {
        sim::AiExpansionDef& e = ai_.expansion[k];
        e = {};
        if (!exp.is_array() || k >= exp.size() || !exp[k].is_object()) continue;
        const json& o = exp[k];
        e.sea = o.value("sea", e.sea);
        e.maxColonies = static_cast<u8>(std::clamp(o.value("maxColonies", static_cast<int>(e.maxColonies)), 0, 7));
        e.triggerHouses = std::max(0, o.value("triggerHouses", e.triggerHouses));
        e.saveHouses = std::max(0, o.value("saveHouses", e.saveHouses));
        if (o.contains("cargo")) parseGoodAmounts(o["cargo"], *this, "cargo", "expansion", e.cargo);
        e.routeAmount = std::max(1, o.value("routeAmount", e.routeAmount));
        e.trade = o.value("trade", e.trade);                                    // M21
        e.tradeTarget = std::max(1, o.value("tradeTarget", e.tradeTarget));
        e.phaseTimeoutTicks = static_cast<u32>(std::max(1, o.value("phaseTimeoutTicks", static_cast<int>(e.phaseTimeoutTicks))));
        e.maxTries = static_cast<u8>(std::clamp(o.value("maxTries", static_cast<int>(e.maxTries)), 1, 16));
        e.seaHouses = std::max(0, o.value("seaHouses", e.seaHouses)); // Devlog 109
        e.shipBacklog = std::max(0, o.value("shipBacklog", e.shipBacklog)); // Devlog 108
        e.shipShort = std::max(0, o.value("shipShort", e.shipShort));
        e.minColonyLand = std::max(0, o.value("minColonyLand", e.minColonyLand)); // Devlog 101
    }
    // combat: Platzhalter (M20 ohne Wirkung) — der Block wird akzeptiert, aber nichts gelesen.

    // Voreinstellungen: {"id": {"name": "...", "economy": 1..3, "expansion": 1..3, "combat": 1..3}}.
    // Ohne Block gibt es easy/normal/hard als 1/2/3 auf allen Achsen.
    if (j.contains("presets") && j["presets"].is_object()) {
        for (const auto& [id, o] : j["presets"].items()) {
            if (!o.is_object()) continue;
            sim::AiDef::Preset p;
            p.id = id;
            p.name = o.value("name", id);
            p.profile.economy = level3(o, "economy", 2);
            p.profile.expansion = level3(o, "expansion", 2);
            p.profile.combat = level3(o, "combat", 2);
            ai_.presets.push_back(std::move(p));
        }
    }
    if (ai_.presets.empty()) {
        ai_.presets.push_back({"easy", "Leicht", {1, 1, 1}});
        ai_.presets.push_back({"normal", "Normal", {2, 2, 2}});
        ai_.presets.push_back({"hard", "Schwer", {3, 3, 3}});
    }
    aiValid_ = true;
    log::info("ai: {} Regeln, {} Gegner, {} Voreinstellungen", ai_.rules.size(), ai_.opponents.size(), ai_.presets.size());
}
// Setzt ausserdem Tempo/Kapazitaet der Einwohner-Karren an allen residence-Defs (muss nach loadBuildings laufen).
bool Defs::loadPopulation(const std::string& file) {
    json j;
    if (!parseFile(file, j)) return false;
    population_ = {};
    f64 walkerSpeed = 1.0;
    i32 walkerCapacity = 2;
    if (j.contains("economy") && j["economy"].is_object()) {
        const json& e = j["economy"];
        population_.startMoney = e.value("startMoney", 0ll);
        if (e.contains("startStock")) parseGoodAmounts(e["startStock"], *this, "startStock", "economy", population_.startStock); // M20
        population_.moveInTicks = std::max(1, e.value("moveInTicks", 100));
        population_.moveOutTicks = std::max(1, e.value("moveOutTicks", 200));
        population_.advanceTicks = std::max(1, e.value("advanceTicks", 900));
        population_.declineTicks = std::max(1, e.value("declineTicks", 1200));
        population_.houseBuffer = std::max(1, e.value("houseBuffer", 4));
        population_.growthMaxTax = e.value("growthMaxTax", 120);
        population_.stayMaxTax = e.value("stayMaxTax", 160);
        population_.residentsPerWalker = std::max(0, e.value("residentsPerWalker", 0));
        walkerSpeed = e.value("walkerSpeed", 1.0);
        walkerCapacity = std::max(1, e.value("walkerCapacity", 2));
        // Warenverteilung (Devlog 043), beide fehlend = aus. houseShareStep deckelt auch die Lademenge je Fahrt,
        // ist also ein Durchsatz-Limit: unter cartCapacity braucht ein Haus entsprechend mehr Rundfahrten.
        population_.houseShareStep = std::max(0, e.value("houseShareStep", 0));
        // Leitplanke wie beim inputBuffer: liegt die Nachbestellschwelle so hoch, dass eine Karrenladung die
        // Luecke nicht mehr fuellt, wird houseBuffer nie erreicht — anheben und sagen.
        const i32 want = e.value("houseReorder", 0);
        const i32 lo = std::max(1, population_.houseBuffer - walkerCapacity + 1);
        population_.houseReorder = want <= 0 ? 0 : std::clamp(want, lo, population_.houseBuffer);
        if (want > 0 && population_.houseReorder != want)
            log::warn("defs: houseReorder {} passt nicht zu houseBuffer {} und walkerCapacity {} — auf {} gesetzt", want,
                      population_.houseBuffer, walkerCapacity, population_.houseReorder);
    }
    for (const json& t : j.value("tiers", json::array())) {
        sim::PopulationDef::Tier tier;
        tier.id = t.value("id", "");
        tier.name = t.value("name", tier.id);
        tier.maxResidents = std::max(1, t.value("maxResidents", 8));
        tier.taxH = static_cast<i32>(t.value("taxPerResidentPerMinute", 0.0) * 100.0 + 0.5);
        if (t.contains("needs")) log::warn("defs: tier '{}' has needs of its own; since Devlog 089 there is one list 'needs' for all tiers", tier.id);
        if (tier.id.empty()) {
            log::warn("defs: Stufe ohne id in {}", file);
            continue;
        }
        population_.tiers.push_back(std::move(tier));
    }
    if (population_.tiers.size() > sim::kMaxTiers) {
        log::warn("defs: mehr als {} Stufen — Rest ignoriert", sim::kMaxTiers);
        population_.tiers.resize(sim::kMaxTiers);
    }
    auto tierIndex = [&](const json& n, const char* key, const std::string& what) -> i32 {
        if (!n.contains(key)) return -1;
        const std::string id = n[key].is_string() ? n[key].get<std::string>() : std::string();
        for (usize t = 0; t < population_.tiers.size(); ++t)
            if (population_.tiers[t].id == id) return static_cast<i32>(t);
        log::warn("defs: unknown tier '{}' in '{}' of the need for {}", id, key, what);
        return -1;
    };
    for (const json& n : j.value("needs", json::array())) {
        sim::PopulationDef::Need need;
        std::string what;
        if (n.contains("goods") && n["goods"].is_array()) {
            for (const json& g : n["goods"]) {
                const int idx = goodIndex(g.get<std::string>());
                what += (what.empty() ? "" : "/") + g.get<std::string>();
                if (idx < 0) log::warn("defs: unbekannte Ware '{}' in population.json", g.get<std::string>());
                else need.goods.push_back(idx);
            }
        }
        if (need.goods.empty()) {
            log::warn("defs: need without a valid good skipped ({})", what);
            continue;
        }
        need.rateM = static_cast<i32>(n.value("perResidentPerMinute", 0.0) * 1000.0 + 0.5);
        need.residents = std::max(0, n.value("residents", 0));
        need.optional = n.value("optional", false);
        need.advanceTier = tierIndex(n, "advanceFrom", what);
        need.fromTier = need.advanceTier >= 0 ? need.advanceTier + 1 : std::max(0, tierIndex(n, "fromTier", what));
        if (n.contains("advanceFrom") && n.contains("fromTier")) log::warn("defs: need {} has both advanceFrom and fromTier; advanceFrom wins", what);
        population_.needs.push_back(std::move(need));
    }
    if (population_.needs.size() > sim::kMaxNeeds) {
        log::warn("defs: {} needs, allowed are {} — the rest is ignored", population_.needs.size(), sim::kMaxNeeds);
        population_.needs.resize(sim::kMaxNeeds);
    }
    // The basic goods of a tier together make its maxResidents (Devlog 089). If not, the sum counts: it is what the houses reach.
    for (usize t = 0; t < population_.tiers.size(); ++t) {
        i32 sum = 0;
        for (usize k = 0; k < population_.slots(); ++k)
            if (population_.role(k, t) == sim::NeedRole::Basic) sum += population_.needs[k].residents;
        sim::PopulationDef::Tier& tier = population_.tiers[t];
        if (sum != tier.maxResidents) {
            log::warn("defs: tier '{}': its basic goods make {} residents, maxResidents is {} — {} counts", tier.id, sum, tier.maxResidents, sum);
            tier.maxResidents = std::max(1, sum);
        }
    }
    const i32 speed = std::max(1, static_cast<i32>(walkerSpeed * 100.0 * sim::kTickSeconds + 0.5));
    for (sim::BuildingDef& d : buildings_) {
        if (!d.residence) continue;
        d.cartSpeed = speed;
        d.cartCapacity = walkerCapacity;
        if (d.carts <= 0) d.carts = 1;
    }
    log::info("defs: {} Bevoelkerungsstufen, Startgeld {}", population_.tiers.size(), population_.startMoney);
    return true;
}

bool Defs::loadGoods(const std::string& file) {
    json j;
    if (!parseFile(file, j)) return false;
    goods_.clear();
    for (const json& g : j.value("goods", json::array())) {
        GoodDef def;
        def.id = g.value("id", "");
        def.name = g.value("name", def.id);
        def.fertility = g.value("fertility", false);
        def.warm = g.value("warm", false);
        def.price = std::max(0, g.value("price", 0)); // M21
        if (def.id.empty()) {
            log::warn("defs: good ohne id in {}", file);
            continue;
        }
        goods_.push_back(std::move(def));
    }
    if (goods_.size() > sim::kMaxGoods) {
        log::error("defs: mehr als {} Waren — Fruchtbarkeits-Maske (u32) und Insel-Lager reichen nicht", sim::kMaxGoods);
        return false;
    }
    log::info("defs: {} Waren", goods_.size());
    return !goods_.empty();
}

// {"wood": 3, "tools": 1} -> Liste (Good-Index, Menge); unbekannte Waren werden mit Warnung uebersprungen.
static void parseGoodAmounts(const json& obj, const Defs& defs, const char* what, const std::string& owner,
                             std::vector<sim::GoodAmount>& out, const char* skipKey) {
    if (!obj.is_object()) {
        log::warn("defs: '{}' bei '{}' muss ein Objekt {{ware: menge}} sein", what, owner);
        return;
    }
    for (const auto& [key, val] : obj.items()) {
        if (skipKey && key == skipKey) continue;
        const int idx = defs.goodIndex(key);
        if (idx < 0) {
            log::warn("defs: unbekannte Ware '{}' in {} bei '{}'", key, what, owner);
            continue;
        }
        const i32 amount = val.is_number() ? val.get<i32>() : 0;
        if (amount <= 0) {
            log::warn("defs: Menge fuer '{}' in {} bei '{}' muss > 0 sein", key, what, owner);
            continue;
        }
        out.push_back({idx, amount});
    }
}

bool Defs::peekMapFrom(const std::string& file, MapInfo& out) {
    json j;
    if (!parseFile(file, j)) return false;
    out.path = file;
    out.name = j.value("name", std::filesystem::path(file).stem().string());
    out.size = {160, 160};
    if (j.contains("map") && j["map"].is_object()) out.size = {j["map"].value("width", 160), j["map"].value("height", 160)};
    out.islands = j.contains("islands") && j["islands"].is_array() ? static_cast<int>(j["islands"].size()) : 0;
    out.islandList.clear();
    if (out.islands > 0)
        for (const json& i : j["islands"]) {
            IslandPeek p;
            p.name = i.is_object() ? i.value("name", std::string("?")) : std::string("?");
            p.village = i.is_object() ? i.value("village", std::string()) : std::string();
            if (i.is_object() && i.contains("fertility") && i["fertility"].is_array())
                for (const json& f : i["fertility"])
                    if (f.is_string()) p.fertility.push_back(f.get<std::string>());
            out.islandList.push_back(std::move(p));
        }
    return out.islands > 0;
}

bool Defs::loadIslandsFrom(const std::string& file) {
    json j;
    if (!parseFile(file, j)) return false;
    mapgen_ = {};
    mapgen_.name = j.value("name", std::filesystem::path(file).stem().string()); // M18: Kartenname fuer Menue und Spielstand
    mapgen_.seed = j.value("seed", 1ull);
    if (j.contains("startStock")) parseGoodAmounts(j["startStock"], *this, "startStock", mapgen_.name, mapgen_.startStock); // kartenweiter Ersatz fuer das Paket je Partei (M20)
    if (j.contains("map")) {
        mapgen_.size.x = j["map"].value("width", 160);
        mapgen_.size.y = j["map"].value("height", 160);
    }
    mapgen_.forestThreshold = j.value("forestThreshold", mapgen_.forestThreshold);
    if (j.contains("mountains")) { // shares of the island radius (Devlog 076)
        mapgen_.rangeLength = j["mountains"].value("length", mapgen_.rangeLength);
        mapgen_.rangeWidth = j["mountains"].value("width", mapgen_.rangeWidth);
        mapgen_.rangeAside = j["mountains"].value("aside", mapgen_.rangeAside);
    }
    for (const json& o : j.value("deposits", json::array())) { // ore at the mountains (Devlog 080)
        sim::DepositRule rule;
        const std::string id = o.value("good", std::string());
        rule.good = goodIndex(id);
        rule.amount = o.value("amount", rule.amount);
        rule.count = std::clamp(o.value("count", rule.count), 0, 16);
        rule.countLarge = std::clamp(o.value("countLarge", rule.count), 0, 16); // without it all islands get the same
        rule.largeFrom = static_cast<u32>(std::max(0, o.value("largeFrom", 0)));
        if (rule.good < 0 || rule.amount <= 0) {
            log::warn("defs: deposits of '{}' on map '{}' ignored (unknown good or amount <= 0)", id, mapgen_.name);
            continue;
        }
        mapgen_.deposits.push_back(rule);
    }
    mapgen_.twoRiversRadius = j.value("twoRiversRadius", mapgen_.twoRiversRadius); // Fluesse (Devlog 029)
    for (const json& i : j.value("islands", json::array())) {
        sim::IslandGenDef def;
        def.name = i.value("name", "Insel");
        if (i.contains("center") && i["center"].is_array() && i["center"].size() == 2) {
            def.center.x = i["center"][0].get<f32>();
            def.center.y = i["center"][1].get<f32>();
        }
        def.radius = i.value("radius", 20.f);
        def.village = i.value("village", ""); // M21: Dorf-Profil (trade.json), aufgeloest in resolveDefs
        // Fluesse (Devlog 029): Datenregel "grosse Inseln zwei, kleine einer", je Insel ueberschreibbar
        def.rivers = std::max(0, i.value("rivers", def.radius >= mapgen_.twoRiversRadius ? 2 : 1));
        for (const json& fid : i.value("fertility", json::array())) {
            const int idx = goodIndex(fid.get<std::string>());
            if (idx < 0) {
                log::warn("defs: unbekannte Fruchtbarkeit '{}' bei Insel '{}'", fid.get<std::string>(), def.name);
                continue;
            }
            if (!goods_[static_cast<usize>(idx)].fertility)
                log::warn("defs: '{}' ist nicht als fertility markiert", goods_[static_cast<usize>(idx)].id);
            def.fertilityMask |= 1u << idx;
        }
        if (i.contains("startStock")) // bis M19 Insel-Eigenschaft; seit M20 gilt ein Startpaket je Partei (Karte oder population.json)
            log::warn("defs: startStock an Insel '{}' wird seit M20 ignoriert — Startpaket je Partei steht in population.json (economy.startStock) oder kartenweit", def.name);
        mapgen_.islands.push_back(std::move(def));
    }
    log::info("defs: {} Inseln, Karte {}x{}, Seed {}", mapgen_.islands.size(), mapgen_.size.x, mapgen_.size.y,
              mapgen_.seed);
    if (!buildings_.empty()) resolveDefs(); // --map nach load(): Dorf-IDs gegen die geladenen Defs aufloesen
    return !mapgen_.islands.empty();
}

// trade.json (M21): Verkaufsanteil und Dorf-Profile. Jedes Profil wird ein Gebaeude-Def (village.active) hinten in
// buildings_ — die Def-Indizes der normalen Gebaeude bleiben unveraendert. Preise kommen aus goods.json `price`.
void Defs::loadTrade(const std::string& file) {
    trade_ = {};
    for (usize g = 0; g < goods_.size() && g < sim::kMaxGoods; ++g) trade_.price[g] = goods_[g].price;
    std::erase_if(buildings_, [](const sim::BuildingDef& d) { return d.village.active; }); // erneutes Laden
    json j;
    if (!parseFile(file, j)) return;
    trade_.sellPercent = std::clamp(j.value("sellPercent", 50), 0, 100);
    const sim::BuildingDef* tpl = buildings_.empty() ? nullptr : &buildings_[0]; // Logistik-Defaults wie alle Defs
    for (const json& v : j.value("villages", json::array())) {
        sim::BuildingDef def;
        def.id = v.value("id", "");
        if (def.id.empty() || buildingIndex(def.id) >= 0) {
            log::warn("defs: Dorf ohne id oder mit doppelter id in {}", file);
            continue;
        }
        def.name = v.value("name", def.id);
        def.category = 0;
        def.footprint = {3, 3};
        def.terrainMask = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
        def.hub = true;
        def.indestructible = true;
        def.buildable = false;
        def.radius = std::max(1, v.value("radius", 5));
        def.village.active = true;
        def.village.roads = std::max(def.radius + 1, v.value("roads", def.radius + 1));
        if (v.value("roads", def.radius + 1) < def.radius + 1)
            log::warn("defs: Dorf '{}': roads muss >= radius + 1 sein — auf {} gesetzt", def.id, def.village.roads);
        auto parseSide = [&](const char* key, bool sell) {
            if (!v.contains(key) || !v[key].is_object()) return;
            for (const auto& [gid, spec] : v[key].items()) {
                const int gi = goodIndex(gid);
                if (gi < 0 || !spec.is_object()) {
                    log::warn("defs: Dorf '{}': unbekannte Ware oder ungueltiger Eintrag '{}' in {}", def.id, gid, key);
                    continue;
                }
                sim::BuildingDef::Village::Good g;
                g.good = gi;
                g.sell = sell;
                g.limit = std::max(0, spec.value("limit", 0));
                const int perMinute = std::max(0, spec.value("perMinute", 0));
                g.cycleTicks = perMinute > 0 ? std::max(1, static_cast<int>(sim::kTicksPerMinute) / perMinute) : 0;
                if (perMinute > 0 && static_cast<int>(sim::kTicksPerMinute) % perMinute != 0)
                    log::warn("defs: Dorf '{}': perMinute {} teilt {} nicht — gerundet auf alle {} Ticks", def.id, perMinute, sim::kTicksPerMinute, g.cycleTicks);
                def.storage = std::max(def.storage, g.limit);
                def.village.goods.push_back(g);
            }
        };
        parseSide("sells", true);
        parseSide("buys", false);
        if (tpl) {
            def.cartSpeed = tpl->cartSpeed;
            def.cartCapacity = tpl->cartCapacity;
            def.retryTicks = tpl->retryTicks;
        }
        def.carts = std::max(0, v.value("carts", 2));
        buildings_.push_back(std::move(def));
    }
    log::info("defs: Handel — {} Doerfer, Verkauf {} %", j.value("villages", json::array()).size(), trade_.sellPercent);
}

void Defs::resolveDefs() {
    for (const auto& [idx, id] : pendingShipyards_) {
        if (idx >= buildings_.size()) continue;
        const int si = shipIndex(id);
        if (si < 0) {
            log::warn("defs: Werft '{}': unbekannter Schiffstyp '{}' — Produktion deaktiviert", buildings_[idx].id, id);
            buildings_[idx].production.ship = -1;
        } else {
            buildings_[idx].production.ship = si;
        }
    }
    for (const PendingUpgradeTier& p : pendingUpgradeTiers_) {
        if (p.building >= buildings_.size()) continue;
        sim::BuildingDef& d = buildings_[p.building];
        if (p.upgrade >= static_cast<i32>(d.upgrades.size())) continue;
        i32& req = p.upgrade < 0 ? d.reqTier : d.upgrades[static_cast<usize>(p.upgrade)].reqTier;
        req = -1;
        for (usize t = 0; t < population_.tiers.size(); ++t)
            if (population_.tiers[t].id == p.tier) req = static_cast<i32>(t);
        if (req < 0) log::warn("defs: '{}'{}: unknown tier '{}' in requires — no requirement", d.id, p.upgrade < 0 ? "" : " (upgrade)", p.tier);
    }
    for (sim::IslandGenDef& isl : mapgen_.islands) {
        isl.villageDef = -1;
        if (isl.village.empty()) continue;
        isl.villageDef = villageIndex(isl.village);
        if (isl.villageDef < 0) log::warn("defs: Insel '{}': unbekanntes Dorf-Profil '{}'", isl.name, isl.village);
    }
}

int Defs::villageIndex(std::string_view id) const {
    for (usize i = 0; i < buildings_.size(); ++i)
        if (buildings_[i].village.active && buildings_[i].id == id) return static_cast<int>(i);
    return -1;
}

bool Defs::loadBuildings(const std::string& file) {
    json j;
    if (!parseFile(file, j)) return false;
    buildings_.clear();
    categories_.clear();
    pendingShipyards_.clear();
    pendingUpgradeTiers_.clear();
    for (const json& c : j.value("categories", json::array())) categories_.push_back(c.get<std::string>());
    // Build menu groups (Devlog 098): "menu" lists groups of categories; a category in no group gets one of its own
    menuGroups_.clear();
    std::vector<bool> grouped(categories_.size(), false);
    for (const json& g : j.value("menu", json::array())) {
        std::vector<u8> group;
        for (const json& c : g.is_array() ? g : json::array()) {
            const std::string name = c.is_string() ? c.get<std::string>() : std::string();
            const auto it = std::find(categories_.begin(), categories_.end(), name);
            if (it == categories_.end()) {
                log::warn("defs: unknown category '{}' in \"menu\" of {}", name, file);
                continue;
            }
            const usize ci = static_cast<usize>(it - categories_.begin());
            if (grouped[ci]) {
                log::warn("defs: category '{}' stands in two groups of \"menu\" in {}", name, file);
                continue;
            }
            grouped[ci] = true;
            group.push_back(static_cast<u8>(ci));
        }
        if (!group.empty()) menuGroups_.push_back(std::move(group));
    }
    for (usize c = 0; c < categories_.size(); ++c)
        if (!grouped[c]) menuGroups_.push_back({static_cast<u8>(c)});

    // Logistik-Defaults (Pull-Modell): werden in jede Def kopiert, damit die Sim keine zweite Def-Quelle braucht
    struct { i32 speed = 20, capacity = 2, outBuf = 4, inBuf = 4, fetch = 10, retry = 10; } lg;
    if (j.contains("logistics") && j["logistics"].is_object()) {
        const json& l = j["logistics"];
        const f64 tilesPerSecond = l.value("cartSpeed", 2.0);
        lg.speed = std::max(1, static_cast<i32>(tilesPerSecond * 100.0 * sim::kTickSeconds + 0.5)); // Hundertstel-Tiles/Tick
        lg.capacity = std::max(1, l.value("cartCapacity", 2));
        lg.outBuf = std::max(1, l.value("outputBuffer", 4));
        lg.inBuf = std::max(1, l.value("inputBuffer", 4));
        lg.fetch = std::max(0, l.value("fetchRadius", 10));
        lg.retry = std::max(1, l.value("retryTicks", 10));
    }

    const u32 defaultTerrain = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    // Def-Referenzen (Feld -> Hof, resource.buildings) werden nach dem Laden aller Defs aufgeloest
    std::vector<std::pair<usize, std::string>> fieldFor;
    std::vector<std::pair<usize, std::vector<std::string>>> resourceBuildings;
    for (const json& b : j.value("buildings", json::array())) {
        sim::BuildingDef def;
        def.id = b.value("id", "");
        def.name = b.value("name", def.id);
        if (def.id.empty()) {
            log::warn("defs: Gebaeude ohne id in {} uebersprungen", file);
            continue;
        }
        const std::string cat = b.value("category", "");
        const auto catIt = std::find(categories_.begin(), categories_.end(), cat);
        if (catIt == categories_.end()) {
            log::warn("defs: unbekannte Kategorie '{}' bei Gebaeude '{}'", cat, def.id);
            def.category = 0;
        } else {
            def.category = static_cast<u8>(catIt - categories_.begin());
        }
        if (b.contains("footprint") && b["footprint"].is_array() && b["footprint"].size() == 2) {
            def.footprint.x = std::clamp(b["footprint"][0].get<i32>(), 1, 4);
            def.footprint.y = std::clamp(b["footprint"][1].get<i32>(), 1, 4);
        }
        if (b.contains("terrain")) {
            for (const json& t : b["terrain"]) {
                const int ti = terrainByName(t.get<std::string>());
                if (ti < 0) log::warn("defs: unbekanntes Terrain '{}' bei Gebaeude '{}'", t.get<std::string>(), def.id);
                else def.terrainMask |= sim::terrainBit(static_cast<sim::Terrain>(ti));
            }
        } else {
            def.terrainMask = defaultTerrain;
        }
        if (def.terrainMask == 0) {
            log::warn("defs: Gebaeude '{}' hat kein gueltiges Terrain, nutze Default", def.id);
            def.terrainMask = defaultTerrain;
        }
        def.coast = b.value("coast", false);
        def.river = b.value("river", false); // Devlog 092: must touch a river (sim::PlaceError::NoRiver), turns towards it
        def.road = b.value("road", false);
        def.kontor = b.value("kontor", false);
        def.pier = b.value("pier", false);
        def.hub = b.value("hub", false);
        def.indestructible = b.value("indestructible", false);
        def.buildable = b.value("buildable", true);
        def.radius = b.value("radius", 0);
        def.storage = b.value("storage", 0);
        if (def.storage > 0 && !def.hub) log::warn("defs: '{}' hat storage, ist aber kein hub", def.id);
        if (b.contains("fertility")) {
            const std::string fid = b["fertility"].get<std::string>();
            def.fertilityGood = goodIndex(fid);
            if (def.fertilityGood < 0) log::warn("defs: unbekannte Fruchtbarkeit '{}' bei Gebaeude '{}'", fid, def.id);
        }
        if (b.contains("deposit")) { // mine (Devlog 082)
            const std::string id = b["deposit"].get<std::string>();
            def.depositGood = goodIndex(id);
            if (def.depositGood < 0) log::warn("defs: unknown good '{}' in deposit of '{}'", id, def.id);
        }
        if (b.contains("needsTerrain")) log::warn("defs: 'needsTerrain' bei '{}' ist veraltet — bitte 'resource' {{terrain: [..], radius, tiles}}", def.id);
        if (b.contains("resource") && b["resource"].is_object()) {
            const json& r = b["resource"];
            for (const json& t : r.value("terrain", json::array())) {
                const int ti = terrainByName(t.get<std::string>());
                if (ti < 0) log::warn("defs: unbekanntes resource.terrain '{}' bei Gebaeude '{}'", t.get<std::string>(), def.id);
                else def.resource.terrainMask |= sim::terrainBit(static_cast<sim::Terrain>(ti));
            }
            def.resource.radius = r.value("radius", 0);
            def.resource.tiles = std::max(1, r.value("tiles", 1));
            std::vector<std::string> ids;
            for (const json& bid : r.value("buildings", json::array())) ids.push_back(bid.get<std::string>());
            if (!ids.empty()) resourceBuildings.emplace_back(buildings_.size(), std::move(ids));
            if (def.resource.terrainMask == 0 && !r.contains("buildings"))
                log::warn("defs: resource bei '{}' braucht terrain oder buildings", def.id);
            if (def.resource.radius <= 0) log::warn("defs: resource bei '{}' braucht radius > 0", def.id);
        }
        def.field = b.value("field", false);
        if (b.contains("for")) fieldFor.emplace_back(buildings_.size(), b["for"].get<std::string>());
        if (def.field && def.footprint != IVec2{1, 1}) {
            log::warn("defs: Feld '{}' muss 1x1 sein", def.id);
            def.footprint = {1, 1};
        }
        if (b.contains("cost")) {
            const json& c = b["cost"];
            def.cost.money = c.value("money", 0);
            parseGoodAmounts(c, *this, "cost", def.id, def.cost.materials, "money");
        }
        if (b.contains("bridge")) { // Bruecke (Devlog 029): Strasse darf auf Fluss, kostet dort bridgeCost
            if (!def.road) {
                log::warn("defs: bridge bei '{}' wirkt nur an einer Strasse (road)", def.id);
            } else {
                const json& c = b["bridge"];
                def.bridge = true;
                def.bridgeCost.money = c.value("money", 0);
                parseGoodAmounts(c, *this, "bridge", def.id, def.bridgeCost.materials, "money");
                def.terrainMask |= sim::terrainBit(sim::Terrain::River);
            }
        }
        if (b.contains("production")) {
            const json& p = b["production"];
            if (!p.is_object() || p.contains("rate") || (p.contains("input") && !p["input"].is_object()) ||
                (p.contains("output") && !p["output"].is_string())) {
                log::warn("defs: 'production' bei '{}' hat das alte Format — erwartet {{input: {{ware: n}}, "
                          "output: \"ware\", outputAmount, cycleTicks}}; Produktion deaktiviert",
                          def.id);
            } else {
                if (p.contains("input")) parseGoodAmounts(p["input"], *this, "production.input", def.id, def.production.inputs);
                const std::string out = p.value("output", "");
                def.production.outputGood = out.empty() ? -1 : goodIndex(out);
                if (!out.empty() && def.production.outputGood < 0)
                    log::warn("defs: unbekannte Ausgangsware '{}' bei Gebaeude '{}'", out, def.id);
                def.production.outputAmount = p.value("outputAmount", 1);
                def.production.cycleTicks = p.value("cycleTicks", 0);
                if (p.contains("ship") && p["ship"].is_string()) { // Werft (M21): Schiffstyp statt Ware, aufgeloest in resolveDefs
                    pendingShipyards_.emplace_back(buildings_.size(), p["ship"].get<std::string>());
                    def.production.ship = 0x7FFF; // Platzhalter, damit active()/processor() schon beim Laden stimmen
                }
                if (def.production.outputGood >= 0 && def.production.cycleTicks <= 0) {
                    log::warn("defs: 'production.cycleTicks' bei '{}' fehlt oder <= 0; Produktion deaktiviert", def.id);
                    def.production.outputGood = -1;
                }
                if (def.production.inputs.size() > sim::kMaxInputs) {
                    log::warn("defs: '{}' hat {} Inputs, erlaubt sind {} — Rest ignoriert", def.id, def.production.inputs.size(), sim::kMaxInputs);
                    def.production.inputs.resize(sim::kMaxInputs);
                }
            }
        }
        // Logistik: Defaults + Overrides. Karren: Hub 1 (Kontor per JSON 2), Verarbeiter 1, sonst 0.
        def.cartSpeed = lg.speed;
        def.cartCapacity = lg.capacity;
        def.retryTicks = lg.retry;
        def.buffer = std::max(1, b.value("buffer", lg.outBuf));
        def.inputBuffer = std::max(1, b.value("inputBuffer", lg.inBuf));
        // Der Eingangspuffer ist seit Devlog 040 eine echte Obergrenze: der Karren laedt nur, was noch hineinpasst.
        // Liegt er unter dem Bedarf eines Zyklus, koennte der Betrieb nie starten (production.cpp verlangt
        // inStock[k] >= inputs[k].second) — frueher rettete ihn das Ueberschiessen. Deshalb hier anheben statt
        // stillschweigend blockieren; keine heutige Def ist betroffen (Werft 12 bei Bedarf 12/8, sonst Bedarf 1).
        for (const sim::GoodAmount& in : def.production.inputs)
            if (in.second > def.inputBuffer) {
                log::warn("defs: '{}' braucht {} je Zyklus, inputBuffer war {} — auf {} angehoben", def.id, in.second,
                          def.inputBuffer, in.second);
                def.inputBuffer = in.second;
            }
        def.fetchRadius = std::max(0, b.value("fetchRadius", lg.fetch));
        def.residence = b.value("residence", false);
        def.upkeepH = static_cast<i32>(b.value("upkeep", 0.0) * 100.0 + 0.5);
        def.carts = std::max(0, b.value("carts", def.hub || def.production.processor() || def.residence ? 1 : 0));
        if (def.carts > 0 && !def.hub && !def.production.processor() && !def.residence)
            log::warn("defs: '{}' hat Karren, ist aber weder Hub, Verarbeiter noch Wohnhaus", def.id);
        if (b.contains("requires") && b["requires"].is_object()) { // unlocked by residents (Devlog 081), written like for upgrades
            const json& r = b["requires"];
            def.reqResidents = std::max(0, r.value("residents", 0));
            if (r.contains("tier") && r["tier"].is_string()) pendingUpgradeTiers_.push_back({buildings_.size(), -1, r["tier"].get<std::string>()});
            else log::warn("defs: '{}': requires without a tier — no requirement", def.id);
        }
        // Ausbaustufen (Devlog 065): jede Stufe ersetzt Lager/Karren/Unterhalt; was fehlt, erbt sie von der Stufe davor.
        if (b.contains("upgrades") && b["upgrades"].is_array()) {
            if (!def.hub) log::warn("defs: '{}' hat upgrades, ist aber kein hub — Stufen wirken nur an Kontor/Markthaus", def.id);
            i32 storage = def.storage, carts = def.carts, upkeepH = def.upkeepH;
            for (const json& u : b["upgrades"]) {
                if (!u.is_object()) continue;
                if (def.upgrades.size() >= 255) {
                    log::warn("defs: '{}' hat mehr als 255 Ausbaustufen — Rest ignoriert", def.id);
                    break;
                }
                sim::BuildingDef::Upgrade up;
                up.name = u.value("name", def.name + " " + std::to_string(def.upgrades.size() + 2));
                if (u.contains("cost") && u["cost"].is_object()) {
                    const json& c = u["cost"];
                    up.cost.money = std::max(0, c.value("money", 0));
                    parseGoodAmounts(c, *this, "upgrades.cost", def.id, up.cost.materials, "money");
                }
                storage = up.storage = std::max(0, u.value("storage", storage));
                carts = up.carts = std::max(0, u.value("carts", carts));
                upkeepH = up.upkeepH = u.contains("upkeep") ? static_cast<i32>(u["upkeep"].get<f64>() * 100.0 + 0.5) : upkeepH;
                if (u.contains("requires") && u["requires"].is_object()) {
                    const json& r = u["requires"];
                    up.reqResidents = std::max(0, r.value("residents", 0));
                    if (r.contains("tier") && r["tier"].is_string())
                        pendingUpgradeTiers_.push_back({buildings_.size(), static_cast<i32>(def.upgrades.size()), r["tier"].get<std::string>()});
                }
                def.upgrades.push_back(std::move(up));
            }
        }
        // Strassen (M19) sind keine Gebaeude-Instanzen, sondern ein Byte im Tile: alles, was eine Instanz braeuchte,
        // waere still wirkungslos. Deshalb hier laut und erzwungen (wie die 1x1-Regel fuer Felder).
        if (def.road) {
            const bool hadExtras = def.footprint != IVec2{1, 1} || def.production.active() || def.carts != 0 || def.upkeepH != 0 ||
                                   def.hub || def.kontor || def.pier || def.field || def.residence || def.resource.active() ||
                                   def.storage != 0 || def.radius != 0;
            if (hadExtras) log::warn("defs: Strasse '{}' hat Gebaeude-Eigenschaften (Footprint/Produktion/Karren/Unterhalt/Hub/...) — ignoriert", def.id);
            def.footprint = {1, 1};
            def.production = {};
            def.resource = {};
            def.carts = 0;
            def.upkeepH = 0;
            def.storage = 0;
            def.radius = 0;
            def.upgrades.clear();
            def.hub = def.kontor = def.pier = def.field = def.residence = false;
            def.fieldFor = -1;
            // Surface and speed (Devlog 071): "roadLevel" 0 = dirt, 1 = stone; "speed" in percent of the cart speed.
            int level = b.value("roadLevel", 0);
            if (level < 0 || level >= static_cast<int>(sim::kRoadTypes)) {
                log::warn("defs: road '{}' has roadLevel {}, allowed are 0..{}", def.id, level, sim::kRoadTypes - 1);
                level = 0;
            }
            for (const sim::BuildingDef& o : buildings_)
                if (o.road && o.roadLevel == level) log::warn("defs: roads '{}' and '{}' have the same roadLevel {}", o.id, def.id, level);
            def.roadLevel = static_cast<u8>(level);
            def.roadSpeed = std::clamp(b.value("speed", 100), 10, 1000);
        }
        if (buildingIndex(def.id) >= 0) log::warn("defs: doppelte Gebaeude-id '{}'", def.id);
        buildings_.push_back(std::move(def));
    }
    for (const auto& [idx, id] : fieldFor) {
        const int owner = buildingIndex(id);
        if (owner < 0) log::warn("defs: unbekannter Hof '{}' bei Feld '{}'", id, buildings_[idx].id);
        else buildings_[idx].fieldFor = owner;
    }
    for (const auto& [idx, ids] : resourceBuildings)
        for (const std::string& id : ids) {
            const int ref = buildingIndex(id);
            if (ref < 0) log::warn("defs: unbekanntes resource.buildings '{}' bei '{}'", id, buildings_[idx].id);
            else buildings_[idx].resource.buildingDefs.push_back(static_cast<u16>(ref));
        }
    log::info("defs: {} Gebaeude, {} Kategorien", buildings_.size(), categories_.size());
    return !buildings_.empty();
}

bool Defs::loadScenarioFrom(const std::string& file, sim::Scenario& out) const {
    json j;
    if (!parseFile(file, j)) return false;
    out = {};
    out.island = static_cast<u8>(std::clamp(j.value("island", 1), 1, 255));
    out.roads = j.value("roads", true);
    if (j.contains("window") && j["window"].is_object()) { // Bauplatz-Suchfenster relativ zum Kontor (M18)
        const json& wj = j["window"];
        out.window = {wj.value("x", out.window.x), wj.value("y", out.window.y), std::max(1, wj.value("w", out.window.w)),
                      std::max(1, wj.value("h", out.window.h))};
    }
    auto parseItems = [&](const json& arr, std::vector<sim::ScenarioItem>& items) {
        for (const json& b : arr) {
            const std::string id = b.value("id", "");
            const int def = buildingIndex(id);
            if (def < 0) {
                log::warn("scenario: unbekanntes Gebaeude '{}' in {}", id, file);
                continue;
            }
            items.push_back({static_cast<u16>(def), std::max(1, b.value("count", 1))});
        }
    };
    parseItems(j.value("buildings", json::array()), out.items);
    // Zeitleiste: { "tick": N, "sail": {"island": 2} | {"tile": [x,y]} | "found": {"island": 2} |
    //              "load"/"unload": {"wood": 40} | "build": {"island": 2, "roads": true, "buildings": [...]} }
    for (const json& s : j.value("timeline", json::array())) {
        sim::TimelineStep st;
        st.tick = s.value("tick", 0ull);
        using K = sim::TimelineStep::Kind;
        if (s.contains("sail")) {
            st.kind = K::Sail;
            const json& a = s["sail"];
            st.island = static_cast<u8>(a.value("island", 0));
            if (a.contains("tile") && a["tile"].is_array() && a["tile"].size() == 2) st.tile = {a["tile"][0].get<i32>(), a["tile"][1].get<i32>()};
        } else if (s.contains("found")) {
            st.kind = K::Found;
            st.island = static_cast<u8>(s["found"].value("island", 0));
        } else if (s.contains("load") || s.contains("unload")) {
            const bool load = s.contains("load");
            st.kind = load ? K::Load : K::Unload;
            parseGoodAmounts(s[load ? "load" : "unload"], *this, load ? "load" : "unload", "timeline", st.goods);
        } else if (s.contains("build")) {
            st.kind = K::Build;
            const json& b = s["build"];
            st.island = static_cast<u8>(b.value("island", out.island));
            st.roads = b.value("roads", true);
            st.ensure = b.value("ensure", false); // Devlog 089: totals, placed once they are unlocked
            if (b.contains("window") && b["window"].is_object()) { // eigenes Fenster fuer diese Insel (M18)
                const json& wj = b["window"];
                st.window = {wj.value("x", out.window.x), wj.value("y", out.window.y), std::max(1, wj.value("w", out.window.w)),
                             std::max(1, wj.value("h", out.window.h))};
            }
            parseItems(b.value("buildings", json::array()), st.items);
        } else if (s.contains("route")) {
            // "route": { "stops": [ { "island": 2, "load": {"tobacco": 50}, "unload": {"wood": 20} }, { "island": 1, ... } ] }
            st.kind = K::Route;
            st.route.active = true;
            const json& stops = s["route"].value("stops", json::array());
            st.route.stops.assign(std::min(stops.size(), sim::kMaxRouteStops), sim::RouteStop{}); // M21: 2..8 Stops
            for (usize k = 0; k < st.route.stops.size(); ++k) {
                sim::RouteStop& stop = st.route.stops[k];
                stop.island = static_cast<u8>(stops[k].value("island", 0));
                std::vector<sim::GoodAmount> load, unload;
                if (stops[k].contains("load")) parseGoodAmounts(stops[k]["load"], *this, "load", "route", load);
                if (stops[k].contains("unload")) parseGoodAmounts(stops[k]["unload"], *this, "unload", "route", unload);
                for (const sim::GoodAmount& g : load) stop.goods.emplace_back(g.first, g.second);
                for (const sim::GoodAmount& g : unload) stop.goods.emplace_back(g.first, -g.second);
                if (stops[k].contains("wait") && stops[k]["wait"].is_object()) { // M21: {"wait": {"tobacco": 20}} = liegen bleiben, bis 20 an Bord
                    std::vector<sim::GoodAmount> wait;
                    parseGoodAmounts(stops[k]["wait"], *this, "wait", "route", wait);
                    if (!wait.empty()) { stop.waitGood = wait[0].first; stop.waitAmount = wait[0].second; }
                }
            }
        } else {
            log::warn("scenario: Zeitleisten-Schritt bei Tick {} ohne sail/found/load/unload/build/route", st.tick);
            continue;
        }
        out.timeline.push_back(std::move(st));
    }
    std::stable_sort(out.timeline.begin(), out.timeline.end(), [](const sim::TimelineStep& a, const sim::TimelineStep& b) { return a.tick < b.tick; });
    log::info("scenario: {} — {} Eintraege, Insel {}, {} Zeitleisten-Schritte", file, out.items.size(), out.island, out.timeline.size());
    return true;
}

int Defs::buildingIndex(std::string_view id) const {
    for (usize i = 0; i < buildings_.size(); ++i)
        if (buildings_[i].id == id) return static_cast<int>(i);
    return -1;
}

int Defs::goodIndex(std::string_view id) const {
    for (usize i = 0; i < goods_.size(); ++i)
        if (goods_[i].id == id) return static_cast<int>(i);
    return -1;
}

const GoodDef* Defs::good(std::string_view id) const {
    const int i = goodIndex(id);
    return i < 0 ? nullptr : &goods_[static_cast<usize>(i)];
}

const char* Defs::goodName(i32 index) const {
    if (index < 0 || static_cast<usize>(index) >= goods_.size()) return "?";
    return goods_[static_cast<usize>(index)].name.c_str();
}

u32 Defs::warmGoods() const {
    u32 mask = 0;
    for (usize g = 0; g < goods_.size() && g < sim::kMaxGoods; ++g)
        if (goods_[g].warm) mask |= 1u << g;
    return mask;
}

std::string Defs::fertilityNames(u32 mask) const {
    std::string out;
    for (usize i = 0; i < goods_.size(); ++i) {
        if (!(mask & (1u << i))) continue;
        if (!out.empty()) out += ", ";
        out += goods_[i].name;
    }
    return out.empty() ? "-" : out;
}

} // namespace neuland::data

namespace neuland::data {

int Defs::shipIndex(std::string_view id) const {
    for (usize i = 0; i < ships_.size(); ++i)
        if (ships_[i].id == id) return static_cast<int>(i);
    return -1;
}

bool Defs::loadShips(const std::string& file) {
    json j;
    if (!parseFile(file, j)) return false;
    ships_.clear();
    nav_ = {};
    if (j.contains("nav") && j["nav"].is_object()) {
        nav_.coastPenalty = std::max(1, j["nav"].value("coastPenalty", 3));
        nav_.foundRadius = std::max(1, j["nav"].value("foundRadius", 4));
        nav_.maxNodes = std::max(1, j["nav"].value("maxNodes", nav_.maxNodes));                      // M18.5: Knotengrenze der Wasser-Suche
        nav_.waterSearchRadius = std::max(0, j["nav"].value("waterSearchRadius", nav_.waterSearchRadius)); // Ringe von nearestWater
    }
    for (const json& s : j.value("ships", json::array())) {
        sim::ShipDef def;
        def.id = s.value("id", "");
        def.name = s.value("name", def.id);
        const f64 tilesPerSecond = s.value("speed", 3.0);
        def.speedQ = std::max(1, static_cast<i32>(tilesPerSecond * sim::kPosScale * sim::kTickSeconds + 0.5));
        def.turnTicks = std::max(1, s.value("turnTicks", 2));
        def.holdSlots = std::max(0, s.value("holdSlots", 4));
        def.slotCapacity = std::max(1, s.value("slotCapacity", 50));
        def.costMoney = std::max(0, s.value("cost", 0)); // M21: Werft-Auftrag
        if (def.id.empty()) {
            log::warn("defs: Schiff ohne id in {}", file);
            continue;
        }
        ships_.push_back(std::move(def));
    }
    log::info("defs: {} Schiffstypen, Kuesten-Penalty {}", ships_.size(), nav_.coastPenalty);
    return true;
}

// audio.json: Lautstaerken, Musik-Playlist, Ambiente-Layer, One-Shots. Muss nach loadBuildings laufen,
// weil die Layer Gebaeude-IDs auf Def-Indizes aufloesen. Fehlt oder klemmt etwas, bleibt audio_.valid false
// und das Spiel startet stumm — Ton ist nie eine Startbedingung.
void Defs::loadAudio(const std::string& file) {
    audio_ = {};
    json j;
    if (!parseFile(file, j)) return;

    if (j.contains("volumes") && j["volumes"].is_object()) {
        const json& v = j["volumes"];
        audio_.volMaster = std::clamp(v.value("master", 0.85f), 0.f, 1.f);
        audio_.volMusic = std::clamp(v.value("music", 0.5f), 0.f, 1.f);
        audio_.volAmbience = std::clamp(v.value("ambience", 0.75f), 0.f, 1.f);
        audio_.volSfx = std::clamp(v.value("sfx", 0.8f), 0.f, 1.f);
    }

    if (j.contains("music") && j["music"].is_object()) {
        const json& m = j["music"];
        for (const json& t : m.value("tracks", json::array()))
            if (t.is_string()) audio_.tracks.push_back(t.get<std::string>());
        audio_.musicCrossfade = std::max(0.f, m.value("crossfadeSeconds", 6.f));
        audio_.musicGapMin = std::max(0.f, m.value("gapMinSeconds", 25.f));
        audio_.musicGapMax = std::max(audio_.musicGapMin, m.value("gapMaxSeconds", 70.f));
        audio_.musicStartDelay = std::max(0.f, m.value("startDelaySeconds", 5.f));
    }

    if (j.contains("ambience") && j["ambience"].is_object()) {
        const json& a = j["ambience"];
        audio_.slewPerSecond = std::max(0.01f, a.value("slewPerSecond", 1.4f));
        audio_.buildingMinZoom = a.value("buildingMinZoom", 1.f);
        audio_.sampleStride = std::clamp(a.value("sampleStride", 2), 1, 8);
        if (a.contains("zoomVolume") && a["zoomVolume"].is_object()) {
            const json& z = a["zoomVolume"];
            ZoomVolume& zv = audio_.zoomVolume;
            zv.curve.min = std::max(0.01f, z.value("minZoom", zv.curve.min));
            zv.curve.max = std::max(zv.curve.min, z.value("maxZoom", zv.curve.max));
            zv.curve.exp = std::max(0.05f, z.value("exp", zv.curve.exp));
            zv.minVolume = std::clamp(z.value("minVolume", zv.minVolume), 0.f, 1.f);
        }
        for (const json& l : a.value("layers", json::array())) {
            AudioLayerDef def;
            def.id = l.value("id", "");
            def.file = l.value("file", "");
            if (def.id.empty() || def.file.empty()) {
                log::warn("audio: Layer ohne id/file in {}", file);
                continue;
            }
            const std::string src = l.value("source", "terrain");
            if (src == "terrain") def.source = AudioSource::Terrain;
            else if (src == "residents") def.source = AudioSource::Residents;
            else if (src == "buildings") def.source = AudioSource::Buildings;
            else if (src == "ships") def.source = AudioSource::Ships;
            else {
                log::warn("audio: Layer {} hat unbekanntes source '{}'", def.id, src);
                continue;
            }
            bool ok = true;
            for (const json& t : l.value("terrain", json::array())) {
                const int ti = terrainByName(t.get<std::string>());
                if (ti < 0) {
                    log::warn("audio: Layer {} nennt unbekanntes Terrain '{}'", def.id, t.get<std::string>());
                    ok = false;
                    break;
                }
                def.terrainMask |= 1u << ti;
            }
            for (const json& b : l.value("buildings", json::array())) {
                const int bi = buildingIndex(b.get<std::string>());
                if (bi < 0) {
                    log::warn("audio: Layer {} nennt unbekanntes Gebaeude '{}'", def.id, b.get<std::string>());
                    ok = false;
                    break;
                }
                def.buildings.push_back(static_cast<u16>(bi));
            }
            if (!ok) continue;
            if (def.source == AudioSource::Terrain && def.terrainMask == 0) {
                log::warn("audio: Terrain-Layer {} ohne terrain[]", def.id);
                continue;
            }
            if (def.source == AudioSource::Buildings && def.buildings.empty()) {
                log::warn("audio: Gebaeude-Layer {} ohne buildings[]", def.id);
                continue;
            }
            def.requireWorking = l.value("requireWorking", true);
            def.gain = std::max(0.f, l.value("gain", 1.f));
            def.radius = std::max(1.f, l.value("radius", 16.f));
            if (l.contains("curve") && l["curve"].is_object()) {
                const json& c = l["curve"];
                def.curve.min = c.value("min", 0.f);
                def.curve.max = c.value("max", 1.f);
                def.curve.exp = std::max(0.05f, c.value("exp", 1.f));
            }
            if (audio_.layerIndex(def.id) >= 0) {
                log::warn("audio: doppelte Layer-id {}", def.id);
                continue;
            }
            audio_.layers.push_back(std::move(def));
        }
    }

    if (j.contains("sfx") && j["sfx"].is_object()) {
        const json& s = j["sfx"];
        audio_.sfxBuild = s.value("build", "");
        audio_.sfxDemolish = s.value("demolish", "");
        audio_.sfxError = s.value("error", "");
        audio_.sfxLevelUp = s.value("levelup", "");
    }

    audio_.valid = !audio_.layers.empty() || !audio_.tracks.empty();
    log::info("audio: {} Tracks, {} Ambiente-Layer", audio_.tracks.size(), audio_.layers.size());
}

// Antrieb einer Animation beim Namen (models.json "drive").
AnimDriveDef animDriveByName(std::string_view name, AnimDriveDef def) {
    if (name == "work") return AnimDriveDef::Work;
    if (name == "distance") return AnimDriveDef::Distance;
    if (name == "time") return AnimDriveDef::Time;
    return def;
}

} // namespace neuland::data

namespace neuland::data {

SaveDefs Defs::saveDefs() const {
    SaveDefs sd;
    sd.buildings = buildings_;
    sd.ships = ships_;
    sd.population = &population_;
    for (const GoodDef& g : goods_) sd.goodIds.push_back(g.id);
    sd.deposits = mapgen_.deposits;
    return sd;
}

} // namespace neuland::data
