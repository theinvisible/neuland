#include "platform/settings.h"

#include "core/log.h"
#include "platform/paths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

using nlohmann::json;

namespace anno::settings {

namespace {
constexpr const char* kFile = "settings.json";

f32 vol(const json& j, const char* key, f32 fallback) {
    return std::clamp(j.value(key, fallback), 0.f, 1.f);
}
} // namespace

void load(Settings& s) {
    std::ifstream f(paths::cache(kFile));
    if (!f) return;
    const json j = json::parse(f, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        log::warn("settings: {} ist kein gueltiges JSON, Vorgaben bleiben", kFile);
        return;
    }
    if (j.contains("volumes") && j["volumes"].is_object()) {
        const json& v = j["volumes"];
        s.volumes.master = vol(v, "master", s.volumes.master);
        s.volumes.music = vol(v, "music", s.volumes.music);
        s.volumes.ambience = vol(v, "ambience", s.volumes.ambience);
        s.volumes.sfx = vol(v, "sfx", s.volumes.sfx);
    }
}

void save(const Settings& s) {
    const json j = {{"volumes",
                     {{"master", s.volumes.master},
                      {"music", s.volumes.music},
                      {"ambience", s.volumes.ambience},
                      {"sfx", s.volumes.sfx}}}};
    const std::string path = paths::cache(kFile);
    std::ofstream f(path);
    if (!f) {
        log::warn("settings: kann {} nicht schreiben", path);
        return;
    }
    f << j.dump(2) << '\n';
}

} // namespace anno::settings
