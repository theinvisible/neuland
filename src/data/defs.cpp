#include "data/defs.h"

#include "core/log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

using nlohmann::json;

namespace anno::data {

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
} // namespace

bool Defs::load(const std::string& defsDir) {
    return loadGoods(defsDir + "/goods.json") && loadIslands(defsDir + "/islands.json") &&
           loadBuildings(defsDir + "/buildings.json");
}

namespace {
// Terrain-Namen in buildings.json -> Bit in BuildingDef::terrainMask
const struct {
    const char* name;
    sim::Terrain terrain;
} kTerrainNames[] = {
    {"deep_water", sim::Terrain::DeepWater}, {"water", sim::Terrain::Water},   {"beach", sim::Terrain::Beach},
    {"grass", sim::Terrain::Grass},          {"forest", sim::Terrain::Forest}, {"mountain", sim::Terrain::Mountain},
};

u32 parseTerrainMask(const json& arr, const std::string& id) {
    u32 mask = 0;
    for (const json& t : arr) {
        const std::string name = t.get<std::string>();
        bool found = false;
        for (const auto& e : kTerrainNames)
            if (name == e.name) {
                mask |= sim::terrainBit(e.terrain);
                found = true;
            }
        if (!found) log::warn("defs: unbekanntes Terrain '{}' bei Gebaeude '{}'", name, id);
    }
    return mask;
}
} // namespace

bool Defs::loadBuildings(const std::string& file) {
    json j;
    if (!parseFile(file, j)) return false;
    buildings_.clear();
    categories_.clear();
    for (const json& c : j.value("categories", json::array())) categories_.push_back(c.get<std::string>());

    const u32 defaultTerrain = sim::terrainBit(sim::Terrain::Grass) | sim::terrainBit(sim::Terrain::Beach);
    for (const json& b : j.value("buildings", json::array())) {
        sim::BuildingDef def;
        def.id = b.value("id", "");
        def.name = b.value("name", def.id);
        def.sprite = b.value("sprite", "");
        if (def.id.empty() || def.sprite.empty()) {
            log::warn("defs: Gebaeude ohne id/sprite in {} uebersprungen", file);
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
        def.terrainMask = b.contains("terrain") ? parseTerrainMask(b["terrain"], def.id) : defaultTerrain;
        if (def.terrainMask == 0) {
            log::warn("defs: Gebaeude '{}' hat kein gueltiges Terrain, nutze Default", def.id);
            def.terrainMask = defaultTerrain;
        }
        def.coast = b.value("coast", false);
        def.road = b.value("road", false);
        def.kontor = b.value("kontor", false);
        def.indestructible = b.value("indestructible", false);
        def.buildable = b.value("buildable", true);
        def.radius = b.value("radius", 0);
        if (b.contains("fertility")) {
            const std::string fid = b["fertility"].get<std::string>();
            def.fertilityGood = goodIndex(fid);
            if (def.fertilityGood < 0) log::warn("defs: unbekannte Fruchtbarkeit '{}' bei Gebaeude '{}'", fid, def.id);
        }
        if (b.contains("cost")) {
            const json& c = b["cost"];
            def.cost.money = c.value("money", 0);
            def.cost.wood = c.value("wood", 0);
            def.cost.tools = c.value("tools", 0);
            def.cost.bricks = c.value("bricks", 0);
        }
        if (b.contains("production")) {
            const json& p = b["production"];
            for (const json& in : p.value("input", json::array())) {
                const int idx = goodIndex(in.get<std::string>());
                if (idx < 0) {
                    log::warn("defs: unbekannte Eingangsware '{}' bei Gebaeude '{}'", in.get<std::string>(), def.id);
                    continue;
                }
                def.production.inputs.push_back(idx);
            }
            const std::string out = p.value("output", "");
            if (!out.empty()) {
                def.production.output = goodIndex(out);
                if (def.production.output < 0) log::warn("defs: unbekannte Ausgangsware '{}' bei Gebaeude '{}'", out, def.id);
            }
            def.production.rate = p.value("rate", 0);
        }
        if (buildingIndex(def.id) >= 0) log::warn("defs: doppelte Gebaeude-id '{}'", def.id);
        buildings_.push_back(std::move(def));
    }
    log::info("defs: {} Gebaeude, {} Kategorien", buildings_.size(), categories_.size());
    return !buildings_.empty();
}

int Defs::buildingIndex(std::string_view id) const {
    for (usize i = 0; i < buildings_.size(); ++i)
        if (buildings_[i].id == id) return static_cast<int>(i);
    return -1;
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
        if (def.id.empty()) {
            log::warn("defs: good ohne id in {}", file);
            continue;
        }
        goods_.push_back(std::move(def));
    }
    if (goods_.size() > 32) {
        log::error("defs: mehr als 32 Waren — Fruchtbarkeits-Maske (u32) reicht nicht mehr");
        return false;
    }
    log::info("defs: {} Waren", goods_.size());
    return !goods_.empty();
}

bool Defs::loadIslands(const std::string& file) {
    json j;
    if (!parseFile(file, j)) return false;
    mapgen_ = {};
    mapgen_.seed = j.value("seed", 1ull);
    if (j.contains("map")) {
        mapgen_.size.x = j["map"].value("width", 160);
        mapgen_.size.y = j["map"].value("height", 160);
    }
    mapgen_.forestThreshold = j.value("forestThreshold", mapgen_.forestThreshold);
    mapgen_.mountainThreshold = j.value("mountainThreshold", mapgen_.mountainThreshold);
    for (const json& i : j.value("islands", json::array())) {
        sim::IslandGenDef def;
        def.name = i.value("name", "Insel");
        if (i.contains("center") && i["center"].is_array() && i["center"].size() == 2) {
            def.center.x = i["center"][0].get<f32>();
            def.center.y = i["center"][1].get<f32>();
        }
        def.radius = i.value("radius", 20.f);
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
        mapgen_.islands.push_back(std::move(def));
    }
    log::info("defs: {} Inseln, Karte {}x{}, Seed {}", mapgen_.islands.size(), mapgen_.size.x, mapgen_.size.y,
              mapgen_.seed);
    return !mapgen_.islands.empty();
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

std::string Defs::fertilityNames(u32 mask) const {
    std::string out;
    for (usize i = 0; i < goods_.size(); ++i) {
        if (!(mask & (1u << i))) continue;
        if (!out.empty()) out += ", ";
        out += goods_[i].name;
    }
    return out.empty() ? "-" : out;
}

} // namespace anno::data
