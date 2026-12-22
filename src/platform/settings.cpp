#include "platform/settings.h"

#include "core/log.h"
#include "platform/paths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

using nlohmann::json;

namespace neuland::settings {

namespace {
constexpr const char* kFile = "settings.json";

f32 vol(const json& j, const char* key, f32 fallback) {
    return std::clamp(j.value(key, fallback), 0.f, 1.f);
}
void read(const json& j, Settings& s); // die Felder; load() faengt Typfehler darum herum ab
} // namespace

void load(Settings& s) {
    std::ifstream f(paths::cache(kFile));
    if (!f) return;
    const json j = json::parse(f, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        log::warn("settings: {} ist kein gueltiges JSON, Vorgaben bleiben", kFile);
        return;
    }
    // Ein falscher Typ ("vsync": "ja", "width": "1920") wirft json::type_error aus value(). Ungefangen waere das
    // ein Absturz beim Start — genau das, was eine von Hand bearbeitete settings.json nie ausloesen darf. Dann
    // gelten fuer diesen Start die Vorgaben, ganz oder gar nicht: kein halb uebernommener Stand.
    const Settings before = s;
    try {
        read(j, s);
    } catch (const json::exception& e) {
        s = before;
        log::warn("settings: {} hat einen falschen Wert ({}), Vorgaben bleiben", kFile, e.what());
    }
}

namespace {
void read(const json& j, Settings& s) {
    if (j.contains("volumes") && j["volumes"].is_object()) {
        const json& v = j["volumes"];
        s.volumesFromFile = true;
        s.volumes.master = vol(v, "master", s.volumes.master);
        s.volumes.music = vol(v, "music", s.volumes.music);
        s.volumes.ambience = vol(v, "ambience", s.volumes.ambience);
        s.volumes.sfx = vol(v, "sfx", s.volumes.sfx);
    }
    // Unbekannte/fehlende Schluessel lassen die Vorgabe stehen, alte Dateien bleiben gueltig.
    if (j.contains("gameplay") && j["gameplay"].is_object()) {
        const json& g = j["gameplay"];
        Gameplay& p = s.gameplay;
        p.autosaveMinutes = autosaveMinutes(autosaveIndex(g.value("autosaveMinutes", p.autosaveMinutes)));
        p.edgeScroll = g.value("edgeScroll", p.edgeScroll);
        p.language = g.value("language", p.language); // an unknown code falls back when the language is picked
        p.scrollSpeed = std::clamp(g.value("scrollSpeed", p.scrollSpeed), kScrollSpeedMin, kScrollSpeedMax);
        const int ui = g.value("uiScalePct", p.uiScalePct);
        p.uiScalePct = ui <= 0 ? 0 : std::clamp(ui, kUiScaleMin, kUiScaleMax);
    }
    // M22: Fenster und VSync. Freie Groessen sind erlaubt (--size, von Hand gezogenes Fenster),
    // nur unbrauchbar Kleines wird geklemmt.
    if (j.contains("display") && j["display"].is_object()) {
        const json& d = j["display"];
        Display& p = s.display;
        p.width = std::clamp(d.value("width", p.width), 640, 16384);
        p.height = std::clamp(d.value("height", p.height), 480, 16384);
        p.fullscreen = d.value("fullscreen", p.fullscreen);
        p.vsync = d.value("vsync", p.vsync);
        p.fpsLimit = std::clamp(d.value("fpsLimit", p.fpsLimit), kFpsLimitMin, 1000); // the display sets the real maximum
        p.preferLowPowerGpu = d.value("preferLowPowerGpu", p.preferLowPowerGpu);
        // Nur bekannte Treibernamen uebernehmen: ein Tippfehler in der Datei wuerde SDL_Init sonst hart
        // scheitern lassen ("<name> not available") und das Spiel unstartbar machen.
        const std::string drv = d.value("videoDriver", p.videoDriver);
        p.videoDriver.clear();
        for (const VideoDriverOption& o : kVideoDrivers)
            if (drv == o.value) p.videoDriver = drv;
        if (!drv.empty() && p.videoDriver.empty()) log::warn("settings: unbekannter videoDriver \"{}\" — Automatik", drv);
    }
    // Devlog 057: Grafik. Zwischenwerte landen auf der naechsten Stufe.
    if (j.contains("graphics") && j["graphics"].is_object()) {
        const json& g = j["graphics"];
        Graphics& p = s.graphics;
        p.shadowSize = shadowSizeAt(shadowIndex(g.value("shadowSize", p.shadowSize)));
        p.msaa = msaaAt(msaaIndex(g.value("msaa", p.msaa)));
        p.textures = g.value("textures", p.textures);
    }
    // M22: Tastenbelegung. Unbekannte Namen lassen die Vorgabe stehen — eine von Hand verdrehte
    // settings.json darf das Spiel nie unbedienbar machen.
    if (j.contains("keys")) keymap::fromJson(j["keys"], s.keys);
    // M20: zuletzt gewaehlte Partie; fehlt der Block, bleibt die Default-Partie
    if (j.contains("newGame") && j["newGame"].is_object()) {
        const json& n = j["newGame"];
        NewGame& ng = s.newGame;
        ng.map = n.value("map", std::string());
        ng.humanIsland = std::clamp(n.value("humanIsland", 1), 1, 255);
        ng.opponents.clear();
        if (n.contains("opponents") && n["opponents"].is_array())
            for (const json& o : n["opponents"]) {
                if (!o.is_object()) continue;
                NewGame::Opponent op;
                op.island = std::clamp(o.value("island", 0), 0, 255);
                op.economy = std::clamp(o.value("economy", 2), 1, 3);
                op.expansion = std::clamp(o.value("expansion", 2), 1, 3);
                op.combat = std::clamp(o.value("combat", 2), 1, 3);
                if (op.island > 0) ng.opponents.push_back(op);
            }
        ng.villages.clear();
        if (n.contains("villages") && n["villages"].is_array())
            for (const json& v : n["villages"])
                if (v.is_number_integer() && v.get<int>() > 0 && v.get<int>() <= 255) ng.villages.push_back(v.get<int>());
    }
}
} // namespace

void save(const Settings& s) {
    json opponents = json::array();
    for (const NewGame::Opponent& o : s.newGame.opponents)
        opponents.push_back({{"island", o.island}, {"economy", o.economy}, {"expansion", o.expansion}, {"combat", o.combat}});
    const json j = {{"volumes",
                     {{"master", s.volumes.master},
                      {"music", s.volumes.music},
                      {"ambience", s.volumes.ambience},
                      {"sfx", s.volumes.sfx}}},
                    {"gameplay",
                     {{"autosaveMinutes", s.gameplay.autosaveMinutes},
                      {"edgeScroll", s.gameplay.edgeScroll},
                      {"language", s.gameplay.language},
                      {"scrollSpeed", s.gameplay.scrollSpeed},
                      {"uiScalePct", s.gameplay.uiScalePct}}},
                    {"display",
                     {{"width", s.display.width},
                      {"height", s.display.height},
                      {"fullscreen", s.display.fullscreen},
                      {"vsync", s.display.vsync},
                      {"fpsLimit", s.display.fpsLimit},
                      {"preferLowPowerGpu", s.display.preferLowPowerGpu},
                      {"videoDriver", s.display.videoDriver}}},
                    {"graphics", {{"shadowSize", s.graphics.shadowSize}, {"msaa", s.graphics.msaa}, {"textures", s.graphics.textures}}},
                    {"keys", keymap::toJson(s.keys)},
                    {"newGame", {{"map", s.newGame.map}, {"humanIsland", s.newGame.humanIsland}, {"opponents", opponents}, {"villages", s.newGame.villages}}}};
    const std::string path = paths::cache(kFile);
    std::ofstream f(path);
    if (!f) {
        log::warn("settings: kann {} nicht schreiben", path);
        return;
    }
    f << j.dump(2) << '\n';
}

} // namespace neuland::settings
