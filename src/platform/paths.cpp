#include "platform/paths.h"

#include "core/log.h"

#include <SDL3/SDL.h>

#include <filesystem>

namespace fs = std::filesystem;

namespace neuland::paths {

namespace {
std::string g_root;   // enthaelt assets/ und shaders/
std::string g_cache;  // Schreibbarer Cache-Ordner

std::string join(std::string_view a, std::string_view b) {
    return (fs::path(a) / fs::path(b)).generic_string();
}
} // namespace

void init() {
    // 1. neben der Exe, 2. Source-Tree (Dev)
    if (const char* base = SDL_GetBasePath(); base && fs::exists(fs::path(base) / "assets")) {
        g_root = base;
    } else {
        g_root = NEULAND_SOURCE_DIR;
    }

    if (char* pref = SDL_GetPrefPath("", "neuland")) {
        g_cache = pref;
        SDL_free(pref);
    } else {
        g_cache = join(g_root, ".cache");
    }
    log::info("paths: root={} cache={}", g_root, g_cache);
}

std::string assetRoot() { return join(g_root, "assets"); }
std::string asset(std::string_view rel) { return join(assetRoot(), rel); }
std::string shader(std::string_view rel) { return join(join(g_root, "shaders/compiled"), rel); }

std::string cache(std::string_view rel) {
    const fs::path p = fs::path(g_cache) / fs::path(rel);
    // cache() laeuft bei jedem Atlas-Zugriff; create_directories ginge sonst jedes Mal auf die Platte.
    // Das zuletzt angelegte Elternverzeichnis merken — in der Praxis immer dasselbe.
    static fs::path lastDir;
    const fs::path dir = p.parent_path();
    if (dir != lastDir) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        lastDir = dir;
    }
    return p.generic_string();
}

} // namespace neuland::paths

namespace neuland::paths {

std::string save(std::string_view rel) {
    const fs::path p = fs::path(g_cache) / "saves" / fs::path(rel);
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    return p.generic_string();
}

} // namespace neuland::paths
