#include "game/game.h"

#include "core/log.h"
#include "platform/paths.h"
#include "sim/mapgen.h"
#include "ui/debug_panels.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace anno {

bool Game::init(App& app) {
    app_ = &app;
    log::info("Game init");

    if (!defs_.load(paths::asset("defs"))) return false;
    sim::generateWorld(world_, defs_.mapgen());

    raster_ = gfx::createPlutoSvgRasterizer();
    if (!sprites_.init(app.gpu().handle(), raster_.get(), paths::asset("svg"))) return false;
    if (!batch_.init(app.gpu().handle(), app.gpu().swapchainFormat())) return false;

    const char* names[6] = {"tiles/deep_water", "tiles/water", "tiles/beach",
                            "tiles/grass",      "tiles/forest", "tiles/mountain"};
    for (int i = 0; i < 6; ++i) {
        tileSprite_[i] = sprites_.find(names[i]);
        if (tileSprite_[i] == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {}", names[i]);
            return false;
        }
    }
    cursorSprite_ = sprites_.find("ui/tile_cursor");

    // Start ueber der ersten Insel (oder Kartenmitte bei --overview)
    if (opts_.overview || world_.islands.empty()) {
        cam_.center = gfx::tileToWorld(static_cast<f32>(world_.size.x) * 0.5f, static_cast<f32>(world_.size.y) * 0.5f);
    } else {
        const IRect& b = world_.islands[0].bbox;
        cam_.center = gfx::tileToWorld(static_cast<f32>(b.x) + static_cast<f32>(b.w) * 0.5f,
                                       static_cast<f32>(b.y) + static_cast<f32>(b.h) * 0.5f);
    }
    cam_.zoomLevel = std::clamp(opts_.zoomLevel, 0, gfx::kZoomLevels - 1);
    cam_.dpiScale = app.stats().displayScale;
    return true;
}

void Game::shutdown() {
    log::info("Game shutdown after {} ticks", world_.tick);
    batch_.shutdown();
    sprites_.shutdown();
}

void Game::tick(f64 /*dt*/) {
    sim::step(world_);
}

Vec2 Game::mouseToPixels(f32 x, f32 y) const {
    const f32 d = app_->stats().pixelDensity;
    return {x * d, y * d};
}

IVec2 Game::hoveredTile() const {
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const Vec2 t = gfx::worldToTile(cam_.screenToWorld(mousePx_, org));
    const i32 tx = static_cast<i32>(std::floor(t.x)), ty = static_cast<i32>(std::floor(t.y));
    return world_.inBounds(tx, ty) ? IVec2{tx, ty} : IVec2{-1, -1};
}

void Game::frame(f64 dt, f32 /*alpha*/) {
    cam_.dpiScale = app_->stats().displayScale;

    if (!ImGui::GetIO().WantCaptureKeyboard) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        Vec2 dir;
        if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP]) dir.y -= 1;
        if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN]) dir.y += 1;
        if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT]) dir.x -= 1;
        if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) dir.x += 1;
        if (dir.x != 0 || dir.y != 0) {
            const f32 speedPx = (keys[SDL_SCANCODE_LSHIFT] ? 1600.f : 800.f) * cam_.dpiScale;
            cam_.center += normalize(dir) * (speedPx * static_cast<f32>(dt) / cam_.scale());
        }
    }
}

void Game::prepare(gfx::Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    batch_.begin();

    const f32 s = cam_.scale();
    const Vec2 org = cam_.origin(f.width, f.height);
    const f32 halfW = gfx::kTileW * 0.5f * s;
    const f32 tileH = gfx::kTileH * s;
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(f.height);

    const Vec2 corners[4] = {{0, 0}, {vw, 0}, {0, vh}, {vw, vh}};
    f32 tx0 = 1e9f, ty0 = 1e9f, tx1 = -1e9f, ty1 = -1e9f;
    for (const Vec2 c : corners) {
        const Vec2 t = gfx::worldToTile(cam_.screenToWorld(c, org));
        tx0 = std::min(tx0, t.x); tx1 = std::max(tx1, t.x);
        ty0 = std::min(ty0, t.y); ty1 = std::max(ty1, t.y);
    }
    const i32 x0 = std::max(0, static_cast<i32>(std::floor(tx0)) - 2);
    const i32 x1 = std::min(world_.size.x - 1, static_cast<i32>(std::ceil(tx1)) + 2);
    const i32 y0 = std::max(0, static_cast<i32>(std::floor(ty0)) - 2);
    const i32 y1 = std::min(world_.size.y - 1, static_cast<i32>(std::ceil(ty1)) + 2);

    visibleTiles_ = 0;
    for (i32 ty = y0; ty <= y1; ++ty) {
        for (i32 tx = x0; tx <= x1; ++tx) {
            const auto t = static_cast<usize>(world_.at(tx, ty).terrain);
            const gfx::SpriteRegion& r = sprites_.get(tileSprite_[t], s);
            const Vec2 top = cam_.worldToScreen(gfx::tileToWorld(static_cast<f32>(tx), static_cast<f32>(ty)), org);
            const f32 x = top.x - halfW;
            const f32 y = top.y + tileH - static_cast<f32>(r.h); // Anker: Rauten-Unterkante
            if (x + static_cast<f32>(r.w) < 0 || x > vw || y + static_cast<f32>(r.h) < 0 || y > vh) continue;
            batch_.draw(r, x, y, gfx::kWhite, static_cast<f32>(tx + ty));
            ++visibleTiles_;
        }
    }

    if (cursorSprite_ != gfx::kInvalidSprite && !ImGui::GetIO().WantCaptureMouse) {
        const IVec2 h = hoveredTile();
        if (h.x >= 0) {
            const gfx::SpriteRegion& r = sprites_.get(cursorSprite_, s);
            const Vec2 top = cam_.worldToScreen(gfx::tileToWorld(static_cast<f32>(h.x), static_cast<f32>(h.y)), org);
            batch_.draw(r, top.x - halfW, top.y, gfx::kWhite, 1e6f);
        }
    }

    sprites_.flush(f.cmd);
    batch_.upload(f.cmd);
    prepareMs_ = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void Game::render(gfx::Frame& f) {
    batch_.render(f.cmd, f.pass, f.width, f.height);
}

void Game::drawRenderPanel() {
    ImGui::SetNextWindowPos(ImVec2(10, 260), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (ImGui::Begin("Render", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        const auto& st = sprites_.stats();
        ImGui::Text("Zoom %d/%d (x%.2f)  Scale %.4f  Tile %.0fx%.0f px", cam_.zoomLevel, gfx::kZoomLevels - 1,
                    cam_.zoom(), cam_.scale(), gfx::kTileW * cam_.scale(), gfx::kTileH * cam_.scale());
        ImGui::Text("Kamera %.0f / %.0f", cam_.center.x, cam_.center.y);
        ImGui::Text("Tiles sichtbar: %u  Sprites: %u  Draws: %u", visibleTiles_, batch_.count(), batch_.drawCalls());
        ImGui::Text("Prepare: %.2f ms", prepareMs_);
        ImGui::Separator();
        ImGui::Text("Sprites: %u  Scale-Stufen: %u  Atlas-Seiten: %u", st.sprites, st.levels,
                    sprites_.pageCount(cam_.scale()));
        ImGui::Text("Gerastert: %u  Cache-Hits: %u", st.rasterized, st.cacheHits);
        ImGui::Separator();
        ImGui::TextDisabled("WASD/Pfeile: Pan  Rad/+/-: Zoom  MMB/RMB: Drag  F2: Atlas-Dump");
    }
    ImGui::End();
}

void Game::drawIslandPanel() {
    const IVec2 h = hoveredTile();
    if (h.x < 0) return;
    const sim::Tile& tile = world_.at(h.x, h.y);
    static const char* terrainNames[6] = {"Tiefwasser", "Wasser", "Strand", "Gras", "Wald", "Berg"};

    ImGui::SetNextWindowPos(ImVec2(10, 520), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (ImGui::Begin("Insel", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("Tile %d/%d: %s", h.x, h.y, terrainNames[static_cast<usize>(tile.terrain)]);
        if (const sim::Island* isl = world_.islandAt(h.x, h.y)) {
            ImGui::Separator();
            ImGui::Text("%s (Insel %u)", isl->name.c_str(), isl->id);
            ImGui::Text("Land: %u Tiles  BBox %dx%d", isl->landTiles, isl->bbox.w, isl->bbox.h);
            ImGui::Text("Fruchtbarkeit: %s", defs_.fertilityNames(isl->fertilityMask).c_str());
            ImGui::Text("Status: %s", isl->kontor ? "besiedelt" : "unbesiedelt");
        } else {
            ImGui::TextDisabled("offenes Meer");
        }
    }
    ImGui::End();
}

void Game::gui() {
    if (!showDebug_) return;
    ui::drawDebugOverlay(*app_, world_);
    drawRenderPanel();
    drawIslandPanel();
}

void Game::event(const SDL_Event& e) {
    const ImGuiIO& io = ImGui::GetIO();
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat) break;
        switch (e.key.key) {
        case SDLK_F1: showDebug_ = !showDebug_; break;
        case SDLK_F2: {
            const std::string p = paths::cache("atlas_dump.png");
            log::info("atlas dump -> {} ({})", p, sprites_.dumpAtlas(cam_.scale(), 0, p) ? "ok" : "fehlgeschlagen");
            break;
        }
        case SDLK_ESCAPE: app_->requestQuit(); break;
        case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS:
            cam_.zoomAt(cam_.zoomLevel + 1, {app_->stats().pixelWidth * 0.5f, app_->stats().pixelHeight * 0.5f},
                        app_->stats().pixelWidth, app_->stats().pixelHeight);
            break;
        case SDLK_MINUS: case SDLK_KP_MINUS:
            cam_.zoomAt(cam_.zoomLevel - 1, {app_->stats().pixelWidth * 0.5f, app_->stats().pixelHeight * 0.5f},
                        app_->stats().pixelWidth, app_->stats().pixelHeight);
            break;
        default: break;
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        mousePx_ = mouseToPixels(e.motion.x, e.motion.y);
        if (dragging_) {
            const Vec2 d = mouseToPixels(e.motion.xrel, e.motion.yrel);
            cam_.center -= d / cam_.scale();
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (io.WantCaptureMouse) break;
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) dragging_ = true;
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) dragging_ = false;
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        if (io.WantCaptureMouse) break;
        const int dir = e.wheel.y > 0 ? 1 : (e.wheel.y < 0 ? -1 : 0);
        if (dir != 0)
            cam_.zoomAt(cam_.zoomLevel + dir, mousePx_, app_->stats().pixelWidth, app_->stats().pixelHeight);
        break;
    }
    default:
        break;
    }
}

} // namespace anno
