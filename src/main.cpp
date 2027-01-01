#include "core/log.h"
#include "data/lang.h"
#include "game/game.h"
#include "platform/app.h"
#include "platform/paths.h"
#include "platform/settings.h"
#include "platform/web.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#ifdef __linux__
#include <cerrno>
#include <unistd.h>
#endif

namespace {

// --new-lang fr: writes an empty language file into the user's folder. --check-lang fr|<file>: what is missing or wrong.
int languageTool(const char* tool, const std::string& arg) {
    namespace data = neuland::data;
    neuland::paths::init();
    const std::string reference = neuland::paths::asset("lang/de.json");
    const bool isFile = arg.ends_with(".json");
    const std::string user = isFile ? arg : neuland::paths::userLanguages() + "/" + arg + ".json";
    if (std::strcmp(tool, "--new-lang") == 0) {
        const bool ok = data::writeLanguageTemplate(user, reference);
        std::printf(ok ? "created %s\n" : "could not create %s (does it exist already?)\n", user.c_str());
        return ok ? 0 : 1;
    }
    const std::string file = isFile || std::filesystem::exists(user) ? user : neuland::paths::asset("lang/" + arg + ".json");
    const data::LanguageReport r = data::checkLanguage(file, reference);
    if (!r.readable) {
        std::printf("%s: not a readable language file\n", file.c_str());
        return 1;
    }
    for (const std::string& k : r.missing) std::printf("missing:  %s\n", k.c_str());
    for (const std::string& k : r.unknown) std::printf("unknown:  %s\n", k.c_str());
    for (const std::string& p : r.problems) std::printf("problem:  %s\n", p.c_str());
    std::printf("%s: %zu of %zu texts translated, %zu unknown, %zu problems\n", file.c_str(), r.translated, r.total, r.unknown.size(), r.problems.size());
    return r.missing.empty() && r.unknown.empty() && r.problems.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    neuland::AppConfig cfg;
    cfg.title = "Neuland";
    neuland::GameOptions opts;
    bool sizeGiven = false, vsyncGiven = false, gpuGiven = false; // --size / --novsync / --lowpower haben Vorrang vor settings.json

    // Minimales Argument-Parsing fuer Dev/Test: --size WxH  --overview  --demo  --skip N  --load <file>  --uiscale X
    // --speed X  --pause  --no-ai  --sync-sim  --sync-ai  --nosound  --novsync  --debug
    // --lowpower  --map <islands.json>  --msaa N  --shadows N  --cam3d yaw,pitch,dist[,x,z]  --build-group N  --model-sheet  --settings <gruppe>  --gfx-cycle
    // --lang <code>|pseudo  --new-lang <code>  --check-lang <code|file>
    // --human-island N  --opponent N[:preset] (M20: Partie ohne Hauptmenue)
    // --version: vor SDL und Logdatei, damit die Paket-Jobs der Release-Pipeline sie ohne Display aufrufen koennen.
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("neuland %s\n", NEULAND_VERSION);
            return 0;
        }
        // Tools for translators (assets/lang/README.md), also without a window.
        if ((std::strcmp(argv[i], "--new-lang") == 0 || std::strcmp(argv[i], "--check-lang") == 0) && i + 1 < argc)
            return languageTool(argv[i], argv[i + 1]);
    }
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (std::strcmp(a, "--map") == 0 && i + 1 < argc) {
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
        } else if (std::strcmp(a, "--debug") == 0) {
            opts.debugPanel = true; // F1-Panel beim Start offen (Messlaeufe, ferngesteuert ohne Tastatur)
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
        } else if (std::strcmp(a, "--render3d") == 0) {
            // Bis Devlog 054 der Schalter fuer die 3D-Szene; sie ist jetzt der einzige Renderer. Weiter angenommen,
            // damit bestehende Aufrufe und Verknuepfungen nicht mit "unbekanntes Argument" quittiert werden.
        } else if (std::strcmp(a, "--cam3d") == 0 && i + 1 < argc) {
            // yaw,pitch,dist — Startansicht der 3D-Kamera in Grad, Grad, Tiles (Sichtpruefung ohne Maus)
            // Optional dahinter ,x,z: das Tile, auf das die Kamera schaut (sonst der uebliche Startpunkt).
            const int got = std::sscanf(argv[++i], "%f,%f,%f,%f,%f", &opts.cam3dYaw, &opts.cam3dPitch, &opts.cam3dDist, &opts.cam3dTarget.x, &opts.cam3dTarget.y);
            opts.cam3dGiven = got >= 3;
            opts.cam3dTargetGiven = got == 5;
        } else if (std::strcmp(a, "--build-group") == 0 && i + 1 < argc) {
            opts.buildGroup = std::atoi(argv[++i]); // open group of the build menu (visual check without the mouse)
        } else if (std::strcmp(a, "--select") == 0 && i + 1 < argc) {
            std::sscanf(argv[++i], "%d,%d", &opts.selectTile.x, &opts.selectTile.y); // Gebaeude auf dem Tile auswaehlen
        } else if (std::strcmp(a, "--demolish-at") == 0 && i + 1 < argc) {
            std::sscanf(argv[++i], "%d,%d", &opts.demolishTile.x, &opts.demolishTile.y); // Abriss-Modus, Maus ueber dem Tile
        } else if (std::strcmp(a, "--place-at") == 0 && i + 1 < argc) {
            // Baumodus fuer eine Def, Maus ueber dem Tile: "woodcutter,40,30" (Sichtpruefung des Effizienz-Schilds, Devlog 067)
            const std::string v = argv[++i];
            const std::size_t c = v.find(',');
            if (c != std::string::npos && std::sscanf(v.c_str() + c + 1, "%d,%d", &opts.placeTile.x, &opts.placeTile.y) == 2) opts.placeDef = v.substr(0, c);
        } else if (std::strcmp(a, "--model-sheet") == 0) {
            opts.modelSheet = true; // alle Modelle aus models.json im Raster statt der Welt (Devlog 053)
        } else if (std::strcmp(a, "--shadows") == 0 && i + 1 < argc) {
            opts.shadowSize = std::max(0, std::atoi(argv[++i])); // Kantenlaenge der Schattenkarte, 0 = keine Schatten (Devlog 056)
            opts.shadowsGiven = true;                            // Vorrang vor settings.json (Devlog 057)
        } else if (std::strcmp(a, "--msaa") == 0 && i + 1 < argc) {
            opts.msaa = std::atoi(argv[++i]); // Kantenglaettung der 3D-Szene: 1 = aus, 2/4/8
            opts.msaaGiven = true;
        } else if (std::strcmp(a, "--lang") == 0 && i + 1 < argc) {
            opts.lang = argv[++i]; // language code for this run, or "pseudo" (devlog 069)
        } else if (std::strcmp(a, "--settings") == 0 && i + 1 < argc) {
            opts.openSettings = argv[++i]; // allgemein|anzeige|grafik|tasten|sound: Fenster beim Start offen (Sichtpruefung)
        } else if (std::strcmp(a, "--gfx-cycle") == 0) {
            opts.gfxCycle = true; // schaltet alle 2 s Schatten/Kantenglaettung/Texturen durch (Devlog 057)
        } else if (std::strcmp(a, "--nosound") == 0) {
            opts.noSound = true; // Ton gar nicht erst starten (Tests, stille Sichtpruefung)
        } else if (std::strcmp(a, "--novsync") == 0) {
            cfg.vsync = false;
            vsyncGiven = true;
            opts.noVsyncGiven = true; // measuring runs: no frame rate limit either (devlog 107)
        } else if (std::strcmp(a, "--lowpower") == 0) {
            cfg.preferLowPowerGpu = true; // Hybrid-Grafik: auf der iGPU rendern (A/B-Referenz zur dedizierten GPU)
            gpuGiven = true;
        } else {
            neuland::log::warn("unbekanntes Argument: {}", a);
        }
    }

    neuland::log::info("neuland starting");
    // Einstellungen **vor** dem Fenster lesen (M22): Fenstergroesse, Vollbild und VSync gehen in die
    // AppConfig, sonst muesste das Fenster nach dem Start springen. Ohne SDL_Init davor: paths::init
    // braucht nur SDL_GetBasePath/SDL_GetPrefPath, und die kommen ohne initialisiertes SDL aus. Wichtig
    // ist das fuer die Videotreiber-Wahl unten — der Treiber steht ab dem ersten SDL_Init(SDL_INIT_VIDEO)
    // fest, und das ist seither das in App::init.
    neuland::settings::Settings settings;
    neuland::paths::init();
    neuland::settings::load(settings);
    if (!sizeGiven) {
        cfg.width = settings.display.width;
        cfg.height = settings.display.height;
    }
    if (!vsyncGiven) cfg.vsync = settings.display.vsync;
    if (!gpuGiven) cfg.preferLowPowerGpu = settings.display.preferLowPowerGpu;
    if constexpr (neuland::web::kWeb) {
        cfg.vsync = !vsyncGiven; // the settings window does not offer it there
        settings.display.fullscreen = false;
    }
    cfg.fullscreen = settings.display.fullscreen;

#ifdef __linux__
    // Videotreiber vorgeben (nur Linux: Wayland gegen XWayland). Der zweite Name ist der Rueckfall —
    // ohne ihn scheitert SDL_Init hart, wenn die Wahl auf diesem System nicht geht, und eine einmal
    // gespeicherte Fehlwahl haette das Spiel unstartbar gemacht. SDL_SetHint scheitert absichtlich,
    // wenn SDL_VIDEO_DRIVER (oder das SDL2-Erbe SDL_VIDEODRIVER) gesetzt ist: die Umgebungsvariable
    // behaelt Vorrang, wie --size und --novsync vor settings.json.
    if (!settings.display.videoDriver.empty()) {
        const std::string chain = settings.display.videoDriver == "x11" ? "x11,wayland" : "wayland,x11";
        if (!SDL_SetHint(SDL_HINT_VIDEO_DRIVER, chain.c_str()))
            neuland::log::info("Videotreiber: Umgebungsvariable hat Vorrang ({})", SDL_GetError());
    }
#endif

#ifdef __EMSCRIPTEN__
    // Never torn down: the page throws everything away at once. Only a failed start gets to the end of this function.
    neuland::App& app = *new neuland::App;
#else
    neuland::App app;
#endif
    if (!app.init(cfg)) {
        app.shutdown();
        return 1;
    }
#ifdef __linux__
    if (const char* cur = SDL_GetCurrentVideoDriver();
        cur && !settings.display.videoDriver.empty() && settings.display.videoDriver != cur)
        neuland::log::warn("Videotreiber {} nicht aktiv (nicht verfuegbar oder ueberstimmt) — laeuft auf {}",
                        settings.display.videoDriver, cur);
#endif

#ifdef __EMSCRIPTEN__
    return app.run(*new neuland::Game(opts, settings));
#else
    neuland::Game game(opts, settings);
    const int rc = app.run(game);
    app.shutdown();
#ifdef __linux__
    // Der Videotreiber steht ab SDL_Init fest — ein Wechsel geht nur ueber einen neuen Prozess.
    // Hier ist alles heruntergefahren (Sim- und Rasterizer-Thread, GPU, SDL_Quit) und Game::shutdown hat
    // die Einstellungen bereits geschrieben; execv ersetzt das Prozessabbild, es bleibt kein Zombie.
    if (game.restartRequested()) {
        // Der neue Wert steht schon in settings.json (Game haelt eine eigene Kopie und hat sie in
        // Game::shutdown geschrieben) — hier nicht aus `settings` loggen, die ist an der Stelle veraltet.
        neuland::log::info("Neustart angefordert — Prozess wird mit derselben Argumentliste neu gestartet");
        execv("/proc/self/exe", argv); // dieselbe Argumentliste wie beim Start
        neuland::log::error("Neustart fehlgeschlagen: {}", std::strerror(errno));
    }
#endif
    return rc;
#endif
}
