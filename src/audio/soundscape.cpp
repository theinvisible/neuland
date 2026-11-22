#include "audio/soundscape.h"

#include <algorithm>
#include <cmath>

namespace neuland::audio {

namespace {

// Abstandsgewicht einer Punktquelle: 1 direkt unter dem Hoerer, 0 ab `radius`.
// Quadratisch abfallend, damit ein weit entferntes Gebaeude schnell unhoerbar wird.
f32 distanceWeight(Vec2 listener, Vec2 at, f32 radius) {
    const f32 d = length(at - listener);
    if (d >= radius) return 0.f;
    const f32 t = 1.f - d / radius;
    return t * t;
}

// Panorama einer Quelle: auf dem Bildschirm liegt x bei (tx - ty) * kTileW/2, also
// bestimmt die Differenz der Kachelkoordinaten die Seite, nicht tx allein. Bei gedrehter
// Karte (Devlog 034) gilt das fuer die *View*-Achsen: den Abstandsvektor erst mitdrehen.
f32 isoPan(Vec2 listener, Vec2 at, f32 halfWidth, int rot) {
    const Vec2 d = rotQuarter(at - listener, rot);
    return std::clamp((d.x - d.y) / halfWidth, -1.f, 1.f);
}

// Mittelpunkt eines Gebaeude-Footprints in Kachelkoordinaten.
Vec2 buildingCenter(const sim::Building& b, sim::BuildingDefs bd) {
    const IVec2 fp = b.def < bd.size() ? sim::footprintOf(bd, b) : IVec2{1, 1};
    return {static_cast<f32>(b.origin.x) + static_cast<f32>(fp.x) * 0.5f,
            static_cast<f32>(b.origin.y) + static_cast<f32>(fp.y) * 0.5f};
}

// Sammelt gewichtete Summe und panorama-gewichtete Summe einer Punktquelle.
struct PointAccum {
    f32 weight = 0.f;
    f32 panSum = 0.f;

    void add(f32 w, f32 pan) {
        weight += w;
        panSum += w * pan;
    }
    f32 pan() const { return weight > 0.f ? std::clamp(panSum / weight, -1.f, 1.f) : 0.f; }
};

} // namespace

void evaluate(const sim::World& w, sim::BuildingDefs bd, const data::AudioDefs& defs, const ListenerView& view, Mix& out) {
    out = {};
    out.count = static_cast<u32>(std::min(defs.layers.size(), kMaxLayers));
    if (out.count == 0) return;

    // Sichtbarer Bereich auf die Karte klemmen.
    const i32 x0 = std::max(0, view.tiles.x);
    const i32 y0 = std::max(0, view.tiles.y);
    const i32 x1 = std::min(w.size.x, view.tiles.right());
    const i32 y1 = std::min(w.size.y, view.tiles.bottom());
    if (x0 >= x1 || y0 >= y1) return;

    // --- Terrain-Anteile ueber die sichtbaren Kacheln (mit Stride, das reicht voellig) ---
    const i32 stride = std::max(1, defs.sampleStride);
    u32 terrainCount[sim::kTerrainCount]{};
    u32 sampled = 0;
    for (i32 y = y0; y < y1; y += stride) {
        for (i32 x = x0; x < x1; x += stride) {
            ++terrainCount[static_cast<int>(w.at(x, y).terrain)];
            ++sampled;
        }
    }
    if (sampled == 0) return;
    const f32 invSampled = 1.f / static_cast<f32>(sampled);

    // --- Gebaeude einmal durchgehen: Einwohner sichtbarer Haeuser + Punktquellen je Layer ---
    // Layer-Index -> Akkumulator; ein Gebaeude kann nur zu einem Layer gehoeren.
    PointAccum accum[kMaxLayers]{};
    f32 residents = 0.f;
    const bool buildingsAudible = view.zoom >= defs.buildingMinZoom;
    const f32 halfWidth = std::max(1.f, view.halfWidthIso);

    for (usize h = 1; h < w.buildings.size(); ++h) {
        const sim::Building& b = w.buildings[h];
        if (!b.alive || b.def >= bd.size()) continue;
        const sim::BuildingDef& def = bd[b.def];
        const Vec2 c = buildingCenter(b, bd);
        // Grob am sichtbaren Rechteck pruefen (Footprint-Mitte reicht, der Bereich ist bereits gepolstert).
        if (c.x < static_cast<f32>(x0) || c.x >= static_cast<f32>(x1) || c.y < static_cast<f32>(y0) ||
            c.y >= static_cast<f32>(y1))
            continue;

        if (def.residence) residents += static_cast<f32>(b.residents);
        if (!buildingsAudible) continue;

        for (usize li = 0; li < out.count; ++li) {
            const data::AudioLayerDef& layer = defs.layers[li];
            if (layer.source != data::AudioSource::Buildings) continue;
            if (std::find(layer.buildings.begin(), layer.buildings.end(), b.def) == layer.buildings.end()) continue;
            if (layer.requireWorking && b.status != sim::WorkStatus::Working) break; // stummes Gebaeude
            const f32 wgt = distanceWeight(view.center, c, layer.radius);
            if (wgt > 0.f) accum[li].add(wgt, isoPan(view.center, c, halfWidth, view.rot));
            break; // jedes Gebaeude gehoert zu hoechstens einem Layer
        }
    }

    // --- Schiffe: nur fahrende zaehlen, ein liegendes Schiff macht keinen Fahrtwind ---
    PointAccum ships;
    if (buildingsAudible) {
        for (const sim::Ship& s : w.ships) {
            if (s.state != sim::ShipState::Moving) continue;
            const Vec2 c{static_cast<f32>(s.pos.x) / sim::kPosScale, static_cast<f32>(s.pos.y) / sim::kPosScale};
            if (c.x < static_cast<f32>(x0) || c.x >= static_cast<f32>(x1) || c.y < static_cast<f32>(y0) ||
                c.y >= static_cast<f32>(y1))
                continue;
            ships.add(1.f, isoPan(view.center, c, halfWidth, view.rot));
        }
    }

    // --- Layer auswerten ---
    // Gesamtpegel je Zoomstufe: weit weg leise, nah dran voll. Gilt fuer alle Ambiente-Layer;
    // die Rueckmeldungs-Klaenge (AudioSystem::play) und die Musik bleiben davon unberuehrt.
    const f32 zoomVol = defs.zoomVolume.eval(view.zoom);
    for (usize li = 0; li < out.count; ++li) {
        const data::AudioLayerDef& layer = defs.layers[li];
        f32 raw = 0.f;
        f32 pan = 0.f;
        switch (layer.source) {
        case data::AudioSource::Terrain: {
            u32 hits = 0;
            for (int t = 0; t < sim::kTerrainCount; ++t)
                if (layer.terrainMask & (1u << t)) hits += terrainCount[t];
            raw = static_cast<f32>(hits) * invSampled;
            break;
        }
        case data::AudioSource::Residents:
            raw = residents;
            break;
        case data::AudioSource::Buildings:
            raw = accum[li].weight;
            pan = accum[li].pan();
            break;
        case data::AudioSource::Ships:
            raw = ships.weight;
            pan = ships.pan();
            break;
        }
        out.gain[li] = std::clamp(layer.curve.eval(raw) * layer.gain * zoomVol, 0.f, 1.f);
        out.pan[li] = pan;
    }
}

void slew(Mix& cur, const Mix& target, f32 ratePerSecond, f32 dt) {
    cur.count = target.count;
    const f32 step = std::max(0.f, ratePerSecond * dt);
    for (usize i = 0; i < target.count && i < kMaxLayers; ++i) {
        const f32 d = target.gain[i] - cur.gain[i];
        cur.gain[i] = std::abs(d) <= step ? target.gain[i] : cur.gain[i] + (d > 0.f ? step : -step);
        // Das Panorama darf schneller folgen, es erzeugt keine hoerbaren Spruenge.
        const f32 pd = target.pan[i] - cur.pan[i];
        const f32 pstep = step * 2.f;
        cur.pan[i] = std::abs(pd) <= pstep ? target.pan[i] : cur.pan[i] + (pd > 0.f ? pstep : -pstep);
    }
}

} // namespace neuland::audio
