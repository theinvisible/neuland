#pragma once
#include <string>
#include <string_view>

// Pfadaufloesung: Assets/Shader liegen neben der Exe (Release) oder im Source-Tree (Dev-Build).
namespace neuland::paths {

void init();

std::string assetRoot();
std::string asset(std::string_view rel);   // assets/<rel>
std::string shader(std::string_view rel);  // shaders/compiled/<rel>
std::string cache(std::string_view rel);   // <pref-path>/<rel>, Verzeichnisse werden angelegt
std::string save(std::string_view rel);    // <pref-path>/saves/<rel>, Verzeichnisse werden angelegt (Savegames)

// Folder for language files of the user (<pref-path>/lang, created if missing), next to the shipped asset("lang").
std::string userLanguages();

} // namespace neuland::paths
