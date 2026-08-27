#include "core/log.h"
#include "game/game.h"
#include "platform/app.h"

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    anno::log::info("anno-poc starting");

    anno::App app;
    anno::AppConfig cfg;
    cfg.title = "anno-poc";
    if (!app.init(cfg)) {
        app.shutdown();
        return 1;
    }

    anno::Game game;
    const int rc = app.run(game);
    app.shutdown();
    return rc;
}
