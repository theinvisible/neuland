#pragma once
#include "core/types.h"

#include <string>
#include <string_view>
#include <vector>

// Reine Daten aus assets/defs/audio.json — kein SDL, damit die Soundscape-Logik
// headless in sim_tests laufen kann. Geladen von data::Defs (data/defs.h).
namespace neuland::data {

// Bildet einen Rohwert (Kachelanteil, Einwohnerzahl, gewichtete Gebaeudezahl) auf 0..1 ab.
struct AudioCurve {
    f32 min = 0.f; // ab hier hoerbar
    f32 max = 1.f; // ab hier voll
    f32 exp = 1.f; // < 1 laesst den Layer frueher aufgehen

    f32 eval(f32 v) const;
};

// Weltklaenge folgen der Kamerahoehe: ganz herausgezoomt leise, herangezoomt voll.
// Betrifft nur das Ambiente — Musik und die Rueckmeldungs-Klaenge (sfx) muessen immer
// gleich hoerbar sein, egal wo die Kamera steht.
struct ZoomVolume {
    AudioCurve curve{0.5f, 2.f, 1.f}; // Zoomstufe -> 0..1
    f32 minVolume = 0.2f;             // Pegel bei curve.min und darunter

    f32 eval(f32 zoom) const { return minVolume + (1.f - minVolume) * curve.eval(zoom); }
};

// Woraus sich der Zielpegel eines Layers speist.
enum class AudioSource : u8 {
    Terrain,   // Anteil der sichtbaren Kacheln mit terrainMask
    Residents, // Summe der Einwohner sichtbarer Wohnhaeuser
    Buildings, // sichtbare Gebaeude aus `buildings` (Punktquelle mit Panning)
    Ships,     // sichtbare fahrende Schiffe (Punktquelle)
};

// Ein Layer = genau eine Loop-Stimme im Mixer.
struct AudioLayerDef {
    std::string id;
    std::string file; // relativ zu assets/audio
    AudioSource source = AudioSource::Terrain;
    u32 terrainMask = 0;             // Terrain: Bit = sim::Terrain
    std::vector<u16> buildings;      // Buildings: Def-Indizes
    bool requireWorking = true;      // Buildings: nur bei WorkStatus::Working zaehlen
    AudioCurve curve;
    f32 gain = 1.f;                  // fester Zusatzpegel des Layers
    f32 radius = 16.f;               // Punktquellen: Abstandsabfall in Kacheln
};

struct AudioDefs {
    bool valid = false; // false = audio.json fehlte oder war unbrauchbar; das Spiel laeuft dann stumm

    f32 volMaster = 0.85f;
    f32 volMusic = 0.5f;
    f32 volAmbience = 0.75f;
    f32 volSfx = 0.8f;

    std::vector<std::string> tracks; // relativ zu assets/audio
    f32 musicCrossfade = 6.f;
    f32 musicGapMin = 25.f;
    f32 musicGapMax = 70.f;
    f32 musicStartDelay = 5.f;

    f32 slewPerSecond = 1.4f;   // Pegelaenderung je Sekunde beim Ueberblenden
    f32 buildingMinZoom = 1.f;  // darunter schweigen die Gebaeude-Layer
    i32 sampleStride = 2;       // jede n-te sichtbare Kachel abtasten
    ZoomVolume zoomVolume;      // Gesamtpegel des Ambientes je Zoomstufe

    std::vector<AudioLayerDef> layers;

    std::string sfxBuild;
    std::string sfxDemolish;
    std::string sfxError;
    std::string sfxLevelUp;

    int layerIndex(std::string_view id) const;
};

} // namespace neuland::data
