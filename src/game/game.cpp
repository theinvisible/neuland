#include "game/game.h"

#include "core/log.h"
#include "gfx/footprint_draw.h"
#include "platform/paths.h"
#include "sim/buildings.h"
#include "sim/mapgen.h"
#include "sim/production.h"
#include "sim/scenario.h"
#include "sim/economy.h"
#include "ui/building_panel.h"
#include "ui/city_panel.h"
#include "ui/debug_panels.h"
#include "ui/ship_panel.h"
#include "ui/stock_panel.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace anno {

namespace {

// Overlay-Bits pro Tile (Game::overlay_)
constexpr u8 kOvReach = 1; // Bauradius eines Hubs (blau)
constexpr u8 kOvArea = 2;  // Rohstoff-Radius eines Betriebs (gelb)
constexpr u8 kOvHit = 4;   // gezaehltes Rohstoff-Tile -> Terrain-Sprite gruen getoent
constexpr u32 kReachColor = gfx::rgbaPremul(70, 150, 255, 100);
constexpr u32 kAreaColor = gfx::rgbaPremul(255, 210, 80, 80);
constexpr u32 kHitTint = gfx::rgba(120, 255, 120);

} // namespace

bool Game::init(App& app) {
    app_ = &app;
    log::info("Game init");

    if (!defs_.load(paths::asset("defs"))) return false;
    sim::generateWorld(world_, defs_.mapgen());
    sim::initEconomy(world_, defs_.population());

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

    // Gebaeude-Sprites: jede Def muss ihr Sprite haben (Defs kennt die SpriteLibrary nicht -> hier pruefen)
    buildingSprite_.clear();
    for (const sim::BuildingDef& d : defs_.buildings()) {
        const gfx::SpriteId id = sprites_.find(d.sprite);
        if (id == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {} (Gebaeude '{}')", d.sprite, d.id);
            return false;
        }
        buildingSprite_.push_back(id);
    }
    const char* armNames[4] = {"buildings/road_px", "buildings/road_nx", "buildings/road_py", "buildings/road_ny"};
    for (int i = 0; i < 4; ++i) {
        roadArm_[i] = sprites_.find(armNames[i]);
        if (roadArm_[i] == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {}", armNames[i]);
            return false;
        }
    }
    iconWarn_ = sprites_.find("ui/status_warn");
    iconError_ = sprites_.find("ui/status_error");
    cartSprite_ = sprites_.find("units/cart");
    if (iconWarn_ == gfx::kInvalidSprite || iconError_ == gfx::kInvalidSprite || cartSprite_ == gfx::kInvalidSprite)
        log::warn("sprites ui/status_warn, ui/status_error oder units/cart fehlen — Status-Icons/Karren aus");
    overlaySprite_ = sprites_.find("ui/tile_overlay");
    if (overlaySprite_ == gfx::kInvalidSprite) log::warn("sprite ui/tile_overlay fehlt — Radius-Anzeige aus");
    walkerSprite_ = sprites_.find("units/walker");
    if (walkerSprite_ == gfx::kInvalidSprite) log::warn("sprite units/walker fehlt — Einwohner werden als Karren gezeichnet");
    for (int h = 0; h < 8; ++h) {
        char name[64];
        std::snprintf(name, sizeof name, "%s_%d", defs_.ships().empty() ? "units/ship" : defs_.ships()[0].sprite.c_str(), h);
        shipSprites_.heading[static_cast<usize>(h)] = sprites_.find(name);
        if (shipSprites_.heading[static_cast<usize>(h)] == gfx::kInvalidSprite) log::warn("sprite fehlt: {} — Schiff unsichtbar", name);
    }
    shipSprites_.marker = sprites_.find("ui/move_marker");
    shipSprites_.select = overlaySprite_;
    tierSprite_.clear();
    for (const sim::PopulationDef::Tier& t : defs_.population().tiers) {
        const gfx::SpriteId id = sprites_.find(t.sprite);
        if (id == gfx::kInvalidSprite) {
            log::error("sprite fehlt: {} (Stufe '{}')", t.sprite, t.id);
            return false;
        }
        tierSprite_.push_back(id);
    }

    // Startzustand: Kontor + Anleger an der Kueste der ersten Insel
    const int kontorDef = defs_.buildingIndex("kontor");
    const int pierDef = defs_.buildingIndex("pier");
    if (kontorDef >= 0 && !world_.islands.empty())
        sim::placeStartKontor(world_, defs_.buildingDefs(), static_cast<u16>(kontorDef),
                              pierDef >= 0 ? static_cast<u16>(pierDef) : u16{0xFFFF}, 1);
    if (!defs_.ships().empty() && !world_.islands.empty() && !sim::placeStartShip(world_, defs_.buildingDefs(), defs_.shipDefs(), 0, 1))
        log::warn("kein Startschiff (kein Wasser am Kontor?)");

    // Start ueber dem Kontor / der ersten Insel (oder Kartenmitte bei --overview)
    if (opts_.overview || world_.islands.empty()) {
        cam_.center = gfx::tileToWorld(static_cast<f32>(world_.size.x) * 0.5f, static_cast<f32>(world_.size.y) * 0.5f);
    } else if (const sim::Building* k = world_.building(world_.islands[0].kontor)) {
        cam_.center = gfx::tileToWorld(static_cast<f32>(k->origin.x) + 1.5f, static_cast<f32>(k->origin.y) + 1.5f);
    } else {
        const IRect& b = world_.islands[0].bbox;
        cam_.center = gfx::tileToWorld(static_cast<f32>(b.x) + static_cast<f32>(b.w) * 0.5f,
                                       static_cast<f32>(b.y) + static_cast<f32>(b.h) * 0.5f);
    }
    cam_.zoomLevel = std::clamp(opts_.zoomLevel, 0, gfx::kZoomLevels - 1);
    cam_.dpiScale = app.stats().displayScale;
    if (opts_.demo) queueDemoSettlement();
    for (int i = 0; i < opts_.skipTicks; ++i) tick(sim::kTickSeconds); // vorspulen (deterministisch, inkl. Zeitleiste)
    if (opts_.skipTicks > 0) log::info("{} Ticks vorgespult", opts_.skipTicks);
    return true;
}

// --demo: Szenario aus assets/scenarios/demo.json als Commands einreihen (laeuft im ersten Tick).
void Game::queueDemoSettlement() {
    if (!defs_.loadScenario(paths::asset("scenarios/demo.json"), demo_)) return;
    commands_ = sim::buildSettlement(world_, defs_.buildingDefs(), demo_);
    demoActive_ = !demo_.timeline.empty() && !world_.ships.empty();
    log::info("demo: {} Commands eingereiht, {} Zeitleisten-Schritte", commands_.size(), demo_.timeline.size());
}

void Game::shutdown() {
    log::info("Game shutdown after {} ticks", world_.tick);
    batch_.shutdown();
    sprites_.shutdown();
}

void Game::tick(f64 /*dt*/) {
    if (demoActive_) sim::timelineCommands(world_, defs_.simDefs(), demo_, world_.tick, 1, commands_); // Schiff 1
    sim::step(world_, defs_.simDefs(), commands_);
    commands_.clear();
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

void Game::frame(f64 dt, f32 alpha) {
    cam_.dpiScale = app_->stats().displayScale;
    tickAlpha_ = alpha;
    buildMode_.hover(ImGui::GetIO().WantCaptureMouse ? IVec2{-1, -1} : hoveredTile());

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

const sim::Building* Game::selectedBuilding() {
    const sim::Building* b = world_.building(selected_);
    if (b && b->origin == selectedOrigin_) return b;
    selected_ = 0;
    return nullptr;
}

void Game::selectTile(IVec2 t) {
    selected_ = 0;
    if (!world_.inBounds(t.x, t.y)) return;
    const u16 h = world_.at(t.x, t.y).building;
    const sim::Building* b = world_.building(h);
    if (!b || b->def >= defs_.buildings().size() || defs_.buildings()[b->def].road) return; // Strassen nicht waehlbar
    selected_ = h;
    selectedOrigin_ = b->origin;
}

// Radius-Flaechen: Auswahl (Hub -> Bauradius, Betrieb -> Rohstoff-Radius + gezaehlte Tiles) und im Baumodus der
// Bauradius aller Hubs plus der Radius des Ghosts. Nur Anzeige, wird jeden Frame neu berechnet.
void Game::buildOverlayMask() {
    overlay_.assign(world_.tiles.size(), 0);
    const sim::BuildingDefs bd = defs_.buildingDefs();
    auto forRect = [&](IRect r, auto&& fn) {
        const i32 x0 = std::max(0, r.x), x1 = std::min(world_.size.x, r.right());
        const i32 y0 = std::max(0, r.y), y1 = std::min(world_.size.y, r.bottom());
        for (i32 y = y0; y < y1; ++y)
            for (i32 x = x0; x < x1; ++x) fn(x, y, overlay_[static_cast<usize>(y) * world_.size.x + x]);
    };
    auto markReach = [&](IVec2 origin, IVec2 fp, i32 radius, u8 island) {
        if (island == 0) return;
        forRect(sim::reachRect(origin, fp, radius), [&](i32 x, i32 y, u8& o) {
            if (world_.at(x, y).island == island) o |= kOvReach;
        });
    };
    auto markResource = [&](IVec2 origin, IVec2 fp, const sim::BuildingDef::Resource& res) {
        forRect(sim::reachRect(origin, fp, res.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
            const sim::Tile& t = world_.at(x, y);
            if (res.terrainMask & sim::terrainBit(t.terrain)) o |= kOvHit;
            if (const sim::Building* fb = world_.building(t.building); fb && !res.buildingDefs.empty() &&
                std::find(res.buildingDefs.begin(), res.buildingDefs.end(), fb->def) != res.buildingDefs.end())
                o |= kOvHit;
        });
    };
    // Alle Betriebe, die `pred` erfuellen, mit ihrem Rohstoff-Radius markieren (Felder/Wald: wo darf ich hin?)
    auto markOwners = [&](auto&& pred) {
        for (usize i = 1; i < world_.buildings.size(); ++i) {
            const sim::Building& h = world_.buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].resource.active() && pred(bd[h.def], h.def))
                markResource(h.origin, bd[h.def].footprint, bd[h.def].resource);
        }
    };

    sim::roadReach(world_, bd, roads_); // nur aktive Hubs (Markthaus mit Strasse zum Kontor) haben einen Bauradius
    if (const sim::Building* b = selectedBuilding(); b && b->def < bd.size()) {
        const sim::BuildingDef& d = bd[b->def];
        if (d.hub && roads_.hubActive[selected_]) markReach(b->origin, d.footprint, d.radius, b->island);
        if (d.resource.active()) markResource(b->origin, d.footprint, d.resource);
    }
    if (buildMode_.mode() == BuildMode::Mode::Place && buildMode_.selectedDef() < bd.size()) {
        for (usize i = 1; i < world_.buildings.size(); ++i) {
            const sim::Building& h = world_.buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].hub && roads_.hubActive[i])
                markReach(h.origin, bd[h.def].footprint, bd[h.def].radius, h.island);
        }
        const sim::BuildingDef& sel = bd[buildMode_.selectedDef()];
        if (sel.field && sel.fieldFor >= 0) // Felder: Radien aller passenden Hoefe
            markOwners([&](const sim::BuildingDef&, u16 def) { return static_cast<i32>(def) == sel.fieldFor; });
        const IVec2 hv = ImGui::GetIO().WantCaptureMouse ? IVec2{-1, -1} : hoveredTile();
        if (hv.x >= 0) {
            if (sel.hub) markReach(hv, sel.footprint, sel.radius, world_.at(hv.x, hv.y).island);
            if (sel.resource.active()) markResource(hv, sel.footprint, sel.resource);
        }
    }
    if (buildMode_.mode() == BuildMode::Mode::Plant) // Wald pflanzen: Radien aller Holzfaeller
        markOwners([](const sim::BuildingDef& d, u16) { return (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) != 0; });
}

void Game::prepare(gfx::Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    batch_.begin();
    buildOverlayMask();
    const bool overlayOn = overlaySprite_ != gfx::kInvalidSprite;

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
            // Flache Kacheln (64x32) in den Boden-Layer, nur hohe (Wald/Berg) nehmen am Tiefensort teil
            const f32 depth = static_cast<f32>(r.h) == tileH ? gfx::kGroundDepth : static_cast<f32>(tx + ty);
            const u8 ov = overlay_[static_cast<usize>(ty) * world_.size.x + tx];
            batch_.draw(r, x, y, (ov & kOvHit) ? kHitTint : gfx::kWhite, depth);
            ++visibleTiles_;
            if (overlayOn && (ov & (kOvReach | kOvArea))) {
                const gfx::SpriteRegion& o = sprites_.get(overlaySprite_, s);
                const f32 oy = top.y + tileH - static_cast<f32>(o.h);
                const f32 od = gfx::overlayDepth({tx, ty});
                if (ov & kOvReach) batch_.draw(o, x, oy, kReachColor, od);
                if (ov & kOvArea) batch_.draw(o, x, oy, kAreaColor, od);
            }
        }
    }

    prepareBuildings(f, org);
    carts_.draw(batch_, sprites_, cartSprite_, walkerSprite_, cam_, org, world_, defs_.buildingDefs(), tickAlpha_);
    ships_.draw(batch_, sprites_, shipSprites_, cam_, org, world_, defs_.shipDefs(), tickAlpha_, selectedShip_);

    // Auswahl-Marker: Tile-Cursor auf allen Footprint-Tiles
    if (const sim::Building* sel = selectedBuilding(); sel && cursorSprite_ != gfx::kInvalidSprite && sel->def < defs_.buildings().size()) {
        const gfx::SpriteRegion& r = sprites_.get(cursorSprite_, s);
        const IVec2 fp = defs_.buildings()[sel->def].footprint;
        for (i32 dy = 0; dy < fp.y; ++dy)
            for (i32 dx = 0; dx < fp.x; ++dx)
                gfx::drawTileSprite(batch_, r, cam_, org, sel->origin + IVec2{dx, dy}, gfx::kWhite, gfx::kGhostDepth - 1.f);
    }

    if (!ImGui::GetIO().WantCaptureMouse) {
        BuildMode::Sprites bs;
        bs.buildings = &buildingSprite_;
        bs.cursor = cursorSprite_;
        buildMode_.drawGhost(batch_, sprites_, cam_, org, world_, defs_.simDefs(), bs);

        const IVec2 h = hoveredTile();
        if (cursorSprite_ != gfx::kInvalidSprite && h.x >= 0) {
            const gfx::SpriteRegion& r = sprites_.get(cursorSprite_, s);
            const Vec2 top = cam_.worldToScreen(gfx::tileToWorld(static_cast<f32>(h.x), static_cast<f32>(h.y)), org);
            batch_.draw(r, top.x - halfW, top.y, gfx::kWhite, 1e6f);
        }
    }

    sprites_.flush(f.cmd);
    batch_.upload(f.cmd);
    prepareMs_ = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// Alle lebenden Gebaeude: Strassen als Basis + Arme (Nachbarschaft zur Render-Zeit), sonst Streifen-Sprite.
void Game::prepareBuildings(const gfx::Frame& f, Vec2 org) {
    const f32 s = cam_.scale();
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(f.height);
    const sim::BuildingDefs bd = defs_.buildingDefs();
    visibleBuildings_ = 0;

    for (usize i = 1; i < world_.buildings.size(); ++i) {
        const sim::Building& b = world_.buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const sim::BuildingDef& d = bd[b.def];
        // Wohnhaeuser: Sprite der Bevoelkerungsstufe
        const gfx::SpriteId spriteId = d.residence && b.tier < tierSprite_.size() ? tierSprite_[b.tier] : buildingSprite_[b.def];
        const gfx::SpriteRegion& r = sprites_.get(spriteId, s);
        const Rect rc = gfx::footprintScreenRect(r, cam_, org, b.origin, d.footprint);
        if (rc.right() < 0 || rc.x > vw || rc.bottom() < 0 || rc.y > vh) continue;
        ++visibleBuildings_;

        if (d.road) {
            const f32 depth = gfx::kRoadDepth; // Strassen liegen flach im Boden-Layer
            gfx::drawTileSprite(batch_, r, cam_, org, b.origin, gfx::kWhite, depth);
            const IVec2 n4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (int k = 0; k < 4; ++k)
                if (sim::isRoad(world_, bd, b.origin.x + n4[k].x, b.origin.y + n4[k].y))
                    gfx::drawTileSprite(batch_, sprites_.get(roadArm_[k], s), cam_, org, b.origin, gfx::kWhite, depth);
            continue;
        }
        // Felder/Weiden, die fuer den markierten Hof zaehlen, gruen toenen (wie Wald/Wasser-Tiles)
        const bool hit = d.field && (overlay_[static_cast<usize>(b.origin.y) * world_.size.x + b.origin.x] & kOvHit);
        gfx::drawFootprint(batch_, r, cam_, org, b.origin, d.footprint, hit ? kHitTint : gfx::kWhite);

        // Status-Icon ueber der Gebaeudemitte
        gfx::SpriteId icon = gfx::kInvalidSprite;
        switch (b.status) {
        case sim::WorkStatus::NotConnected: case sim::WorkStatus::NoRoad: case sim::WorkStatus::NoResource: icon = iconError_; break;
        case sim::WorkStatus::MissingInput: case sim::WorkStatus::StorageFull: icon = iconWarn_; break;
        default: break;
        }
        if (icon != gfx::kInvalidSprite) {
            const gfx::SpriteRegion& ir = sprites_.get(icon, s);
            batch_.draw(ir, rc.x + rc.w * 0.5f - static_cast<f32>(ir.w) * 0.5f, rc.y - static_cast<f32>(ir.h) * 0.75f,
                        gfx::kWhite, gfx::kGhostDepth - 1.f);
        }
    }
}

void Game::render(gfx::Frame& f) {
    batch_.render(f.cmd, f.pass, f.width, f.height);
}

void Game::drawRenderPanel() {
    ImGui::SetNextWindowPos(ImVec2(10, 490), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (ImGui::Begin("Render", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        const auto& st = sprites_.stats();
        ImGui::Text("Zoom %d/%d (x%.2f)  Scale %.4f  Tile %.0fx%.0f px", cam_.zoomLevel, gfx::kZoomLevels - 1,
                    cam_.zoom(), cam_.scale(), gfx::kTileW * cam_.scale(), gfx::kTileH * cam_.scale());
        ImGui::Text("Kamera %.0f / %.0f", cam_.center.x, cam_.center.y);
        ImGui::Text("Tiles sichtbar: %u  Gebaeude: %u  Karren: %u  Schiffe: %u  Sprites: %u  Draws: %u  Dropped: %u", visibleTiles_,
                    visibleBuildings_, static_cast<u32>(world_.carts.size()), static_cast<u32>(world_.ships.size()), batch_.count(), batch_.drawCalls(), batch_.dropped());
        ImGui::Text("Prepare: %.2f ms", prepareMs_);
        ImGui::Separator();
        ImGui::Text("Sprites: %u  Scale-Stufen: %u  Atlas-Seiten: %u", st.sprites, st.levels,
                    sprites_.pageCount(cam_.scale()));
        ImGui::Text("Gerastert: %u  Cache-Hits: %u", st.rasterized, st.cacheHits);
        ImGui::Separator();
        ImGui::TextDisabled("WASD/Pfeile: Pan  Rad/+/-: Zoom  MMB/RMB: Drag  F2: Atlas-Dump");
        ImGui::TextDisabled("LMB: bauen/waehlen  1-9: Gebaeude  X: Abriss  Esc: abbrechen");
        ImGui::TextDisabled("Schiff: LMB waehlen, RMB auf Wasser fahren, Tab naechstes Schiff, N naechste Insel");
    }
    ImGui::End();
}

void Game::drawIslandPanel() {
    const IVec2 h = hoveredTile();
    if (h.x < 0) return;
    const sim::Tile& tile = world_.at(h.x, h.y);
    static const char* terrainNames[6] = {"Tiefwasser", "Wasser", "Strand", "Gras", "Wald", "Berg"};

    ImGui::SetNextWindowPos(ImVec2(410, 240), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (ImGui::Begin("Insel", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("Tile %d/%d: %s", h.x, h.y, terrainNames[static_cast<usize>(tile.terrain)]);
        if (const sim::Island* isl = world_.islandAt(h.x, h.y)) {
            ImGui::Separator();
            ImGui::Text("%s (Insel %u)", isl->name.c_str(), isl->id);
            ImGui::Text("Land: %u Tiles  BBox %dx%d", isl->landTiles, isl->bbox.w, isl->bbox.h);
            ImGui::Text("Fruchtbarkeit: %s", defs_.fertilityNames(isl->fertilityMask).c_str());
            const i32 cap = sim::islandCapacity(world_, defs_.buildingDefs(), isl->id);
            ImGui::Text("Status: %s  (Kapazitaet %d je Ware)", isl->kontor ? "besiedelt" : "unbesiedelt", cap);
            bool any = false;
            for (usize g = 0; g < defs_.goods().size(); ++g) {
                if (isl->stock[g] == 0) continue;
                if (!any) ImGui::Text("Lager:");
                any = true;
                ImGui::SameLine();
                ImGui::Text("%s %d", defs_.goods()[g].name.c_str(), isl->stock[g]);
            }
        } else {
            ImGui::TextDisabled("offenes Meer");
        }
        if (const sim::Building* b = world_.buildingAt(h.x, h.y)) {
            ImGui::Text("Ursprung %d/%d", b->origin.x, b->origin.y);
            ui::drawBuildingInfo(defs_, world_, defs_.buildingDefs(), *b, tile.building);
        }
        if (buildMode_.mode() == BuildMode::Mode::Place) {
            const sim::PlaceError err = sim::canPlace(world_, defs_.buildingDefs(), buildMode_.selectedDef(), h);
            ImGui::Separator();
            const sim::BuildingDef& sel = defs_.buildings()[buildMode_.selectedDef()];
            if (sel.resource.active())
                ImGui::Text("Bauplatz: %s  Effizienz %u %%", sim::placeErrorName(err), sim::resourceEfficiency(world_, defs_.buildingDefs(), sel, h));
            else
                ImGui::Text("Bauplatz: %s", sim::placeErrorName(err));
        } else if (buildMode_.mode() == BuildMode::Mode::Plant) {
            ImGui::Separator();
            ImGui::Text("Wald pflanzen: %s", sim::placeErrorName(sim::canPlantForest(world_, defs_.buildingDefs(), h)));
        } else if (buildMode_.mode() == BuildMode::Mode::Found) {
            ImGui::Separator();
            const sim::SimDefs sd = defs_.simDefs();
            ImGui::Text("Kontor gruenden: %s", sim::placeErrorName(sim::canFoundKontor(world_, sd.buildings, sd.ships, sd.navDef(), buildMode_.foundShip(), h)));
        }
    }
    ImGui::End();
}

void Game::gui() {
    buildMode_.drawMenu(defs_);
    // Lager-Panel folgt der Auswahl: Insel des gewaehlten Gebaeudes bzw. des gedockten Schiffs
    if (const sim::Building* b = selectedBuilding(); b && b->island) stockIsland_ = b->island;
    else if (selectedShip_ != 0 && selectedShip_ <= world_.ships.size())
        if (const u8 di = sim::dockedIsland(world_, defs_.buildingDefs(), world_.ships[selectedShip_ - 1])) stockIsland_ = di;
    ui::drawStockPanel(defs_, world_, defs_.buildingDefs(), stockIsland_);
    const ui::CityPanelAction ca = ui::drawCityPanel(defs_, world_);
    if (ca.taxTier >= 0) commands_.push_back(sim::SetTax{static_cast<u8>(ca.taxTier), static_cast<u8>(std::clamp(ca.taxPercent, 0, 200))});
    if (selectedShip_ != 0) {
        if (selectedShip_ > world_.ships.size()) selectedShip_ = 0;
        const ui::ShipPanelAction a = ui::drawShipPanel(defs_, world_, selectedShip_);
        for (const ui::ShipPanelAction::Move& m : a.transfers) commands_.push_back(sim::Transfer{selectedShip_, m.good, m.amount});
        if (a.found && selectedShip_) {
            const i32 kd = sim::kontorDefIndex(defs_.buildingDefs());
            if (kd >= 0) buildMode_.foundMode(static_cast<u16>(kd), selectedShip_);
        }
        if (a.close) selectedShip_ = 0;
        if (a.stop && selectedShip_) orderShip(sim::posTile(world_.ships[selectedShip_ - 1].pos));
        if (a.toPier && selectedShip_) {
            for (usize i = 1; i < world_.buildings.size(); ++i) { // Anleger der Heimatinsel
                const sim::Building& pb = world_.buildings[i];
                if (pb.alive && pb.island == 1 && pb.def < defs_.buildings().size() && defs_.buildings()[pb.def].pier) { orderShip(pb.origin); break; }
            }
        }
    }
    if (const sim::Building* b = selectedBuilding()) {
        const ui::BuildingPanelAction a = ui::drawBuildingPanel(defs_, world_, defs_.buildingDefs(), selected_);
        if (a.demolish) commands_.push_back(sim::Demolish{b->origin});
        if (a.demolish || a.close) selected_ = 0;
        if (a.plant) buildMode_.plantMode();                                     // Auswahl bleibt: Radius-Overlay zeigt, wo
        if (a.selectDef >= 0) buildMode_.select(static_cast<u16>(a.selectDef)); // Felder/Wald erlaubt sind
    }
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
        case SDLK_ESCAPE:
            if (buildMode_.active()) buildMode_.cancel();
            else if (selected_ != 0 || selectedShip_ != 0) { selected_ = 0; selectedShip_ = 0; }
            else app_->requestQuit();
            break;
        case SDLK_TAB:
            if (!io.WantCaptureKeyboard) selectNextShip();
            break;
        case SDLK_N: // naechste besiedelte Insel (Shift+Tab kam als Tastenkombination nicht zuverlaessig durch ImGui)
            if (!io.WantCaptureKeyboard) focusNextIsland();
            break;
        case SDLK_X:
            if (!io.WantCaptureKeyboard) buildMode_.demolishMode();
            break;
        case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4: case SDLK_5:
        case SDLK_6: case SDLK_7: case SDLK_8: case SDLK_9: {
            if (io.WantCaptureKeyboard) break;
            const std::vector<u16> order = BuildMode::menuOrder(defs_);
            const usize idx = static_cast<usize>(e.key.key - SDLK_1);
            if (idx < order.size()) buildMode_.select(order[idx]);
            break;
        }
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
        if (e.button.button == SDL_BUTTON_LEFT) buildMode_.leftDown(hoveredTile(), defs_.buildingDefs());
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) {
            dragging_ = true;
            rmbDownPx_ = mousePx_;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        // Up bewusst nicht ueber ImGui gaten, sonst bleibt ein Drag haengen
        if (e.button.button == SDL_BUTTON_LEFT) {
            const IVec2 t = io.WantCaptureMouse ? IVec2{-1, -1} : hoveredTile();
            if (buildMode_.active()) buildMode_.leftUp(t, world_, defs_.buildingDefs(), commands_);
            else if (!io.WantCaptureMouse) {
                // Klick auf ein Schiff waehlt es aus (vor Gebaeuden), sonst Gebaeude; Strasse/frei hebt auf
                const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
                selectedShip_ = ships_.hit(sprites_, shipSprites_, cam_, org, world_, defs_.shipDefs(), tickAlpha_, mousePx_);
                if (selectedShip_) selected_ = 0;
                else if (t.x >= 0) selectTile(t);
            }
        }
        if (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_RIGHT) {
            dragging_ = false;
            // Rechtsklick ohne Bewegung (Drag bleibt Kamera-Pan): Baumodus abbrechen; sonst ausgewaehltes Schiff zum
            // Tile schicken (Land -> naechstes Wasser, eigenes Tile = Stopp); sonst Auswahl aufheben
            if (e.button.button == SDL_BUTTON_RIGHT && length(mousePx_ - rmbDownPx_) < 4.f * app_->stats().pixelDensity) {
                const IVec2 t = io.WantCaptureMouse ? IVec2{-1, -1} : hoveredTile();
                if (buildMode_.active()) buildMode_.cancel();
                else if (selectedShip_ != 0 && t.x >= 0) orderShip(t);
                else { selected_ = 0; selectedShip_ = 0; }
            }
        }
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

void Game::orderShip(IVec2 target) {
    if (selectedShip_ == 0 || selectedShip_ > world_.ships.size()) return;
    commands_.push_back(sim::MoveShip{selectedShip_, target});
}

void Game::focusNextIsland() {
    // naechste besiedelte Insel nach stockIsland_ (zyklisch), Kamera auf ihr Kontor
    const usize n = world_.islands.size();
    for (usize k = 1; k <= n; ++k) {
        const u8 id = static_cast<u8>((stockIsland_ - 1 + k) % n + 1);
        const sim::Building* kontor = world_.building(world_.islands[id - 1].kontor);
        if (!kontor) continue;
        stockIsland_ = id;
        const IVec2 fp = kontor->def < defs_.buildings().size() ? defs_.buildings()[kontor->def].footprint : IVec2{3, 3};
        cam_.center = gfx::tileToWorld(static_cast<f32>(kontor->origin.x) + fp.x * 0.5f, static_cast<f32>(kontor->origin.y) + fp.y * 0.5f);
        return;
    }
}

void Game::selectNextShip() {
    if (world_.ships.empty()) return;
    selectedShip_ = static_cast<u16>(selectedShip_ % world_.ships.size() + 1);
    selected_ = 0;
    const Vec2 p = ShipRenderer::position(world_.ships[selectedShip_ - 1], defs_.shipDefs(), tickAlpha_);
    cam_.center = gfx::tileToWorld(p.x, p.y);
}

} // namespace anno
