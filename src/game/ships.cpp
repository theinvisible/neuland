#include "game/ships.h"

#include "gfx/footprint_draw.h"
#include "ui/party_colors.h"

#include <algorithm>
#include <cmath>

namespace anno {

// Wie Game::pickBuilding: der Antialiasing-Saum soll keine Klicks fangen (Devlog 038).
constexpr u8 kPickAlpha = 32;

Vec2 ShipRenderer::position(const sim::Ship& s, sim::ShipDefs defs, f32 alpha) {
    Vec2 p{static_cast<f32>(s.pos.x) / sim::kPosScale, static_cast<f32>(s.pos.y) / sim::kPosScale};
    if (s.state != sim::ShipState::Moving || s.def >= defs.size() || s.pathIdx >= s.path.size()) return p;
    // Zwischen zwei Ticks in Richtung des naechsten Wegpunkts weiterschieben, nie darueber hinaus
    const IVec2 wq = sim::tileCenterQ(s.path[s.pathIdx]);
    const Vec2 wp{static_cast<f32>(wq.x) / sim::kPosScale, static_cast<f32>(wq.y) / sim::kPosScale};
    const Vec2 d = wp - p;
    const f32 dist = length(d);
    if (dist <= 0.f) return p;
    const f32 step = std::min(dist, std::clamp(alpha, 0.f, 1.f) * static_cast<f32>(defs[s.def].speedQ) / sim::kPosScale);
    return p + d * (step / dist);
}

// Wimpel ueber dem Mast: Position einmal hier, damit Zeichnen und Treffertest nicht auseinanderlaufen —
// er ragt ueber das Schiffsrechteck hinaus und ist am Anleger oft der einzige freie Teil des Schiffs.
Rect ShipRenderer::pennantRect(const gfx::SpriteRegion& pr, Rect shipRect) {
    return {std::round(shipRect.x + shipRect.w * 0.5f - static_cast<f32>(pr.w) * 0.5f),
            std::round(shipRect.y - static_cast<f32>(pr.h) * 0.6f), static_cast<f32>(pr.w), static_cast<f32>(pr.h)};
}

Rect ShipRenderer::spriteRect(const gfx::SpriteRegion& r, const gfx::Camera& cam, Vec2 org, Vec2 pos) {
    // 1x1-Konvention wie Karren: Rautenmitte des Sprites auf dem Fuss (Wasserlinie)
    const f32 s = cam.scale();
    const Vec2 foot = cam.worldToScreen(gfx::tileToWorld(pos.x, pos.y), org);
    return {foot.x - static_cast<f32>(gfx::kTileW / 2) * s, foot.y + static_cast<f32>(gfx::kTileH / 2) * s - static_cast<f32>(r.h),
            static_cast<f32>(r.w), static_cast<f32>(r.h)};
}

void ShipRenderer::draw(gfx::SpriteBatch& batch, gfx::SpriteLibrary& lib, const Sprites& sp, const gfx::Camera& cam, Vec2 org,
                        gfx::ViewRot view, const sim::World& w, sim::ShipDefs defs, f32 alpha, u16 selected) const {
    const f32 s = cam.scale();
    for (usize i = 0; i < w.ships.size(); ++i) {
        const sim::Ship& ship = w.ships[i];
        const gfx::SpriteId id = sp.heading[static_cast<usize>(view.heading8(ship.heading % 8))]; // Fahrtrichtung in der gedrehten Ansicht
        if (id == gfx::kInvalidSprite) continue;
        const gfx::SpriteRegion& r = lib.get(id, s);
        if (!r.valid()) continue;
        const Vec2 pos = view.toViewF(position(ship, defs, alpha)); // View-Tiles fuer Projektion und Tiefe
        const Rect rc = spriteRect(r, cam, org, pos);
        const IVec2 tile{static_cast<i32>(std::floor(pos.x)), static_cast<i32>(std::floor(pos.y))};
        if (selected == i + 1) {
            // Raute am Boden (Parteifarbe) plus Silhouetten-Kontur wie beim Gebaeude. Die Raute allein reichte
            // nicht: sie liegt auf overlayDepth und damit *unter* dem Plankendeck eines Anlegers — genau dort,
            // wo Schiffe die meiste Zeit stehen, war die Auswahl unsichtbar. Die Kontur liegt ueber der Welt.
            if (sp.select != gfx::kInvalidSprite)
                gfx::drawTileSprite(batch, lib.get(sp.select, s), cam, org, tile, ui::partyOverlay(ship.owner, 130), gfx::overlayDepth(tile));
            if (batch.hasOutline()) { // ohne Pipeline ersatzlos weg (sonst ein deckender Klecks, s. sprite_batch.h)
                const auto t = static_cast<f32>(gfx::kOutlineRadius);
                const gfx::SpriteRegion big = gfx::inflate(r, gfx::kOutlineRadius);
                // Wie beim Gebaeude erst runden, dann verschieben — round(rc.x - t) waere bei rc.x == -0.5 daneben.
                batch.drawRect(big, std::round(rc.x) - t, std::round(rc.y) - t, static_cast<f32>(big.w), static_cast<f32>(big.h),
                               gfx::kSelectOutline, gfx::kGhostDepth - 1.f, gfx::kFlagOutline);
            }
        }
        batch.draw(r, rc.x, rc.y, gfx::kWhite, gfx::entityDepth(pos));
        if (sp.pennant != gfx::kInvalidSprite) { // Wimpel ueber dem Mast, Parteifarbe als Tint
            const gfx::SpriteRegion& pr = lib.get(sp.pennant, s);
            if (pr.valid()) {
                const Rect prc = pennantRect(pr, rc);
                batch.draw(pr, prc.x, prc.y, ui::partyColor(ship.owner), gfx::entityDepth(pos) + 0.001f);
            }
        }
        if (ship.state == sim::ShipState::Moving && ship.target.x >= 0 && sp.marker != gfx::kInvalidSprite) {
            const IVec2 target = view.toView(ship.target);
            gfx::drawTileSprite(batch, lib.get(sp.marker, s), cam, org, target, gfx::kWhite, gfx::overlayDepth(target));
        }
    }
}

u16 ShipRenderer::hit(gfx::SpriteLibrary& lib, const Sprites& sp, const gfx::Camera& cam, Vec2 org, gfx::ViewRot view, const sim::World& w,
                      sim::ShipDefs defs, f32 alpha, Vec2 screenPx, f32* outDepth) const {
    u16 best = 0;
    f32 bestDepth = 0.f;
    for (usize i = 0; i < w.ships.size(); ++i) {
        const sim::Ship& ship = w.ships[i];
        const gfx::SpriteId id = sp.heading[static_cast<usize>(view.heading8(ship.heading % 8))];
        if (id == gfx::kInvalidSprite) continue;
        const gfx::SpriteRegion& r = lib.get(id, cam.scale());
        if (!r.valid()) continue;
        const Vec2 pos = view.toViewF(position(ship, defs, alpha));
        const Rect rc = spriteRect(r, cam, org, pos);
        const f32 depth = gfx::entityDepth(pos);
        if (best != 0 && depth < bestDepth) continue; // chancenlos: kein Atlas-Zugriff noetig
        // Rechteck + Alpha an der Stelle, an der das Teil auch gezeichnet wird. Dieselbe Rundung wie
        // SpriteBatch::drawRect, sonst ist der Test am Rand ein Pixel daneben.
        auto alphaHit = [&](gfx::SpriteId sid, const gfx::SpriteRegion& reg, Rect dst) {
            const i32 dx = static_cast<i32>(std::floor(screenPx.x)) - static_cast<i32>(std::round(dst.x));
            const i32 dy = static_cast<i32>(std::floor(screenPx.y)) - static_cast<i32>(std::round(dst.y));
            if (dx < 0 || dy < 0 || static_cast<u32>(dx) >= reg.w || static_cast<u32>(dy) >= reg.h) return false;
            return lib.alphaAt(sid, cam.scale(), static_cast<u32>(dx), static_cast<u32>(dy)) > kPickAlpha;
        };
        bool got = alphaHit(id, r, rc);
        if (!got && sp.pennant != gfx::kInvalidSprite) { // der Wimpel gehoert zum Schiff, also auch zur Trefferflaeche
            const gfx::SpriteRegion& pr = lib.get(sp.pennant, cam.scale());
            if (pr.valid()) got = alphaHit(sp.pennant, pr, pennantRect(pr, rc));
        }
        if (!got) continue;
        best = static_cast<u16>(i + 1);
        bestDepth = depth;
    }
    if (outDepth) *outDepth = bestDepth;
    return best;
}

} // namespace anno
