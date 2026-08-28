#include "data/defs.h"

#include "core/log.h"

#include <nlohmann/json.hpp>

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
    return loadGoods(defsDir + "/goods.json") && loadIslands(defsDir + "/islands.json");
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
