// Game: das Weltbild als 3D-Szene (Devlog 052-054). Liest `const sim::World&` aus dem Snapshot und zeichnet
// Dreiecksnetze in einem eigenen Pass mit Tiefenpuffer; das HUD liegt als Sprite-Schicht darueber. Seit Devlog 054
// ist das der einzige Renderer der Welt.
//
// Hier steht keine Form und keine Farbe eines Modells: Gebaeude, Einheiten und Baeume kommen aus
// assets/defs/models.json (data/model_defs.h -> gfx/model_mesh.h), liegen als ein Netz auf der GPU und werden
// instanziert gezeichnet. Diese Datei sammelt je Frame nur Instanzen (Lage, Toenung, Parteifarbe) und das
// Wenige, das wirklich je Frame neu entsteht: Wasser, Overlays, Auswahl- und Zielmarken.
#include "game/game.h"

#include "core/log.h"
#include "game/terrain3d.h"
#include "game/workers.h"
#include "gfx/model_mesh.h"
#include "gfx/shadow_fit.h"
#include "gfx/texture_gen.h"
#include "platform/paths.h"
#include "sim/deposits.h"
#include "sim/buildings.h"
#include "sim/population.h"
#include "ui/party_colors.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

namespace neuland {

namespace {

using gfx::Affine;
using gfx::MeshBuilder;
using gfx::Vec3;
using gfx::Xform;
using gfx::rgb3;

// Chunks, die je Frame hoechstens neu gebaut werden, solange das Zeitbudget haelt; die ersten kMinBuilds immer,
// damit auch ein langsamer Rechner vorankommt. Was nicht drankommt, erscheint einen Frame spaeter.
constexpr f64 kBuildBudgetMs = 6.0;
constexpr int kMinBuilds = 4;
constexpr u32 kHashChecksPerFrame = 16; // sichtbare Chunks, deren Pruefsumme je Frame nachgerechnet wird
constexpr u32 kShadowHashChecksPerFrame = 4; // ... und Chunks der Schattenkarte (auch die neben dem Bild)
constexpr f32 kSeaMargin = 3000.f;      // Wasser und Meeresboden reichen so weit ueber die Karte hinaus (Horizont)

constexpr u32 kWaterColor = rgb3(70, 136, 176, 70); // duenn: den Tiefenverlauf macht der Boden darunter
// Unterkante der Gebaeudesockel in models.json (tiefer reicht kein Gebaeudemodell): untere Grenze des Vorfilters.
constexpr f32 kPlinthBottom = -0.45f;
// Status-Icons ueber den Gebaeuden liegen im Sprite-Batch unter dem ganzen HUD (ui::kHudDepth = 2e6).
constexpr f32 kWorldIconDepth = 1e6f;
constexpr u32 kGhostOk3 = rgb3(90, 230, 90);
constexpr u32 kGhostBad3 = rgb3(240, 70, 70);
constexpr u32 kGhostBlocked3 = rgb3(200, 200, 200);
// Schatten: so weit (in Vielfachen des Kameraabstands) reicht die Schattenkarte in die Tiefe. Bei der flachsten
// Neigung liegt der fernste sichtbare Boden bei etwa dem 3-fachen; dahinter blendet der Schatten aus.
constexpr f32 kShadowRange = 3.2f;
constexpr f32 kShadowMinTexels = 3.f; // Texel der Karte je Kachel, unter denen es keinen Schatten mehr gibt (voll ab dem Doppelten)

struct ScopeAdd { // geglaettete Messung wie ScopeMs in game_render.cpp
    f64& out;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    ~ScopeAdd() { out = out * 0.9 + std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count() * 0.1; }
};

// Parteifarbe einer Instanz: rgb aus ui/party_colors.h, Alpha = Deckkraft.
u32 partyRgb(u8 owner, u32 alpha = 255) { return (ui::partyColor(owner) & 0x00FFFFFFu) | (alpha << 24); }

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
    if (!gpu.initScene(gfxMsaa())) return false;
    if (!s3_.mesh.init(gpu.handle(), gpu.swapchainFormat(), gpu.depthFormat(), gpu.sceneSamples(), gfx::OutlinePass::kMaskFormat,
                       static_cast<u32>(std::max(0, gfxShadowSize()))))
        return false;
    s3_.texturesOn = gfxTextures();
    // Ohne Kontur-Pass laeuft das Spiel weiter, die Auswahl zeigt dann nur die helle Flaeche unter dem Gebaeude.
    if (!s3_.outline.init(gpu.handle(), gpu.swapchainFormat())) log::warn("Auswahl-Kontur nicht verfuegbar (Shader fullscreen/outline fehlen)");
    s3_.ready = true;
    if (opts_.cam3dGiven) { // --cam3d: feste Startansicht fuer Sichtpruefungen
        s3_.cam.yaw = gfx::radians(opts_.cam3dYaw);
        s3_.cam.pitch = gfx::radians(opts_.cam3dPitch);
        s3_.cam.dist = opts_.cam3dDist;
        s3_.cam.clamp();
    }
    if (!s3_.icons.init(gpu.handle(), gpu.swapchainFormat(), gpu.depthFormat(), gpu.sceneSamples())) return false;
    return true;
}

// Alle Modelle aus defs_.models() zu einem Netz bauen und die Tabellen "wer zeichnet womit" fuellen. Laeuft beim
// ersten Frame und nach "Modelle neu laden" (F1) — innerhalb des Upload-Passes, weil das Netz gleich hochgeht.
// Fehlt ein Modell, bekommt die Def einen auffaelligen Ersatzquader und eine Zeile im Log.
void Game::buildModels3d() {
    Scene3D& S = s3_;
    const data::ModelDefs& md = defs_.models();
    S.mesh.release(S.modelMesh);
    S.modelSet.clear();
    std::vector<std::pair<std::string, u32>> built; // dasselbe Modell nur einmal ins Netz (Dorf-Profile teilen sich eins)
    auto modelFor = [&](const std::string& id, const std::string& alt, f32 w, f32 h, const char* what) -> u32 {
        const data::ModelDef* def = md.find(id);
        if (!def && !alt.empty()) def = md.find(alt);
        const std::string key = def ? def->id : "?" + std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h));
        for (const auto& [k, idx] : built)
            if (k == key) return idx;
        if (!def) log::warn("render3d: kein Modell fuer {} '{}' in models.json — Ersatzquader", what, id);
        const u32 idx = S.modelSet.add(def ? *def : data::fallbackModel(key, w, h));
        built.emplace_back(key, idx);
        return idx;
    };
    // Varianten: "<id>", "<id>#2", "<id>#3", ... bis zur ersten Luecke.
    auto variants = [&](const std::string& id, f32 w, f32 h, const char* what, std::vector<u32>& out) {
        out.assign(1, modelFor(id, {}, w, h, what));
        for (int k = 2; md.find(id + "#" + std::to_string(k)); ++k) out.push_back(modelFor(id + "#" + std::to_string(k), {}, w, h, what));
    };

    S.buildingModel.clear();
    for (const sim::BuildingDef& d : defs_.buildings()) {
        // Wohnhaeuser nehmen das Modell ihrer Stufe und brauchen keins unter der Def-ID. Die Strasse ist Gelaende
        // und wird nie als Gebaeude gezeichnet — ihr Modell ist nur das Bild im Bau-Menue.
        if (d.residence) {
            S.buildingModel.push_back(gfx::kNoPart);
            continue;
        }
        S.buildingModel.push_back(modelFor(d.id, d.village.active ? "village" : "", static_cast<f32>(d.footprint.x), static_cast<f32>(d.footprint.y), "Gebaeude"));
    }
    // Ausbaustufen (Devlog 065): "<id>@2", "<id>@3", ... je Stufe der Def. Fehlt eines, gilt das der Stufe darunter —
    // ein Ausbau ohne eigenes Modell sieht also aus wie zuvor, statt als lila Ersatzquader aufzufallen.
    S.levelModel.assign(defs_.buildings().size(), {});
    for (usize i = 0; i < defs_.buildings().size(); ++i) {
        const sim::BuildingDef& d = defs_.buildings()[i];
        if (d.residence || i >= S.buildingModel.size()) continue;
        u32 below = S.buildingModel[i];
        for (usize k = 0; k < d.upgrades.size(); ++k) {
            const std::string key = d.id + "@" + std::to_string(k + 2);
            below = md.find(key) ? modelFor(key, {}, static_cast<f32>(d.footprint.x), static_cast<f32>(d.footprint.y), "Ausbaustufe") : below;
            S.levelModel[i].push_back(below);
        }
    }
    // Arbeiter (Devlog 067): nur wer ein Modell hat, bekommt einen — kein Ersatzquader fuer die anderen.
    S.workerModel.assign(defs_.buildings().size(), gfx::kNoPart);
    S.workspotModel.assign(defs_.buildings().size(), gfx::kNoPart);
    S.workspotWarm.assign(defs_.buildings().size(), gfx::kNoPart);
    S.workerLook.assign(defs_.buildings().size(), {});
    for (usize i = 0; i < defs_.buildings().size(); ++i) {
        const std::string& id = defs_.buildings()[i].id;
        if (const data::ModelDef* wd = md.find("worker:" + id)) {
            S.workerModel[i] = modelFor(wd->id, {}, 1.f, 1.f, "Arbeiter");
            Scene3D::WorkerLook& look = S.workerLook[i];
            look.out = wd->tripOut;
            look.back = wd->tripBack;
            look.reach = wd->tripReach;
            for (const data::ModelClip& c : wd->clips)
                if (c.drive == data::AnimDriveDef::Distance) {
                    look.stride = c.period;
                    break;
                }
        }
        if (md.find("workspot:" + id)) S.workspotModel[i] = modelFor("workspot:" + id, {}, 1.f, 1.f, "Arbeitsplatz");
        const std::string warm = "workspot:" + id + ":warm";
        S.workspotWarm[i] = md.find(warm) ? modelFor(warm, {}, 1.f, 1.f, "Arbeitsplatz") : S.workspotModel[i];
    }
    S.tierModel.clear();
    for (const sim::PopulationDef::Tier& t : defs_.population().tiers) S.tierModel.push_back(modelFor("tier:" + t.id, {}, 2.f, 2.f, "Wohnstufe"));
    S.shipModel.clear();
    for (const sim::ShipDef& d : defs_.ships()) S.shipModel.push_back(modelFor("ship:" + d.id, {}, 1.f, 0.5f, "Schiff"));
    variants("unit:cart", 0.4f, 0.3f, "Einheit", S.cartModels);
    variants("unit:walker", 0.3f, 0.3f, "Einheit", S.walkerModels);

    // Baeume werden nicht instanziert, sondern in die Gelaende-Chunks gebacken (terrain3d::buildChunk): je Variante
    // ein eigenes kleines Netz. Ohne Baum-Modell bleibt es beim Kegel des Gelaendenetzes.
    auto baked = [&](const char* id, std::vector<gfx::MeshBuilder>& out) {
        out.clear();
        for (int k = 1;; ++k) {
            const data::ModelDef* def = md.find(k == 1 ? std::string(id) : std::string(id) + "#" + std::to_string(k));
            if (!def) break;
            gfx::buildStatic(*def, out.emplace_back()); // solids or a mesh from Blender
            if (opts_.modelSheet) S.modelSet.add(*def); // only for the model sheet also as a model of its own
        }
    };
    baked("tree", S.trees); // conifers; broadleaf and rare trees beside them (Devlog 075)
    baked("tree:leaf", S.leafTrees);
    baked("tree:rare", S.rareTrees);
    baked("roadside:tuft", S.tufts); // along the roads (Devlog 072)
    baked("roadside:stone", S.roadStones);
    baked("roadside:kerb", S.kerbs);
    baked("meadow:flower", S.flowers); // on grass and in the forest (Devlog 073)
    baked("meadow:bush", S.bushes);
    baked("meadow:mushroom", S.mushrooms);
    baked("forest:fern", S.ferns); // ... on beach and mountains too (Devlog 074)
    baked("forest:log", S.logs);
    baked("beach:shell", S.shells);
    baked("beach:drift", S.driftwood);
    baked("beach:grass", S.duneGrass);
    baked("mountain:crag", S.crags);
    baked("mountain:iron", S.ore); // deposits (Devlog 080)
    baked("reef:coral", S.corals); // under water along the coast (Devlog 077)
    baked("reef:weed", S.weed);
    baked("reef:seagrass", S.seagrass);
    baked("reef:clam", S.clams);
    baked("reef:urchin", S.urchins);
    baked("reef:rock", S.reefRocks);
    baked("tree:palm", S.palms); // warm islands (Devlog 104)
    baked("tree:beachpalm", S.beachPalms);
    baked("tree:dry", S.dryTrees);
    baked("tree:dryrare", S.dryRareTrees);
    baked("dry:tuft", S.dryTufts);
    baked("dry:bush", S.dryBushes);
    baked("dry:crag", S.dryCrags);

    S.modelMesh = S.mesh.createMesh(S.modelSet.mesh);
    // Materialien und Licht kommen aus derselben Datei und werden mit den Modellen neu geladen.
    const gfx::MaterialAtlas atlas = gfx::buildMaterialAtlas(md.materials);
    S.mesh.setMaterials(atlas);
    S.texLayers = atlas.layers;
    S.roadLook = {{md.layerOf("terrain:dirt"), md.layerOf("terrain:cobble")}, md.layerOf("terrain:bridge"), S.leafTrees, S.rareTrees, S.tufts, S.roadStones, S.kerbs, S.flowers, S.bushes, S.mushrooms,
                  S.ferns, S.logs, S.shells, S.driftwood, S.duneGrass, S.crags, S.corals, S.weed, S.seagrass, S.clams, S.urchins, S.reefRocks, S.ore};
    S.warmLook = S.roadLook;
    S.warmLook.leafTrees = S.dryTrees;
    S.warmLook.rareTrees = S.dryRareTrees;
    S.warmLook.palms = S.palms;
    S.warmLook.beachPalms = S.beachPalms;
    S.warmLook.tufts = S.dryTufts;
    S.warmLook.bushes = S.dryBushes;
    S.warmLook.crags = S.dryCrags;
    S.warmLook.ferns = S.warmLook.mushrooms = {}; // too dry for them
    S.roadLook.warmGoods = defs_.warmGoods();
    S.roadLook.warm = &S.warmLook;
    S.params.sunDir = {md.light.sunDir[0], md.light.sunDir[1], md.light.sunDir[2]};
    S.params.sunColor = {md.light.sun[0], md.light.sun[1], md.light.sun[2]};
    S.params.skyColor = {md.light.sky[0], md.light.sky[1], md.light.sky[2]};
    S.params.groundColor = {md.light.ground[0], md.light.ground[1], md.light.ground[2]};
    S.modelsDirty = false;
    S.iconsDirty = true; // neue Modelle, neue Vorschaubilder
    resetChunks3d(); // die Chunks tragen die alten Baeume
    log::info("render3d: {} Modelle, {} Teilnetze, {} Dreiecke, {} Baumvarianten, {} Texturschichten", S.modelSet.models.size(),
              S.modelSet.parts.size(), S.modelSet.mesh.indices.size() / 3, S.trees.size(), atlas.layers);
}

// Modell eines Gebaeudes: Wohnhaeuser nach Stufe, alles andere nach Def. kNoPart = keins (Strasse).
u32 Game::modelOf3d(u16 def, u8 tier, u8 level) const {
    const sim::BuildingDefs bd = defs_.buildingDefs();
    if (def >= bd.size() || def >= s3_.buildingModel.size()) return gfx::kNoPart;
    if (bd[def].residence && !s3_.tierModel.empty()) return s3_.tierModel[std::min<usize>(tier, s3_.tierModel.size() - 1)];
    if (level > 0 && def < s3_.levelModel.size() && !s3_.levelModel[def].empty()) // Ausbaustufe (Devlog 065)
        return s3_.levelModel[def][std::min<usize>(level, s3_.levelModel[def].size()) - 1];
    return s3_.buildingModel[def];
}

// Eine Instanz des Modells in die Liste: der Rumpf, jeder Rotor mit seiner Drehung und jeder bewegte Netz-Teil in
// seiner Lage. `phase` liefert zu einem Antrieb die Phase 0..1 (eine Umdrehung bzw. ein Umlauf des Clips) — fuer
// Gebaeude aus dem Produktionsfortschritt, fuer Einheiten aus der Strecke. `field`: for fields, which grow together with their
// neighbours (game/fields3d.h); the default shows a single one.
template <class Phase>
void Game::emitModel3d(std::vector<Scene3D::Inst>& list, u32 model, const gfx::Affine& m, u32 tint, u32 party, Phase&& phase, const FieldLook& field) const {
    if (model >= s3_.modelSet.models.size()) return;
    const gfx::CompiledModel& cm = s3_.modelSet.models[model];
    auto put = [&](u32 part, const Affine& a) {
        Scene3D::Inst inst;
        inst.part = part;
        for (int i = 0; i < 12; ++i) inst.data.m[i] = a.m[i];
        inst.data.tint = tint;
        inst.data.party = party;
        list.push_back(inst);
    };
    if (!cm.joined.empty() && cm.joined[field.mask] != gfx::kNoPart) put(cm.joined[field.mask], m); // ground and fence never turn
    for (u32 side = 0; side < 4; ++side)
        if ((field.yard >> side & 1) && cm.yard[side] != gfx::kNoPart) put(cm.yard[side], m);
    const Affine turned = cm.turn && field.turn ? gfx::mul(m, gfx::rotateAbout({0.5f, 0.f, 0.5f}, data::ModelAxis::Y, static_cast<f32>(field.turn) * 0.5f * gfx::kPi)) : m;
    if (cm.body != gfx::kNoPart) put(cm.body, turned);
    if (field.rare && cm.rare != gfx::kNoPart) put(cm.rare, turned);
    for (const gfx::CompiledRotor& r : cm.rotors) put(r.part, gfx::mul(m, gfx::rotateAbout(r.pivot, r.axis, r.dir * phase(r) * (2.f * gfx::kPi))));
    if (!cm.clipParts.empty() && !cm.clips.empty()) { // Netz-Modell (Devlog 060): je Clip ein Takt (Devlog 066)
        constexpr usize kCached = 4;
        f32 ph[kCached];
        for (usize c = 0; c < std::min(kCached, cm.clips.size()); ++c) ph[c] = phase(cm.clips[c]);
        for (const gfx::CompiledClipPart& p : cm.clipParts)
            if (field.rare || !p.rare) put(p.part, gfx::mul(turned, s3_.modelSet.pose(p, p.clip < kCached ? ph[p.clip] : phase(cm.clips[p.clip]))));
    }
}

// Grafik-Einstellungen im Betrieb anwenden (Devlog 057): was sich gegenueber dem laufenden Stand geaendert hat, und
// nur das. Laeuft aus Game::frame vor dem GPU-Frame — Pipelines und Ziele duerfen nicht unter einem offenen Pass
// wechseln. Chunks, Modellnetz und Texturschichten bleiben; nichts laedt im Bild nach.
void Game::applyGraphics3d() {
    Scene3D& S = s3_;
    if (!S.ready) return;
    gfx::GpuDevice& gpu = app_->gpu();
    if (S.texturesOn != gfxTextures()) {
        S.texturesOn = gfxTextures();
        S.iconsDirty = true; // die Vorschaubilder im Bau-Menue zeigen dieselben Flaechen
    }
    if (!S.mesh.setShadowSize(static_cast<u32>(std::max(0, gfxShadowSize())))) log::error("Schattenkarte liess sich nicht umstellen");
    const SDL_GPUSampleCount before = gpu.sceneSamples();
    gpu.initScene(gfxMsaa());
    if (gpu.sceneSamples() != before) {
        // Die Sample-Zahl steckt in den Pipelines des Szene-Passes und in den Zielen des Icon-Atlas.
        if (!S.mesh.setSamples(gpu.sceneSamples())) log::error("Kantenglaettung liess sich nicht umstellen");
        S.icons.shutdown();
        if (!S.icons.init(gpu.handle(), gpu.swapchainFormat(), gpu.depthFormat(), gpu.sceneSamples())) log::error("Icon-Atlas liess sich nicht neu anlegen");
        S.iconsDirty = true;
    }
}

void Game::resetChunks3d() {
    for (Scene3D::Chunk& c : s3_.chunks) s3_.mesh.release(c.mesh);
    s3_.chunks.clear();
    s3_.visible.clear();
    s3_.shadowChunks.clear();
    s3_.grid = {};
    s3_.worldSize = {};
    s3_.hashCursor = 0;
    s3_.shadowHashCursor = 0;
}

void Game::shutdown3d() {
    if (!s3_.ready) return;
    resetChunks3d();
    s3_.icons.shutdown();
    s3_.outline.shutdown();
    s3_.mesh.release(s3_.modelMesh);
    s3_.mesh.shutdown();
    s3_.ready = false;
}

// --- Kamera -----------------------------------------------------------------------------------------------------

Vec2 Game::tileUnderPx(Vec2 px) const {
    Vec2 t = s3_.cam.target; // trifft der Strahl den Boden nicht (kann bei den Neigungsgrenzen nicht vorkommen): das Ziel
    s3_.cam.groundHit(px, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight), t);
    return t;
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
bool Game::warmIsland3d(IVec2 tile) const {
    const sim::World& w = world();
    const u8 island = w.inBounds(tile.x, tile.y) ? w.at(tile.x, tile.y).island : u8{0};
    return island != 0 && island <= w.islands.size() && (w.islands[island - 1].fertilityMask & s3_.roadLook.warmGoods) != 0;
}

// Gebaeude: eine Instanz seines Modells, gedreht wie sein Footprint; Rotoren stehen, wo ihr Antrieb sie hinstellt.
void Game::buildingInstances3d(const sim::Building& b, usize index, u32 tint, std::vector<Scene3D::Inst>& out) const {
    const sim::BuildingDefs bd = defs_.buildingDefs();
    if (b.def >= bd.size()) return;
    const sim::BuildingDef& d = bd[b.def];
    const Vec3 origin{static_cast<f32>(b.origin.x), 0.f, static_cast<f32>(b.origin.y)};
    const Affine m = Affine::from(Xform::footprint(origin, static_cast<f32>(d.footprint.x), static_cast<f32>(d.footprint.y), d.field ? u8{0} : b.rot)); // fields have no direction
    if ((tint >> 24) == 0 && warmIsland3d(b.origin)) tint = terrain3d::kDryLawn & 0x00FFFFFFu; // no tint, only the colour of its lawn
    emitModel3d(out, modelOf3d(b.def, b.tier, b.level), m, tint, partyRgb(b.owner), [&](const gfx::AnimSource& r) {
        if (r.sweep[0] != 0.f || r.sweep[1] != 0.f) return sweepPhase(realTime_, r.period, b.origin, r.sweep);
        return buildingPhase(r.drive, r.cycles, r.period, b, d, index, tickAlpha_, realTime_); // Antriebe: game/anim.h
    }, d.field ? fieldLook(world(), bd, b.def, b.owner, b.origin) : FieldLook{});
}

// Schiff: auf der Wasserlinie, leicht schaukelnd, der Bug in Fahrtrichtung.
void Game::shipInstances3d(const sim::Ship& ship, usize index, u32 tint, std::vector<Scene3D::Inst>& out) const {
    if (ship.def >= s3_.shipModel.size()) return;
    const Vec2 p = shipPosition(ship, defs_.shipDefs(), tickAlpha_);
    const f32 bob = 0.012f * static_cast<f32>(std::sin(realTime_ * 1.7 + static_cast<f64>(index) * 2.1));
    const IVec2 d8 = sim::kDir8[ship.heading & 7];
    const Affine m = Affine::from(Xform::heading({p.x, terrain3d::kWaterY + bob, p.y}, {static_cast<f32>(d8.x), static_cast<f32>(d8.y)}));
    emitModel3d(out, s3_.shipModel[ship.def], m, tint, partyRgb(ship.owner), [&](const gfx::AnimSource& r) { return timePhase(realTime_, r.period, index); });
}

bool Game::rayInstances3d(const gfx::Ray3& ray, std::span<const Scene3D::Inst> insts, f32& t) const {
    bool hit = false;
    for (const Scene3D::Inst& inst : insts) {
        Affine m, inv;
        for (int i = 0; i < 12; ++i) m.m[i] = inst.data.m[i];
        if (!gfx::inverse(m, inv)) continue;
        // Der Strahl in Modellkoordinaten: affin abgebildet behaelt er seinen Parameter, t ist also Weltabstand.
        f32 tt = 0.f;
        if (gfx::rayRange(s3_.modelSet.mesh, s3_.modelSet.parts[inst.part], inv.apply(ray.origin), inv.applyDir(ray.dir), tt) && (!hit || tt < t)) {
            t = tt;
            hit = true;
        }
    }
    return hit;
}

// Gebaeude unter dem Pixel: Vorfilter ist der Quader aus Footprint und Modellhoehe, entschieden wird an den
// Dreiecken des Modells. Ein Klick durch die Luecke neben einem Turm oder unter den Muehlenfluegeln hindurch faellt
// damit auf den Boden — oder auf das Gebaeude dahinter.
sim::BuildingHandle Game::pickBuilding(Vec2 screenPx, f32* outDepth) const {
    const gfx::Ray3 ray = s3_.cam.ray(screenPx, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight));
    const sim::BuildingDefs bd = defs_.buildingDefs();
    static thread_local std::vector<Scene3D::Inst> insts; // Arbeitsliste, ohne Allokation nach dem Aufwaermen
    sim::BuildingHandle best = 0;
    f32 bestT = 1e30f;
    for (usize i = 1; i < world().buildings.size(); ++i) {
        const sim::Building& b = world().buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const IVec2 fp = sim::footprintOf(bd, b);
        const Vec3 lo{static_cast<f32>(b.origin.x), kPlinthBottom, static_cast<f32>(b.origin.y)};
        const Vec3 hi{static_cast<f32>(b.origin.x + fp.x), modelTop3d(b.def, b.tier, b.level), static_cast<f32>(b.origin.y + fp.y)};
        f32 t = 0.f;
        if (!rayBox(ray, lo, hi, t) || t >= bestT) continue; // der Quader liegt schon hinter dem besten Treffer
        insts.clear();
        buildingInstances3d(b, i, 0u, insts);
        if (rayInstances3d(ray, insts, t) && t < bestT) {
            bestT = t;
            best = static_cast<sim::BuildingHandle>(i);
        }
    }
    if (outDepth) *outDepth = best ? -bestT : 0.f;
    return best;
}

// Oberkante des Modells (Huellbox) — Treffertest, Culling-Box, Lage des Status-Icons. Ohne Modell eine halbe Kachel.
f32 Game::modelTop3d(u16 def, u8 tier, u8 level) const {
    const u32 m = modelOf3d(def, tier, level);
    return m < s3_.modelSet.models.size() ? std::max(0.15f, s3_.modelSet.models[m].hi.y) : 0.5f;
}

f32 Game::markerTop3d(u16 def, u8 tier, u8 level) const {
    const u32 m = modelOf3d(def, tier, level);
    if (m < s3_.modelSet.models.size() && s3_.modelSet.models[m].marker > 0.f) return s3_.modelSet.models[m].marker;
    return modelTop3d(def, tier, level);
}

u16 Game::pickShip(Vec2 screenPx, f32* outDepth) const {
    const gfx::Ray3 ray = s3_.cam.ray(screenPx, static_cast<f32>(app_->stats().pixelWidth), static_cast<f32>(app_->stats().pixelHeight));
    static thread_local std::vector<Scene3D::Inst> insts;
    u16 best = 0, nearMiss = 0;
    f32 bestT = 1e30f, nearT = 1e30f;
    for (usize i = 0; i < world().ships.size(); ++i) {
        const sim::Ship& ship = world().ships[i];
        const Vec2 p = shipPosition(ship, defs_.shipDefs(), tickAlpha_);
        f32 tBox = 0.f;
        // Grosszuegiger Quader um Rumpf und Segel: Vorfilter — und der Rueckfall, wenn der Strahl die Form knapp verfehlt.
        if (!rayBox(ray, {p.x - 0.7f, terrain3d::kWaterY - 0.15f, p.y - 0.7f}, {p.x + 0.7f, 1.6f, p.y + 0.7f}, tBox)) continue;
        insts.clear();
        shipInstances3d(ship, i, 0u, insts);
        f32 t = 0.f;
        if (rayInstances3d(ray, insts, t)) {
            if (t < bestT) {
                bestT = t;
                best = static_cast<u16>(i + 1);
            }
        } else if (tBox < nearT) {
            nearT = tBox;
            nearMiss = static_cast<u16>(i + 1);
        }
    }
    if (best) {
        if (outDepth) *outDepth = -bestT;
        return best;
    }
    // Knapp daneben: das Schiff gilt als getroffen, aber mit der kleinstmoeglichen "Naehe" — jedes Gebaeude unter
    // dem Pixel geht vor (Game::event vergleicht die Tiefen).
    if (outDepth) *outDepth = -1e30f;
    return nearMiss;
}

// --- Frame ------------------------------------------------------------------------------------------------------

// Instanzen nach Teilnetz ordnen und je Teilnetz einen Draw-Call bilden. `data` nimmt beide Listen hintereinander auf.
void Game::flushInstances3d(std::vector<Scene3D::Inst>& list, std::vector<gfx::ModelDraw>& draws) {
    Scene3D& S = s3_;
    draws.clear();
    std::stable_sort(list.begin(), list.end(), [](const Scene3D::Inst& a, const Scene3D::Inst& b) { return a.part < b.part; });
    for (const Scene3D::Inst& inst : list) {
        const u32 at = static_cast<u32>(S.instData.size());
        S.instData.push_back(inst.data);
        if (!draws.empty() && draws.back().firstIndex == S.modelSet.parts[inst.part].firstIndex) {
            ++draws.back().instanceCount;
            continue;
        }
        const gfx::ModelRange& r = S.modelSet.parts[inst.part];
        draws.push_back({r.firstIndex, r.indexCount, at, 1});
    }
}

IRect Game::prepareWorld3d(gfx::Frame& f) {
    const ScopeAdd tmr{timings_.tiles};
    Scene3D& S = s3_;
    const sim::World& w = world();
    const sim::BuildingDefs bd = defs_.buildingDefs();
    const f32 vw = static_cast<f32>(f.width), vh = static_cast<f32>(std::max(1u, f.height));
    gfx::Camera3D& cam = S.cam;
    cam.clamp();

    S.mesh.beginUploads(f.cmd);
    if (S.modelsDirty) buildModels3d(); // erster Frame oder "Modelle neu laden": Netz bauen, Chunks verwerfen
    S.instData.clear();
    S.iconCells.clear();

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
    S.params.textures = S.texturesOn;
    const gfx::Frustum frustum = gfx::Frustum::from(S.params.viewProj);

    // Schattenkarte: die Sonne schaut auf das Stueck Welt, das im Bild ist — bis zur Sichttiefe `range`, dahinter
    // blendet der Schatten aus. Was in der Karte landet, entscheidet `sunFrustum` (auch Dinge neben dem Bild).
    S.shadowPass = false;
    S.params.shadowStrength = 0.f;
    gfx::Frustum sunFrustum{};
    const f32 shadowAmount = defs_.models().light.shadow;
    if (S.mesh.shadowSize() > 0 && shadowAmount > 0.f) {
        const f32 range = cam.dist * kShadowRange;
        gfx::shadowReceivers(cam, vw, vh, range, terrain3d::kSeaFloorY, terrain3d::kMaxY, S.receivers);
        const gfx::ShadowFit fit = gfx::fitShadow(S.params.sunDir, S.receivers, terrain3d::kMaxY - terrain3d::kSeaFloorY, S.mesh.shadowSize());
        if (fit.valid) {
            S.shadowPass = true;
            S.lightViewProj = fit.viewProj;
            S.shadowTexel = fit.texelWorld;
            sunFrustum = gfx::Frustum::from(fit.viewProj);
            S.params.shadowViewProj = fit.viewProj;
            // Weit herausgezoomt deckt ein Texel der Karte eine Viertelkachel und mehr: dort waere der Schatten nur
            // noch ein Fleck neben dem Haus. Unter kShadowMinTexels Texeln je Kachel blendet er deshalb ganz aus.
            S.params.shadowStrength = shadowAmount * std::clamp((1.f / fit.texelWorld - kShadowMinTexels) / kShadowMinTexels, 0.f, 1.f);
            // Der Messpunkt rueckt gut ein Texel von der Flaeche ab, die Vergleichstiefe ein Stueck nach vorn (mindestens
            // ein paar Stufen eines 16-Bit-Tiefenwerts): zusammen mit der Neigungs-Verschiebung beim Zeichnen der Karte
            // beschattet sich keine Flaeche selbst.
            S.params.shadowOffset = fit.texelWorld * 1.6f + 0.004f;
            S.params.shadowBias = std::max(0.012f / fit.depthWorld, 2.5f / 65535.f);
            S.params.shadowFadeStart = range * 0.82f;
            S.params.shadowFadeEnd = range * 0.98f;
        }
    }

    MeshBuilder& op = S.opaque;
    MeshBuilder& al = S.alpha;
    op.clear();
    al.clear();
    S.water.clear();
    S.solid.clear();
    S.translucent.clear();
    S.outlined.clear();
    S.outlineDraws.clear();

    S.casters.clear();
    S.casterDraws.clear();
    S.shadowChunks.clear();

    if (opts_.modelSheet) { // Musterbogen statt Welt (--model-sheet)
        prepareModelSheet3d(frustum);
        S.mesh.setDynamic(gfx::MeshRenderer::Opaque, op);
        flushInstances3d(S.solid, S.solidDraws);
        flushInstances3d(S.translucent, S.translucentDraws);
        prepareIcons3d();
        S.mesh.setInstances(S.instData);
        S.mesh.endUploads();
        return {0, 0, std::min(w.size.x, 64), std::min(w.size.y, 64)};
    }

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

    // Gelaende: sichtbare Chunks sammeln, fehlende bauen, einige auf Aenderungen pruefen.
    S.visible.clear();
    if (S.grid.x > 0 && S.grid.y > 0) {
        const auto tBuild0 = std::chrono::steady_clock::now();
        int builds = 0;
        auto rebuild = [&](Scene3D::Chunk& c, i32 cx, i32 cy, u64 hash) {
            S.mesh.release(c.mesh);
            S.scratch.clear();
            terrain3d::buildChunk(w, cx, cy, S.scratch, S.trees, S.roadLook, bd);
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
                    rebuild(c, cx, cy, terrain3d::chunkHash(w, cx, cy, bd));
                }
                S.visible.push_back(idx);
            }
        // Schattenkarte: alle Chunks im Ausschnitt der Sonne — die sichtbaren und die, deren Berge und Baeume von
        // ausserhalb ins Bild schatten. Gesucht wird ueber dem Grundriss der Empfaenger, um die Schattenlaenge erweitert.
        if (S.shadowPass) {
            f32 rx0 = 1e9f, rz0 = 1e9f, rx1 = -1e9f, rz1 = -1e9f;
            for (const Vec3& p : S.receivers) {
                rx0 = std::min(rx0, p.x); rx1 = std::max(rx1, p.x);
                rz0 = std::min(rz0, p.z); rz1 = std::max(rz1, p.z);
            }
            const Vec3 sun = normalize(S.params.sunDir);
            const f32 reach = (terrain3d::kMaxY - terrain3d::kSeaFloorY) / sun.y;
            rx0 += std::min(0.f, sun.x * reach); rx1 += std::max(0.f, sun.x * reach);
            rz0 += std::min(0.f, sun.z * reach); rz1 += std::max(0.f, sun.z * reach);
            const i32 cx0 = std::clamp(static_cast<i32>(std::floor(rx0)) / terrain3d::kChunk, 0, S.grid.x - 1);
            const i32 cx1 = std::clamp(static_cast<i32>(std::floor(rx1)) / terrain3d::kChunk, 0, S.grid.x - 1);
            const i32 cy0 = std::clamp(static_cast<i32>(std::floor(rz0)) / terrain3d::kChunk, 0, S.grid.y - 1);
            const i32 cy1 = std::clamp(static_cast<i32>(std::floor(rz1)) / terrain3d::kChunk, 0, S.grid.y - 1);
            if (rx1 >= 0.f && rz1 >= 0.f && rx0 < static_cast<f32>(w.size.x) && rz0 < static_cast<f32>(w.size.y))
                for (i32 cy = cy0; cy <= cy1; ++cy)
                    for (i32 cx = cx0; cx <= cx1; ++cx) {
                        const Vec3 lo{static_cast<f32>(cx * terrain3d::kChunk), terrain3d::kDeepY, static_cast<f32>(cy * terrain3d::kChunk)};
                        const Vec3 hi{lo.x + terrain3d::kChunk, terrain3d::kMaxY, lo.z + terrain3d::kChunk};
                        if (!sunFrustum.intersectsBox(lo, hi)) continue;
                        const u32 idx = static_cast<u32>(cy * S.grid.x + cx);
                        Scene3D::Chunk& c = S.chunks[idx];
                        if (!c.built) {
                            const f64 ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - tBuild0).count();
                            if (builds >= kMinBuilds && ms > kBuildBudgetMs) continue; // naechster Frame
                            rebuild(c, cx, cy, terrain3d::chunkHash(w, cx, cy, bd));
                        }
                        if (c.mesh.valid()) S.shadowChunks.push_back(idx);
                    }
        }
        const u32 n = static_cast<u32>(S.visible.size());
        for (u32 k = 0; k < std::min(n, kHashChecksPerFrame); ++k) {
            const u32 idx = S.visible[(S.hashCursor + k) % n];
            const i32 cx = static_cast<i32>(idx) % S.grid.x, cy = static_cast<i32>(idx) / S.grid.x;
            if (const u64 h = terrain3d::chunkHash(w, cx, cy, bd); h != S.chunks[idx].hash) rebuild(S.chunks[idx], cx, cy, h);
        }
        S.hashCursor = n ? (S.hashCursor + kHashChecksPerFrame) % n : 0;
        // Dasselbe, sparsamer, fuer die Chunks der Schattenkarte: ein gerodeter Wald neben dem Bild soll nicht weiter
        // ins Bild schatten, bis man hinschaut.
        const u32 m = static_cast<u32>(S.shadowChunks.size());
        for (u32 k = 0; k < std::min(m, kShadowHashChecksPerFrame); ++k) {
            const u32 idx = S.shadowChunks[(S.shadowHashCursor + k) % m];
            const i32 cx = static_cast<i32>(idx) % S.grid.x, cy = static_cast<i32>(idx) / S.grid.x;
            if (const u64 h = terrain3d::chunkHash(w, cx, cy, bd); h != S.chunks[idx].hash) rebuild(S.chunks[idx], cx, cy, h);
        }
        S.shadowHashCursor = m ? (S.shadowHashCursor + kShadowHashChecksPerFrame) % m : 0;
    }
    S.chunksDrawn = static_cast<u32>(S.visible.size());
    visibleTiles_ = S.chunksDrawn * static_cast<u32>(terrain3d::kChunk * terrain3d::kChunk);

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

    // Kontur (Devlog 055): im Abriss-Modus das Gebaeude, das der Klick treffen wuerde, in Rot; sonst die Auswahl in
    // Weiss. Sie umlaeuft die Silhouette — die Modelle selbst bleiben in ihren Farben.
    const sim::Building* sel = selectedBuilding();
    const sim::Building* outlineB = sel;
    S.outlineColor = gfx::rgbaPremul(255, 255, 255, 255);
    S.outlineFloorY = 0.f; // Gebaeude: der Sockel reicht in den Boden, die Kontur folgt der Bodenlinie
    if (buildMode_.mode() == BuildMode::Mode::Demolish && !mouseOnUi()) {
        outlineB = w.building(pickBuilding(mousePx_));
        const bool blocked = outlineB && outlineB->def < bd.size() && bd[outlineB->def].indestructible;
        S.outlineColor = blocked ? gfx::rgbaPremul(200, 200, 200, 255) : gfx::rgbaPremul(240, 70, 70, 255);
    }

    // Gebaeude: je eines eine Instanz seines Modells, gedreht wie sein Footprint.
    const f32 iconScale = uiScale();
    visibleBuildings_ = 0;
    for (usize i = 1; i < w.buildings.size(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size()) continue;
        const sim::BuildingDef& d = bd[b.def];
        const IVec2 fp = sim::footprintOf(bd, b);
        const f32 top = modelTop3d(b.def, b.tier, b.level);
        const Vec3 origin{static_cast<f32>(b.origin.x), 0.f, static_cast<f32>(b.origin.y)};
        const Vec3 boxLo{origin.x, terrain3d::kShallowY, origin.z}, boxHi{origin.x + static_cast<f32>(fp.x), top + 0.4f, origin.z + static_cast<f32>(fp.y)};
        if (!frustum.intersectsBox(boxLo, boxHi)) {
            // Nicht im Bild, aber im Ausschnitt der Sonne: sein Schatten kann hineinfallen.
            if (S.shadowPass && sunFrustum.intersectsBox(boxLo, boxHi)) buildingInstances3d(b, i, 0u, S.casters);
            continue;
        }
        ++visibleBuildings_;
        const bool hit = overlayActive_ && d.field && (overlay_[static_cast<usize>(b.origin.y) * w.size.x + b.origin.x] & kOvHit);
        buildingInstances3d(b, i, hit ? rgb3(120, 255, 120, 102) : 0u, S.solid); // gezaehlte Felder gruen getoent
        if (&b == outlineB) buildingInstances3d(b, i, 0u, S.outlined);               // dasselbe noch einmal in die Kontur-Maske

        // Status icon: a HUD sprite as a billboard over the roof, in the sprite batch below the HUD. A house shows the warning only
        // when it loses people (Devlog 090); one that is just not full yet says what it lacks in its info.
        gfx::SpriteId icon = gfx::kInvalidSprite;
        switch (b.status) {
        case sim::WorkStatus::NotConnected: case sim::WorkStatus::NoRoad: case sim::WorkStatus::NoResource: icon = iconError_; break;
        case sim::WorkStatus::MissingInput: case sim::WorkStatus::StorageFull: case sim::WorkStatus::NoOrder: case sim::WorkStatus::Exhausted:
            if (!d.residence) icon = iconWarn_;
            break;
        default: break;
        }
        if (d.residence && icon == gfx::kInvalidSprite && sim::houseInDanger(b)) icon = iconWarn_;
        if (icon != gfx::kInvalidSprite) {
            Vec2 px;
            const gfx::SpriteRegion& ir = sprites_.get(icon);
            const f32 iconY = markerTop3d(b.def, b.tier, b.level) + 0.25f; // over the roof, not over a kite high above it
            if (ir.valid() && cam.project({origin.x + static_cast<f32>(fp.x) * 0.5f, iconY, origin.z + static_cast<f32>(fp.y) * 0.5f}, vw, vh, px)) {
                const f32 bob = 2.f * iconScale * static_cast<f32>(std::sin(realTime_ * 3.0 + static_cast<f64>(i) * 1.3));
                batch_.draw(ir, px.x - static_cast<f32>(ir.w) * 0.5f, px.y - static_cast<f32>(ir.h) + bob, gfx::kWhite, kWorldIconDepth);
            }
        }
    }
    // Arbeiter (Devlog 067): solange ein Betrieb arbeitet, geht sein Arbeiter zu einem Ressourcen-Tile, arbeitet dort
    // und ist bei Phase 1 zurueck — genau dann zaehlt sein Puffer hoch. Weg und Ziel: game/workers.h.
    for (usize i = 1; i < w.buildings.size() && !S.workerModel.empty(); ++i) {
        const sim::Building& b = w.buildings[i];
        if (!b.alive || b.def >= bd.size() || b.def >= S.workerModel.size() || b.status != sim::WorkStatus::Working) continue;
        const u32 worker = S.workerModel[b.def], spotModel = (warmIsland3d(b.origin) ? S.workspotWarm : S.workspotModel)[b.def];
        if (worker == gfx::kNoPart && spotModel == gfx::kNoPart) continue;
        const sim::BuildingDef& d = bd[b.def];
        const IVec2 fp = sim::footprintOf(bd, b);
        const f32 r = static_cast<f32>(d.resource.radius) + 1.f;
        if (!frustum.intersectsBox({static_cast<f32>(b.origin.x) - r, terrain3d::kShallowY, static_cast<f32>(b.origin.y) - r},
                                   {static_cast<f32>(b.origin.x + fp.x) + r, 2.f, static_cast<f32>(b.origin.y + fp.y) + r}))
            continue;
        WorkerTrip trip;
        if (!workerTrip(w, bd, b, static_cast<sim::BuildingHandle>(i), S.workerTiles, trip)) continue;
        const Scene3D::WorkerLook& look = S.workerLook[b.def];
        const f32 p = workPhase(b, d.production.cycleTicks, 1.f, tickAlpha_);
        const WorkerPose pose = workerPose(trip, p, look.out, look.back, look.reach, look.stride);
        auto heightOf = [&](Vec2 at) { return trip.water ? terrain3d::kWaterY : terrain3d::walkHeight(w, at); };
        auto phaseOf = [&](f32 stride) {
            return [&, stride](const gfx::AnimSource& a) {
                if (a.drive == data::AnimDriveDef::Distance) return stride;
                if (a.drive == data::AnimDriveDef::Work) return workPhase(b, d.production.cycleTicks, a.cycles, tickAlpha_);
                return timePhase(realTime_, a.period, i);
            };
        };
        const u32 party = partyRgb(b.owner);
        if (spotModel != gfx::kNoPart) { // steht am Ziel, mit derselben Richtung wie der Hinweg: der Arbeiter vor ihm
            const Vec2 dir{trip.spot.x - trip.home.x, trip.spot.y - trip.home.y}; // Xform::heading normiert
            emitModel3d(S.solid, spotModel, Affine::from(Xform::heading({trip.spot.x, heightOf(trip.spot), trip.spot.y}, dir)), 0u, party, phaseOf(0.f));
        }
        if (worker != gfx::kNoPart)
            emitModel3d(S.solid, worker, Affine::from(Xform::heading({pose.pos.x, heightOf(pose.pos), pose.pos.y}, pose.dir)), 0u, party, phaseOf(pose.stride));
    }

    if (sel && sel->def < bd.size()) { // Auswahl: helle Flaeche unter dem Gebaeude — welche Tiles es belegt
        const IVec2 fp = sim::footprintOf(bd, *sel);
        al.flat(Xform{}, static_cast<f32>(sel->origin.x) - 0.1f, static_cast<f32>(sel->origin.y) - 0.1f, static_cast<f32>(sel->origin.x + fp.x) + 0.1f,
                static_cast<f32>(sel->origin.y + fp.y) + 0.1f, 0.055f, rgb3(255, 255, 255, 70));
    }

    // Karren und Laeufer (Einwohner): Position und Richtung aus game/units.h; die Raeder drehen ueber die
    // zurueckgelegte Strecke.
    const sim::RoadSpeeds speeds = sim::roadSpeeds(bd);
    for (usize ci = 0; ci < w.carts.size(); ++ci) {
        const sim::Cart& c = w.carts[ci];
        if (c.state == sim::CartState::Idle) continue;
        const sim::Building* home = w.building(c.home);
        if (!home || home->def >= bd.size()) continue;
        // Grober Vorfilter vor der Bogenlaengen-Rechnung: die Wegkacheln sind 4-adjazent verkettet, kein Punkt des
        // Wegs liegt weiter als path.size() + 2 Tiles vom Heimat-Ursprung.
        const i32 pad = static_cast<i32>(c.path.size()) + 2;
        if (home->origin.x + pad < x0 || home->origin.x - pad > x1 || home->origin.y + pad < y0 || home->origin.y - pad > y1) continue;
        CartPose pose;
        if (!cartPose(w, bd, speeds, c, tickAlpha_, pose)) continue;
        const Vec3 pos{pose.pos.x, terrain3d::walkHeight(w, pose.pos), pose.pos.y}; // auf Strasse bzw. Brueckendeck
        if (!frustum.intersectsBox({pos.x - 0.3f, pos.y, pos.z - 0.3f}, {pos.x + 0.3f, pos.y + 0.5f, pos.z + 0.3f})) continue;
        const std::vector<u32>& set = bd[home->def].residence ? S.walkerModels : S.cartModels;
        if (set.empty()) continue;
        const u32 model = set[(static_cast<usize>(c.home) * 7u + ci) % set.size()]; // Variante je Einheit, stabil ueber die Fahrt
        emitModel3d(S.solid, model, Affine::from(Xform::heading(pos, pose.dir)), 0u, partyRgb(home->owner), [&](const gfx::AnimSource& r) {
            return r.drive == data::AnimDriveDef::Distance ? distancePhase(pose.travelled, r.period) : timePhase(realTime_, r.period, ci);
        });
    }

    // Schiffe: auf der Wasserlinie, leicht schaukelnd; Auswahl als Scheibe in Parteifarbe, Fahrziel als Raute.
    for (usize i = 0; i < w.ships.size(); ++i) {
        const sim::Ship& ship = w.ships[i];
        const Vec2 p = shipPosition(ship, defs_.shipDefs(), tickAlpha_);
        shipInstances3d(ship, i, 0u, S.solid);
        if (selectedShip_ == i + 1 && !outlineB) { // gewaehltes Schiff: Kontur, ohne den Kiel unter der Wasserlinie
            shipInstances3d(ship, i, 0u, S.outlined);
            S.outlineFloorY = terrain3d::kWaterY;
        }
        if (selectedShip_ == i + 1) {
            const u32 ring = partyRgb(ship.owner, 150);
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

    // Ghost / Abriss-Markierung: BuildMode::describeGhost sagt, was wo steht und ob es gueltig ist; gezeichnet wird
    // es als halbtransparente, eingefaerbte Instanz desselben Modells.
    if (!mouseOnUi()) {
        buildMode_.describeGhost(snap(), defs_.simDefs(), localPlayer_, S.ghost);
        const u16 gdef = buildMode_.selectedDef();
        S.ghostFields.clear(); // fields being laid out grow together with each other and with those already there (Devlog 105)
        if (gdef < bd.size() && bd[gdef].field)
            for (const BuildMode::GhostItem& it : S.ghost)
                if (it.kind == BuildMode::GhostItem::Kind::Tile && it.tone == BuildMode::GhostItem::Tone::Ok) S.ghostFields.push_back(it.tile);
        std::sort(S.ghostFields.begin(), S.ghostFields.end(), plannedBefore);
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
            const u8 rot = it.kind == BuildMode::GhostItem::Kind::Footprint ? sim::siteRot(w, d, it.tile, buildMode_.rot()) : u8{0};
            const IVec2 fp = sim::rotFootprint(d.footprint, rot);
            const Vec3 origin{static_cast<f32>(it.tile.x), 0.f, static_cast<f32>(it.tile.y)};
            al.flat(Xform{}, origin.x, origin.z, origin.x + static_cast<f32>(fp.x), origin.z + static_cast<f32>(fp.y), 0.06f, (tone & 0x00FFFFFFu) | (70u << 24));
            emitModel3d(S.translucent, modelOf3d(gdef, 0), Affine::from(Xform::footprint(origin, static_cast<f32>(d.footprint.x), static_cast<f32>(d.footprint.y), rot)),
                        (tone & 0x00FFFFFFu) | (153u << 24), partyRgb(localPlayer_, 175), [](const gfx::AnimSource&) { return 0.f; },
                        d.field && it.tone == BuildMode::GhostItem::Tone::Ok ? fieldLook(w, bd, gdef, localPlayer_, it.tile, S.ghostFields) : FieldLook{});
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
    flushInstances3d(S.solid, S.solidDraws);
    flushInstances3d(S.translucent, S.translucentDraws);
    flushInstances3d(S.outlined, S.outlineDraws);
    flushInstances3d(S.casters, S.casterDraws);
    prepareIcons3d();
    S.mesh.setInstances(S.instData);
    S.mesh.endUploads();
    return visibleWorld;
}

// Musterbogen (--model-sheet): alle Modelle in einem Raster auf einer ebenen Flaeche statt der Welt — zum Ansehen
// und Abstimmen jedes Modells, auch derer, die in keiner Demo stehen. Rotoren laufen frei, Partei ist die eigene.
void Game::prepareModelSheet3d(const gfx::Frustum& frustum) {
    (void)frustum;
    Scene3D& S = s3_;
    S.visible.clear();
    S.chunksDrawn = 0;
    constexpr f32 kCell = 4.f; // Rasterweite: das groesste Gebaeude ist 3x3
    constexpr int kCols = 7;
    const usize n = S.modelSet.models.size();
    const int rows = static_cast<int>((n + kCols - 1) / kCols);
    S.opaque.flat(Xform{}, -200.f, -200.f, 200.f + kCell * kCols, 200.f + kCell * static_cast<f32>(rows), -0.02f, rgb3(118, 150, 96));
    for (usize i = 0; i < n; ++i) {
        const gfx::CompiledModel& cm = S.modelSet.models[i];
        // Gebaeude beginnen bei (0,0), Einheiten und Baeume stehen um den Ursprung: beide mittig in ihre Zelle.
        const Vec3 mid{(cm.lo.x + cm.hi.x) * 0.5f, 0.f, (cm.lo.z + cm.hi.z) * 0.5f};
        const Vec3 cell{kCell * (static_cast<f32>(i % kCols) + 0.5f), 0.f, kCell * (static_cast<f32>(i / kCols) + 0.5f)};
        const Xform xf{{cell.x - mid.x, 0.f, cell.z - mid.z}, {1.f, 0.f}, {0.f, 1.f}};
        emitModel3d(S.solid, static_cast<u32>(i), Affine::from(xf), 0u, partyRgb(localPlayer_),
                    [&](const gfx::AnimSource& r) { return timePhase(realTime_, r.drive == data::AnimDriveDef::Work ? 3.f : std::max(0.5f, r.period * 2.f), i); });
    }
    if (!S.sheetCentered) { // einmal auf die Mitte des Bogens schauen; danach gehoert die Kamera dem Betrachter
        S.sheetCentered = true;
        if (!opts_.cam3dTargetGiven) S.cam.target = {kCell * kCols * 0.5f, kCell * static_cast<f32>(rows) * 0.5f};
        if (!opts_.cam3dGiven) S.cam.dist = 34.f;
    }
}

// Vorschaubilder der Modelle fuers HUD (Bau-Menue, Stufen-Icons): je Modell eine Instanz in Ruhelage und eine
// Kamera, die es formatfuellend zeigt. Nur in dem Frame, in dem die Modelle neu gebaut wurden — die Instanzen
// haengen hinten an denen der Szene, gezeichnet wird in drawIcons3d.
void Game::prepareIcons3d() {
    Scene3D& S = s3_;
    if (!S.iconsDirty) return;
    S.iconDraws.clear();
    const u32 n = static_cast<u32>(S.modelSet.models.size());
    if (n == 0 || !S.icons.resize(n)) {
        S.iconsDirty = false;
        return;
    }
    std::vector<Scene3D::Inst> one;
    for (u32 i = 0; i < n; ++i) {
        const gfx::CompiledModel& cm = S.modelSet.models[i];
        one.clear();
        emitModel3d(one, i, Affine{}, 0u, partyRgb(localPlayer_), [](const gfx::AnimSource&) { return 0.f; });
        Scene3D::IconDraw cell;
        cell.cell = i;
        cell.viewProj = gfx::iconViewProj(cm.lo, cm.hi, cell.eye);
        cell.firstDraw = static_cast<u32>(S.iconDraws.size());
        for (const Scene3D::Inst& inst : one) {
            const gfx::ModelRange& r = S.modelSet.parts[inst.part];
            S.iconDraws.push_back({r.firstIndex, r.indexCount, static_cast<u32>(S.instData.size()), 1});
            S.instData.push_back(inst.data);
        }
        cell.drawCount = static_cast<u32>(S.iconDraws.size()) - cell.firstDraw;
        S.iconCells.push_back(cell);
    }
}

void Game::drawIcons3d(gfx::Frame& f) {
    Scene3D& S = s3_;
    if (!S.iconsDirty) return;
    S.iconsDirty = false;
    SDL_GPURenderPass* pass = S.icons.begin(f.cmd);
    if (!pass) return;
    gfx::SceneParams p;
    p.sunDir = S.params.sunDir; // dasselbe Licht wie in der Szene, aber ohne Schattenkarte (shadowStrength 0)
    p.sunColor = S.params.sunColor;
    p.skyColor = S.params.skyColor;
    p.groundColor = S.params.groundColor;
    p.textures = S.texturesOn;
    p.fogStart = 1e9f; // kein Dunst, kein Wasser: ein Modell auf durchsichtigem Grund
    p.fogEnd = 2e9f;
    p.waterY = -1e3f;
    for (const Scene3D::IconDraw& cell : S.iconCells) {
        p.viewProj = cell.viewProj;
        p.camPos = cell.eye;
        S.icons.setCell(pass, cell.cell);
        S.mesh.begin(f.cmd, pass, p);
        S.mesh.drawModels(S.modelMesh, std::span<const gfx::ModelDraw>(S.iconDraws).subspan(cell.firstDraw, cell.drawCount), false);
    }
    S.mesh.end();
    S.icons.end(f.cmd, pass);
}

void Game::drawScene3d(gfx::Frame& f) {
    gfx::GpuDevice& gpu = app_->gpu();
    Scene3D& S = s3_;
    // Schattenkarte zuerst: nur Tiefe, aus Sicht der Sonne. Hinein geht alles Feste — Gelaende samt Baeumen und
    // Strassen, die Modelle im Bild und die Gebaeude knapp daneben. Wasser, Overlays und Ghosts werfen keinen Schatten.
    if (S.shadowPass && S.mesh.beginShadow(f.cmd, S.lightViewProj, S.params.time)) {
        for (const u32 idx : S.shadowChunks) S.mesh.drawShadow(S.chunks[idx].mesh);
        S.mesh.drawModelsShadow(S.modelMesh, S.solidDraws);
        S.mesh.drawModelsShadow(S.modelMesh, S.casterDraws);
        S.mesh.endShadow();
    }
    const Vec3 fog = S.params.fogColor;
    if (!gpu.beginScenePass(f, SDL_FColor{fog.x, fog.y, fog.z, 1.f})) return;
    S.mesh.begin(f.cmd, f.pass, S.params);
    // Opak zuerst (schreibt Tiefe), dann Wasser, dann alles Halbtransparente darueber.
    for (const u32 idx : S.visible) S.mesh.draw(S.chunks[idx].mesh);
    S.mesh.drawDynamic(gfx::MeshRenderer::Opaque);
    S.mesh.drawModels(S.modelMesh, S.solidDraws, false);
    S.mesh.drawDynamic(gfx::MeshRenderer::Water);
    S.mesh.drawDynamic(gfx::MeshRenderer::Alpha);
    S.mesh.drawModels(S.modelMesh, S.translucentDraws, true);
    S.mesh.end();
    gpu.endScenePass(f);

    // Kontur-Maske: die markierten Instanzen noch einmal, in eine eigene Textur und ohne Tiefentest. Den Ring daraus
    // zeichnet Game::render im Haupt-Pass, ueber der Szene und unter dem HUD.
    if (S.outlineDraws.empty()) return;
    if (SDL_GPURenderPass* mask = S.outline.beginMask(f.cmd, f.width, f.height)) {
        gfx::SceneParams p = S.params;
        p.waterY = S.outlineFloorY; // darunter ist das Modell nicht zu sehen (mask.frag schneidet dort)
        S.mesh.begin(f.cmd, mask, p);
        S.mesh.drawModelsMask(S.modelMesh, S.outlineDraws);
        S.mesh.end();
        S.outline.endMask(mask);
    }
}

} // namespace neuland
