#include "data/save.h"

#include "core/hash.h"
#include "core/log.h"
#include "core/utf8.h"
#include "data/defs.h"
#include "sim/trade.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <type_traits>
#include <utility>

using nlohmann::json;

namespace neuland::data {

namespace {

// Enum-IDs (stabil, unabhaengig von den deutschen Anzeigenamen der Sim)
const char* const kWorkStatusIds[sim::kWorkStatusCount] = {"none", "working", "not_connected", "no_road", "no_resource", "missing_input",
                                                            "storage_full", "no_order",  "exhausted"};
const char* const kCartStateIds[sim::kCartStateCount] = {"idle", "to_source", "to_home"};
const char* const kShipStateIds[sim::kShipStateCount] = {"idle", "moving", "docked"};
const char* const kPlayerKindIds[sim::kPlayerKindCount] = {"none", "human", "ai", "neutral"};
const char* const kAiGoalIds[sim::kAiGoalCount] = {"none",     "connect", "efficiency", "supply", "housing",
                                                  "taxes",    "demolish", "sea",       "trade",  "expand"};
const char* const kAiSeaPhaseIds[sim::kAiSeaPhaseCount] = {"idle", "loading", "sailing", "founding", "unloading", "colonizing", "trading", "failed"};

template <int N> int idIndex(const char* const (&ids)[N], const std::string& s) {
    for (int i = 0; i < N; ++i)
        if (s == ids[i]) return i;
    return -1;
}

std::string hashHex(u64 h) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

// Fehler waehrend des Einlesens: wird als Exception durch die verschachtelten Parser nach oben gereicht.
struct LoadFail {
    LoadError error;
    std::string what;
};
[[noreturn]] void fail(LoadError e, std::string what) { throw LoadFail{e, std::move(what)}; }

// Passt der JSON-Wert als Ganzzahl in T? nlohmann schneidet sonst still ab: get<u8>() auf 300 liefert 44,
// get<u16>() auf 65537 liefert 1 — und ein abgeschnittener Index besteht danach jede Bereichspruefung.
template <class T> bool intFits(const json& f) {
    if (!f.is_number_integer()) return false;
    if (f.is_number_unsigned()) return std::in_range<T>(f.get<u64>());
    return std::in_range<T>(f.get<i64>());
}
// Array-Element als Ganzzahl mit Bereichspruefung
template <class T> T elem(const json& a, usize i, const char* what) {
    if (!a.is_array() || i >= a.size() || !intFits<T>(a[i])) fail(LoadError::Corrupt, std::string(what) + ": Element ausserhalb des Wertebereichs");
    return a[i].get<T>();
}

json ivec(IVec2 v) { return json::array({v.x, v.y}); }
IVec2 toIVec(const json& j, const char* what) {
    if (!j.is_array() || j.size() != 2 || !intFits<i32>(j[0]) || !intFits<i32>(j[1])) fail(LoadError::Corrupt, what);
    return {j[0].get<i32>(), j[1].get<i32>()};
}

json pathJson(const std::vector<IVec2>& path) {
    json a = json::array();
    for (const IVec2& p : path) { a.push_back(p.x); a.push_back(p.y); }
    return a;
}
std::vector<IVec2> toPath(const json& j, const char* what) {
    if (!j.is_array() || j.size() % 2 != 0) fail(LoadError::Corrupt, what);
    std::vector<IVec2> out;
    out.reserve(j.size() / 2);
    for (usize i = 0; i + 1 < j.size(); i += 2) {
        if (!intFits<i32>(j[i]) || !intFits<i32>(j[i + 1])) fail(LoadError::Corrupt, what);
        out.push_back({j[i].get<i32>(), j[i + 1].get<i32>()});
    }
    return out;
}

// Pflichtfeld mit Typpruefung
const json& field(const json& j, const char* key, const char* what) {
    if (!j.is_object() || !j.contains(key)) fail(LoadError::Corrupt, std::string(what) + ": '" + key + "' fehlt");
    return j[key];
}
template <class T> T num(const json& j, const char* key, const char* what) {
    const json& f = field(j, key, what);
    if (!f.is_number()) fail(LoadError::Corrupt, std::string(what) + ": '" + key + "' ist keine Zahl");
    if constexpr (std::is_integral_v<T>) // kein Bruch, kein stilles Abschneiden (s. intFits)
        if (!intFits<T>(f)) fail(LoadError::Corrupt, std::string(what) + ": '" + key + "' ausserhalb des Wertebereichs");
    return f.get<T>();
}
template <class T> T numOr(const json& j, const char* key, T def) {
    return j.is_object() && j.contains(key) && j[key].is_number() ? j[key].get<T>() : def;
}
bool boolean(const json& j, const char* key, const char* what) {
    const json& f = field(j, key, what);
    if (!f.is_boolean()) fail(LoadError::Corrupt, std::string(what) + ": '" + key + "' ist kein bool");
    return f.get<bool>();
}
std::string str(const json& j, const char* key, const char* what) {
    const json& f = field(j, key, what);
    if (!f.is_string()) fail(LoadError::Corrupt, std::string(what) + ": '" + key + "' ist kein String");
    return f.get<std::string>();
}

// --- Waren / Defs als IDs --------------------------------------------------------------------------------------

json goodJson(const SaveDefs& d, i32 good) {
    if (good < 0) return nullptr;
    if (static_cast<usize>(good) >= d.goodIds.size()) return good; // unbekannter Index: Zahl (kommt in der Praxis nicht vor)
    return d.goodIds[static_cast<usize>(good)];
}
i32 toGood(const SaveDefs& d, const json& j, const char* what) {
    if (j.is_null()) return -1;
    if (j.is_number_integer()) { // unbekannter Index (goodJson): Bereich prueft validateLoaded
        if (!intFits<i32>(j)) fail(LoadError::Corrupt, std::string(what) + ": Ware ausserhalb");
        return j.get<i32>();
    }
    if (!j.is_string()) fail(LoadError::Corrupt, std::string(what) + ": Ware ist weder ID noch null");
    const std::string id = j.get<std::string>();
    for (usize i = 0; i < d.goodIds.size(); ++i)
        if (d.goodIds[i] == id) return static_cast<i32>(i);
    fail(LoadError::UnknownId, std::string(what) + ": unbekannte Ware '" + id + "'");
}

json defJson(const SaveDefs& d, u16 def) {
    return def < d.buildings.size() ? json(d.buildings[def].id) : json(def);
}
u16 toDef(const SaveDefs& d, const json& j, const char* what) {
    if (j.is_number_integer()) {
        if (!intFits<int>(j)) fail(LoadError::Corrupt, std::string(what) + ": Enum-Wert ausserhalb");
        if (!intFits<u16>(j)) fail(LoadError::Corrupt, std::string(what) + ": def ausserhalb");
        return j.get<u16>();
    }
    if (!j.is_string()) fail(LoadError::Corrupt, std::string(what) + ": def ist keine ID");
    const std::string id = j.get<std::string>();
    for (usize i = 0; i < d.buildings.size(); ++i)
        if (d.buildings[i].id == id) return static_cast<u16>(i);
    fail(LoadError::UnknownId, std::string(what) + ": unbekannte Gebaeude-Def '" + id + "'");
}

json shipDefJson(const SaveDefs& d, u16 def) {
    return def < d.ships.size() ? json(d.ships[def].id) : json(def);
}
u16 toShipDef(const SaveDefs& d, const json& j, const char* what) {
    if (j.is_number_integer()) {
        if (!intFits<u16>(j)) fail(LoadError::Corrupt, std::string(what) + ": def ausserhalb");
        return j.get<u16>();
    }
    if (!j.is_string()) fail(LoadError::Corrupt, std::string(what) + ": def ist keine ID");
    const std::string id = j.get<std::string>();
    for (usize i = 0; i < d.ships.size(); ++i)
        if (d.ships[i].id == id) return static_cast<u16>(i);
    fail(LoadError::UnknownId, std::string(what) + ": unbekannter Schiffstyp '" + id + "'");
}

json tierJson(const SaveDefs& d, u8 tier) {
    if (d.population && tier < d.population->tiers.size() && !d.population->tiers[tier].id.empty()) return d.population->tiers[tier].id;
    return tier;
}
u8 toTier(const SaveDefs& d, const json& j, const char* what) {
    if (j.is_number_integer()) {
        if (!intFits<u8>(j)) fail(LoadError::Corrupt, std::string(what) + ": tier ausserhalb");
        return j.get<u8>();
    }
    if (!j.is_string()) fail(LoadError::Corrupt, std::string(what) + ": tier ist keine ID");
    const std::string id = j.get<std::string>();
    if (d.population)
        for (usize i = 0; i < d.population->tiers.size(); ++i)
            if (d.population->tiers[i].id == id) return static_cast<u8>(i);
    fail(LoadError::UnknownId, std::string(what) + ": unbekannte Bevoelkerungsstufe '" + id + "'");
}

template <int N> json enumJson(const char* const (&ids)[N], int v) { return v >= 0 && v < N ? json(ids[v]) : json(v); }
template <int N> int toEnum(const char* const (&ids)[N], const json& j, const char* what) {
    if (j.is_number_integer()) {
        const int v = intFits<int>(j) ? j.get<int>() : -1;
        if (v < 0 || v >= N) fail(LoadError::Corrupt, std::string(what) + ": Enum-Wert ausserhalb");
        return v;
    }
    if (!j.is_string()) fail(LoadError::Corrupt, std::string(what) + ": Enum ist kein String");
    const int v = idIndex(ids, j.get<std::string>());
    if (v < 0) fail(LoadError::Corrupt, std::string(what) + ": unbekannter Enum-Wert '" + j.get<std::string>() + "'");
    return v;
}

sim::PlayerKind toPlayerKind(const json& j) { return static_cast<sim::PlayerKind>(toEnum(kPlayerKindIds, j, "player.kind")); }
sim::AiGoal toAiGoal(const json& j) { return static_cast<sim::AiGoal>(toEnum(kAiGoalIds, j, "ai.goal")); }
sim::AiSeaPhase toAiSeaPhase(const json& j) { return static_cast<sim::AiSeaPhase>(toEnum(kAiSeaPhaseIds, j, "ai.sea.phase")); }

// --- Tiles (RLE) -----------------------------------------------------------------------------------------------

json tilesJson(const sim::World& w) {
    // Triple: terrain-Name, island, Lauflaenge — row-major. Die Karte ist grossflaechig Wasser, RLE lohnt sich.
    json a = json::array();
    usize i = 0;
    const usize n = w.tiles.size();
    while (i < n) {
        const sim::Tile& t = w.tiles[i];
        usize run = 1;
        while (i + run < n && w.tiles[i + run].terrain == t.terrain && w.tiles[i + run].island == t.island) ++run;
        a.push_back(terrainName(t.terrain));
        a.push_back(t.island);
        a.push_back(run);
        i += run;
    }
    return a;
}
void readTiles(const json& a, sim::World& w) {
    if (!a.is_array() || a.size() % 3 != 0) fail(LoadError::Corrupt, "tiles: kein RLE-Array");
    const usize n = static_cast<usize>(w.size.x) * static_cast<usize>(w.size.y);
    w.tiles.assign(n, sim::Tile{});
    usize pos = 0;
    for (usize k = 0; k + 2 < a.size(); k += 3) {
        if (!a[k].is_string() || !a[k + 1].is_number_integer() || !a[k + 2].is_number_integer()) fail(LoadError::Corrupt, "tiles: Triple");
        const int terrain = terrainByName(a[k].get<std::string>());
        const int island = a[k + 1].get<int>();
        const i64 run = a[k + 2].get<i64>();
        if (terrain < 0 || island < 0 || island > 255 || run <= 0 || pos + static_cast<usize>(run) > n) fail(LoadError::Corrupt, "tiles: Werte");
        for (i64 r = 0; r < run; ++r, ++pos) {
            w.tiles[pos].terrain = static_cast<sim::Terrain>(terrain);
            w.tiles[pos].island = static_cast<u8>(island);
        }
    }
    if (pos != n) fail(LoadError::Corrupt, "tiles: Lauflaengen decken die Karte nicht");
}

// --- Inseln ----------------------------------------------------------------------------------------------------

// --- Strassen (RLE, v7 / M19) --------------------------------------------------------------------------------------
// Paare (owner, run) ueber den Tile-Raum, row-major — getrennt von der Terrain-RLE, damit Strassen deren lange
// Wasser-/Gras-Laeufe nicht zerhacken. Der Besitzer ist eine Zahl, kein Def-Verweis: nichts haengt an der Defs-Reihenfolge.
json roadsJson(const std::vector<u8>& owner) {
    json a = json::array();
    usize i = 0;
    const usize n = owner.size();
    while (i < n) {
        usize run = 1;
        while (i + run < n && owner[i + run] == owner[i]) ++run;
        a.push_back(owner[i]);
        a.push_back(run);
        i += run;
    }
    return a;
}
// One byte of every tile (roadOwner or roadType) as RLE.
json roadsJson(const sim::World& w, u8 sim::Tile::* field) {
    std::vector<u8> v(w.tiles.size());
    for (usize i = 0; i < v.size(); ++i) v[i] = w.tiles[i].*field;
    return roadsJson(v);
}
void readRoads(const json& a, sim::World& w, u8 sim::Tile::* field, i64 maxValue) {
    if (!a.is_array() || a.size() % 2 != 0) fail(LoadError::Corrupt, "roads: kein RLE-Array");
    const usize n = w.tiles.size();
    usize pos = 0;
    for (usize k = 0; k + 1 < a.size(); k += 2) {
        if (!a[k].is_number_integer() || !a[k + 1].is_number_integer()) fail(LoadError::Corrupt, "roads: Paar");
        const i64 value = a[k].get<i64>();
        const i64 run = a[k + 1].get<i64>();
        if (value < 0 || value > maxValue || run <= 0 || pos + static_cast<usize>(run) > n)
            fail(LoadError::Corrupt, "roads: Werte");
        for (i64 r = 0; r < run; ++r, ++pos) w.tiles[pos].*field = static_cast<u8>(value);
    }
    if (pos != n) fail(LoadError::Corrupt, "roads: Lauflaengen decken die Karte nicht");
}

json islandJson(const SaveDefs& d, const sim::Island& isl) {
    json j;
    j["id"] = isl.id;
    j["name"] = isl.name;
    j["bbox"] = json::array({isl.bbox.x, isl.bbox.y, isl.bbox.w, isl.bbox.h});
    json fert = json::array();
    for (usize g = 0; g < sim::kMaxGoods; ++g)
        if (isl.fertilityMask & (1u << g)) fert.push_back(goodJson(d, static_cast<i32>(g)));
    j["fertility"] = fert;
    j["landTiles"] = isl.landTiles;
    // Je Partei eine Niederlassung (M12): Lager, Steuersaetze, Kontor. Feste Laenge = sim::kMaxPlayers.
    json cities = json::array();
    for (const sim::IslandCity& c : isl.cities) {
        json cj;
        cj["kontor"] = c.kontor;
        json stock = json::object();
        for (usize g = 0; g < sim::kMaxGoods; ++g)
            if (c.stock[g] != 0) {
                const json key = goodJson(d, static_cast<i32>(g));
                stock[key.is_string() ? key.get<std::string>() : std::to_string(g)] = c.stock[g];
            }
        cj["stock"] = stock;
        cj["taxRate"] = json::array({c.taxRate[0], c.taxRate[1], c.taxRate[2], c.taxRate[3]});
        json trade = json::object(); // M21: Handelsauftraege, spaerlich
        for (usize g = 0; g < sim::kMaxGoods; ++g)
            if (c.trade[g] != 0) {
                const json key = goodJson(d, static_cast<i32>(g));
                trade[key.is_string() ? key.get<std::string>() : std::to_string(g)] = c.trade[g];
            }
        cj["trade"] = trade;
        cities.push_back(std::move(cj));
    }
    j["cities"] = cities;
    return j;
}
sim::Island readIsland(const SaveDefs& d, const json& j, usize index) {
    sim::Island isl;
    const int id = num<int>(j, "id", "island");
    if (id != static_cast<int>(index) + 1) fail(LoadError::Corrupt, "island: id passt nicht zur Position");
    isl.id = static_cast<u8>(id);
    isl.name = str(j, "name", "island");
    const json& bb = field(j, "bbox", "island");
    if (!bb.is_array() || bb.size() != 4) fail(LoadError::Corrupt, "island: bbox");
    isl.bbox = {elem<i32>(bb, 0, "island.bbox"), elem<i32>(bb, 1, "island.bbox"), elem<i32>(bb, 2, "island.bbox"), elem<i32>(bb, 3, "island.bbox")};
    for (const json& f : field(j, "fertility", "island")) {
        const i32 g = toGood(d, f, "island.fertility");
        if (g >= 0 && static_cast<usize>(g) < sim::kMaxGoods) isl.fertilityMask |= 1u << g;
    }
    isl.landTiles = num<u32>(j, "landTiles", "island");
    const json& cities = field(j, "cities", "island");
    if (!cities.is_array() || cities.size() != sim::kMaxPlayers) fail(LoadError::Corrupt, "island: cities");
    for (usize p = 0; p < sim::kMaxPlayers; ++p) {
        sim::IslandCity& c = isl.cities[p];
        const json& cj = cities[p];
        if (!cj.is_object()) fail(LoadError::Corrupt, "island: city");
        c.kontor = num<sim::BuildingHandle>(cj, "kontor", "island.city");
        const json& stock = field(cj, "stock", "island.city");
        if (!stock.is_object()) fail(LoadError::Corrupt, "island: stock");
        for (auto it = stock.begin(); it != stock.end(); ++it) {
            const i32 g = toGood(d, json(it.key()), "island.stock");
            if (g < 0 || static_cast<usize>(g) >= sim::kMaxGoods || !it.value().is_number_integer()) fail(LoadError::Corrupt, "island: stock");
            c.stock[static_cast<usize>(g)] = it.value().get<i32>();
        }
        const json& tax = field(cj, "taxRate", "island.city");
        if (!tax.is_array() || tax.size() != sim::kMaxTiers) fail(LoadError::Corrupt, "island: taxRate");
        for (usize t = 0; t < sim::kMaxTiers; ++t) c.taxRate[t] = elem<u8>(tax, t, "island.taxRate");
        const json& trade = field(cj, "trade", "island.city"); // v9
        if (!trade.is_object()) fail(LoadError::Corrupt, "island: trade");
        for (auto it = trade.begin(); it != trade.end(); ++it) {
            const i32 g = toGood(d, json(it.key()), "island.trade");
            if (g < 0 || static_cast<usize>(g) >= sim::kMaxGoods || !it.value().is_number_integer()) fail(LoadError::Corrupt, "island: trade");
            c.trade[static_cast<usize>(g)] = it.value().get<i32>();
        }
    }
    return isl;
}

// --- Gebaeude --------------------------------------------------------------------------------------------------

json buildingJson(const SaveDefs& d, const sim::Building& b) {
    if (!b.alive) return json{{"next", b.next}}; // toter Slot: nur die Free-List-Verkettung
    json j;
    j["def"] = defJson(d, b.def);
    j["island"] = b.island;
    j["owner"] = b.owner;
    j["rot"] = b.rot;
    j["origin"] = ivec(b.origin);
    j["builtTick"] = b.builtTick; // v8 (M20)
    j["efficiency"] = b.efficiency;
    j["status"] = enumJson(kWorkStatusIds, static_cast<int>(b.status));
    j["progress"] = b.progress;
    j["outStock"] = b.outStock;
    j["outReserved"] = b.outReserved;
    j["inStock"] = json::array({b.inStock[0], b.inStock[1], b.inStock[2]});
    j["tier"] = tierJson(d, b.tier);
    j["residents"] = b.residents;
    j["unmet"] = b.unmet;
    j["advance"] = b.advance;
    // v11 (Devlog 079): the slots of a house up to the last one in use. Reading accepts every length up to kMaxNeeds, so that
    // number can be raised without a new version.
    usize slots = sim::kMaxNeeds;
    while (slots > 0 && b.needStock[slots - 1] == 0 && b.needAcc[slots - 1] == 0) --slots;
    json stock = json::array(), acc = json::array();
    for (usize k = 0; k < slots; ++k) {
        stock.push_back(b.needStock[k]);
        acc.push_back(b.needAcc[k]);
    }
    j["needStock"] = std::move(stock);
    j["needAcc"] = std::move(acc);
    // Ausbaustufe (Devlog 065): optional wie camera.rot — nur geschrieben, wenn gesetzt. Damit bleibt jeder Stand ohne
    // Ausbau Zeichen fuer Zeichen wie vorher, und aeltere Staende laden ohne Save-Version mit Stufe 0.
    if (b.level != 0) j["level"] = b.level;
    return j;
}
sim::Building readBuilding(const SaveDefs& d, const json& j) {
    sim::Building b;
    if (j.is_null()) return b; // Slot 0
    if (!j.is_object()) fail(LoadError::Corrupt, "building: kein Objekt");
    if (!j.contains("def")) { // tot
        b.alive = false;
        b.next = num<sim::BuildingHandle>(j, "next", "building");
        return b;
    }
    b.alive = true;
    b.def = toDef(d, j["def"], "building");
    b.island = num<u8>(j, "island", "building");
    b.owner = num<u8>(j, "owner", "building");
    b.rot = num<u8>(j, "rot", "building");
    b.origin = toIVec(field(j, "origin", "building"), "building.origin");
    b.builtTick = num<u32>(j, "builtTick", "building");
    b.efficiency = num<u8>(j, "efficiency", "building");
    b.status = static_cast<sim::WorkStatus>(toEnum(kWorkStatusIds, field(j, "status", "building"), "building.status"));
    b.progress = num<u32>(j, "progress", "building");
    b.outStock = num<i32>(j, "outStock", "building");
    b.outReserved = num<i32>(j, "outReserved", "building");
    const json& in = field(j, "inStock", "building");
    const json& stock = field(j, "needStock", "building");
    const json& acc = field(j, "needAcc", "building");
    if (!in.is_array() || in.size() != sim::kMaxInputs || !stock.is_array() || !acc.is_array() || stock.size() != acc.size() || acc.size() > sim::kMaxNeeds)
        fail(LoadError::Corrupt, "building: buffers");
    for (usize k = 0; k < sim::kMaxInputs; ++k) b.inStock[k] = elem<i32>(in, k, "building.inStock");
    for (usize k = 0; k < acc.size(); ++k) {
        b.needStock[k] = elem<u16>(stock, k, "building.needStock");
        b.needAcc[k] = elem<u32>(acc, k, "building.needAcc");
    }
    b.tier = toTier(d, field(j, "tier", "building"), "building");
    b.residents = num<u16>(j, "residents", "building");
    b.unmet = num<u16>(j, "unmet", "building");
    b.advance = num<u32>(j, "advance", "building");
    if (j.contains("level")) b.level = num<u8>(j, "level", "building"); // Devlog 065, optional
    return b;
}

// --- Karren ----------------------------------------------------------------------------------------------------

json cartJson(const SaveDefs& d, const sim::Cart& c) {
    json j;
    j["home"] = c.home;
    j["source"] = c.source;
    j["sourceOrigin"] = ivec(c.sourceOrigin);
    j["state"] = enumJson(kCartStateIds, static_cast<int>(c.state));
    j["fromStock"] = c.fromStock;
    j["good"] = goodJson(d, c.good);
    j["amount"] = c.amount;
    j["reserved"] = c.reserved;
    j["inputSlot"] = c.inputSlot;
    j["path"] = pathJson(c.path);
    j["progress"] = c.progress;
    return j;
}
sim::Cart readCart(const SaveDefs& d, const json& j) {
    sim::Cart c;
    c.home = num<sim::BuildingHandle>(j, "home", "cart");
    c.source = num<sim::BuildingHandle>(j, "source", "cart");
    c.sourceOrigin = toIVec(field(j, "sourceOrigin", "cart"), "cart.sourceOrigin");
    c.state = static_cast<sim::CartState>(toEnum(kCartStateIds, field(j, "state", "cart"), "cart.state"));
    c.fromStock = boolean(j, "fromStock", "cart");
    c.good = toGood(d, field(j, "good", "cart"), "cart.good");
    c.amount = num<i32>(j, "amount", "cart");
    c.reserved = num<i32>(j, "reserved", "cart");
    c.inputSlot = num<i32>(j, "inputSlot", "cart");
    c.path = toPath(field(j, "path", "cart"), "cart.path");
    c.progress = num<u32>(j, "progress", "cart");
    return c;
}

// --- Schiffe ---------------------------------------------------------------------------------------------------

// Handelsroute: gehoert zum Schiff, steht aber auch in Zeitleisten-Schritten (TimelineStep::route). Ein Format fuer beide.
json routeJson(const SaveDefs& d, const sim::TradeRoute& r) {
    json route;
    route["active"] = r.active;
    route["next"] = r.next;
    route["timer"] = r.timer;
    json stops = json::array();
    for (const sim::RouteStop& st : r.stops) {
        json goods = json::array();
        for (const sim::GoodAmount& g : st.goods) goods.push_back(json{{"good", goodJson(d, g.first)}, {"amount", g.second}});
        json wait = json{{"good", st.waitGood >= 0 ? goodJson(d, st.waitGood) : json(nullptr)}, {"amount", st.waitAmount}}; // v9
        stops.push_back(json{{"island", st.island}, {"goods", goods}, {"wait", wait}});
    }
    route["stops"] = stops;
    return route;
}
sim::TradeRoute readRoute(const SaveDefs& d, const json& route) {
    sim::TradeRoute r;
    r.active = boolean(route, "active", "ship.route");
    r.next = num<u8>(route, "next", "ship.route");
    r.timer = num<u16>(route, "timer", "ship.route");
    const json& stops = field(route, "stops", "ship.route");
    if (!stops.is_array() || stops.size() < 2 || stops.size() > sim::kMaxRouteStops) fail(LoadError::Corrupt, "ship.route: stops"); // v9: 2..8 Stops
    r.stops.assign(stops.size(), sim::RouteStop{});
    for (usize k = 0; k < stops.size(); ++k) {
        const int island = num<int>(stops[k], "island", "ship.route.stop");
        if (island < 0 || island > 255) fail(LoadError::Corrupt, "ship.route: island");
        r.stops[k].island = static_cast<u8>(island);
        for (const json& g : field(stops[k], "goods", "ship.route.stop"))
            r.stops[k].goods.emplace_back(toGood(d, field(g, "good", "ship.route.goods"), "ship.route.goods"), num<i32>(g, "amount", "ship.route.goods"));
        const json& wait = field(stops[k], "wait", "ship.route.stop"); // v9
        if (!wait.is_object() || !wait.contains("good") || !wait.contains("amount")) fail(LoadError::Corrupt, "ship.route: wait");
        r.stops[k].waitGood = wait["good"].is_null() ? -1 : toGood(d, wait["good"], "ship.route.wait");
        r.stops[k].waitAmount = num<i32>(wait, "amount", "ship.route.wait");
    }
    if (r.next > r.stops.size()) fail(LoadError::Corrupt, "ship.route: next");
    return r;
}

json shipJson(const SaveDefs& d, const sim::Ship& s) {
    json j;
    j["def"] = shipDefJson(d, s.def);
    j["owner"] = s.owner;
    j["state"] = enumJson(kShipStateIds, static_cast<int>(s.state));
    j["pos"] = ivec(s.pos);
    j["heading"] = s.heading;
    j["targetHeading"] = s.targetHeading;
    j["turnAcc"] = s.turnAcc;
    j["noPath"] = s.noPath;
    j["path"] = pathJson(s.path);
    j["pathIdx"] = s.pathIdx;
    j["target"] = ivec(s.target);
    j["dockedAt"] = s.dockedAt;
    json hold = json::array();
    for (const sim::HoldSlot& h : s.hold) {
        if (h.good < 0) hold.push_back(nullptr);
        else hold.push_back(json{{"good", goodJson(d, h.good)}, {"amount", h.amount}});
    }
    j["hold"] = hold;
    j["route"] = routeJson(d, s.route);
    return j;
}
sim::Ship readShip(const SaveDefs& d, const json& j) {
    sim::Ship s;
    s.def = toShipDef(d, field(j, "def", "ship"), "ship");
    s.owner = num<u8>(j, "owner", "ship");
    s.state = static_cast<sim::ShipState>(toEnum(kShipStateIds, field(j, "state", "ship"), "ship.state"));
    s.pos = toIVec(field(j, "pos", "ship"), "ship.pos");
    s.heading = num<u8>(j, "heading", "ship");
    s.targetHeading = num<u8>(j, "targetHeading", "ship");
    s.turnAcc = num<u8>(j, "turnAcc", "ship");
    s.noPath = boolean(j, "noPath", "ship");
    s.path = toPath(field(j, "path", "ship"), "ship.path");
    s.pathIdx = num<u32>(j, "pathIdx", "ship");
    s.target = toIVec(field(j, "target", "ship"), "ship.target");
    s.dockedAt = num<sim::BuildingHandle>(j, "dockedAt", "ship");
    const json& hold = field(j, "hold", "ship");
    if (!hold.is_array() || hold.size() != sim::kMaxHoldSlots) fail(LoadError::Corrupt, "ship: hold");
    for (usize k = 0; k < sim::kMaxHoldSlots; ++k) {
        if (hold[k].is_null()) continue;
        s.hold[k].good = toGood(d, field(hold[k], "good", "ship.hold"), "ship.hold");
        s.hold[k].amount = num<i32>(hold[k], "amount", "ship.hold");
    }
    s.route = readRoute(d, field(j, "route", "ship"));
    return s;
}

// --- Szenario / Zeitleiste (meta.scenario, Review 2026-09) ---------------------------------------------------------
// Defs und Waren als IDs wie ueberall im Stand. Ein Routen-Block steht nur an Route-Schritten.

const char* const kTimelineKindIds[] = {"sail", "found", "load", "unload", "build", "route"};

json rectJson(const IRect& r) { return json::array({r.x, r.y, r.w, r.h}); }
IRect toRect(const json& j, const char* what) {
    return {elem<i32>(j, 0, what), elem<i32>(j, 1, what), elem<i32>(j, 2, what), elem<i32>(j, 3, what)};
}
json itemsJson(const SaveDefs& d, const std::vector<sim::ScenarioItem>& items) {
    json a = json::array();
    for (const sim::ScenarioItem& it : items) a.push_back(json{{"def", defJson(d, it.def)}, {"count", it.count}});
    return a;
}
std::vector<sim::ScenarioItem> readItems(const SaveDefs& d, const json& a, const char* what) {
    if (!a.is_array()) fail(LoadError::Corrupt, std::string(what) + ": items");
    std::vector<sim::ScenarioItem> out;
    for (const json& it : a) out.push_back({toDef(d, field(it, "def", what), what), num<i32>(it, "count", what)});
    return out;
}
json goodsJson(const SaveDefs& d, const std::vector<sim::GoodAmount>& goods) {
    json a = json::array();
    for (const sim::GoodAmount& g : goods) a.push_back(json{{"good", goodJson(d, g.first)}, {"amount", g.second}});
    return a;
}
std::vector<sim::GoodAmount> readGoods(const SaveDefs& d, const json& a, const char* what) {
    if (!a.is_array()) fail(LoadError::Corrupt, std::string(what) + ": goods");
    std::vector<sim::GoodAmount> out;
    for (const json& g : a) out.emplace_back(toGood(d, field(g, "good", what), what), num<i32>(g, "amount", what));
    return out;
}

json scenarioJson(const SaveDefs& d, const sim::Scenario& sc) {
    json j;
    j["player"] = sc.player;
    j["island"] = sc.island;
    j["roads"] = sc.roads;
    j["window"] = rectJson(sc.window);
    j["items"] = itemsJson(d, sc.items);
    json tl = json::array();
    for (const sim::TimelineStep& s : sc.timeline) {
        json sj;
        sj["kind"] = enumJson(kTimelineKindIds, static_cast<int>(s.kind));
        sj["tick"] = s.tick;
        sj["island"] = s.island;
        sj["tile"] = ivec(s.tile);
        sj["goods"] = goodsJson(d, s.goods);
        sj["items"] = itemsJson(d, s.items);
        sj["roads"] = s.roads;
        sj["window"] = rectJson(s.window);
        if (s.ensure) sj["ensure"] = true; // Devlog 089, optional: older saves do not have it
        if (s.kind == sim::TimelineStep::Kind::Route) sj["route"] = routeJson(d, s.route);
        tl.push_back(std::move(sj));
    }
    j["timeline"] = std::move(tl);
    return j;
}
sim::Scenario readScenario(const SaveDefs& d, const json& j) {
    if (!j.is_object()) fail(LoadError::Corrupt, "scenario: kein Objekt");
    sim::Scenario sc;
    sc.player = num<u8>(j, "player", "scenario");
    sc.island = num<u8>(j, "island", "scenario");
    sc.roads = boolean(j, "roads", "scenario");
    sc.window = toRect(field(j, "window", "scenario"), "scenario.window");
    sc.items = readItems(d, field(j, "items", "scenario"), "scenario.items");
    const json& tl = field(j, "timeline", "scenario");
    if (!tl.is_array()) fail(LoadError::Corrupt, "scenario: timeline");
    for (const json& sj : tl) {
        sim::TimelineStep s;
        s.kind = static_cast<sim::TimelineStep::Kind>(toEnum(kTimelineKindIds, field(sj, "kind", "scenario.timeline"), "scenario.timeline.kind"));
        s.tick = num<u64>(sj, "tick", "scenario.timeline");
        s.island = num<u8>(sj, "island", "scenario.timeline");
        s.tile = toIVec(field(sj, "tile", "scenario.timeline"), "scenario.timeline.tile");
        s.goods = readGoods(d, field(sj, "goods", "scenario.timeline"), "scenario.timeline.goods");
        s.items = readItems(d, field(sj, "items", "scenario.timeline"), "scenario.timeline.items");
        s.roads = boolean(sj, "roads", "scenario.timeline");
        s.window = toRect(field(sj, "window", "scenario.timeline"), "scenario.timeline.window");
        s.ensure = sj.contains("ensure") && boolean(sj, "ensure", "scenario.timeline");
        if (s.kind == sim::TimelineStep::Kind::Route) s.route = readRoute(d, field(sj, "route", "scenario.timeline"));
        sc.timeline.push_back(std::move(s));
    }
    return sc;
}

// --- World -----------------------------------------------------------------------------------------------------

void readWorld(const SaveDefs& d, const json& j, sim::World& w) {
    w.size = toIVec(field(j, "size", "world"), "world.size");
    if (w.size.x <= 0 || w.size.y <= 0 || static_cast<i64>(w.size.x) * w.size.y > 4096 * 4096) fail(LoadError::Corrupt, "world: size");
    readTiles(field(j, "tiles", "world"), w);
    // v7 (M19) and v10 (Devlog 071): required fields, the migration writes them for older saves
    readRoads(field(j, "roads", "world"), w, &sim::Tile::roadOwner, static_cast<i64>(sim::kMaxPlayers));
    readRoads(field(j, "roadTypes", "world"), w, &sim::Tile::roadType, static_cast<i64>(sim::kRoadTypes) - 1);
    for (const sim::Tile& t : w.tiles)
        if (t.roadType != sim::kRoadDirt && t.roadOwner == 0) fail(LoadError::Corrupt, "roadTypes: surface without a road");

    const json& islands = field(j, "islands", "world");
    if (!islands.is_array() || islands.size() > 255) fail(LoadError::Corrupt, "world: islands");
    w.islands.clear();
    for (usize i = 0; i < islands.size(); ++i) w.islands.push_back(readIsland(d, islands[i], i));
    for (const sim::Tile& t : w.tiles)
        if (t.island > w.islands.size()) fail(LoadError::Corrupt, "tiles: Insel-ID ohne Insel");

    const json& deposits = field(j, "deposits", "world"); // v12 (Devlog 080)
    if (!deposits.is_array()) fail(LoadError::Corrupt, "world: deposits");
    w.deposits.clear();
    for (const json& o : deposits) {
        if (!o.is_object()) fail(LoadError::Corrupt, "world: deposit");
        w.deposits.push_back({toIVec(field(o, "tile", "deposit"), "deposit.tile"), toGood(d, field(o, "good", "deposit"), "deposit.good"),
                              num<i32>(o, "amount", "deposit"), num<i32>(o, "initial", "deposit")});
    }

    const json& buildings = field(j, "buildings", "world");
    if (!buildings.is_array() || buildings.empty() || buildings.size() > 0xFFFFFFFFull) fail(LoadError::Corrupt, "world: buildings");
    w.buildings.clear();
    for (const json& b : buildings) w.buildings.push_back(readBuilding(d, b));
    w.buildings[0].alive = false; // Slot 0 ist reserviert
    // Tile::building aus den Footprints rekonstruieren
    for (usize h = 1; h < w.buildings.size(); ++h) {
        const sim::Building& b = w.buildings[h];
        if (!b.alive) continue;
        if (b.def >= d.buildings.size()) fail(LoadError::Corrupt, "building: def-Index ausserhalb");
        const IVec2 fp = sim::rotFootprint(d.buildings[b.def].footprint, b.rot); // M23.5: gedrehte Werft belegt 2x3
        for (i32 y = 0; y < fp.y; ++y)
            for (i32 x = 0; x < fp.x; ++x) {
                const i32 tx = b.origin.x + x, ty = b.origin.y + y;
                if (!w.inBounds(tx, ty)) fail(LoadError::Corrupt, "building: Footprint ausserhalb der Karte");
                if (w.at(tx, ty).building != 0) fail(LoadError::Corrupt, "building: Footprints ueberlappen");
                if (w.at(tx, ty).roadOwner != 0) fail(LoadError::Corrupt, "building: Footprint auf Strasse");
                w.at(tx, ty).building = static_cast<sim::BuildingHandle>(h);
            }
    }
    w.freeHead = num<sim::BuildingHandle>(j, "freeHead", "world");
    if (w.freeHead >= w.buildings.size()) fail(LoadError::Corrupt, "world: freeHead");
    for (const sim::Island& isl : w.islands)
        for (const sim::IslandCity& c : isl.cities)
            if (c.kontor != 0 && !w.building(c.kontor)) fail(LoadError::Corrupt, "island: kontor zeigt auf kein lebendes Gebaeude");

    w.carts.clear();
    for (const json& c : field(j, "carts", "world")) w.carts.push_back(readCart(d, c));
    w.ships.clear();
    for (const json& s : field(j, "ships", "world")) w.ships.push_back(readShip(d, s));
    for (const sim::Ship& s : w.ships)
        if (s.def >= d.ships.size()) fail(LoadError::Corrupt, "ship: def-Index ausserhalb");

    w.tick = num<u64>(j, "tick", "world");
    const json& players = field(j, "players", "world");
    if (!players.is_array() || players.size() != sim::kMaxPlayers) fail(LoadError::Corrupt, "world: players");
    for (usize p = 0; p < sim::kMaxPlayers; ++p) {
        const json& pj = players[p];
        if (!pj.is_object()) fail(LoadError::Corrupt, "world: player");
        sim::Player& pl = w.players[p];
        pl.kind = toPlayerKind(field(pj, "kind", "player"));
        pl.money = num<i64>(pj, "money", "player");
        pl.moneyAcc = num<i64>(pj, "moneyAcc", "player");
        const json& peak = field(pj, "peak", "player"); // v13 (Devlog 081)
        if (!peak.is_array() || peak.size() > sim::kMaxTiers) fail(LoadError::Corrupt, "player: peak");
        for (usize t = 0; t < peak.size(); ++t) {
            pl.peakResidents[t] = elem<i32>(peak, t, "player.peak");
            if (pl.peakResidents[t] < 0) fail(LoadError::Corrupt, "player: peak below zero");
        }
    }
    const json& ai = field(j, "ai", "world");
    if (!ai.is_array() || ai.size() != sim::kMaxPlayers) fail(LoadError::Corrupt, "world: ai");
    for (usize p = 0; p < sim::kMaxPlayers; ++p) {
        const json& aj = ai[p];
        if (!aj.is_object()) fail(LoadError::Corrupt, "world: ai-Eintrag");
        sim::AiState& st = w.ai[p];
        st.rng.state = num<u64>(aj, "rng", "ai");
        st.nextThink = num<u64>(aj, "nextThink", "ai");
        st.goal = toAiGoal(field(aj, "goal", "ai"));
        st.goalDef = num<u16>(aj, "goalDef", "ai");
        st.fails = num<u16>(aj, "fails", "ai");
        // v8 (M20): Profil, See-Automat, Abriss-Gedaechtnis — Pflichtfelder, migrate7to8 legt sie an
        const json& prof = field(aj, "profile", "ai");
        if (!prof.is_array() || prof.size() != 3) fail(LoadError::Corrupt, "ai.profile");
        st.profile.economy = elem<u8>(prof, 0, "ai.profile");
        st.profile.expansion = elem<u8>(prof, 1, "ai.profile");
        st.profile.combat = elem<u8>(prof, 2, "ai.profile");
        const json& sea = field(aj, "sea", "ai");
        if (!sea.is_object()) fail(LoadError::Corrupt, "ai.sea");
        st.sea.phase = toAiSeaPhase(field(sea, "phase", "ai.sea"));
        st.sea.island = num<u8>(sea, "island", "ai.sea");
        st.sea.origin = toIVec(field(sea, "origin", "ai.sea"), "ai.sea.origin");
        st.sea.since = num<u64>(sea, "since", "ai.sea");
        st.sea.tries = num<u8>(sea, "tries", "ai.sea");
        st.sea.failedMask = num<u64>(sea, "failed", "ai.sea");
        const json& dem = field(aj, "demolish", "ai");
        if (!dem.is_object()) fail(LoadError::Corrupt, "ai.demolish");
        st.lastDemolishTick = num<u32>(dem, "tick", "ai.demolish");
        st.lastDemolishDef = num<u16>(dem, "def", "ai.demolish");
    }
}

// Querbezuege des eingelesenen Stands: alles, was die Sim spaeter **ungeprueft** als Index oder Handle benutzt
// (w.city(island, owner), pop.tiers[tier], stock[good], buildings[freeHead] ...). readWorld prueft Form und Typen,
// das hier die Werte. Laeuft fuer jede Version: migrierte Staende ueberspringen den worldHash-Vergleich, und auch
// der schuetzt nur vor Zufall, nicht vor einer gezielt neu berechneten Datei. Pruefsumme und Hash sind kein Ersatz.
// Wie validateLoaded, fuer die Zeitleiste im Stand: buildSettlement und timelineCommands indizieren defs[item.def]
// und die Inseln der Welt. Commands laufen spaeter zwar durch die ueblichen Pruefungen, der Aufbau davor nicht.
void validateScenario(const SaveDefs& d, const sim::World& w, const sim::Scenario& sc) {
    const auto bad = [](const std::string& what) { fail(LoadError::Corrupt, what); };
    const usize nGoods = d.goodIds.empty() ? sim::kMaxGoods : std::min(d.goodIds.size(), sim::kMaxGoods);
    const auto itemsOk = [&](const std::vector<sim::ScenarioItem>& items) {
        return std::all_of(items.begin(), items.end(), [&](const sim::ScenarioItem& it) { return it.def < d.buildings.size(); });
    };
    const auto goodsOk = [&](const std::vector<sim::GoodAmount>& goods) {
        return std::all_of(goods.begin(), goods.end(), [&](const sim::GoodAmount& g) { return g.first >= 0 && static_cast<usize>(g.first) < nGoods; });
    };
    if (!sim::validPlayer(sc.player)) bad("scenario: player ausserhalb");
    if (sc.island > w.islands.size()) bad("scenario: island ausserhalb");
    if (!itemsOk(sc.items)) bad("scenario: Def-Index ausserhalb");
    for (const sim::TimelineStep& s : sc.timeline) {
        if (s.island > w.islands.size()) bad("scenario.timeline: island ausserhalb");
        if (!itemsOk(s.items) || !goodsOk(s.goods)) bad("scenario.timeline: Def/Ware ausserhalb");
        for (const sim::RouteStop& st : s.route.stops)
            if (st.island > w.islands.size() || !goodsOk(st.goods) || (st.waitGood != -1 && (st.waitGood < 0 || static_cast<usize>(st.waitGood) >= nGoods)))
                bad("scenario.timeline: Route ausserhalb");
    }
}

void validateLoaded(const SaveDefs& d, const sim::World& w) {
    const auto bad = [](const std::string& what) { fail(LoadError::Corrupt, what); };
    const usize nIslands = w.islands.size();
    const auto islandOk = [&](u8 id) { return id >= 1 && id <= nIslands; };
    // Ware: -1 = keine; sonst Index in die Goods-Defs (Lager-Arrays haben kMaxGoods Plaetze)
    const usize nGoods = d.goodIds.empty() ? sim::kMaxGoods : std::min(d.goodIds.size(), sim::kMaxGoods);
    const auto goodOk = [&](i32 g) { return g == -1 || (g >= 0 && static_cast<usize>(g) < nGoods); };
    const auto pathOk = [&](const std::vector<IVec2>& path) {
        return std::all_of(path.begin(), path.end(), [&](IVec2 p) { return w.inBounds(p.x, p.y); });
    };

    for (const sim::Island& isl : w.islands) {
        const IRect& b = isl.bbox;
        if (b.w < 0 || b.h < 0) bad("island: bbox negativ");
        // Leere Insel (w/h 0): x/y sind Platzhalter und werden nie durchlaufen
        if (b.w > 0 && b.h > 0 && (b.x < 0 || b.y < 0 || b.x > w.size.x - b.w || b.y > w.size.y - b.h)) bad("island: bbox ausserhalb der Karte");
        for (const sim::IslandCity& c : isl.cities)
            for (const i32 t : c.trade)
                if (!sim::validTrade(t)) bad("island: trade ausserhalb"); // sellKeepOf(-t - 1) liefe ueber
    }

    for (usize i = 0; i < w.deposits.size(); ++i) {
        const sim::Deposit& o = w.deposits[i];
        if (!w.inBounds(o.tile.x, o.tile.y) || !islandOk(w.at(o.tile.x, o.tile.y).island)) bad("deposit: not on an island");
        if (o.good < 0 || !goodOk(o.good)) bad("deposit: good");
        if (o.amount < 0 || o.amount > o.initial) bad("deposit: amount");
        if (sim::depositAt(w, o.tile.x, o.tile.y) != static_cast<i32>(i)) bad("deposit: two on one tile");
    }

    usize deadSlots = 0;
    for (usize h = 1; h < w.buildings.size(); ++h) {
        const sim::Building& b = w.buildings[h];
        if (!b.alive) {
            ++deadSlots;
            continue;
        }
        if (!sim::validPlayer(b.owner)) bad("building: owner ausserhalb");
        if (!islandOk(b.island)) bad("building: island ausserhalb");
        if (b.rot > 3) bad("building: rot ausserhalb");
        const usize nTiers = d.population ? d.population->tiers.size() : sim::kMaxTiers;
        if (d.buildings[b.def].residence ? b.tier >= nTiers : b.tier >= sim::kMaxTiers) bad("building: tier ausserhalb");
    }
    // Free-List: jeder Knoten ein toter Slot, keine Schleife. placeBuilding haengt sonst ein lebendes Gebaeude aus
    // bzw. liest buildings[next] hinter dem Vektorende.
    usize steps = 0;
    for (sim::BuildingHandle h = w.freeHead; h != 0; h = w.buildings[h].next) {
        if (h >= w.buildings.size() || w.buildings[h].alive) bad("world: Free-List zeigt auf kein freies Slot");
        if (++steps > deadSlots) bad("world: Free-List hat eine Schleife");
    }

    for (const sim::Cart& c : w.carts) {
        // home/source duerfen tot sein — runCarts raeumt solche Karren ab, load() prueft die Quelle —, aber kein Index
        // hinter dem Vektorende.
        if (c.home >= w.buildings.size() || c.source >= w.buildings.size()) bad("cart: Handle ausserhalb");
        if (!goodOk(c.good)) bad("cart: Ware ausserhalb");
        if (c.fromStock && c.state != sim::CartState::Idle && c.good < 0) bad("cart: Lager-Fahrt ohne Ware"); // stock[good]
        const sim::Building* home = w.building(c.home);
        const bool resident = home && home->def < d.buildings.size() && d.buildings[home->def].residence;
        if (c.inputSlot < -1 || c.inputSlot >= static_cast<i32>(resident ? sim::kMaxNeeds : sim::kMaxInputs)) bad("cart: inputSlot out of range");
        if (!pathOk(c.path)) bad("cart: Pfad ausserhalb der Karte");
        if (c.progress > c.total()) bad("cart: progress hinter dem Pfadende");
    }

    for (const sim::Ship& s : w.ships) {
        if (!sim::validPlayer(s.owner)) bad("ship: owner ausserhalb");
        if (s.pos.x < 0 || s.pos.y < 0 || s.pos.x / sim::kPosScale >= w.size.x || s.pos.y / sim::kPosScale >= w.size.y)
            bad("ship: Position ausserhalb der Karte");
        if (s.heading >= 8 || s.targetHeading >= 8) bad("ship: heading ausserhalb"); // kDir8, zugleich Sprite-Index
        if (!pathOk(s.path) || s.pathIdx > s.path.size()) bad("ship: Pfad ausserhalb");
        if (s.target != IVec2{-1, -1} && !w.inBounds(s.target.x, s.target.y)) bad("ship: target ausserhalb");
        if (s.dockedAt >= w.buildings.size()) bad("ship: dockedAt ausserhalb");
        for (const sim::HoldSlot& h : s.hold)
            if (!goodOk(h.good)) bad("ship: Ware im Laderaum ausserhalb");
        for (const sim::RouteStop& st : s.route.stops) {
            if (st.island > nIslands) bad("ship.route: island ausserhalb");
            if (!goodOk(st.waitGood)) bad("ship.route: Warte-Ware ausserhalb");
            for (const sim::GoodAmount& g : st.goods)
                if (g.first < 0 || !goodOk(g.first)) bad("ship.route: Ware ausserhalb");
        }
    }

    for (const sim::AiState& a : w.ai) {
        if (a.profile.economy > 3 || a.profile.expansion > 3 || a.profile.combat > 3) bad("ai: profile ausserhalb");
        if (a.sea.island > nIslands) bad("ai.sea: island ausserhalb");
        // Jede Phase ausser Idle/Failed arbeitet auf w.city(sea.island, ...) — dort braucht es eine echte Insel
        if (a.sea.phase != sim::AiSeaPhase::Idle && a.sea.phase != sim::AiSeaPhase::Failed && !islandOk(a.sea.island))
            bad("ai.sea: Phase ohne Zielinsel");
        if (!d.buildings.empty() && (a.goalDef >= d.buildings.size() || a.lastDemolishDef >= d.buildings.size()))
            bad("ai: Def-Index ausserhalb");
    }
}

} // namespace

const char* loadErrorName(LoadError e) {
    switch (e) {
    case LoadError::None: return "ok";
    case LoadError::FileNotFound: return "file not found";
    case LoadError::Parse: return "not valid JSON";
    case LoadError::BadMagic: return "not a Neuland savegame";
    case LoadError::Version: return "savegame version does not match";
    case LoadError::UnknownId: return "unknown def ID (defs changed?)";
    case LoadError::Corrupt: return "savegame is damaged";
    case LoadError::Checksum: return "file checksum does not match";
    case LoadError::HashMismatch: return "state hash does not match";
    }
    return "?";
}

json worldToJson(const sim::World& w, const SaveDefs& d, const SaveMeta& meta) {
    json j;
    j["magic"] = kSaveMagic;
    j["version"] = kSaveVersion;
    j["tick"] = w.tick;
    j["worldHash"] = hashHex(sim::worldHash(w));
    j["meta"] = {{"demoActive", meta.demoActive},
                 {"stockIsland", meta.stockIsland},
                 {"camera", {{"x", meta.camX}, {"y", meta.camY}, {"zoom", meta.zoomLevel}, {"rot", meta.camRot}}}, // rot: Devlog 034, optional
                 {"timeScale", meta.timeScale},
                 {"mapName", meta.mapName},
                 {"name", meta.name}, // M22: freier Anzeigename, optional (aeltere Staende haben ihn nicht)
                 {"mapSize", ivec(w.size)}}; // eine Quelle: die Weltgroesse, nicht der Wert des Aufrufers (M18, v6)
    if (meta.camera3) // Devlog 054, optional: die 3D-Kamera unter demselben Schluessel wie die alte Iso-Kamera
        j["meta"]["camera"]["view3d"] = {{"tx", meta.camera3->targetX}, {"ty", meta.camera3->targetY}, {"yaw", meta.camera3->yaw},
                                         {"pitch", meta.camera3->pitch}, {"dist", meta.camera3->dist}};
    if (meta.scenario) j["meta"]["scenario"] = scenarioJson(d, *meta.scenario); // optional, s. SaveMeta::scenario

    json world;
    world["size"] = ivec(w.size);
    world["tiles"] = tilesJson(w);
    world["roads"] = roadsJson(w, &sim::Tile::roadOwner);     // v7 (M19)
    world["roadTypes"] = roadsJson(w, &sim::Tile::roadType); // v10 (Devlog 071)
    json islands = json::array();
    for (const sim::Island& isl : w.islands) islands.push_back(islandJson(d, isl));
    world["islands"] = islands;
    json deposits = json::array(); // v12 (Devlog 080)
    for (const sim::Deposit& o : w.deposits)
        deposits.push_back(json{{"tile", ivec(o.tile)}, {"good", goodJson(d, o.good)}, {"amount", o.amount}, {"initial", o.initial}});
    world["deposits"] = deposits;
    json buildings = json::array();
    buildings.push_back(nullptr); // Slot 0 reserviert
    for (usize h = 1; h < w.buildings.size(); ++h) buildings.push_back(buildingJson(d, w.buildings[h]));
    world["buildings"] = buildings;
    world["freeHead"] = w.freeHead;
    json carts = json::array();
    for (const sim::Cart& c : w.carts) carts.push_back(cartJson(d, c));
    world["carts"] = carts;
    json ships = json::array();
    for (const sim::Ship& s : w.ships) ships.push_back(shipJson(d, s));
    world["ships"] = ships;
    world["tick"] = w.tick;
    json players = json::array();
    for (const sim::Player& p : w.players)
        players.push_back(json{{"kind", kPlayerKindIds[static_cast<usize>(p.kind)]}, {"money", p.money}, {"moneyAcc", p.moneyAcc}, {"peak", p.peakResidents}});
    world["players"] = players;
    json ai = json::array();
    for (const sim::AiState& a : w.ai)
        ai.push_back(json{{"rng", a.rng.state},
                          {"nextThink", a.nextThink},
                          {"goal", kAiGoalIds[static_cast<usize>(a.goal)]},
                          {"goalDef", a.goalDef},
                          {"fails", a.fails},
                          {"profile", json::array({a.profile.economy, a.profile.expansion, a.profile.combat})},
                          {"sea", json{{"phase", kAiSeaPhaseIds[static_cast<usize>(a.sea.phase)]},
                                       {"island", a.sea.island},
                                       {"origin", ivec(a.sea.origin)},
                                       {"since", a.sea.since},
                                       {"tries", a.sea.tries},
                                       {"failed", a.sea.failedMask}}},
                          {"demolish", json{{"tick", a.lastDemolishTick}, {"def", a.lastDemolishDef}}}});
    world["ai"] = ai;
    j["world"] = std::move(world);
    return j;
}

// --- Migrationskette (M18, M19, M20, M21) ---------------------------------------------------------------------------------------
// Jeder Schritt hebt das Dokument um genau eine Version und setzt "version" nach. Reine JSON-Transformationen vor
// readWorld — die Strukturpruefungen dort gelten danach unveraendert.
namespace {
void migrate5to6(json& j) {
    // v6: meta.mapName / meta.mapSize. Der Name ist nicht rekonstruierbar ("unbekannt"), die Groesse steht in
    // world.size und wird beim Lesen ohnehin von dort genommen.
    if (!j.contains("meta") || !j["meta"].is_object()) j["meta"] = json::object();
    j["meta"]["mapName"] = "unbekannt";
    if (j.contains("world") && j["world"].is_object() && j["world"].contains("size")) j["meta"]["mapSize"] = j["world"]["size"];
    j["version"] = 6;
}
void migrate6to7(json& j, const SaveDefs& d) {
    // v7 (M19): Strassen sind Tile-Bytes (world.roads, RLE-Paare owner/run), keine Gebaeude. Jedes Strassen-Gebaeude
    // wird zu einem toten Slot {"next"} - kein Handle-Remap: Karren, Kontore und KI-Gedaechtnis zeigen weiter auf
    // dieselben Handles. Die frei gewordenen Slots haengen sich aufsteigend verkettet vor die alte Free-List.
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate6to7: world fehlt");
    json& world = j["world"];
    const IVec2 size = toIVec(field(world, "size", "world"), "world.size");
    if (size.x <= 0 || size.y <= 0 || static_cast<i64>(size.x) * size.y > 4096 * 4096) fail(LoadError::Corrupt, "migrate6to7: size");
    std::vector<u8> owner(static_cast<usize>(size.x) * static_cast<usize>(size.y), 0);
    if (!world.contains("buildings") || !world["buildings"].is_array()) fail(LoadError::Corrupt, "migrate6to7: buildings");
    json& buildings = world["buildings"];
    std::vector<u32> freed;
    for (usize h = 1; h < buildings.size(); ++h) {
        json& b = buildings[h];
        if (!b.is_object() || !b.contains("def") || !b["def"].is_string()) continue;
        const std::string id = b["def"].get<std::string>();
        bool road = false;
        for (const sim::BuildingDef& bd : d.buildings)
            if (bd.road && bd.id == id) { road = true; break; }
        if (!road) continue;
        const IVec2 o = toIVec(field(b, "origin", "building"), "building.origin");
        const int ow = numOr<int>(b, "owner", 0);
        if (o.x < 0 || o.y < 0 || o.x >= size.x || o.y >= size.y || ow < 0 || ow > static_cast<int>(sim::kMaxPlayers))
            fail(LoadError::Corrupt, "migrate6to7: Strasse ausserhalb oder ohne gueltige Partei");
        owner[static_cast<usize>(o.y) * static_cast<usize>(size.x) + static_cast<usize>(o.x)] = static_cast<u8>(ow);
        freed.push_back(static_cast<u32>(h));
    }
    const u32 oldHead = numOr<u32>(world, "freeHead", 0u);
    for (usize i = 0; i < freed.size(); ++i) buildings[freed[i]] = json{{"next", i + 1 < freed.size() ? freed[i + 1] : oldHead}};
    if (!freed.empty()) world["freeHead"] = freed[0];
    world["roads"] = roadsJson(owner);
    j["version"] = 7;
}
void migrate7to8(json& j) {
    // v8 (M20): Building::builtTick (Alter fuer "wer zuerst da war" und die Abriss-Karenz) — Bestand bekommt 0, dort
    // entscheidet bei Gleichstand das Handle; AiState traegt Profil (normal), See-Automat (idle) und Abriss-Gedaechtnis.
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate7to8: world fehlt");
    json& world = j["world"];
    if (!world.contains("buildings") || !world["buildings"].is_array()) fail(LoadError::Corrupt, "migrate7to8: buildings");
    for (json& b : world["buildings"])
        if (b.is_object() && b.contains("def")) b["builtTick"] = 0;
    if (!world.contains("ai") || !world["ai"].is_array()) fail(LoadError::Corrupt, "migrate7to8: ai");
    for (json& a : world["ai"]) {
        if (!a.is_object()) fail(LoadError::Corrupt, "migrate7to8: ai-Eintrag");
        a["profile"] = json::array({2, 2, 2});
        a["sea"] = json{{"phase", "idle"}, {"island", 0}, {"origin", json::array({-1, -1})}, {"since", 0}, {"tries", 0}, {"failed", 0}};
        a["demolish"] = json{{"tick", 0}, {"def", 0}};
    }
    j["version"] = 8;
}
void migrate8to9(json& j) {
    // v9 (M21): Handelsauftraege je Stadt (leer) und Wartebedingung je Routen-Stop (keine). Die Stop-Zahl bleibt 2.
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate8to9: world fehlt");
    json& world = j["world"];
    if (!world.contains("islands") || !world["islands"].is_array()) fail(LoadError::Corrupt, "migrate8to9: islands");
    for (json& isl : world["islands"]) {
        if (!isl.is_object() || !isl.contains("cities") || !isl["cities"].is_array()) fail(LoadError::Corrupt, "migrate8to9: cities");
        for (json& c : isl["cities"])
            if (c.is_object()) c["trade"] = json::object();
    }
    if (!world.contains("ships") || !world["ships"].is_array()) fail(LoadError::Corrupt, "migrate8to9: ships");
    for (json& s : world["ships"]) {
        if (!s.is_object() || !s.contains("route") || !s["route"].is_object() || !s["route"].contains("stops") || !s["route"]["stops"].is_array())
            fail(LoadError::Corrupt, "migrate8to9: route");
        for (json& st : s["route"]["stops"])
            if (st.is_object()) st["wait"] = json{{"good", nullptr}, {"amount", 0}};
    }
    j["version"] = 9;
}
void migrate9to10(json& j, const SaveDefs& d) {
    // v10 (Devlog 071): roads have a surface (world.roadTypes, RLE like world.roads) — every existing road is dirt.
    // The AI memory stores def *indices*, and the def of the stone road was inserted into the middle of the list:
    // everything from its place on moves up by one.
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate9to10: world is missing");
    json& world = j["world"];
    const IVec2 size = toIVec(field(world, "size", "world"), "world.size");
    if (size.x <= 0 || size.y <= 0 || static_cast<i64>(size.x) * size.y > 4096 * 4096) fail(LoadError::Corrupt, "migrate9to10: size");
    world["roadTypes"] = json::array({0, static_cast<i64>(size.x) * size.y});
    usize stone = d.buildings.size();
    for (usize i = 0; i < d.buildings.size(); ++i)
        if (d.buildings[i].id == "road_stone") stone = i;
    auto shift = [&](json& o, const char* key) {
        if (o.is_object() && o.contains(key) && o[key].is_number_integer())
            if (const i64 v = o[key].get<i64>(); v >= static_cast<i64>(stone)) o[key] = v + 1;
    };
    if (!world.contains("ai") || !world["ai"].is_array()) fail(LoadError::Corrupt, "migrate9to10: ai");
    for (json& a : world["ai"]) {
        if (!a.is_object()) fail(LoadError::Corrupt, "migrate9to10: ai entry");
        shift(a, "goalDef");
        if (a.contains("demolish")) shift(a["demolish"], "def");
    }
    j["version"] = 10;
}
void migrate10to11(json& j, const SaveDefs& d) {
    // v11 (Devlog 079): houses keep their stock apart from the input buffers of the workshops (building.needStock).
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate10to11: world is missing");
    json& world = j["world"];
    if (!world.contains("buildings") || !world["buildings"].is_array()) fail(LoadError::Corrupt, "migrate10to11: buildings");
    for (json& b : world["buildings"]) {
        if (!b.is_object() || !b.contains("def")) continue; // slot 0 and dead slots
        if (!b.contains("inStock") || !b["inStock"].is_array()) fail(LoadError::Corrupt, "migrate10to11: inStock");
        const json zero = json::array({0, 0, 0});
        const u16 def = toDef(d, b["def"], "building");
        const bool residence = def < d.buildings.size() && d.buildings[def].residence;
        b["needStock"] = residence ? b["inStock"] : zero;
        if (residence) b["inStock"] = zero;
    }
    j["version"] = 11;
}
void migrate11to12(json& j) {
    // v12 (Devlog 080): ore deposits. They depend on the terrain and the buildings, so worldFromJson places them in the finished world.
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate11to12: world is missing");
    j["world"]["deposits"] = json::array();
    j["version"] = 12;
}
void migrate12to13(json& j) {
    // v13 (Devlog 081): players[].peak. The residents are counted in the finished world (worldFromJson).
    if (!j.contains("world") || !j["world"].is_object() || !j["world"].contains("players") || !j["world"]["players"].is_array())
        fail(LoadError::Corrupt, "migrate12to13: players");
    for (json& p : j["world"]["players"]) {
        if (!p.is_object()) fail(LoadError::Corrupt, "migrate12to13: player");
        p["peak"] = json::array();
    }
    j["version"] = 13;
}
// v14 (Devlog 086): the good "food" is now "fish" (bread is new and simply not there yet). Only fields that hold a good are
// renamed, so a save name or an island called "food" stays as it is.
void renameGood(json& g, const char* from, const char* to) {
    if (g.is_string() && g.get<std::string>() == from) g = to;
}
void renameKey(json& obj, const char* from, const char* to) {
    if (!obj.is_object() || !obj.contains(from)) return;
    json v = std::move(obj[from]);
    obj.erase(from);
    if (obj.contains(to) && obj[to].is_number_integer() && v.is_number_integer()) v = obj[to].get<i64>() + v.get<i64>();
    obj[to] = std::move(v);
}
void renameGoodAmounts(json& list, const char* from, const char* to) { // [{good, amount}]
    if (!list.is_array()) return;
    for (json& g : list)
        if (g.is_object() && g.contains("good")) renameGood(g["good"], from, to);
}
void renameRoute(json& route, const char* from, const char* to) {
    if (!route.is_object() || !route.contains("stops") || !route["stops"].is_array()) return;
    for (json& st : route["stops"]) {
        if (!st.is_object()) continue;
        if (st.contains("goods")) renameGoodAmounts(st["goods"], from, to);
        if (st.contains("wait") && st["wait"].is_object() && st["wait"].contains("good")) renameGood(st["wait"]["good"], from, to);
    }
}
void migrate13to14(json& j) {
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate13to14: world is missing");
    json& world = j["world"];
    const char* from = "food";
    const char* to = "fish";
    if (world.contains("islands") && world["islands"].is_array())
        for (json& isl : world["islands"]) {
            if (!isl.is_object()) continue;
            if (isl.contains("fertility") && isl["fertility"].is_array())
                for (json& f : isl["fertility"]) renameGood(f, from, to);
            if (!isl.contains("cities") || !isl["cities"].is_array()) continue;
            for (json& c : isl["cities"]) {
                if (!c.is_object()) continue;
                if (c.contains("stock")) renameKey(c["stock"], from, to);
                if (c.contains("trade")) renameKey(c["trade"], from, to);
            }
        }
    if (world.contains("carts") && world["carts"].is_array())
        for (json& c : world["carts"])
            if (c.is_object() && c.contains("good")) renameGood(c["good"], from, to);
    if (world.contains("ships") && world["ships"].is_array())
        for (json& s : world["ships"]) {
            if (!s.is_object()) continue;
            if (s.contains("hold")) renameGoodAmounts(s["hold"], from, to);
            if (s.contains("route")) renameRoute(s["route"], from, to);
        }
    if (world.contains("deposits")) renameGoodAmounts(world["deposits"], from, to);
    if (j.contains("meta") && j["meta"].is_object() && j["meta"].contains("scenario") && j["meta"]["scenario"].is_object()) {
        json& sc = j["meta"]["scenario"];
        if (sc.contains("timeline") && sc["timeline"].is_array())
            for (json& step : sc["timeline"]) {
                if (!step.is_object()) continue;
                if (step.contains("goods")) renameGoodAmounts(step["goods"], from, to);
                if (step.contains("route")) renameRoute(step["route"], from, to);
            }
    }
    j["version"] = 14;
}
// v15 (Devlog 091): safflower grows on the warm islands, the ones with tobacco or sugar cane. Only if the defs know the good.
void migrate14to15(json& j, const SaveDefs& d) {
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate14to15: world is missing");
    json& world = j["world"];
    const bool known = std::find(d.goodIds.begin(), d.goodIds.end(), "safflower") != d.goodIds.end();
    if (known && world.contains("islands") && world["islands"].is_array())
        for (json& isl : world["islands"]) {
            if (!isl.is_object() || !isl.contains("fertility") || !isl["fertility"].is_array()) continue;
            json& f = isl["fertility"];
            const auto has = [&](const char* id) { return std::any_of(f.begin(), f.end(), [&](const json& g) { return g.is_string() && g.get<std::string>() == id; }); };
            if ((has("tobacco") || has("sugar")) && !has("safflower")) f.push_back("safflower");
        }
    j["version"] = 15;
}
// v16 (Devlog 095): the needs changed. Slot 2 of a house was "alcohol or tobacco" and is alcohol now; what lies there stays and
// counts as alcohol. The distillery got coal as a second input, and inputs are kept by slot, in the order of their ids: its sugar
// cane moves from slot 0 to where the defs have it now, in the building and on its carts. Otherwise it would turn into coal.
void migrate15to16(json& j, const SaveDefs& d) {
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate15to16: world is missing");
    json& world = j["world"];
    const auto sugar = std::find(d.goodIds.begin(), d.goodIds.end(), "sugar");
    if (sugar != d.goodIds.end() && world.contains("buildings") && world["buildings"].is_array()) {
        const i32 good = static_cast<i32>(sugar - d.goodIds.begin());
        json& buildings = world["buildings"];
        std::vector<i32> moved(buildings.size(), 0); // per handle: the new slot of the sugar cane, 0 = unchanged
        for (usize h = 0; h < buildings.size(); ++h) {
            json& b = buildings[h];
            if (!b.is_object() || !b.contains("def") || !b["def"].is_string() || b["def"].get<std::string>() != "distillery") continue;
            const u16 def = toDef(d, b["def"], "building");
            if (def >= d.buildings.size()) continue;
            const auto& in = d.buildings[def].production.inputs;
            usize slot = 0;
            while (slot < in.size() && in[slot].first != good) ++slot;
            if (slot == 0 || slot >= in.size() || slot >= sim::kMaxInputs) continue;
            if (!b.contains("inStock") || !b["inStock"].is_array() || b["inStock"].size() <= slot) fail(LoadError::Corrupt, "migrate15to16: inStock");
            b["inStock"][slot] = b["inStock"][0];
            b["inStock"][0] = 0;
            moved[h] = static_cast<i32>(slot);
        }
        if (world.contains("carts") && world["carts"].is_array())
            for (json& c : world["carts"]) {
                if (!c.is_object() || !c.contains("home") || !c["home"].is_number_integer() || !c.contains("inputSlot")) continue;
                const i64 home = c["home"].get<i64>();
                if (home > 0 && static_cast<usize>(home) < moved.size() && moved[static_cast<usize>(home)] != 0 && c["inputSlot"] == 0)
                    c["inputSlot"] = moved[static_cast<usize>(home)];
            }
    }
    j["version"] = 16;
}
// v17 (Devlog 096): the tobacco farm takes no paper any more and so has no cart. Its carts go, with what they had reserved at
// a paper mill; the paper in its input is dropped. Houses keep their slot 7: what was tobacco there counts as cigars.
void migrate16to17(json& j) {
    if (!j.contains("world") || !j["world"].is_object()) fail(LoadError::Corrupt, "migrate16to17: world is missing");
    json& world = j["world"];
    if (world.contains("buildings") && world["buildings"].is_array()) {
        json& buildings = world["buildings"];
        std::vector<u8> farm(buildings.size(), 0);
        for (usize h = 0; h < buildings.size(); ++h) {
            json& b = buildings[h];
            if (!b.is_object() || !b.contains("def") || !b["def"].is_string() || b["def"].get<std::string>() != "farm_tobacco") continue;
            farm[h] = 1;
            if (b.contains("inStock") && b["inStock"].is_array())
                for (json& n : b["inStock"]) n = 0;
        }
        if (world.contains("carts") && world["carts"].is_array()) {
            json kept = json::array();
            for (json& c : world["carts"]) {
                const i64 home = c.is_object() && c.contains("home") && c["home"].is_number_integer() ? c["home"].get<i64>() : 0;
                if (home <= 0 || static_cast<usize>(home) >= farm.size() || !farm[static_cast<usize>(home)]) {
                    kept.push_back(std::move(c));
                    continue;
                }
                // On its way to a workshop it has reserved goods there (Cart::reserved): give them back
                const i64 source = c.contains("source") && c["source"].is_number_integer() ? c["source"].get<i64>() : 0;
                const i64 reserved = c.contains("reserved") && c["reserved"].is_number_integer() ? c["reserved"].get<i64>() : 0;
                const bool fromStock = c.contains("fromStock") && c["fromStock"].is_boolean() && c["fromStock"].get<bool>();
                const bool toSource = c.contains("state") && c["state"].is_string() && c["state"].get<std::string>() == "to_source";
                if (toSource && !fromStock && reserved > 0 && source > 0 && static_cast<usize>(source) < buildings.size()) {
                    json& s = buildings[static_cast<usize>(source)];
                    if (s.is_object() && s.contains("outReserved") && s["outReserved"].is_number_integer())
                        s["outReserved"] = std::max<i64>(0, s["outReserved"].get<i64>() - reserved);
                }
            }
            world["carts"] = std::move(kept);
        }
    }
    j["version"] = 17;
}
void migrateChain(json& j, const SaveDefs& d, int from) {
    for (; from < kSaveVersion; ++from) {
        switch (from) {
        case 5: migrate5to6(j); break;
        case 6: migrate6to7(j, d); break;
        case 7: migrate7to8(j); break;
        case 8: migrate8to9(j); break;
        case 9: migrate9to10(j, d); break;
        case 10: migrate10to11(j, d); break;
        case 11: migrate11to12(j); break;
        case 12: migrate12to13(j); break;
        case 13: migrate13to14(j); break;
        case 14: migrate14to15(j, d); break;
        case 15: migrate15to16(j, d); break;
        case 16: migrate16to17(j); break;
        default: break;
        }
    }
}
} // namespace

LoadError worldFromJson(const json& j, const SaveDefs& d, sim::World& w, SaveMeta& meta) {
    if (!j.is_object()) return LoadError::Parse;
    if (!j.contains("magic") || !j["magic"].is_string() || j["magic"].get<std::string>() != kSaveMagic) return LoadError::BadMagic;
    if (!j.contains("version") || !j["version"].is_number_integer()) return LoadError::Corrupt;
    const int version = j["version"].get<int>();
    if (version < kMinReadableVersion || version > kSaveVersion) {
        log::warn("save: Version {} nicht lesbar (lesbar {}..{})", version, kMinReadableVersion, kSaveVersion);
        return LoadError::Version;
    }
    // Migrationspfad: auf einer Kopie arbeiten — der Aufrufer behaelt sein Dokument (const), acht Testaufrufe zaehlen darauf.
    json migratedDoc;
    const json* doc = &j;
    sim::World loaded;
    SaveMeta m;
    m.migrated = version < kSaveVersion;
    m.version = version;
    try {
        if (m.migrated) { // im try: Migrationsschritte melden Strukturfehler wie readWorld (LoadFail -> Corrupt)
            migratedDoc = j;
            migrateChain(migratedDoc, d, version);
            doc = &migratedDoc;
        }
        if (!doc->contains("worldHash") || !(*doc)["worldHash"].is_string()) fail(LoadError::Corrupt, "worldHash fehlt");
        readWorld(d, field(*doc, "world", "save"), loaded);
        validateLoaded(d, loaded);
        if (version < 12) sim::placeDeposits(loaded, d.deposits, d.buildings); // Devlog 080
        if (version < 13) sim::unlockFromWorld(loaded, d.buildings, true);             // Devlog 081
        if (doc->contains("meta") && (*doc)["meta"].is_object()) {
            const json& mj = (*doc)["meta"];
            m.demoActive = mj.value("demoActive", false);
            m.stockIsland = static_cast<u8>(numOr<int>(mj, "stockIsland", 1));
            m.timeScale = numOr<f32>(mj, "timeScale", 1.f);
            if (mj.contains("camera") && mj["camera"].is_object()) {
                const json& c = mj["camera"];
                m.camX = numOr<f32>(c, "x", 0.f);
                m.camY = numOr<f32>(c, "y", 0.f);
                m.zoomLevel = numOr<int>(c, "zoom", -1);
                m.camRot = numOr<int>(c, "rot", 0) & 3; // aeltere Staende: 0
                if (c.contains("view3d") && c["view3d"].is_object()) { // Devlog 054; fehlt in aelteren Staenden
                    const json& v = c["view3d"];
                    m.camera3 = SaveMeta::Camera3{numOr<f32>(v, "tx", 0.f), numOr<f32>(v, "ty", 0.f), numOr<f32>(v, "yaw", 0.f),
                                                  numOr<f32>(v, "pitch", 0.f), numOr<f32>(v, "dist", 0.f)};
                }
            }
            if (mj.contains("mapName") && mj["mapName"].is_string()) m.mapName = mj["mapName"].get<std::string>();
            if (mj.contains("name") && mj["name"].is_string()) m.name = mj["name"].get<std::string>(); // M22
            if (mj.contains("scenario")) { // optional (Review 2026-09); kaputt ist kaputt wie jedes andere Feld
                m.scenario = readScenario(d, mj["scenario"]);
                validateScenario(d, loaded, *m.scenario);
            }
        }
        m.mapSize = loaded.size; // eine Quelle, auch fuer v5
        const std::string expected = (*doc)["worldHash"].get<std::string>();
        const std::string actual = hashHex(sim::worldHash(loaded));
        if (expected != actual) {
            if (!m.migrated) {
                log::warn("save: worldHash {} erwartet, {} geladen", expected, actual);
                return LoadError::HashMismatch;
            }
            // Migrationspfad: der gespeicherte Hash stammt von einem aelteren Stand des Formats und gilt als nicht
            // vergleichbar. Absicherung sind Container-Pruefsumme und die Strukturpruefungen in readWorld.
            log::warn("save: v{} -> v{} migriert, worldHash {} statt {} — nicht vergleichbar, nur protokolliert", version,
                      kSaveVersion, actual, expected);
        } else if (m.migrated) {
            log::info("save: v{} -> v{} migriert (worldHash unveraendert)", version, kSaveVersion);
        }
    } catch (const LoadFail& f) {
        log::warn("save: {} ({})", loadErrorName(f.error), f.what);
        return f.error;
    } catch (const json::exception& e) {
        log::warn("save: JSON-Fehler {}", e.what());
        return LoadError::Corrupt;
    }
    // A building that got a requirement after this game was saved stays available to everyone who already has one (Devlog 081).
    // Behind the hash check like the carts below; with unchanged defs nobody owns a locked building, so nothing happens.
    sim::unlockFromWorld(loaded, d.buildings, false);
    // Karren an die aktuellen Defs angleichen (Devlog 044). Karren entstehen nur beim Setzen des Gebaeudes
    // (sim/buildings.cpp: placeBuilding) und liegen danach als Sim-Zustand im Spielstand. Wird `carts` einer Def
    // spaeter erhoeht — beim Markthaus 1 -> 2 —, bekaemen das sonst nur **neu gebaute** Gebaeude, und ein laufender
    // Spielstand behielte seine alte Zahl fuer immer. Steht bewusst **hinter** der worldHash-Pruefung: davor wuerde
    // jeder aeltere Stand als HashMismatch abgewiesen. Idempotent — ist die Zahl erreicht, passiert nichts, also
    // bleibt Speichern/Laden hash-gleich. Kein Save-Bump: das Format aendert sich nicht, nur der geladene Zustand.
    {
        std::vector<i32> have(loaded.buildings.size(), 0);
        for (const sim::Cart& c : loaded.carts)
            if (c.home < have.size()) ++have[c.home];
        i32 added = 0;
        for (usize i = 1; i < loaded.buildings.size(); ++i) {
            const sim::Building& b = loaded.buildings[i];
            if (!b.alive || b.def >= d.buildings.size()) continue;
            for (i32 k = have[i]; k < sim::cartsAt(d.buildings[b.def], b.level); ++k) { // Ausbaustufe (Devlog 065)
                sim::Cart c;
                c.home = static_cast<sim::BuildingHandle>(i);
                loaded.carts.push_back(std::move(c));
                ++added;
            }
        }
        if (added > 0) log::info("save: {} Karren nach Def-Aenderung ergaenzt", added);
    }
    w = std::move(loaded);
    meta = m;
    return LoadError::None;
}

// --- Binaer-Container --------------------------------------------------------------------------------------------
// Header (little-endian): magic "NEULANDS" (8), version u32, payloadSize u64, checksum u64 (FNV-1a ueber die Payload),
// danach die Payload = CBOR des JSON-Dokuments. Keine Klartext-Werte auf Platte; jede Aenderung an der Payload faellt
// ueber die Pruefsumme auf, jede Aenderung am Zustand zusaetzlich ueber worldHash.
namespace {
constexpr char kBinaryMagic[8] = {'N', 'E', 'U', 'L', 'A', 'N', 'D', 'S'};
constexpr usize kHeaderSize = 8 + 4 + 8 + 8;

void putU32(std::vector<u8>& out, u32 v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<u8>(v >> (8 * i))); }
void putU64(std::vector<u8>& out, u64 v) { for (int i = 0; i < 8; ++i) out.push_back(static_cast<u8>(v >> (8 * i))); }
u32 getU32(const u8* p) { u32 v = 0; for (int i = 0; i < 4; ++i) v |= static_cast<u32>(p[i]) << (8 * i); return v; }
u64 getU64(const u8* p) { u64 v = 0; for (int i = 0; i < 8; ++i) v |= static_cast<u64>(p[i]) << (8 * i); return v; }
} // namespace

std::vector<u8> encodeSave(const json& j) {
    const std::vector<u8> payload = json::to_cbor(j);
    std::vector<u8> out(kBinaryMagic, kBinaryMagic + 8);
    putU32(out, static_cast<u32>(kSaveVersion));
    putU64(out, payload.size());
    putU64(out, fnv1a(payload.data(), payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

LoadError decodeSave(const std::vector<u8>& bytes, json& out, int* versionOut) {
    if (bytes.size() < kHeaderSize || !std::equal(kBinaryMagic, kBinaryMagic + 8, bytes.begin())) return LoadError::BadMagic;
    const u32 version = getU32(bytes.data() + 8);
    if (versionOut) *versionOut = static_cast<int>(version);
    if (version < static_cast<u32>(kMinReadableVersion) || version > static_cast<u32>(kSaveVersion)) {
        log::warn("save: Container-Version {} nicht lesbar (lesbar {}..{})", version, kMinReadableVersion, kSaveVersion);
        return LoadError::Version;
    }
    const u64 size = getU64(bytes.data() + 12), checksum = getU64(bytes.data() + 20);
    if (size != bytes.size() - kHeaderSize) return LoadError::Corrupt;
    if (fnv1a(bytes.data() + kHeaderSize, static_cast<usize>(size)) != checksum) {
        log::warn("save: Pruefsumme der Datei passt nicht");
        return LoadError::Checksum;
    }
    out = json::from_cbor(bytes.begin() + static_cast<std::ptrdiff_t>(kHeaderSize), bytes.end(), true, false);
    if (out.is_discarded()) return LoadError::Parse;
    return LoadError::None;
}

bool saveGame(const std::string& path, const sim::World& w, const SaveDefs& d, const SaveMeta& meta) {
    const std::vector<u8> bytes = encodeSave(worldToJson(w, d, meta));
    // Atomar: erst neben die Zieldatei schreiben, dann umbenennen. Direkt hineingeschrieben liesse ein Absturz oder
    // ein voller Datentraeger mitten im Autosave einen halben Stand zurueck — und der vorige waere schon weg.
    // Eine liegengebliebene .tmp stoert nicht: die Spielstand-Liste zeigt nur *.sav.
    const std::string tmp = path + ".tmp";
    std::error_code ec;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            log::error("save: kann {} nicht schreiben", tmp);
            return false;
        }
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.close(); // erst nach close() ist sicher, dass alles den Puffer verlassen hat
        if (!f) {
            log::error("save: Fehler beim Schreiben von {}", tmp);
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    std::filesystem::rename(tmp, path, ec); // ersetzt eine vorhandene Zieldatei (auch unter Windows)
    if (ec) {
        log::error("save: {} -> {} fehlgeschlagen: {}", tmp, path, ec.message());
        std::filesystem::remove(tmp, ec);
        return false;
    }
    log::info("save: {} geschrieben (Tick {}, {} Bytes)", path, w.tick, bytes.size());
    return true;
}

// Freier Anzeigename -> Dateistamm (M22). Der Anzeigename selbst wandert in `meta.name` und darf
// Umlaute tragen; die Datei bleibt reines ASCII, weil MSVC einen engen std::string in
// std::filesystem::path als ANSI deutet und "Bäckerei.sav" damit je nach Codepage kaputt waere.
std::string saveSlug(std::string_view displayName) {
    static constexpr usize kMaxLen = 48;
    const std::string folded = asciiFold(displayName);
    std::string out;
    out.reserve(std::min(folded.size(), kMaxLen));
    for (const char c : folded) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == ' ';
        const char mapped = ok ? c : '_';
        if (mapped == '_' && !out.empty() && out.back() == '_') continue; // Mehrfach-Unterstriche zusammenziehen
        if (out.empty() && (mapped == '_' || mapped == ' ')) continue;    // nicht mit Fuellzeichen anfangen
        out.push_back(mapped);
        if (out.size() >= kMaxLen) break;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '_')) out.pop_back();
    if (out.empty()) return "spielstand";
    // Die festen Staende duerfen nicht ueberschrieben werden (Gross-/Kleinschreibung ist auf NTFS gleich)
    std::string lower = out;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "quick" || lower == "autosave") out += "_1";
    return out;
}

SaveInfo saveInfo(const std::string& path) {
    SaveInfo info;
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        info.error = LoadError::FileNotFound;
        return info;
    }
    info.exists = true;
    const std::vector<u8> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    json j;
    int containerVersion = 0;
    info.error = decodeSave(bytes, j, &containerVersion);
    if (info.error != LoadError::None) return info;
    if (!j.is_object() || !j.contains("tick") || !j["tick"].is_number_unsigned() || !j.contains("version") || !j["version"].is_number_integer()) {
        info.error = LoadError::Corrupt;
        return info;
    }
    info.version = j["version"].get<int>();
    if (info.version != containerVersion) { // zusammengeklebte Payload: Header sagt etwas anderes als das Dokument
        info.error = LoadError::Corrupt;
        return info;
    }
    info.tick = j["tick"].get<u64>();
    if (j.contains("meta") && j["meta"].is_object()) {
        const json& mj = j["meta"];
        if (mj.contains("mapName") && mj["mapName"].is_string()) info.mapName = mj["mapName"].get<std::string>();
        if (mj.contains("name") && mj["name"].is_string()) info.name = mj["name"].get<std::string>(); // M22
    }
    // Nur Vorschau fuers Ladefenster: eine unlesbare Groesse bleibt 0x0, statt eine json::type_error
    // (kein try hier) aus dem Spielstand-Menue zu werfen
    if (j.contains("world") && j["world"].is_object() && j["world"].contains("size")) {
        const json& sz = j["world"]["size"];
        if (sz.is_array() && sz.size() == 2 && intFits<i32>(sz[0]) && intFits<i32>(sz[1])) info.mapSize = {sz[0].get<i32>(), sz[1].get<i32>()};
    }
    return info;
}

LoadError loadGame(const std::string& path, const SaveDefs& d, sim::World& w, SaveMeta& meta) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        log::warn("save: {} nicht gefunden", path);
        return LoadError::FileNotFound;
    }
    const std::vector<u8> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    json j;
    int containerVersion = 0;
    LoadError e = decodeSave(bytes, j, &containerVersion);
    if (e != LoadError::None) {
        log::warn("save: {} — {}", path, loadErrorName(e));
        return e;
    }
    if (!j.is_object() || !j.contains("version") || !j["version"].is_number_integer() || j["version"].get<int>() != containerVersion) {
        log::warn("save: {} — Container-Version {} passt nicht zum Dokument", path, containerVersion);
        return LoadError::Corrupt;
    }
    e = worldFromJson(j, d, w, meta);
    if (e == LoadError::None) log::info("save: {} geladen (Tick {}, Karte '{}' {}x{}{})", path, w.tick, meta.mapName, meta.mapSize.x, meta.mapSize.y, meta.migrated ? ", migriert" : "");
    return e;
}

} // namespace neuland::data
