#pragma once
#include "core/math.h"
#include "core/types.h"
#include "sim/buildings.h"
#include "sim/roads.h"
#include "sim/ship.h"
#include "sim/world.h"

// Where a moving unit is *between* two sim ticks. Pure view maths without any state: the sim decides everything, `alpha`
// (0..1, share of the current 10 Hz tick) only pushes ahead, so that movement is smooth at a high frame rate instead of
// jumping at 10 Hz. Free of SDL.
namespace neuland {

// Where a cart (or resident) is on its way.
struct CartPose {
    Vec2 pos{};          // continuous world tile position (foot point)
    Vec2 dir{};          // direction of travel in world tiles, not normalised; {0,0} when it stands
    f32 travelled = 0.f; // arc length since the start in tiles -> drives the wheels (game/anim.h distancePhase)
};
// Position = arc length along middle of home -> middles of the road tiles -> middle of the target, scaled by progress/total
// (way back: reversed), clamped at the end. Corners are cut within their tile, so the cart follows the curve of the road
// (Devlog 071, terrain3d.cpp). false if the cart is not under way. While paused `progress` stands still — and so does
// everything that depends on `travelled`. `speeds` from sim::roadSpeeds, once per frame.
bool cartPose(const sim::World& w, sim::BuildingDefs defs, const sim::RoadSpeeds& speeds, const sim::Cart& c, f32 alpha, CartPose& out);

// Interpolated (continuous) tile position of a ship: pushed ahead towards the next waypoint (alpha * speedQ, capped at the
// remaining distance).
Vec2 shipPosition(const sim::Ship& s, sim::ShipDefs defs, f32 alpha);

} // namespace neuland
