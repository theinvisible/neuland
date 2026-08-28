#include "core/log.h"
#include "game/game.h"
#include "platform/app.h"

#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    anno::AppConfig cfg;
    cfg.title = "anno-poc";
    anno::GameOptions opts;

    // Minimales Argument-Parsing fuer Dev/Test: --zoom N  --size WxH  --overview  --demo  --skip N  --novsync
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (std::strcmp(a, "--zoom") == 0 && i + 1 < argc) {
            opts.zoomLevel = std::atoi(argv[++i]);
        } else if (std::strcmp(a, "--size") == 0 && i + 1 < argc) {
            int w = 0, h = 0;
            if (std::sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w > 0 && h > 0) {
                cfg.width = w;
                cfg.height = h;
            }
        } else if (std::strcmp(a, "--overview") == 0) {
            opts.overview = true;
        } else if (std::strcmp(a, "--demo") == 0) {
            opts.demo = true;
        } else if (std::strcmp(a, "--skip") == 0 && i + 1 < argc) {
            opts.skipTicks = std::atoi(argv[++i]); // Sim beim Start vorspulen (Sichtpruefung spaeter Zustaende)
        } else if (std::strcmp(a, "--novsync") == 0) {
            cfg.vsync = false;
        } else {
            anno::log::warn("unbekanntes Argument: {}", a);
        }
    }

    anno::log::info("anno-poc starting");
    anno::App app;
    if (!app.init(cfg)) {
        app.shutdown();
        return 1;
    }

    anno::Game game(opts);
    const int rc = app.run(game);
    app.shutdown();
    return rc;
}
