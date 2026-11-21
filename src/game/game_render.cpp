// Game: Weltbild — Treffertest gegen die Silhouetten, Overlay-Maske, prepare() (Terrain, Gebaeude, Karren,
// Schiffe, Ghost) und Umgebungston. Aus game.cpp herausgeloest (Review 2026-09).
#include "game/game.h"

#include "core/log.h"
#include "gfx/footprint_draw.h"
#include "platform/paths.h"
#include "sim/buildings.h"
#include "sim/layout.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/roads.h"
#include "sim/route.h"
#include "sim/scenario.h"
#include "ui/debug_panel.h"
#include "ui/info_model.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstdio>

namespace anno {

namespace {

// Overlay-Bits pro Tile: Game::kOvReach / kOvArea / kOvHit (game.h)
constexpr u32 kReachColor = gfx::rgbaPremul(70, 150, 255, 100);
constexpr u32 kAreaColor = gfx::rgbaPremul(255, 210, 80, 80);
constexpr u32 kHitTint = gfx::rgba(120, 255, 120);
// Auswahl (Devlog 038): Die Rauten sind seit der Kontur (gfx::kSelectOutline) nur noch die Nebenauskunft
// ("welche Tiles belegt das?") und werden heruntergedimmt — sonst streiten zwei Marker um dieselbe
// Aufmerksamkeit. Der Sprite ui/tile_cursor ist bereits blass (fill-opacity 0.18 + Kontur), der Tint
// multipliziert das noch einmal.
constexpr u32 kSelectFootprint = gfx::rgbaPremul(255, 255, 255, 90);
// Ab welchem Alpha ein Pixel als getroffen gilt. Nicht 0: der Antialiasing-Saum eines Sprites reicht ein bis
// zwei Pixel ueber die sichtbare Kante hinaus und finge sonst Klicks, die eigentlich dem Nachbarn gelten.
constexpr u8 kPickAlpha = 32;
// Wie viel je Frame aus dem Rasterizer in die Atlanten kopiert werden darf (SpriteLibrary::integrate).
constexpr usize kIntegrateBudgetBytes = 8u * 1024 * 1024;
// Halbe Kantenlaenge, um die ein Anbau ueber das Sprite-Rechteck seines Gebaeudes hinausragen darf
// (Welt-Pixel). Weitet Culling und Treffer-Grobfilter auf; grosszuegig statt exakt, weil es nur darum
// geht, dass nichts am Bildrand wegpoppt (Devlog 045).
constexpr f32 kOverlayPad = 64.f;
const BuildingOverlay kNoOverlay{}; // Rueckfall fuer Defs ohne Anbau — spart die Fallunterscheidung am Aufrufort
// Vier Nachbarn in Welt-Richtungen; Reihenfolge = roadArm_ / foamSprite_ (+x, -x, +y, -y)
constexpr IVec2 kN4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

// Misst CPU-Abschnitte fuer das F1-Panel und mittelt exponentiell: Einzelframes schwanken zu stark zum Ablesen.
// addMs fuer Abschnitte ohne eigenen Block (spart das Einruecken langer Schleifen), ScopeMs sonst.
void addMs(f64& out, std::chrono::steady_clock::time_point t0) {
    out = out * 0.9 + std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count() * 0.1;
}

struct ScopeMs {
    f64& out;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~ScopeMs() {
        const f64 ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
        out = out * 0.9 + ms * 0.1;
    }
};

} // namespace

// Treffertest gegen die gezeichnete Silhouette (Devlog 038). Ohne das faengt die Boden-Raute den Klick: alles,
// was ein Sprite ueber seinen Footprint hinaus nach oben zeichnet (Dach, Turm, Mast), waere unklickbar, und
// genau die davon verdeckten Tiles waeren es stattdessen.
//
// Laeuft ueber alle lebenden Gebaeude statt ueber eine im letzten prepare() gefuellte Liste: `event` kommt vor
// `prepare`, eine solche Liste waere beim Rand-Scrollen einen Frame alt und muesste bei jedem Weltwechsel
// (Laden, neue Partie) geleert werden. Der Grobfilter unten ist rein arithmetisch, die Sprite-Library sieht
// nur echte Kandidaten — auf einer grossen Karte sind das eine Handvoll statt Tausender.
// Ursprungs-Tile eines Handles ({-1,-1} = keins) — sim::Demolish adressiert ueber ein Tile, nicht ueber ein Handle.
IVec2 Game::pickedOrigin(sim::BuildingHandle h) const {
    const sim::Building* b = world().building(h);
    return b ? b->origin : IVec2{-1, -1};
}

// Das Bild, das fuer `b` in Blickvariante k gezeichnet wird — die eine Quelle fuer prepareBuildings,
// pickBuilding und die Auswahl-Kontur. Heute definiert keine Def eine Bildfolge, der Helfer liefert also
// ueberall das Basis-Sprite; er ist die Naht, die das spaeter gefahrlos macht.
Game::BuildingView Game::buildingFrame(const sim::Building& b, usize index, int k) const {
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const gfx::RotatedSprite* set =
        bd[b.def].residence && b.tier < tierSprite_.size() ? &tierSprite_[b.tier] : &buildingSprite_[b.def];
    if (b.def < buildingClip_.size() && buildingClip_[b.def].valid()) {
        const AnimBinding& a = buildingClip_[b.def];
        set = &a.clip.at(buildingFrameOf(a, b, bd[b.def], index, tickAlpha_, realTime_));
    }
    BuildingView v;
    v.id = set->id[k & 3];
    v.mirror = set->mirror[k & 3];
    v.drawnView = set->drawnView(k);
    return v;
}

sim::BuildingHandle Game::pickBuilding(Vec2 screenPx, f32* outDepth) {
    if (opts_.render3d) return pickBuilding3d(screenPx, outDepth); // Strahl gegen Quader statt Pixel gegen Silhouette
    const f32 s = cam_.scale();
    const Vec2 org = cam_.origin(app_->stats().pixelWidth, app_->stats().pixelHeight);
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const gfx::ViewRot vr = view();
    sim::BuildingHandle best = 0;
    f32 bestDepth = 0.f;
    for (usize i = 1; i < world().buildings.size(); ++i) {
        const sim::Building& b = world().buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const gfx::ViewRot::Rect2 v = vr.toViewRect(b.origin, sim::footprintOf(bd, b));
        // Grobfilter ohne Region, exakt aus der Sprite-Konvention (iso.h): der Sprite haengt nur nach *oben*
        // ueber seine Boden-Raute, nie darunter, und seine Breite ist genau (fp.x + fp.y) * 32 Welt-Pixel.
        const Vec2 anchor = cam_.worldToScreen(gfx::footprintAnchor(v.origin, v.fp), org);
        // Ein Anbau darf breiter sein als die Boden-Raute (Rauch weht, Fluegel greifen aus), deshalb den
        // Grobfilter um seine halbe Kantenlaenge aufweiten, sobald einer da ist.
        const f32 pad = b.def < buildingOverlay_.size() && buildingOverlay_[b.def].valid() ? kOverlayPad * s : 0.f;
        if (screenPx.y > anchor.y) continue;
        const f32 left = anchor.x - static_cast<f32>(v.fp.x * (gfx::kTileW / 2)) * s;
        if (screenPx.x < left - pad || screenPx.x >= left + static_cast<f32>((v.fp.x + v.fp.y) * (gfx::kTileW / 2)) * s + pad)
            continue;

        const int k = (b.rot + vr.r) & 3;
        const BuildingView bv = buildingFrame(b, i, k);
        const gfx::SpriteRegion& r = sprites_.get(bv.id, s);
        if (!r.valid()) continue; // noch nicht gerastert: was nicht gezeichnet ist, kann nicht getroffen werden
        const gfx::FootprintHit h = gfx::footprintHitTest(r, cam_, org, v.origin, v.fp, bv.mirror, screenPx);
        if (h.hit && h.depth >= bestDepth && sprites_.alphaAt(bv.id, s, h.sx, h.sy) > kPickAlpha) {
            best = static_cast<sim::BuildingHandle>(i); // >= : bei gleicher Tiefe gewinnt der spaeter gezeichnete
            bestDepth = h.depth;
        }
        // Anbauten zaehlen zur Silhouette: seit die Muehlenfluegel ein eigenes Sprite sind, waere der
        // auffaelligste Teil des Bildes sonst nicht mehr anklickbar und der Klick fiele auf den Boden durch.
        // Geprueft wird das *aktive* Bild, nicht das 80x80-Rechteck — sonst finge das Kreuz seine Luecken mit.
        const BuildingOverlay& ov = b.def < buildingOverlay_.size() ? buildingOverlay_[b.def] : kNoOverlay;
        if (!ov.valid()) continue;
        const f32 od = gfx::overlayAnchorDepth(v.origin, v.fp);
        if (od < bestDepth) continue;
        const u32 frame = buildingFrameOf(ov, b, bd[b.def], i, tickAlpha_, realTime_);
        const gfx::SpriteId oid = ov.clip.at(frame).base();
        const gfx::SpriteRegion& orr = sprites_.get(oid, s);
        if (!orr.valid()) continue;
        const Vec2 ap = gfx::footprintPointToView(v.origin, bd[b.def].footprint, k, bv.drawnView, bv.mirror,
                                                  {ov.anchor.fx, ov.anchor.fy});
        const gfx::AnchoredHit oh = gfx::anchoredHitTest(orr, cam_, org, ap, ov.anchor.z, screenPx);
        if (!oh.hit || sprites_.alphaAt(oid, s, oh.sx, oh.sy) <= kPickAlpha) continue;
        best = static_cast<sim::BuildingHandle>(i);
        bestDepth = od;
    }
    if (outDepth) *outDepth = bestDepth;
    return best;
}

// Radius-Flaechen: Auswahl (Hub -> Bauradius, Betrieb -> Rohstoff-Radius + gezaehlte Tiles) und im Baumodus der
// Bauradius aller Hubs plus der Radius des Ghosts. Nur Anzeige, wird jeden Frame neu berechnet.
void Game::buildOverlayMask() {
    // Overlays kosten das Loeschen der ganzen Karte plus den Strassen-BFS. Beides lohnt nur, wenn ueberhaupt
    // etwas zu markieren ist (Auswahl mit Radius, Bau- oder Pflanzmodus) — sonst waere das bei 1024x1024 rund
    // 1 MB memset je Frame fuer eine leere Maske. Ist nichts aktiv, bleibt overlay_ unberuehrt und die Leser
    // (prepare/prepareBuildings) ueberspringen ihn ueber overlayActive_.
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const sim::Building* selB = selectedBuilding();
    const BuildMode::Mode mode = buildMode_.mode();
    const bool selMarks = selB && selB->def < bd.size() && (bd[selB->def].hub || bd[selB->def].resource.active());
    overlayActive_ = selMarks || mode == BuildMode::Mode::Place || mode == BuildMode::Mode::Plant || mode == BuildMode::Mode::Clear;
    if (!overlayActive_) return;
    overlay_.assign(world().tiles.size(), 0);
    auto forRect = [&](IRect r, auto&& fn) {
        const i32 x0 = std::max(0, r.x), x1 = std::min(world().size.x, r.right());
        const i32 y0 = std::max(0, r.y), y1 = std::min(world().size.y, r.bottom());
        for (i32 y = y0; y < y1; ++y)
            for (i32 x = x0; x < x1; ++x) fn(x, y, overlay_[static_cast<usize>(y) * world().size.x + x]);
    };
    auto markReach = [&](IVec2 origin, IVec2 fp, i32 radius, u8 island) {
        if (island == 0) return;
        forRect(sim::reachRect(origin, fp, radius), [&](i32 x, i32 y, u8& o) {
            if (world().at(x, y).island == island) o |= kOvReach;
        });
    };
    auto markResource = [&](IVec2 origin, IVec2 fp, const sim::BuildingDef::Resource& res) {
        forRect(sim::reachRect(origin, fp, res.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
            const sim::Tile& t = world().at(x, y);
            if (res.terrainMask & sim::terrainBit(t.terrain)) o |= kOvHit;
            if (const sim::Building* fb = world().building(t.building); fb && !res.buildingDefs.empty() &&
                std::find(res.buildingDefs.begin(), res.buildingDefs.end(), fb->def) != res.buildingDefs.end())
                o |= kOvHit;
        });
    };
    // Wie markResource, aber gruen nur, was dieser Betrieb wirklich **beansprucht**: der Arbeitsradius ist
    // unteilbar, aeltere Betriebe derselben Art haben ihren Teil schon weg (sim/buildings.h). `self` 0 = Neubau,
    // also die Ghost-Vorschau. Ohne das zeigte das Overlay Tiles als gezaehlt, die dem Nachbarn gehoeren.
    std::vector<IVec2> claimed;
    auto markClaimed = [&](IVec2 origin, u16 def, u8 owner, sim::BuildingHandle self, u8 rot) {
        const sim::BuildingDef& d = bd[def];
        const IVec2 fp = sim::rotFootprint(d.footprint, rot); // Ghost wie Gebaeude: gedrehter Footprint (M23.5)
        forRect(sim::reachRect(origin, fp, d.resource.radius), [&](i32 x, i32 y, u8& o) {
            if (x >= origin.x && x < origin.x + fp.x && y >= origin.y && y < origin.y + fp.y) return;
            o |= kOvArea;
        });
        sim::claimedResourceTileList(world(), bd, def, origin, owner, self, claimed, rot);
        for (const IVec2 t : claimed)
            if (world().inBounds(t.x, t.y)) overlay_[static_cast<usize>(t.y) * world().size.x + t.x] |= kOvHit;
    };
    // Alle Betriebe, die `pred` erfuellen, mit ihrem Rohstoff-Radius markieren (Felder/Wald: wo darf ich hin?)
    auto markOwners = [&](auto&& pred) {
        for (usize i = 1; i < world().buildings.size(); ++i) {
            const sim::Building& h = world().buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].resource.active() && pred(bd[h.def], h.def))
                markResource(h.origin, sim::footprintOf(bd, h), bd[h.def].resource);
        }
    };

    // snap().hubActive gilt fuer den veroeffentlichten Tick — nur aktive Hubs (Markthaus mit Strasse zum
    // eigenen Kontor) haben einen Bauradius.
    if (selMarks) {
        const sim::BuildingDef& d = bd[selB->def];
        if (d.hub && snap().hubIsActive(selected_)) markReach(selB->origin, sim::footprintOf(bd, *selB), d.radius, selB->island);
        if (d.resource.active()) markClaimed(selB->origin, selB->def, selB->owner, selected_, selB->rot);
    }
    if (buildMode_.mode() == BuildMode::Mode::Place && buildMode_.selectedDef() < bd.size()) {
        for (usize i = 1; i < world().buildings.size(); ++i) {
            const sim::Building& h = world().buildings[i];
            if (h.alive && h.def < bd.size() && bd[h.def].hub && snap().hubIsActive(static_cast<sim::BuildingHandle>(i)))
                markReach(h.origin, sim::footprintOf(bd, h), bd[h.def].radius, h.island);
        }
        const sim::BuildingDef& sel = bd[buildMode_.selectedDef()];
        if (sel.field && sel.fieldFor >= 0) // Felder: Radien aller passenden Hoefe
            markOwners([&](const sim::BuildingDef&, u16 def) { return static_cast<i32>(def) == sel.fieldFor; });
        const IVec2 hv = mouseOnUi() ? IVec2{-1, -1} : hoveredTile();
        if (hv.x >= 0) {
            const u8 grot = buildMode_.rot();
            if (sel.hub) markReach(hv, sim::rotFootprint(sel.footprint, grot), sel.radius, world().at(hv.x, hv.y).island);
            if (sel.resource.active()) markClaimed(hv, buildMode_.selectedDef(), snap().viewPlayer, 0, grot);
        }
    }
    if (buildMode_.mode() == BuildMode::Mode::Plant || buildMode_.mode() == BuildMode::Mode::Clear) // Wald pflanzen/Roden: Radien aller Holzfaeller (welcher Wald ernaehrt wen?)
        markOwners([](const sim::BuildingDef& d, u16) { return (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) != 0; });
}

void Game::prepare(gfx::Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    // Fertige Bitmaps des Rasterizers in die Atlanten, bevor der Frame Regionen aufloest. Mit Byte-Deckel:
    // beim Vorwaermen aller Zoomstufen treffen sonst hunderte auf einmal ein, und flush() zieht danach je
    // Seite die Huellbox aller Blits hoch. 8 MB je Frame sind bei 60 Hz ~480 MB/s — mehr, als der Rasterizer
    // bei warmem Disk-Cache liefert, der Deckel greift also nur in Spitzen.
    sprites_.integrate(cam_.scale(), kIntegrateBudgetBytes);
    // Einmal melden, wenn alle vorgewaermten Stufen komplett sind — ab hier ruckelt kein Zoomwechsel mehr.
    // Zugleich der Messpunkt fuer die Threadzahl des Rasterizers (Devlog 046).
    if (!prewarmLogged_ && sprites_.prewarmDone()) {
        prewarmLogged_ = true;
        const gfx::SpriteLibrary::Stats& st = sprites_.stats();
        log::info("sprites: alle {} Stufen vorgewaermt — {} Atlas-Seiten ({} MB CPU + {} MB GPU), {} gerastert, {} aus dem Cache",
                  st.levels, sprites_.pageCountTotal(), sprites_.atlasCpuBytes() / (1024 * 1024), sprites_.atlasGpuBytes() / (1024 * 1024),
                  st.rasterized, st.cacheHits);
    }
    batch_.begin();
    {
        const ScopeMs tmr{timings_.overlay};
        buildOverlayMask();
    }
    // Weltbild: Iso-Sprites in den Batch oder (--render3d, Devlog 052) Netze fuer den Szene-Pass. Beide liefern den
    // sichtbaren Kachelbereich; alles danach (Minimap, Ton, HUD, Uploads) ist fuer beide Pfade dasselbe.
    const IRect visibleWorld = opts_.render3d ? prepareWorld3d(f) : prepareWorld2d(f);

    // Minimap-Basisbild alle 2 s neu (Terrain aendert sich durch Wald pflanzen/roden und Bauen auf Wald, Gebaeude kommen dazu)
    if (realTime_ >= minimapNext_) {
        minimap_.rebuild(world(), defs_.buildingDefs());
        minimapNext_ = realTime_ + 2.0;
    }

    // Ton (M10): der sichtbare Kachelbereich von oben (in Welt-Tiles) — genau die Region,
    // aus der sich das Ambiente speist.
    updateAudio(visibleWorld, static_cast<f32>(frameDt_));

    { const ScopeMs tmr{timings_.hud}; buildHud(f); } // Top-Bar + Seitenleiste (game_hud.cpp), Tiefenband ueber der Welt

    // Atlas-Prewarm: alle Zoomstufen einreihen — idempotent, nach dem ersten Mal kostet das nur den
    // Level-Lookup. Game::init hat sie bereits alle angelegt; hier steht die Schleife fuer den *DPI-Wechsel
    // zur Laufzeit* (Fenster auf einen anderen Monitor: cam_.dpiScale aendert sich und damit die ganze
    // Familie von Scales). Genau dort duerfen nicht acht neue Stufen in einem Frame entstehen, deshalb
    // hoechstens eine neue je Frame — acht mal newPage waeren ~145 ms Stillstand mitten im Spiel.
    bool created = false;
    for (int lvl = 0; lvl < gfx::kZoomLevels && !opts_.render3d; ++lvl) { // 3D: keine Zoomstufen (Game::init)
        const f32 lvlScale = gfx::kZoomScales[lvl] * cam_.dpiScale;
        if (!sprites_.hasLevel(lvlScale)) {
            if (created) continue;
            created = true;
        }
        sprites_.prewarm(lvlScale);
    }

    sprites_.flush(f.cmd);
    font_.flush(f.cmd);
    minimap_.flush(f.cmd);
    batch_.upload(f.cmd);
    // 3D: die Szene bekommt ihren eigenen Pass mit Tiefenpuffer, bevor App den Haupt-Pass fuer HUD und ImGui
    // oeffnet — der laedt dann das Bild, statt es zu loeschen (gfx::Frame::sceneDrawn).
    if (opts_.render3d) drawScene3d(f);
    addMs(prepareMs_, t0); // wie die Unter-Timer geglaettet — sonst sind die beiden Panel-Zeilen nicht vergleichbar
}


// Die Welt als Iso-Sprites: Kacheln, Gebaeude, Karren, Schiffe, dann Auswahl, Ghost und Blitze.
IRect Game::prepareWorld2d(gfx::Frame& f) {
    const bool overlayOn = overlaySprite_ != gfx::kInvalidSprite;

    const f32 s = cam_.scale();
    const Vec2 org = cam_.origin(f.width, f.height);
    const f32 halfW = gfx::kTileW * 0.5f * s;
    const f32 tileH = gfx::kTileH * s;
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(f.height);

    // Kartendrehung (Devlog 034): die Schleife laeuft ueber *View*-Tiles (Bildschirm-AABB, Tiefe = vx+vy), die Welt wird
    // je Kachel ueber vr.fromView() gelesen. Bei ungerader Drehung ist die View-Karte (H x W).
    const gfx::ViewRot vr = view();
    const IVec2 vs = vr.viewSize();
    const Vec2 corners[4] = {{0, 0}, {vw, 0}, {0, vh}, {vw, vh}};
    f32 tx0 = 1e9f, ty0 = 1e9f, tx1 = -1e9f, ty1 = -1e9f;
    for (const Vec2 c : corners) {
        const Vec2 t = gfx::worldToTile(cam_.screenToWorld(c, org));
        tx0 = std::min(tx0, t.x); tx1 = std::max(tx1, t.x);
        ty0 = std::min(ty0, t.y); ty1 = std::max(ty1, t.y);
    }
    const i32 x0 = std::max(0, static_cast<i32>(std::floor(tx0)) - 2);
    const i32 x1 = std::min(vs.x - 1, static_cast<i32>(std::ceil(tx1)) + 2);
    const i32 y0 = std::max(0, static_cast<i32>(std::floor(ty0)) - 2);
    const i32 y1 = std::min(vs.y - 1, static_cast<i32>(std::ceil(ty1)) + 2);
    // Die Ecken-AABB dient seit M23.3 nur noch dem Welt-Rechteck fuer alles, das Weltkoordinaten filtert (Karren-Culling,
    // Ton) — bewusst grob, Karren sind keine Kachel-Sprites. Die Kachelschleife selbst laeuft ueber das exakte Sichtband.
    const IRect visibleWorld = vr.fromViewRect(IRect{x0, y0, x1 - x0 + 1, y1 - y0 + 1});
    // Strassenarme und Schaumkanten: Nachbar k liegt in Welt-Richtung kN4[k], gezeichnet wird der Arm der *View*-Richtung.
    int armFor[4];
    for (int k = 0; k < 4; ++k) {
        const IVec2 d = vr.rotDir(kN4[k]);
        armFor[k] = 0;
        for (int j = 0; j < 4; ++j)
            if (kN4[j] == d) armFor[k] = j;
    }

    // Welt zeichnen: Kacheln, Gebaeude, Karren, Schiffe — der Loewenanteil von prepare()
    const auto tTiles0 = std::chrono::steady_clock::now();
    // Regionen einmal je Frame aufloesen statt je Kachel: sprites_.get() kostet ein lround plus eine
    // Linearsuche ueber alle Scale-Stufen, und `s` steht den ganzen Frame fest — in der Schleife waeren
    // das rund 20 000 Aufrufe. Ungerasterte Sprites liefern eine ungueltige Region, die batch_.draw()
    // wie bisher verwirft.
    gfx::SpriteRegion terrainRegion[sim::kTerrainCount];
    for (int i = 0; i < sim::kTerrainCount; ++i) terrainRegion[i] = sprites_.get(tileSprite_[i], s);
    gfx::SpriteRegion foamRegion[4];
    if (foamSprite_[0] != gfx::kInvalidSprite)
        for (int k = 0; k < 4; ++k) foamRegion[k] = sprites_.get(foamSprite_[k], s);
    const gfx::SpriteRegion overlayRegion = overlayOn ? sprites_.get(overlaySprite_, s) : gfx::SpriteRegion{};
    // Strassen (M19) sind Boden, keine Gebaeude: Basis + vier Halbarme einmal je Frame aufloesen, gezeichnet in der
    // Kachelschleife — nur im Sichtfenster, die Arme sind vier Byte-Lesezugriffe statt vier Handle-Verfolgungen.
    const i32 roadDef = sim::roadDefIndex(defs_.buildingDefs());
    const gfx::SpriteRegion roadBase = roadDef >= 0 ? sprites_.get(buildingSprite_[static_cast<usize>(roadDef)].base(), s) : gfx::SpriteRegion{};
    gfx::SpriteRegion roadArm[4];
    for (int k = 0; k < 4; ++k) roadArm[k] = sprites_.get(roadArm_[k], s);
    const gfx::SpriteRegion bridgeBase = bridgeBase_ != gfx::kInvalidSprite ? sprites_.get(bridgeBase_, s) : roadBase; // Devlog 029
    visibleRoads_ = 0;
    const sim::World& w = world(); // das Lease einmal aufloesen, nicht drei- bis siebenmal je Kachel
    visibleTiles_ = 0;
    iteratedTiles_ = 0;
    // Exaktes Sichtband statt Ecken-AABB (M23.3, Devlog 050): je Zeile genau die Spalten, deren Kachel mit dem groessten
    // Terrain-Sprite den Bildschirm beruehren kann — die AABB lief ueber ~doppelt so viele. Der Kachel-Cull unten bleibt:
    // er macht das Ergebnis bitgleich (flache Kacheln im Rand, den nur hohe Sprites fuellen, fallen dort weiter raus).
    // Strasse, Schaum und Overlay haengen am selben Anker und sind nicht groesser als das Terrain — kein Zuschlag.
    f32 maxW = 0.f, maxH = 0.f;
    for (const gfx::SpriteRegion& r : terrainRegion)
        if (r.valid()) { maxW = std::max(maxW, static_cast<f32>(r.w)); maxH = std::max(maxH, static_cast<f32>(r.h)); }
    const gfx::ViewBand band = gfx::visibleBand(s, org, vw, vh, maxW, maxH);
    const IVec2 rows = gfx::bandRows(band);
    for (i32 vy = std::max(0, rows.x), vyEnd = std::min(vs.y - 1, rows.y); vy <= vyEnd; ++vy) {
        const IVec2 span = gfx::rowSpan(band, vy);
        for (i32 vx = std::max(0, span.x), vxEnd = std::min(vs.x - 1, span.y); vx <= vxEnd; ++vx) {
            ++iteratedTiles_;
            const IVec2 wt = vr.fromView({vx, vy}); // Welt-Tile: alles, was die Karte liest, geht ueber wt
            const i32 tx = wt.x, ty = wt.y;
            const sim::Terrain terrain = w.at(tx, ty).terrain;
            const gfx::SpriteRegion& r = terrainRegion[static_cast<usize>(terrain)];
            const Vec2 top = cam_.worldToScreen(gfx::tileToWorld(static_cast<f32>(vx), static_cast<f32>(vy)), org);
            const f32 x = top.x - halfW;
            const f32 y = top.y + tileH - static_cast<f32>(r.h); // Anker: Rauten-Unterkante
            if (x + static_cast<f32>(r.w) < 0 || x > vw || y + static_cast<f32>(r.h) < 0 || y > vh) continue;
            // Flache Kacheln (64x32) in den Boden-Layer, nur hohe (Wald/Berg) nehmen am Tiefensort teil;
            // Wasser in ein eigenes Band mit der Wasser-Pipeline (ein Run, animiert im Shader)
            const bool flat = static_cast<f32>(r.h) == tileH;
            const bool water = sim::isWater(terrain) || sim::isRiver(terrain); // Fluss (Devlog 029): Wasser-Pipeline, eigenes Band
            const f32 depth = !flat ? static_cast<f32>(vx + vy) : (water ? gfx::kWaterDepth : gfx::kGroundDepth);
            const u8 ov = overlayActive_ ? overlay_[static_cast<usize>(ty) * w.size.x + tx] : 0;
            batch_.draw(r, x, y, (ov & kOvHit) ? kHitTint : gfx::kWhite, depth, water ? gfx::kFlagWater : 0u);
            ++visibleTiles_;
            if (w.at(tx, ty).roadOwner != 0 && roadBase.valid()) { // Early-out ueber das Byte: Wasser/Gras zahlen nichts
                gfx::drawTileSprite(batch_, sim::isRiver(terrain) ? bridgeBase : roadBase, cam_, org, {vx, vy}, gfx::kWhite, gfx::kRoadDepth); // Bruecke auf Fluss
                for (int k = 0; k < 4; ++k) // Arme zu jeder Strasse, auch fremden (wie vor M19); Nachbar in Welt, Arm in View
                    if (sim::isRoadAt(w, tx + kN4[k].x, ty + kN4[k].y))
                        gfx::drawTileSprite(batch_, roadArm[armFor[k]], cam_, org, {vx, vy}, gfx::kWhite, gfx::kRoadDepth);
                ++visibleRoads_;
            }
            // Kuestenschaum an Kanten zu Land-Nachbarn (Kartenrand zaehlt nicht). Flussufer (Devlog 029) nutzen dieselben
            // Sprites; Meer gegen Fluss bekommt keinen Schaum, sonst stuende an der Muendung eine Kante im Wasser.
            if (water && foamRegion[0].valid()) {
                // Die Phase kostet ein sin() und haengt nur von (tx + ty) ab — sie erst beim ersten
                // Treffer berechnen: die allermeisten Wasserkacheln haben gar keine Kante zum Land.
                bool haveTint = false;
                u32 tint = 0;
                for (int k = 0; k < 4; ++k) {
                    const i32 nx = tx + kN4[k].x, ny = ty + kN4[k].y;
                    if (!w.inBounds(nx, ny) || !sim::isLand(w.at(nx, ny).terrain) || sim::isRiver(w.at(nx, ny).terrain)) continue;
                    if (!haveTint) {
                        const f32 pulse = static_cast<f32>(std::sin(realTime_ * 2.0 + static_cast<f64>(tx + ty) * 0.7));
                        tint = gfx::rgbaPremul(255, 255, 255, static_cast<u8>(std::clamp(90.f + 70.f * pulse, 0.f, 255.f)));
                        haveTint = true;
                    }
                    const gfx::SpriteRegion& fr = foamRegion[armFor[k]];
                    batch_.draw(fr, x, top.y + tileH - static_cast<f32>(fr.h), tint, gfx::kFoamDepth);
                }
            }
            if (overlayOn && (ov & (kOvReach | kOvArea))) {
                const gfx::SpriteRegion& o = overlayRegion;
                const f32 oy = top.y + tileH - static_cast<f32>(o.h);
                const f32 od = gfx::overlayDepth({vx, vy});
                if (ov & kOvReach) batch_.draw(o, x, oy, kReachColor, od);
                if (ov & kOvArea) batch_.draw(o, x, oy, kAreaColor, od);
            }
        }
    }

    prepareBuildings(f, org);
    carts_.draw(batch_, sprites_, cartSprites_, cam_, org, vr, world(), defs_.buildingDefs(), tickAlpha_, visibleWorld);
    ships_.draw(batch_, sprites_, shipSprites_, cam_, org, vr, world(), defs_.shipDefs(), tickAlpha_, selectedShip_);
    addMs(timings_.tiles, tTiles0);

    // Auswahl-Marker: Kontur entlang der Sprite-Silhouette (Devlog 038) plus Tile-Cursor auf allen
    // Footprint-Tiles — die Kontur zeigt, *was* angeklickt wurde, die Rauten, *welche Tiles* belegt sind.
    if (const sim::Building* sel = selectedBuilding(); sel && sel->def < defs_.buildings().size()) {
        const sim::BuildingDefs bd = defs_.buildingDefs();
        const IVec2 fp = sim::footprintOf(bd, *sel);
        const gfx::ViewRot::Rect2 v = vr.toViewRect(sel->origin, fp);
        // Ein einziger Quad, nicht gestreift: die Kontur liegt ohnehin ueber der ganzen Welt.
        if (batch_.hasOutline()) {
            const int k = (sel->rot + vr.r) & 3;
            const BuildingView bv = buildingFrame(*sel, selected_, k);
            const gfx::SpriteRegion& sr = sprites_.get(bv.id, s);
            const f32 t = static_cast<f32>(gfx::kOutlineRadius);
            if (sr.valid()) {
                const Rect rc = gfx::footprintScreenRect(sr, cam_, org, v.origin, v.fp);
                gfx::SpriteRegion big = gfx::inflate(sr, gfx::kOutlineRadius);
                if (bv.mirror) std::swap(big.u0, big.u1); // spiegeln *nach* dem Aufblasen
                // Wie drawFootprint erst runden, dann verschieben — round(rc.x - t) waere bei rc.x == -0.5 daneben.
                batch_.drawRect(big, std::round(rc.x) - t, std::round(rc.y) - t, static_cast<f32>(big.w), static_cast<f32>(big.h),
                                gfx::kSelectOutline, gfx::kGhostDepth - 1.f, gfx::kFlagOutline);
            }
            // Der Anbau gehoert zur Silhouette: ohne eigene Kontur saehe die markierte Muehle halb markiert aus.
            const BuildingOverlay& ov = sel->def < buildingOverlay_.size() ? buildingOverlay_[sel->def] : kNoOverlay;
            if (ov.valid()) {
                const u32 frame = buildingFrameOf(ov, *sel, bd[sel->def], selected_, tickAlpha_, realTime_);
                const gfx::SpriteRegion& orr = sprites_.get(ov.clip.at(frame).base(), s);
                if (orr.valid()) {
                    const Vec2 ap = gfx::footprintPointToView(v.origin, bd[sel->def].footprint, k, bv.drawnView, bv.mirror,
                                                             {ov.anchor.fx, ov.anchor.fy});
                    const Rect orc = gfx::anchoredScreenRect(orr, cam_, org, ap, ov.anchor.z);
                    const gfx::SpriteRegion obig = gfx::inflate(orr, gfx::kOutlineRadius);
                    batch_.drawRect(obig, orc.x - t, orc.y - t, static_cast<f32>(obig.w), static_cast<f32>(obig.h),
                                    gfx::kSelectOutline, gfx::kGhostDepth - 1.f, gfx::kFlagOutline);
                }
            }
        }
        if (cursorSprite_ != gfx::kInvalidSprite) {
            const gfx::SpriteRegion& r = sprites_.get(cursorSprite_, s);
            for (i32 dy = 0; dy < fp.y; ++dy)
                for (i32 dx = 0; dx < fp.x; ++dx)
                    gfx::drawTileSprite(batch_, r, cam_, org, vr.toView(sel->origin + IVec2{dx, dy}), kSelectFootprint,
                                        gfx::kGhostDepth - 1.f);
        }
    }

    if (!mouseOnUi()) {
        BuildMode::Sprites bs;
        bs.buildings = &buildingSprite_;
        bs.overlays = &buildingOverlay_;
        bs.cursor = cursorSprite_;
        buildMode_.drawGhost(batch_, sprites_, cam_, org, vr, snap(), defs_.simDefs(), bs, localPlayer_);
    }

    // Bau-/Abriss-Blitze (M9): Footprint-Tiles kurz aufleuchten lassen
    if (overlaySprite_ != gfx::kInvalidSprite) {
        const gfx::SpriteRegion& r = sprites_.get(overlaySprite_, s);
        constexpr f64 kEffectSeconds = 0.45;
        for (const Effect& e : effects_) {
            const f64 age = realTime_ - e.t0;
            if (age < 0 || age > kEffectSeconds) continue;
            const u8 a = static_cast<u8>(200.0 * (1.0 - age / kEffectSeconds));
            const u32 tint = e.ok ? gfx::rgbaPremul(255, 255, 255, a) : gfx::rgbaPremul(255, 80, 60, a);
            for (const IVec2 t : e.tiles) gfx::drawTileSprite(batch_, r, cam_, org, vr.toView(t), tint, gfx::kGhostDepth - 1.f);
        }
        std::erase_if(effects_, [&](const Effect& e) { return realTime_ - e.t0 > kEffectSeconds; });
    }

    return visibleWorld;
}

// Was der Spieler sieht, an das Ambiente weiterreichen. Der Hoerer sitzt in der Mitte des
// freien Viewports (ohne HUD), damit die Seitenleiste das Panorama nicht verzieht.
void Game::updateAudio(IRect visible, f32 dt) {
    if (!audio_.ready()) return;
    const ScopeMs tmr{timings_.audio};
    audio::ListenerView view;
    view.tiles = visible;
    view.center = tileUnderPx(viewCenterPx()); // Hoerer in Welt-Tiles
    if (opts_.render3d) {
        // Der Ton kennt nur Viertel und einen Zoomfaktor: naechste Vierteldrehung, Zoom aus dem Abstand (der
        // Vorgabe-Abstand entspricht Zoom 1), Breite aus dem Bodenpunkt am rechten Viewport-Rand. Ein Tile quer
        // zum Blick sind sqrt(2) Schritte auf der Iso-Achse (tx - ty).
        view.rot = s3_.cam.quarter();
        view.zoom = std::clamp(gfx::Camera3D::kDefaultDist / s3_.cam.dist, 0.25f, 4.f);
        const Rect& v = hud_.layout().viewport;
        view.halfWidthIso = std::max(1.f, length(tileUnderPx({v.right(), v.y + v.h * 0.5f}) - view.center) * 1.41421356f);
    } else {
        view.rot = cam_.rot; // das Panorama folgt der Kartendrehung (soundscape.cpp isoPan)
        view.zoom = cam_.zoom();
        // Halbe Viewport-Breite in Welt-px, umgerechnet auf die Iso-Achse (tx - ty): x = (tx - ty) * kTileW/2.
        const f32 halfPx = std::max(1.f, hud_.layout().viewport.w * 0.5f);
        view.halfWidthIso = std::max(1.f, halfPx / cam_.scale() / (gfx::kTileW * 0.5f));
    }
    audio_.update(world(), defs_.buildingDefs(), view, dt);
}

// Alle lebenden Gebaeude: Strassen als Basis + Arme (Nachbarschaft zur Render-Zeit), sonst Streifen-Sprite.
void Game::prepareBuildings(const gfx::Frame& f, Vec2 org) {
    const f32 s = cam_.scale();
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(f.height);
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const gfx::ViewRot vr = view();
    visibleBuildings_ = 0;

    for (usize i = 1; i < world().buildings.size(); ++i) {
        const sim::Building& b = world().buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const sim::BuildingDef& d = bd[b.def];
        // Wohnhaeuser: Sprite der Bevoelkerungsstufe. Blickvariante = Gebaeude-Rotation + Kartendrehung.
        // Welches *Bild* es ist, entscheidet buildingFrame — dieselbe Stelle, die auch der Treffertest fragt.
        const int k = (b.rot + vr.r) & 3;
        const BuildingView bv = buildingFrame(b, i, k);
        const gfx::SpriteRegion& r = sprites_.get(bv.id, s);
        const gfx::ViewRot::Rect2 v = vr.toViewRect(b.origin, sim::footprintOf(bd, b)); // View-Footprint (Gebaeude-Drehung + 90/270 transponiert)
        const Rect rc = gfx::footprintScreenRect(r, cam_, org, v.origin, v.fp);
        // Ein Anbau haengt ueber dem Sprite und kann breiter sein — sonst poppt er am Bildrand weg, waehrend
        // sein Gebaeude noch draussen liegt.
        const BuildingOverlay& ov = b.def < buildingOverlay_.size() ? buildingOverlay_[b.def] : kNoOverlay;
        const f32 pad = ov.valid() ? (ov.anchor.z + kOverlayPad) * s : 0.f;
        if (rc.right() + pad < 0 || rc.x - pad > vw || rc.bottom() + pad < 0 || rc.y - pad > vh) continue;
        ++visibleBuildings_;

        // Felder/Weiden, die fuer den markierten Hof zaehlen, gruen toenen (wie Wald/Wasser-Tiles)
        const bool hit = overlayActive_ && d.field && (overlay_[static_cast<usize>(b.origin.y) * world().size.x + b.origin.x] & kOvHit);
        const u32 tint = hit ? kHitTint : gfx::kWhite;
        gfx::drawFootprint(batch_, r, cam_, org, v.origin, v.fp, tint, -1.f, bv.mirror);

        // Anbau (Muehlenfluegel): ein einziges Quad, mittenverankert, direkt ueber den Streifen dieses
        // Gebaeudes und unter allem, was ein Band weiter vorn liegt (gfx::overlayAnchorDepth).
        if (ov.valid()) {
            const u32 frame = buildingFrameOf(ov, b, d, i, tickAlpha_, realTime_);
            const gfx::SpriteRegion& orr = gfx::clipRegion(sprites_, ov.clip, 0, s, frame);
            const Vec2 ap = gfx::footprintPointToView(v.origin, d.footprint, k, bv.drawnView, bv.mirror, {ov.anchor.fx, ov.anchor.fy});
            gfx::drawAnchored(batch_, orr, cam_, org, ap, ov.anchor.z, tint, gfx::overlayAnchorDepth(v.origin, v.fp));
        }

        // Status-Icon ueber der Gebaeudemitte
        gfx::SpriteId icon = gfx::kInvalidSprite;
        switch (b.status) {
        case sim::WorkStatus::NotConnected: case sim::WorkStatus::NoRoad: case sim::WorkStatus::NoResource: icon = iconError_; break;
        case sim::WorkStatus::MissingInput: case sim::WorkStatus::StorageFull: case sim::WorkStatus::NoOrder: icon = iconWarn_; break;
        default: break;
        }
        if (icon != gfx::kInvalidSprite) { // leicht schwebend (+-2 px), Phase je Gebaeude
            const gfx::SpriteRegion& ir = sprites_.get(icon, s);
            const f32 bob = 2.f * s * static_cast<f32>(std::sin(realTime_ * 3.0 + static_cast<f64>(i) * 1.3));
            batch_.draw(ir, rc.x + rc.w * 0.5f - static_cast<f32>(ir.w) * 0.5f, rc.y - static_cast<f32>(ir.h) * 0.75f + bob,
                        gfx::kWhite, gfx::kGhostDepth - 1.f);
        }
    }
}


} // namespace anno
