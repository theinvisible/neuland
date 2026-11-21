// Game: Debug-Panel (ImGui, F1) — Kennzahlen sammeln, Werkzeuge anbinden (aus game_hud.cpp herausgeloest, Review 2026-09).
#include "game/game.h"
#include "game/game_fmt.h"
#include "sim/roads.h"

#include "core/log.h"
#include "core/utf8.h"
#include "platform/paths.h"
#include "sim/ai.h"
#include "sim/economy.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/route.h"
#include "sim/trade.h"
#include "ui/party_colors.h"
#include "sim/ship.h"
#include "ui/debug_panel.h"
#include "ui/info_model.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace anno {

using game_detail::fmt;
// --- Debug-Panel (ImGui, F1) --------------------------------------------------------------------------------------

void Game::gui() {
    if (!showDebug_) return;
    ui::DebugInfo d;
    d.app = app_;
    d.tick = world().tick;
    d.timeScale = sim_.timeScale();
    d.uiScale = uiScale();
    {
        constexpr f32 kDeg = 180.f / gfx::kPi;
        d.cam3dYaw = s3_.cam.yaw * kDeg;
        d.cam3dPitch = s3_.cam.pitch * kDeg;
        d.cam3dDist = s3_.cam.dist;
        d.cam3dTarget = s3_.cam.target;
        d.chunks3d = s3_.chunksDrawn;
        d.meshVerts3d = s3_.mesh.dynamicVertices();
        d.meshTris3d = s3_.mesh.dynamicIndices() / 3;
        d.meshStaticMb = static_cast<f32>(s3_.mesh.staticBytes()) / (1024.f * 1024.f);
        d.models3d = static_cast<u32>(s3_.modelSet.models.size());
        d.instances3d = s3_.mesh.instances();
        d.drawCalls3d = s3_.mesh.drawCalls();
        d.shadowSize = s3_.mesh.shadowSize();
        d.shadowTexelsPerTile = s3_.shadowPass && s3_.shadowTexel > 0.f ? 1.f / s3_.shadowTexel : 0.f;
        d.shadowChunks = static_cast<u32>(s3_.shadowChunks.size());
        d.shadowCasters = static_cast<u32>(s3_.casters.size());
        d.texLayers = s3_.texLayers;
        d.shadowsOn = s3_.shadowsOn;
        d.texturesOn = s3_.texturesOn;
    }
    d.visibleTiles = visibleTiles_;
    d.visibleBuildings = visibleBuildings_;
    d.carts = static_cast<u32>(world().carts.size());
    d.ships = static_cast<u32>(world().ships.size());
    d.batchSprites = batch_.count();
    d.drawCalls = batch_.drawCalls();
    d.dropped = batch_.dropped();
    d.hudWidgets = hud_.widgets();
    d.prepareMs = prepareMs_;
    const SimRunner::Stats simStats = sim_.stats();
    d.tickMs = simStats.stepMs;
    d.publishMs = simStats.publishMs;
    d.simThreaded = sim_.threaded();
    d.simLagMs = simStats.lagSeconds * 1000.0;
    d.simSkippedPublishes = simStats.skippedPublishes;
    d.journalTicks = simStats.journalTicks;
    d.journalCommands = simStats.journalCommands;
    d.aiThinkMs = simStats.aiThinkMs;
    d.barrierMs = simStats.barrierMs;
    d.aiThreads = simStats.aiThreads;
    // M20: eine Zeile je KI-Partei — Denkzeit, Ziel, See-Phase, Inseln, Profil
    for (u8 p = 1; p <= sim::kMaxPlayers; ++p) {
        if (world().player(p).kind != sim::PlayerKind::Ai) continue;
        const sim::AiState& st = world().aiState(p);
        ui::DebugInfo::AiParty a;
        a.player = p;
        a.thinkMs = simStats.aiThinkMsBy[p - 1];
        a.goal = sim::aiGoalName(st.goal);
        a.sea = sim::aiSeaPhaseName(st.sea.phase);
        for (const sim::Island& isl : world().islands) a.islands += isl.city(p).kontor != 0;
        a.profile = st.profile;
        if (const sim::AiDef::Preset* pr = defs_.hasAi() ? defs_.ai().presetFor(st.profile) : nullptr) a.preset = pr->name;
        d.aiParties.push_back(std::move(a));
    }
    d.overlayMs = timings_.overlay;
    d.tilesMs = timings_.tiles;
    d.hudMs = timings_.hud;
    d.audioMs = timings_.audio;
    d.sortMs = batch_.sortMs();
    d.uploadMs = batch_.uploadMs();
    const auto& st = sprites_.stats();
    d.libSprites = st.sprites;
    d.libLevels = st.levels;
    d.libRasterized = st.rasterized;
    d.libCacheHits = st.cacheHits;
    {
        const gfx::RasterWorker::Stats rs = raster_.stats();
        d.rasterThreaded = rs.threaded;
        d.rasterQueued = rs.queuedUrgent + rs.queuedBackground;
        d.rasterUrgent = rs.queuedUrgent;
        d.rasterFailed = st.failed;
        d.rasterLastMs = rs.lastMs;
        d.rasterThreads = rs.threads;
        d.rasterDone = rs.done;
    }
    d.atlasPages = sprites_.pageCount(uiScale());
    d.atlasPagesTotal = sprites_.pageCountTotal();
    d.atlasGpuMb = static_cast<u32>(sprites_.atlasGpuBytes() / (1024 * 1024));
    d.prewarmDone = sprites_.prewarmDone();
    d.fontGlyphs = font_.glyphCount();
    d.fontPages = font_.pageCount();
    d.audioReady = audio_.ready();
    d.audioZoomVolume = defs_.audio().zoomVolume.eval(audioZoom());
    if (const data::AudioDefs* ad = audio_.defs()) {
        const audio::Mix& m = audio_.mix();
        for (u32 i = 0; i < m.count && i < ad->layers.size(); ++i)
            d.audioLayers.push_back({ad->layers[i].id.c_str(), m.gain[i], m.pan[i]});
    }
    d.hoverTile = mouseOnUi() ? IVec2{-1, -1} : hoveredTile();
    if (d.hoverTile.x >= 0) {
        d.hoverLines = ui::islandInfoLines(defs_, snap(), d.hoverTile, localPlayer_);
        if (const sim::Building* b = world().buildingAt(d.hoverTile.x, d.hoverTile.y)) {
            const ui::InfoLines bl = ui::buildingInfoLines(defs_, snap(), *b, world().at(d.hoverTile.x, d.hoverTile.y).building);
            d.hoverLines.insert(d.hoverLines.end(), bl.begin(), bl.end());
        }
        switch (buildMode_.mode()) {
        case BuildMode::Mode::Place: d.placeText = ui::placeLine(defs_, snap(), buildMode_.selectedDef(), d.hoverTile, localPlayer_, buildMode_.rot()).text; break;
        case BuildMode::Mode::Plant: d.placeText = ui::plantLine(defs_, snap(), d.hoverTile, localPlayer_).text; break;
        case BuildMode::Mode::Clear: d.placeText = ui::clearLine(defs_, snap(), d.hoverTile, localPlayer_).text; break;
        case BuildMode::Mode::Found: d.placeText = ui::foundLine(defs_, snap(), buildMode_.foundShip(), d.hoverTile).text; break;
        default: break;
        }
    }
    switch (buildMode_.mode()) {
    case BuildMode::Mode::Place:
        d.modeText = buildMode_.selectedDef() < defs_.buildings().size() ? defs_.buildings()[buildMode_.selectedDef()].name + " setzen" : "?";
        break;
    case BuildMode::Mode::Demolish: d.modeText = "Abreissen"; break;
    case BuildMode::Mode::Plant: d.modeText = "Wald pflanzen"; break;
    case BuildMode::Mode::Clear: d.modeText = "Roden"; break;
    case BuildMode::Mode::Found: d.modeText = fmt("Kontor gruenden (Schiff %u)", buildMode_.foundShip()); break;
    default: break;
    }
    if (debugHashTick_ != world().tick) { // nur solange das Panel offen ist, hoechstens 1x je Tick
        debugHash_ = sim::worldHash(world());
        debugHashTick_ = world().tick;
    }
    d.worldHash = debugHash_;
    d.scenarios = scenarioNames_;
    d.replayText = replayText_;

    const ui::DebugAction act = ui::drawDebugPanel(d);
    // Erst nach dem Zeichnen anwenden: startScenario ersetzt die Welt, auf die `d` noch zeigt.
    if (act.scenario >= 0 && static_cast<usize>(act.scenario) < scenarioPaths_.size())
        startScenario(scenarioPaths_[static_cast<usize>(act.scenario)],
                      act.skipMinutes * static_cast<int>(sim::kTicksPerMinute));
    if (act.toggleShadows) s3_.shadowsOn = !s3_.shadowsOn;
    if (act.toggleTextures) {
        s3_.texturesOn = !s3_.texturesOn;
        s3_.iconsDirty = true; // die Vorschaubilder im Bau-Menue zeigen dieselben Flaechen
    }
    if (act.reloadModels) {
        // Nur Ansichtsdaten: die Sim liest models_ nie, der Sim-Thread sieht von diesem Schreibzugriff nichts.
        defs_.loadModels(paths::asset("defs") + "/models.json");
        s3_.modelsDirty = true; // gebaut wird im naechsten prepare(), dort steht der Upload-Pass offen
        toast("Modelle neu geladen: " + std::to_string(defs_.models().models.size()));
    }
    if (act.verifyReplay) {
        u64 live = 0, replay = 0, tick = 0;
        if (!sim_.verifyReplay(live, replay, tick)) replayText_ = "Journal nicht auswertbar";
        else replayText_ = fmt("Tick %llu: live %016llx / replay %016llx  %s", static_cast<unsigned long long>(tick),
                               static_cast<unsigned long long>(live), static_cast<unsigned long long>(replay),
                               live == replay ? "OK" : "ABWEICHUNG");
    }
}

} // namespace anno
