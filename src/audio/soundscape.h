#pragma once
#include "core/math.h"
#include "core/types.h"
#include "data/audio_defs.h"
#include "sim/buildings.h"
#include "sim/world.h"

// Bestimmt aus dem aktuellen Blick auf die Welt die Zielpegel der Ambiente-Layer.
//
// Bewusst OHNE SDL: die Datei wird zusaetzlich in sim_tests mitkompiliert (wie
// src/ui/info_model.cpp) und headless geprueft. Sie liest die Welt nur — die Sim
// bleibt unangetastet und der worldHash aendert sich nicht.
namespace neuland::audio {

// So viele Layer kann der Mixer gleichzeitig fahren (audio.json "layers").
constexpr usize kMaxLayers = 32;

// Was der Spieler gerade sieht. Fuellt Game::prepare aus dem ohnehin berechneten
// sichtbaren Kachelbereich.
struct ListenerView {
    IRect tiles{};            // sichtbarer Kachelbereich (x/y/w/h, halboffen)
    Vec2 center{};            // Kameramitte in Kachelkoordinaten (der "Hoerer")
    f32 zoom = 1.f;           // gfx::Camera::zoom()
    // Halbe sichtbare Breite entlang der Iso-Achse (tx - ty). Auf dem Bildschirm ist
    // x = (tx - ty) * kTileW/2, deshalb panoramiert genau diese Differenz.
    f32 halfWidthIso = 1.f;
    // Kartendrehung 0..3 (Devlog 034): dreht nur das Panorama — der Abstand und der
    // Kachelbereich sind drehungsinvariant, `center`/`tiles` bleiben Welt-Koordinaten.
    int rot = 0;
};

// Ergebnis: je Layer ein Pegel 0..1 und eine Panorama-Position -1..+1.
struct Mix {
    u32 count = 0;
    f32 gain[kMaxLayers]{};
    f32 pan[kMaxLayers]{};
};

// Zielpegel fuer den aktuellen Blick. `defs` liefert Layer und Kurven, `bd` die
// Gebaeude-Defs (fuer residence). Ergebnis ist rein aus dem Weltzustand abgeleitet.
void evaluate(const sim::World& w, sim::BuildingDefs bd, const data::AudioDefs& defs, const ListenerView& view, Mix& out);

// Laesst `cur` mit hoechstens `ratePerSecond` je Sekunde auf `target` zulaufen.
// Dadurch blendet das Ambiente beim Scrollen ueber, statt zu springen.
void slew(Mix& cur, const Mix& target, f32 ratePerSecond, f32 dt);

} // namespace neuland::audio
