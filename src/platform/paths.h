#pragma once
#include <string>
#include <string_view>

// Pfadaufloesung: Assets/Shader liegen neben der Exe (Release) oder im Source-Tree (Dev-Build).
namespace anno::paths {

void init();

std::string assetRoot();
std::string asset(std::string_view rel);   // assets/<rel>
std::string shader(std::string_view rel);  // shaders/compiled/<rel>
std::string cache(std::string_view rel);   // <pref-path>/<rel>, Verzeichnisse werden angelegt

} // namespace anno::paths
