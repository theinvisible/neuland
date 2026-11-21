// Game: 3D-Renderpfad (--render3d, Devlog 052). Ein zweiter Renderer hinter demselben Snapshot wie game_render.cpp:
// er liest `const sim::World&`, baut Dreiecksnetze statt Sprites und zeichnet sie in einem eigenen Pass mit
// Tiefenpuffer. Sim, HUD, Ton und Spielstand merken davon nichts — das HUD liegt weiter als Sprite-Schicht darueber.
//
// Stand: Spike. Gelaende als Hoehenfeld (game/terrain3d), Gebaeude und Einheiten als einfache Koerper aus dem
// Footprint, direkt hier im Code beschrieben. Das ist die Stelle, an der spaeter echte Modelle und eine
// Beschreibung in assets/ stehen muessen — die Farben und Masse unten sind Platzhalter, keine Balancing-Werte.
#include "game/game.h"

#include "core/log.h"
#include "game/terrain3d.h"
#include "gfx/footprint_draw.h"
#include "sim/buildings.h"
#include "ui/party_colors.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string_view>

namespace anno {

namespace {

using gfx::MeshBuilder;
using gfx::Vec3;
using gfx::Xform;
using gfx::rgb3;

// Chunks, die je Frame hoechstens neu gebaut werden, solange das Zeitbudget haelt; die ersten kMinBuilds immer,
// damit auch ein langsamer Rechner vorankommt. Was nicht drankommt, erscheint einen Frame spaeter.
constexpr f64 kBuildBudgetMs = 6.0;
constexpr int kMinBuilds = 4;
constexpr u32 kHashChecksPerFrame = 16; // sichtbare Chunks, deren Pruefsumme je Frame nachgerechnet wird
constexpr f32 kSeaMargin = 3000.f;      // Wasser und Meeresboden reichen so weit ueber die Karte hinaus (Horizont)

constexpr u32 kWaterColor = rgb3(70, 136, 176, 70); // duenn: den Tiefenverlauf macht der Boden darunter
constexpr f32 kPlinthY = -0.25f; // Unterkante der Gebaeudesockel: unter dem tiefsten Punkt einer Landkachel (kShoreY)
constexpr u32 kGhostOk3 = rgb3(90, 230, 90);
constexpr u32 kGhostBad3 = rgb3(240, 70, 70);
constexpr u32 kGhostBlocked3 = rgb3(200, 200, 200);

struct ScopeAdd { // geglaettete Messung wie ScopeMs in game_render.cpp
    f64& out;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~ScopeAdd() { out = out * 0.9 + std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count() * 0.1; }
};

u32 partyRgb(u8 owner) { return ui::partyColor(owner) | 0xFF000000u; }

// --- Modelle ----------------------------------------------------------------------------------------------------
// Alle Gebaeude entstehen aus dem (ungedrehten) Footprint w x h der Def: lokal x in [0, w], z in [0, h], y nach oben.

bool idHas(const sim::BuildingDef& d, std::string_view part) { return d.id.find(part) != std::string::npos; }

// Oberkante des Modells — fuer den Treffertest, das Status-Icon und die Culling-Box.
f32 modelHeight(const sim::BuildingDef& d, u8 tier) {
    if (d.field) return 0.25f;
    if (d.pier) return 0.3f;
    if (d.kontor) return 2.3f;
    if (d.residence) return 1.05f + 0.22f * static_cast<f32>(tier);
    if (idHas(d, "mill")) return 1.9f;
    if (d.hub) return 1.5f;
    return 1.25f;
}

void fieldModel(MeshBuilder& mb, const Xform& xf, const sim::BuildingDef& d) {
    if (idHas(d, "pasture")) { // Weide: helles Gras, ein Zaunrand, zwei Schafe
        mb.box(xf, 0.04f, 0.04f, 0.96f, 0.96f, kPlinthY, 0.03f, rgb3(132, 184, 88));
        const u32 fence = rgb3(120, 92, 62);
        mb.box(xf, 0.04f, 0.04f, 0.96f, 0.08f, 0.f, 0.14f, fence);
        mb.box(xf, 0.04f, 0.92f, 0.96f, 0.96f, 0.f, 0.14f, fence);
        mb.box(xf, 0.04f, 0.04f, 0.08f, 0.96f, 0.f, 0.14f, fence);
        mb.box(xf, 0.92f, 0.04f, 0.96f, 0.96f, 0.f, 0.14f, fence);
        mb.box(xf, 0.28f, 0.34f, 0.46f, 0.46f, 0.05f, 0.19f, rgb3(240, 238, 228));
        mb.box(xf, 0.58f, 0.62f, 0.76f, 0.74f, 0.05f, 0.19f, rgb3(236, 232, 220));
        return;
    }
    u32 soil = rgb3(150, 118, 78), crop = rgb3(224, 190, 84);
    f32 h = 0.13f;
    if (idHas(d, "tobacco")) { crop = rgb3(92, 142, 66); h = 0.19f; }
    else if (idHas(d, "sugar")) { crop = rgb3(156, 200, 96); h = 0.24f; }
    mb.box(xf, 0.03f, 0.03f, 0.97f, 0.97f, kPlinthY, 0.03f, soil);
    for (int k = 0; k < 4; ++k) { // vier Saatreihen
        const f32 z0 = 0.10f + 0.215f * static_cast<f32>(k);
        mb.box(xf, 0.08f, z0, 0.92f, z0 + 0.13f, 0.03f, h, crop);
    }
}

// Haus: Wandquader mit Satteldach, First entlang der laengeren Seite.
void houseModel(MeshBuilder& mb, const Xform& xf, f32 x0, f32 z0, f32 x1, f32 z1, f32 wallH, f32 roofH, u32 wall, u32 roof) {
    mb.box(xf, x0, z0, x1, z1, 0.f, wallH, wall);
    const f32 o = 0.06f; // Dachueberstand
    mb.gableRoof(xf, x0 - o, z0 - o, x1 + o, z1 + o, wallH - 0.02f, wallH + roofH, (x1 - x0) >= (z1 - z0), roof, wall);
}

void buildingModel(MeshBuilder& mb, const sim::BuildingDef& d, Vec3 origin, u8 rot, u8 tier, u8 owner, f64 time, bool working) {
    const f32 w = static_cast<f32>(d.footprint.x), h = static_cast<f32>(d.footprint.y);
    const Xform xf = Xform::footprint(origin, w, h, rot);
    if (d.field) return fieldModel(mb, xf, d);

    if (d.pier) { // Steg auf Pfaehlen ueber dem Wasser
        const u32 wood = rgb3(150, 112, 74), post = rgb3(96, 72, 50);
        mb.box(xf, 0.08f, 0.08f, 0.92f, 0.92f, 0.f, 0.07f, wood);
        for (const Vec2 p : {Vec2{0.12f, 0.12f}, Vec2{0.82f, 0.12f}, Vec2{0.82f, 0.82f}, Vec2{0.12f, 0.82f}})
            mb.box(xf, p.x, p.y, p.x + 0.07f, p.y + 0.07f, terrain3d::kShallowY, 0.2f, post);
        return;
    }

    // Sockel unter allem, was ein Haus ist: festgetretener Boden, der an abfallenden Uferkacheln bis unter das
    // Gelaende reicht — sonst schwebt der Koerper dort ueber dem Hang.
    mb.box(xf, 0.04f, 0.04f, w - 0.04f, h - 0.04f, kPlinthY, 0.02f, rgb3(150, 134, 100));
    const u32 party = partyRgb(owner);

    if (d.kontor) { // Steinbau mit Zeltdach in Parteifarbe und einem Turm an der Ecke
        const u32 stone = rgb3(216, 206, 186), roof = gfx::mixRgb(party, rgb3(60, 60, 70), 0.25f);
        mb.box(xf, 0.3f, 0.3f, w - 0.3f, h - 0.3f, 0.f, 1.0f, stone);
        mb.pyramid(xf, 0.2f, 0.2f, w - 0.2f, h - 0.2f, 0.98f, 1.75f, roof);
        mb.box(xf, 0.15f, 0.15f, 0.85f, 0.85f, 0.f, 1.55f, gfx::scaleRgb(stone, 0.93f));
        mb.pyramid(xf, 0.08f, 0.08f, 0.92f, 0.92f, 1.53f, 2.25f, roof);
        return;
    }
    if (d.village.active) { // Eingeborenendorf: Rundhuetten mit Strohdach
        const u32 wall = rgb3(178, 148, 106), straw = rgb3(206, 176, 100);
        const f32 r = std::min(w, h) * 0.2f;
        for (const Vec2 p : {Vec2{0.3f, 0.32f}, Vec2{0.7f, 0.42f}, Vec2{0.42f, 0.74f}}) {
            const Vec3 c = xf.apply({p.x * w, 0.f, p.y * h});
            mb.cone(c, r, r, 0.42f, 8, wall);
            mb.cone({c.x, c.y + 0.4f, c.z}, r * 1.25f, 0.f, 0.6f, 8, straw);
        }
        return;
    }
    if (d.residence) { // Wohnhaus: mit der Bevoelkerungsstufe hoeher, heller verputzt, anderes Dach
        constexpr u32 kWall[4] = {rgb3(188, 158, 118), rgb3(222, 206, 174), rgb3(236, 230, 214), rgb3(240, 236, 228)};
        constexpr u32 kRoof[4] = {rgb3(146, 104, 66), rgb3(178, 78, 58), rgb3(122, 86, 96), rgb3(74, 88, 110)};
        const usize t = std::min<usize>(tier, 3);
        houseModel(mb, xf, 0.24f, 0.24f, w - 0.24f, h - 0.24f, 0.5f + 0.2f * static_cast<f32>(t), 0.45f, kWall[t], kRoof[t]);
        return;
    }
    if (idHas(d, "mill")) { // Windmuehle: Turm, Haube, vier Fluegel, die sich drehen, solange gemahlen wird
        const Vec3 base = xf.apply({w * 0.5f, 0.f, h * 0.5f});
        mb.cone(base, 0.46f, 0.32f, 1.15f, 8, rgb3(214, 204, 186));
        mb.cone({base.x, base.y + 1.13f, base.z}, 0.4f, 0.f, 0.42f, 8, rgb3(112, 78, 60));
        // Fluegelkreuz in der Ebene quer zur lokalen x-Achse, vor der Turmwand.
        const f32 hx = w * 0.5f + 0.44f, hy = 1.05f, hz = h * 0.5f;
        const f32 phase = working ? static_cast<f32>(std::fmod(time * 1.1, 2.0 * gfx::kPi)) : 0.35f;
        const u32 sail = rgb3(236, 228, 206);
        for (int k = 0; k < 4; ++k) {
            const f32 a = phase + static_cast<f32>(k) * (gfx::kPi * 0.5f);
            const f32 cy = std::cos(a), cz = std::sin(a); // Richtung des Fluegels in (y, z)
            const f32 py = -cz * 0.07f, pz = cy * 0.07f;  // halbe Breite, senkrecht dazu
            auto p = [&](f32 r, f32 side) { return xf.apply({hx, hy + cy * r + py * side, hz + cz * r + pz * side}); };
            mb.quad(p(0.08f, -1.f), p(0.08f, 1.f), p(0.92f, 1.f), p(0.92f, -1.f), sail);
        }
        return;
    }
    if (d.hub) { // Markthaus: breite Halle, Dach in Parteifarbe
        houseModel(mb, xf, 0.2f, 0.2f, w - 0.2f, h - 0.2f, 0.72f, 0.6f, rgb3(206, 178, 138), gfx::mixRgb(party, rgb3(70, 60, 60), 0.35f));
        return;
    }
    if (d.production.ship >= 0) { // Werft: flache Halle am einen Ende, Helling zum Wasser am anderen
        houseModel(mb, xf, 0.2f, 0.2f, w * 0.55f, h - 0.2f, 0.62f, 0.45f, rgb3(176, 144, 104), rgb3(104, 86, 74));
        const u32 wood = rgb3(150, 112, 74);
        mb.quad(xf.apply({w * 0.6f, 0.3f, 0.35f}), xf.apply({w * 0.6f, 0.3f, h - 0.35f}), xf.apply({w - 0.05f, 0.03f, h - 0.35f}),
                xf.apply({w - 0.05f, 0.03f, 0.35f}), wood);
        return;
    }
    // Alle uebrigen Betriebe: Haus mit Schornstein; die Dachfarbe wechselt mit der Def, damit sie unterscheidbar bleiben.
    constexpr u32 kRoofs[5] = {rgb3(126, 88, 62), rgb3(152, 86, 64), rgb3(104, 98, 86), rgb3(142, 112, 70), rgb3(96, 110, 84)};
    u32 pick = 0;
    for (const char c : d.id) pick = pick * 31u + static_cast<u8>(c);
    const u32 wall = d.production.processor() ? rgb3(196, 176, 150) : rgb3(184, 150, 108);
    houseModel(mb, xf, 0.22f, 0.22f, w - 0.22f, h - 0.22f, 0.6f, 0.48f, wall, kRoofs[pick % 5]);
    mb.box(xf, w - 0.62f, 0.45f, w - 0.44f, 0.63f, 0.6f, 1.2f, rgb3(120, 112, 106));
}

// Schiff: Rumpf mit spitzem Bug, Mast, Rahsegel, Wimpel in Parteifarbe. Lokal +x ist die Fahrtrichtung, y = 0 die
// Wasserlinie. Der Freibord ist hoeher als ein Steg: ein angelegtes Schiff haelt auf der Kachel des Anlegers und
// verschwaende sonst unter dessen Deck.
void shipModel(MeshBuilder& mb, Vec3 pos, int heading, u8 owner) {
    const IVec2 d8 = sim::kDir8[heading & 7];
    const Xform xf = Xform::heading(pos, {static_cast<f32>(d8.x), static_cast<f32>(d8.y)});
    const u32 hull = rgb3(122, 84, 56), deck = rgb3(176, 140, 96);
    constexpr f32 kKeel = -0.12f, kDeck = 0.3f, kBeam = 0.21f, kStern = -0.62f, kShoulder = 0.3f, kBow = 0.78f;
    mb.box(xf, kStern, -kBeam, kShoulder, kBeam, kKeel, kDeck, hull, deck);
    const Vec3 tip0 = xf.apply({kBow, kKeel, 0.f}), tip1 = xf.apply({kBow, kDeck + 0.04f, 0.f});
    const Vec3 a0 = xf.apply({kShoulder, kKeel, -kBeam}), a1 = xf.apply({kShoulder, kDeck, -kBeam});
    const Vec3 b0 = xf.apply({kShoulder, kKeel, kBeam}), b1 = xf.apply({kShoulder, kDeck, kBeam});
    mb.quad(a0, tip0, tip1, a1, hull);
    mb.quad(tip0, b0, b1, tip1, hull);
    mb.tri(a1, tip1, b1, deck);
    mb.box(xf, -0.03f, -0.025f, 0.03f, 0.025f, kDeck, 1.45f, rgb3(92, 66, 46));
    mb.box(xf, 0.03f, -0.4f, 0.07f, 0.4f, 0.55f, 1.25f, rgb3(240, 234, 216));
    mb.box(xf, -0.32f, -0.015f, -0.03f, 0.015f, 1.31f, 1.45f, partyRgb(owner));
}

// Schnitt Strahl / achsparalleler Quader (Slab-Verfahren). tHit = Eintrittsparameter entlang r.dir.
bool rayBox(const gfx::Ray3& r, Vec3 lo, Vec3 hi, f32& tHit) {
    f32 t0 = 0.f, t1 = 1e30f;
    const f32 o[3] = {r.origin.x, r.origin.y, r.origin.z}, d[3] = {r.dir.x, r.dir.y, r.dir.z};
    const f32 l[3] = {lo.x, lo.y, lo.z}, h[3] = {hi.x, hi.y, hi.z};
    for (int k = 0; k < 3; ++k) {
        if (std::abs(d[k]) < 1e-9f) {
            if (o[k] < l[k] || o[k] > h[k]) return false;
            continue;
        }
        f32 a = (l[k] - o[k]) / d[k], b = (h[k] - o[k]) / d[k];
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t0 > t1) return false;
    }
    tHit = t0;
    return true;
}

} // namespace

// --- Aufbau / Abbau ---------------------------------------------------------------------------------------------

bool Game::init3d() {
    gfx::GpuDevice& gpu = app_->gpu();
    if (!gpu.initScene(opts_.msaa)) return false;
    if (!s3_.mesh.init(gpu.handle(), gpu.swapchainFormat(), gpu.depthFormat(), gpu.sceneSamples())) return false;
    s3_.ready = true;
    if (opts_.cam3dGiven) { // --cam3d: feste Startansicht fuer Sichtpruefungen
        s3_.cam.yaw = gfx::radians(opts_.cam3dYaw);
        s3_.cam.pitch = gfx::radians(opts_.cam3dPitch);
        s3_.cam.dist = opts_.cam3dDist;
        s3_.cam.clamp();
    }
    log::info("render3d: 3D-Renderpfad aktiv (Spike, Devlog 052)");
    return true;
}

void Game::resetChunks3d() {
    for (Scene3D::Chunk& c : s3_.chunks) s3_.mesh.release(c.mesh);
    s3_.chunks.clear();
    s3_.visible.clear();
    s3_.grid = {};
    s3_.worldSize = {};
    s3_.hashCursor = 0;
}

void Game::shutdown3d() {
    if (!s3_.ready) return;
    resetChunks3d();
    s3_.mesh.shutdown();
    s3_.ready = false;
}

// --- Kamera -----------------------------------------------------------------------------------------------------

Vec2 Game::tileUnderPx(Vec2 px) const {
    const u32 vw = app_->stats().pixelWidth, vh = app_->stats().pixelHeight;
    if (opts_.render3d) {
        Vec2 t = s3_.cam.target;
        s3_.cam.groundHit(px, static_cast<f32>(vw), static_cast<f32>(vh), t);
        return t;
    }
    return view().fromViewF(gfx::worldToTile(cam_.screenToWorld(px, cam_.origin(vw, vh))));
}

void Game::syncCam2dFrom3d() {
    cam_.rot = s3_.cam.quarter();
    const Vec2 v = view().toViewF(s3_.cam.target);
    cam_.center = gfx::tileToWorld(v.x, v.y);
}

void Game::syncCam3dFrom2d() {
    s3_.cam.yaw = static_cast<f32>(cam_.rot & 3) * (gfx::kPi * 0.5f);
    s3_.cam.target = view().fromViewF(gfx::worldToTile(cam_.center));
    s3_.turning = false;
}

// Einmal je Frame aus Game::frame. `panDir` ist die Bildschirmrichtung der gehaltenen Kameratasten und des
// Rand-Scrollens (x rechts, y unten; {0,0} = nichts), `speedPx` die eingestellte Scrollgeschwindigkeit.
void Game::updateCamera3d(f64 dt, Vec2 panDir, f32 speedPx) {
    gfx::Camera3D& cam = s3_.cam;
    const f32 vw = static_cast<f32>(app_->stats().pixelWidth), vh = static_cast<f32>(std::max(1u, app_->stats().pixelHeight));
    if (panDir.x != 0 || panDir.y != 0) {
        // Bildschirm-Pixel -> Tiles am Zielpunkt; "hoch" ist die Blickrichtung in der Bodenebene. Die liegt im Bild
        // um sin(pitch) gestaucht, also dort entsprechend weiter schieben — dann scrollt es in beide Richtungen
        // gleich schnell ueber den Schirm.
        const f32 tilesPerPx = 2.f * cam.dist * std::tan(gfx::Camera3D::kFovY * 0.5f) / vh;
        const Vec3 r = cam.right(), fw = cam.forward();
        const Vec2 fh = normalize(Vec2{fw.x, fw.z});
        const Vec2 d = normalize(panDir);
        const f32 step = speedPx * static_cast<f32>(dt) * tilesPerPx;
        cam.target += Vec2{r.x, r.z} * (d.x * step) + fh * (-d.y * step / std::max(std::sin(cam.pitch), 0.35f));
    }
    if (s3_.turning) { // Q/E, Kompass: exponentiell auf das Ziel zu, um die Mitte des freien Viewports
        const f32 diff = std::remainder(s3_.yawGoal - cam.yaw, 2.f * gfx::kPi);
        const bool done = std::abs(diff) < 0.002f;
        cam.orbit(done ? diff : diff * (1.f - std::exp(-static_cast<f32>(dt) * 12.f)), 0.f, viewCenterPx(), vw, vh);
        if (done) s3_.turning = false;
    }
    // Das Ziel bleibt auf der Karte — sonst scrollt man ins offene Meer und findet nicht zurueck.
    cam.target.x = std::clamp(cam.target.x, 0.f, static_cast<f32>(std::max(1, world().size.x)));
    cam.target.y = std::clamp(cam.target.y, 0.f, static_cast<f32>(std::max(1, world().size.y)));
    cam.clamp();
}

// --- Treffertest ------------------------------------------------------------------------------------------------
// Beide liefern als "Tiefe" den negativen Strahlparameter: groesser = naeher an der Kamera, wie die Sortiertiefe
// des Sprite-Pfads — der Aufrufer (Game::event) waegt Schiff gegen Gebaeude damit unveraendert ab.

sim::BuildingHandle Game::pickBuilding3d(Vec2 screenPx, f32* outDepth) const {
    const gfx::Ray3 ray = s3_.cam.ray(screenPx, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight));
    const sim::BuildingDefs bd = defs_.buildingDefs();
    sim::BuildingHandle best = 0;
    f32 bestT = 1e30f;
    for (usize i = 1; i < world().buildings.size(); ++i) {
        const sim::Building& b = world().buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const IVec2 fp = sim::footprintOf(bd, b);
        const Vec3 lo{static_cast<f32>(b.origin.x), -0.1f, static_cast<f32>(b.origin.y)};
        const Vec3 hi{static_cast<f32>(b.origin.x + fp.x), modelHeight(bd[b.def], b.tier), static_cast<f32>(b.origin.y + fp.y)};
        f32 t = 0.f;
        if (rayBox(ray, lo, hi, t) && t < bestT) {
            bestT = t;
            best = static_cast<sim::BuildingHandle>(i);
        }
    }
    if (outDepth) *outDepth = best ? -bestT : 0.f;
    return best;
}

u16 Game::pickShip3d(Vec2 screenPx, f32* outDepth) const {
    const gfx::Ray3 ray = s3_.cam.ray(screenPx, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight));
    u16 best = 0;
    f32 bestT = 1e30f;
    for (usize i = 0; i < world().ships.size(); ++i) {
        const Vec2 p = ShipRenderer::position(world().ships[i], defs_.shipDefs(), tickAlpha_);
        f32 t = 0.f;
        // Grosszuegiger Quader um Rumpf und Segel — ein Schiff ist klein, es soll sich trotzdem leicht greifen lassen.
        if (rayBox(ray, {p.x - 0.7f, terrain3d::kWaterY - 0.1f, p.y - 0.7f}, {p.x + 0.7f, 1.3f, p.y + 0.7f}, t) && t < bestT) {
            bestT = t;
            best = static_cast<u16>(i + 1);
        }
    }
    if (outDepth) *outDepth = best ? -bestT : 0.f;
    return best;
}

// --- Frame ------------------------------------------------------------------------------------------------------

IRect Game::prepareWorld3d(gfx::Frame& f) {
    const ScopeAdd tmr{timings_.tiles};
    Scene3D& S = s3_;
    const sim::World& w = world();
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(std::max(1u, f.height));
    gfx::Camera3D& cam = S.cam;
    cam.clamp();

    if (S.worldSize != w.size) { // neue Karte (oder erster Frame): Chunk-Raster anlegen
        resetChunks3d();
        S.worldSize = w.size;
        S.grid = {(w.size.x + terrain3d::kChunk - 1) / terrain3d::kChunk, (w.size.y + terrain3d::kChunk - 1) / terrain3d::kChunk};
        S.chunks.resize(static_cast<usize>(S.grid.x) * static_cast<usize>(S.grid.y));
    }

    S.params.viewProj = cam.viewProj(vw / vh);
    S.params.camPos = cam.eye();
    S.params.time = static_cast<f32>(std::fmod(realTime_, 20.0 * gfx::kPi)); // alle Wellenfrequenzen laufen in 20*pi rund
    S.params.fogStart = cam.dist * 2.2f;
    S.params.fogEnd = cam.dist * 7.f;
    S.params.waterY = terrain3d::kWaterY;
    const gfx::Frustum frustum = gfx::Frustum::from(S.params.viewProj);

    // Sichtbarer Kachelbereich: Huelle der vier Bodenpunkte unter den Bildschirmecken.
    f32 tx0 = 1e9f, ty0 = 1e9f, tx1 = -1e9f, ty1 = -1e9f;
    for (const Vec2 c : {Vec2{0, 0}, Vec2{vw, 0}, Vec2{0, vh}, Vec2{vw, vh}}) {
        Vec2 t = cam.target;
        cam.groundHit(c, vw, vh, t);
        tx0 = std::min(tx0, t.x); tx1 = std::max(tx1, t.x);
        ty0 = std::min(ty0, t.y); ty1 = std::max(ty1, t.y);
    }
    const i32 x0 = std::clamp(static_cast<i32>(std::floor(tx0)) - 2, 0, std::max(0, w.size.x - 1));
    const i32 x1 = std::clamp(static_cast<i32>(std::ceil(tx1)) + 2, 0, std::max(0, w.size.x - 1));
    const i32 y0 = std::clamp(static_cast<i32>(std::floor(ty0)) - 2, 0, std::max(0, w.size.y - 1));
    const i32 y1 = std::clamp(static_cast<i32>(std::ceil(ty1)) + 2, 0, std::max(0, w.size.y - 1));
    const IRect visibleWorld{x0, y0, x1 - x0 + 1, y1 - y0 + 1};

    S.mesh.beginUploads(f.cmd);

    // Gelaende: sichtbare Chunks sammeln, fehlende bauen, einige auf Aenderungen pruefen.
    S.visible.clear();
    if (S.grid.x > 0 && S.grid.y > 0) {
        const auto tBuild0 = std::chrono::steady_clock::now();
        int builds = 0;
        auto rebuild = [&](Scene3D::Chunk& c, i32 cx, i32 cy, u64 hash) {
            S.mesh.release(c.mesh);
            S.scratch.clear();
            terrain3d::buildChunk(w, cx, cy, S.scratch);
            c.mesh = S.mesh.createMesh(S.scratch); // reine Tiefsee: leeres, ungueltiges Netz — gebaut ist es trotzdem
            c.hash = hash;
            c.built = true;
            ++builds;
        };
        for (i32 cy = y0 / terrain3d::kChunk; cy <= y1 / terrain3d::kChunk; ++cy)
            for (i32 cx = x0 / terrain3d::kChunk; cx <= x1 / terrain3d::kChunk; ++cx) {
                const Vec3 lo{static_cast<f32>(cx * terrain3d::kChunk), terrain3d::kDeepY, static_cast<f32>(cy * terrain3d::kChunk)};
                const Vec3 hi{lo.x + terrain3d::kChunk, terrain3d::kMaxY, lo.z + terrain3d::kChunk};
                if (!frustum.intersectsBox(lo, hi)) continue;
                const u32 idx = static_cast<u32>(cy * S.grid.x + cx);
                Scene3D::Chunk& c = S.chunks[idx];
                if (!c.built) {
                    const f64 ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - tBuild0).count();
                    if (builds >= kMinBuilds && ms > kBuildBudgetMs) continue; // naechster Frame
                    rebuild(c, cx, cy, terrain3d::chunkHash(w, cx, cy));
                }
                S.visible.push_back(idx);
            }
        const u32 n = static_cast<u32>(S.visible.size());
        for (u32 k = 0; k < std::min(n, kHashChecksPerFrame); ++k) {
            const u32 idx = S.visible[(S.hashCursor + k) % n];
            const i32 cx = static_cast<i32>(idx) % S.grid.x, cy = static_cast<i32>(idx) / S.grid.x;
            if (const u64 h = terrain3d::chunkHash(w, cx, cy); h != S.chunks[idx].hash) rebuild(S.chunks[idx], cx, cy, h);
        }
        S.hashCursor = n ? (S.hashCursor + kHashChecksPerFrame) % n : 0;
    }
    S.chunksDrawn = static_cast<u32>(S.visible.size());
    iteratedTiles_ = S.chunksDrawn * static_cast<u32>(terrain3d::kChunk * terrain3d::kChunk);
    visibleTiles_ = iteratedTiles_;
    visibleRoads_ = 0;

    MeshBuilder& op = S.opaque;
    MeshBuilder& al = S.alpha;
    op.clear();
    al.clear();
    S.water.clear();

    // Meeresboden und Wasserflaeche: je ein Rechteck weit ueber die Karte hinaus.
    {
        const f32 ax = -kSeaMargin, az = -kSeaMargin, bx = static_cast<f32>(w.size.x) + kSeaMargin, bz = static_cast<f32>(w.size.y) + kSeaMargin;
        const Xform world0{};
        op.flat(world0, ax, az, bx, bz, terrain3d::kSeaFloorY, terrain3d::kSeaFloorColor);
        S.water.flat(world0, ax, az, bx, bz, terrain3d::kWaterY, kWaterColor);
    }

    // Flaeche auf einer Kachel (Overlay, Cursor, Blitz): flach knapp ueber dem Boden bzw. der Wasserlinie.
    auto tileQuad = [&](IVec2 t, u32 color, f32 lift, f32 grow = 0.f) {
        const f32 y = (w.inBounds(t.x, t.y) && sim::isLand(w.at(t.x, t.y).terrain) && !sim::isRiver(w.at(t.x, t.y).terrain) ? 0.f : terrain3d::kWaterY) + lift;
        const f32 fx = static_cast<f32>(t.x), fz = static_cast<f32>(t.y);
        al.flat(Xform{}, fx - grow, fz - grow, fx + 1.f + grow, fz + 1.f + grow, y, color);
    };

    // Radius-Flaechen und gezaehlte Rohstoff-Tiles (buildOverlayMask) — nur im sichtbaren Bereich.
    if (overlayActive_) {
        for (i32 ty = y0; ty <= y1; ++ty)
            for (i32 tx = x0; tx <= x1; ++tx) {
                const u8 ov = overlay_[static_cast<usize>(ty) * w.size.x + tx];
                if (!ov) continue;
                if (ov & kOvReach) tileQuad({tx, ty}, rgb3(70, 150, 255, 70), 0.04f);
                if (ov & kOvArea) tileQuad({tx, ty}, rgb3(255, 210, 80, 60), 0.045f);
                if ((ov & kOvHit) && w.at(tx, ty).building == 0) tileQuad({tx, ty}, rgb3(120, 255, 120, 110), 0.05f);
            }
    }

    // Gebaeude
    const sim::Building* sel = selectedBuilding();
    const f32 iconScale = cam_.scale();
    visibleBuildings_ = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const sim::BuildingDef& d = bd[b.def];
        const IVec2 fp = sim::footprintOf(bd, b);
        const f32 top = modelHeight(d, b.tier);
        const Vec3 origin{static_cast<f32>(b.origin.x), 0.f, static_cast<f32>(b.origin.y)};
        if (!frustum.intersectsBox({origin.x, terrain3d::kShallowY, origin.z}, {origin.x + static_cast<f32>(fp.x), top + 0.4f, origin.z + static_cast<f32>(fp.y)}))
            continue;
        ++visibleBuildings_;
        const bool hit = overlayActive_ && d.field && (overlay_[static_cast<usize>(b.origin.y) * w.size.x + b.origin.x] & kOvHit);
        if (&b == sel) op.setTint(rgb3(255, 255, 255), 0.3f);
        else if (hit) op.setTint(rgb3(120, 255, 120), 0.4f);
        buildingModel(op, d, origin, b.rot, b.tier, b.owner, realTime_, b.status == sim::WorkStatus::Working);
        op.resetTint();

        // Status-Icon: das Sprite des 2D-Pfads als Billboard ueber dem Dach, in der HUD-Schicht des Batches.
        gfx::SpriteId icon = gfx::kInvalidSprite;
        switch (b.status) {
        case sim::WorkStatus::NotConnected: case sim::WorkStatus::NoRoad: case sim::WorkStatus::NoResource: icon = iconError_; break;
        case sim::WorkStatus::MissingInput: case sim::WorkStatus::StorageFull: case sim::WorkStatus::NoOrder: icon = iconWarn_; break;
        default: break;
        }
        if (icon != gfx::kInvalidSprite) {
            Vec2 px;
            const gfx::SpriteRegion& ir = sprites_.get(icon, iconScale);
            if (ir.valid() && cam.project({origin.x + static_cast<f32>(fp.x) * 0.5f, top + 0.25f, origin.z + static_cast<f32>(fp.y) * 0.5f}, vw, vh, px)) {
                const f32 bob = 2.f * iconScale * static_cast<f32>(std::sin(realTime_ * 3.0 + static_cast<f64>(i) * 1.3));
                batch_.draw(ir, px.x - static_cast<f32>(ir.w) * 0.5f, px.y - static_cast<f32>(ir.h) + bob, gfx::kWhite, gfx::kGhostDepth - 1.f);
            }
        }
    }
    if (sel && sel->def < bd.size()) { // Auswahl: helle Flaeche unter dem (aufgehellten) Gebaeude
        const IVec2 fp = sim::footprintOf(bd, *sel);
        al.flat(Xform{}, static_cast<f32>(sel->origin.x) - 0.1f, static_cast<f32>(sel->origin.y) - 0.1f, static_cast<f32>(sel->origin.x + fp.x) + 0.1f,
                static_cast<f32>(sel->origin.y + fp.y) + 0.1f, 0.055f, rgb3(255, 255, 255, 90));
    }

    // Karren und Laeufer (Einwohner): Position und Richtung aus derselben Rechnung wie im Sprite-Pfad.
    for (const sim::Cart& c : w.carts) {
        if (c.state == sim::CartState::Idle) continue;
        const sim::Building* home = w.building(c.home);
        if (!home || home->def >= bd.size()) continue;
        const i32 pad = static_cast<i32>(c.path.size()) + 2; // grober Vorfilter wie CartRenderer::draw
        if (home->origin.x + pad < x0 || home->origin.x - pad > x1 || home->origin.y + pad < y0 || home->origin.y - pad > y1) continue;
        CartRenderer::Pose pose;
        if (!CartRenderer::position(w, bd, c, tickAlpha_, pose)) continue;
        const Vec3 pos{pose.pos.x, terrain3d::groundHeight(w, pose.pos) + 0.03f, pose.pos.y};
        if (!frustum.intersectsBox({pos.x - 0.3f, pos.y, pos.z - 0.3f}, {pos.x + 0.3f, pos.y + 0.5f, pos.z + 0.3f})) continue;
        const Xform xf = Xform::heading(pos, pose.dir);
        if (bd[home->def].residence) { // Laeufer: schmale Figur, Kittel in einer von vier Farben
            constexpr u32 kCoat[4] = {rgb3(196, 84, 70), rgb3(72, 110, 170), rgb3(210, 180, 90), rgb3(96, 150, 96)};
            const usize k = (static_cast<usize>(c.home) * 7u + static_cast<usize>(&c - w.carts.data())) & 3u;
            op.box(xf, -0.05f, -0.05f, 0.05f, 0.05f, 0.f, 0.2f, kCoat[k]);
            op.box(xf, -0.04f, -0.04f, 0.04f, 0.04f, 0.2f, 0.29f, rgb3(232, 196, 160));
        } else { // Karren: Kasten auf zwei Raedern, Zugtier davor
            op.box(xf, -0.2f, -0.1f, 0.08f, 0.1f, 0.06f, 0.2f, rgb3(150, 110, 70), c.amount > 0 ? rgb3(214, 190, 120) : rgb3(120, 88, 58));
            op.box(xf, -0.12f, -0.13f, 0.f, -0.1f, 0.f, 0.12f, rgb3(70, 54, 42));
            op.box(xf, -0.12f, 0.1f, 0.f, 0.13f, 0.f, 0.12f, rgb3(70, 54, 42));
            op.box(xf, 0.12f, -0.05f, 0.32f, 0.05f, 0.04f, 0.19f, rgb3(126, 96, 72));
        }
    }

    // Schiffe: auf der Wasserlinie, leicht schaukelnd; Auswahl als Scheibe in Parteifarbe, Fahrziel als Raute.
    for (usize i = 0; i < w.ships.size(); ++i) {
        const sim::Ship& ship = w.ships[i];
        const Vec2 p = ShipRenderer::position(ship, defs_.shipDefs(), tickAlpha_);
        const f32 bob = 0.012f * static_cast<f32>(std::sin(realTime_ * 1.7 + static_cast<f64>(i) * 2.1));
        shipModel(op, {p.x, terrain3d::kWaterY + bob, p.y}, ship.heading, ship.owner);
        if (selectedShip_ == i + 1) {
            const u32 ring = (ui::partyColor(ship.owner) & 0x00FFFFFFu) | (150u << 24);
            const u32 first = al.v({p.x, terrain3d::kWaterY + 0.03f, p.y}, ring);
            constexpr int kSides = 20;
            for (int k = 0; k < kSides; ++k) {
                const f32 a = static_cast<f32>(k) * (2.f * gfx::kPi / kSides);
                al.v({p.x + std::cos(a) * 0.85f, terrain3d::kWaterY + 0.03f, p.y + std::sin(a) * 0.85f}, ring & 0x50FFFFFFu);
            }
            for (int k = 0; k < kSides; ++k) al.tri(first, first + 1 + static_cast<u32>(k), first + 1 + static_cast<u32>((k + 1) % kSides));
        }
        if (ship.state == sim::ShipState::Moving && ship.target.x >= 0) {
            const f32 cx = static_cast<f32>(ship.target.x) + 0.5f, cz = static_cast<f32>(ship.target.y) + 0.5f, y = terrain3d::kWaterY + 0.04f;
            al.quad({cx - 0.32f, y, cz}, {cx, y, cz + 0.32f}, {cx + 0.32f, y, cz}, {cx, y, cz - 0.32f}, rgb3(255, 255, 255, 170));
        }
    }

    // Ghost / Abriss-Markierung: dieselbe Beschreibung wie der Sprite-Ghost (BuildMode::describeGhost).
    if (!mouseOnUi()) {
        buildMode_.describeGhost(snap(), defs_.simDefs(), localPlayer_, S.ghost);
        const u16 gdef = buildMode_.selectedDef();
        for (const BuildMode::GhostItem& it : S.ghost) {
            const u32 tone = it.tone == BuildMode::GhostItem::Tone::Ok ? kGhostOk3 : it.tone == BuildMode::GhostItem::Tone::Bad ? kGhostBad3 : kGhostBlocked3;
            const u32 flat = (tone & 0x00FFFFFFu) | (120u << 24);
            if (it.kind == BuildMode::GhostItem::Kind::Cursor || gdef >= bd.size()) {
                tileQuad(it.tile, flat, 0.07f);
                continue;
            }
            const sim::BuildingDef& d = bd[gdef];
            if (d.road) {
                tileQuad(it.tile, flat, 0.07f, -0.2f);
                continue;
            }
            const u8 rot = it.kind == BuildMode::GhostItem::Kind::Footprint ? buildMode_.rot() : u8{0};
            const IVec2 fp = sim::rotFootprint(d.footprint, rot);
            al.flat(Xform{}, static_cast<f32>(it.tile.x), static_cast<f32>(it.tile.y), static_cast<f32>(it.tile.x + fp.x), static_cast<f32>(it.tile.y + fp.y), 0.06f,
                    (tone & 0x00FFFFFFu) | (70u << 24));
            al.setTint(tone, 0.6f, 175);
            buildingModel(al, d, {static_cast<f32>(it.tile.x), 0.f, static_cast<f32>(it.tile.y)}, rot, 0, localPlayer_, 0.0, false);
            al.resetTint();
        }
    }

    // Bau-/Abriss-Blitze (M9)
    {
        constexpr f64 kEffectSeconds = 0.45;
        for (const Effect& e : effects_) {
            const f64 age = realTime_ - e.t0;
            if (age < 0 || age > kEffectSeconds) continue;
            const u8 a = static_cast<u8>(200.0 * (1.0 - age / kEffectSeconds));
            for (const IVec2 t : e.tiles) tileQuad(t, e.ok ? rgb3(255, 255, 255, a) : rgb3(255, 80, 60, a), 0.08f);
        }
        std::erase_if(effects_, [&](const Effect& e) { return realTime_ - e.t0 > kEffectSeconds; });
    }

    S.mesh.setDynamic(gfx::MeshRenderer::Opaque, op);
    S.mesh.setDynamic(gfx::MeshRenderer::Water, S.water);
    S.mesh.setDynamic(gfx::MeshRenderer::Alpha, al);
    S.mesh.endUploads();
    return visibleWorld;
}

void Game::drawScene3d(gfx::Frame& f) {
    gfx::GpuDevice& gpu = app_->gpu();
    const Vec3 fog = s3_.params.fogColor;
    if (!gpu.beginScenePass(f, SDL_FColor{fog.x, fog.y, fog.z, 1.f})) return;
    s3_.mesh.begin(f.cmd, f.pass, s3_.params);
    for (const u32 idx : s3_.visible) s3_.mesh.draw(s3_.chunks[idx].mesh);
    s3_.mesh.drawDynamic();
    gpu.endScenePass(f);
}

} // namespace anno
