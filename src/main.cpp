#include "core/log.h"
#include "game/game.h"
#include "platform/app.h"
#include "platform/paths.h"
#include "platform/settings.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>

#include <cstdlib>
#include <cstring>
#include <string>

int main(int argc, char** argv) {
    anno::AppConfig cfg;
    cfg.title = "anno-poc";
    anno::GameOptions opts;
    bool sizeGiven = false, vsyncGiven = false, gpuGiven = false; // --size / --novsync / --lowpower haben Vorrang vor settings.json

    // Minimales Argument-Parsing fuer Dev/Test: --zoom N  --size WxH  --overview  --demo  --skip N  --load <file>  --uiscale X
    // --speed X  --pause  --no-ai  --sync-sim  --sync-ai  --sync-raster  --nosound  --novsync  --lowpower  --map <islands.json>
    // --human-island N  --opponent N[:preset] (M20: Partie ohne Hauptmenue)
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (std::strcmp(a, "--zoom") == 0 && i + 1 < argc) {
            opts.zoomLevel = std::atoi(argv[++i]);
        } else if (std::strcmp(a, "--map") == 0 && i + 1 < argc) {
            opts.mapFile = argv[++i]; // andere Karte (Inseldefinition) statt assets/defs/islands.json (M18)
        } else if (std::strcmp(a, "--scenario") == 0 && i + 1 < argc) {
            opts.scenarioFile = argv[++i]; // Szenario fuer --demo statt assets/scenarios/demo.json (z. B. demo_512.json)
        } else if (std::strcmp(a, "--size") == 0 && i + 1 < argc) {
            int w = 0, h = 0;
            if (std::sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w > 0 && h > 0) {
                cfg.width = w;
                cfg.height = h;
                sizeGiven = true;
            }
        } else if (std::strcmp(a, "--overview") == 0) {
            opts.overview = true;
        } else if (std::strcmp(a, "--demo") == 0) {
            opts.demo = true;
        } else if (std::strcmp(a, "--skip") == 0 && i + 1 < argc) {
            opts.skipTicks = std::atoi(argv[++i]); // Sim beim Start vorspulen (Sichtpruefung spaeter Zustaende)
        } else if (std::strcmp(a, "--load") == 0 && i + 1 < argc) {
            opts.loadFile = argv[++i]; // Spielstand beim Start laden
        } else if (std::strcmp(a, "--uiscale") == 0 && i + 1 < argc) {
            opts.uiScale = static_cast<float>(std::atof(argv[++i])); // HUD-Skalierung erzwingen (4K-Sichtpruefung ohne 4K-Monitor)
        } else if (std::strcmp(a, "--speed") == 0 && i + 1 < argc) {
            opts.speed = static_cast<float>(std::atof(argv[++i])); // Start-Tempo (0 = Pause)
        } else if (std::strcmp(a, "--pause") == 0) {
            opts.speed = 0.f;
        } else if (std::strcmp(a, "--no-ai") == 0) {
            opts.noAi = true;
        } else if (std::strcmp(a, "--sync-sim") == 0) {
            opts.syncSim = true; // Sim inline statt auf eigenem Thread: A/B-Referenz fuer Determinismus (M15)
        } else if (std::strcmp(a, "--sync-ai") == 0) {
            opts.syncAi = true;  // KI inline auf dem Sim-Thread: A/B-Referenz fuer die KI-Threads (M16)
        } else if (std::strcmp(a, "--sync-raster") == 0) {
            opts.syncRaster = true; // SVGs inline im Main-Thread rastern: A/B-Referenz fuer den Rasterizer-Thread (M23.2)
        } else if (std::strcmp(a, "--human-island") == 0 && i + 1 < argc) {
            opts.humanIsland = std::atoi(argv[++i]); // Startinsel des Menschen (M20), ueberspringt das Hauptmenue
        } else if (std::strcmp(a, "--opponent") == 0 && i + 1 < argc) {
            // N[:easy|normal|hard] — mehrfach; ueberspringt das Hauptmenue (M20)
            const std::string spec = argv[++i];
            const size_t colon = spec.find(':');
            opts.opponents.emplace_back(std::atoi(spec.substr(0, colon).c_str()), colon == std::string::npos ? std::string() : spec.substr(colon + 1));
        } else if (std::strcmp(a, "--village") == 0 && i + 1 < argc) {
            // N[:profil] — Eingeborenendorf auf Insel N statt der Doerfer der Karte (M21); mehrfach
            const std::string spec = argv[++i];
            const size_t colon = spec.find(':');
            opts.villages.emplace_back(std::atoi(spec.substr(0, colon).c_str()), colon == std::string::npos ? std::string() : spec.substr(colon + 1));
        } else if (std::strcmp(a, "--no-villages") == 0) {
            opts.noVillages = true; // keine Eingeborenendoerfer (M21)
        } else if (std::strcmp(a, "--no-rivers") == 0) {
            opts.noRivers = true; // keine Fluesse (Devlog 029: Kontrollkarte, Referenzhashes bis M21)
        } else if (std::strcmp(a, "--nosound") == 0) {
            opts.noSound = true; // Ton gar nicht erst starten (Tests, stille Sichtpruefung)
        } else if (std::strcmp(a, "--novsync") == 0) {
            cfg.vsync = false;
            vsyncGiven = true;
        } else if (std::strcmp(a, "--lowpower") == 0) {
            cfg.preferLowPowerGpu = true; // Hybrid-Grafik: auf der iGPU rendern (A/B-Referenz zur dedizierten GPU)
            gpuGiven = true;
        } else {
            anno::log::warn("unbekanntes Argument: {}", a);
        }
    }

    anno::log::info("anno-poc starting");
    // Einstellungen **vor** dem Fenster lesen (M22): Fenstergroesse, Vollbild und VSync gehen in die
    // AppConfig, sonst muesste das Fenster nach dem Start springen. paths::init braucht SDL_GetPrefPath,
    // SDL_Init ist referenzgezaehlt — App::init ruft es gleich noch einmal.
    anno::settings::Settings settings;
    if (SDL_Init(SDL_INIT_VIDEO)) {
        anno::paths::init();
        anno::settings::load(settings);
        if (!sizeGiven) {
            cfg.width = settings.display.width;
            cfg.height = settings.display.height;
        }
        if (!vsyncGiven) cfg.vsync = settings.display.vsync;
        if (!gpuGiven) cfg.preferLowPowerGpu = settings.display.preferLowPowerGpu;
        cfg.fullscreen = settings.display.fullscreen;
    } else {
        anno::log::warn("SDL_Init failed: {} — Einstellungen kommen erst nach dem Fenster", SDL_GetError());
    }

    anno::App app;
    if (!app.init(cfg)) {
        app.shutdown();
        return 1;
    }

    anno::Game game(opts, settings);
    const int rc = app.run(game);
    app.shutdown();
    return rc;
}
