#pragma once
#include "audio/device.h"
#include "audio/sound.h"
#include "audio/soundscape.h"
#include "core/types.h"
#include "data/audio_defs.h"

#include <memory>
#include <string>
#include <vector>

namespace neuland::audio {

// Vom Spiel einstellbare Pegel (0..1). Werden in settings.json gesichert.
struct Volumes {
    f32 master = 0.85f;
    f32 music = 0.5f;
    f32 ambience = 0.75f;
    f32 sfx = 0.8f;
};

// Kurze Ereignisklaenge (assets/defs/audio.json, Abschnitt "sfx").
enum class Cue : u8 { Build, Demolish, Error, LevelUp, Count };

// Musik + Ambiente. Haelt keinen Weltzustand: update() bekommt den Blick, alles
// andere kommt aus den Defs. Fehlt eine Datei oder das Ausgabegeraet, bleibt das
// System stumm und das Spiel laeuft unveraendert weiter.
class AudioSystem {
public:
    // `assetDir` ist der Ordner assets/audio. Liefert false, wenn kein Ton moeglich ist —
    // das ist kein Fehler fuer den Aufrufer.
    bool init(const std::string& assetDir, const data::AudioDefs& defs, const Volumes& vol);
    void shutdown();
    bool ready() const { return dev_.ready() && defs_ != nullptr; }

    // Einmal pro Frame mit der Echtzeit-dt. `view` beschreibt, was der Spieler sieht.
    void update(const sim::World& w, sim::BuildingDefs bd, const ListenerView& view, f32 dt);

    void play(Cue cue);
    void setPaused(bool paused) { dev_.setPaused(paused); }

    const Volumes& volumes() const { return vol_; }
    void setVolumes(const Volumes& v);

    // Nur fuer das Debug-Panel: aktuelle Pegel der Ambiente-Layer.
    const Mix& mix() const { return cur_; }
    const data::AudioDefs* defs() const { return defs_; }

private:
    // Eine laufende Ambiente-Schleife.
    struct Loop {
        Sound sound;
        u32 voice = Device::kInvalidVoice;
        usize cursor = 0; // Frame-Position in sound
        f32 pan = 0.f;    // zuletzt eingemischtes Panorama
        bool active = false;
    };

    // Ein Musiktitel in der Wiedergabe (zwei davon fuer die Ueberblendung).
    struct MusicVoice {
        MusicStream stream;
        u32 voice = Device::kInvalidVoice;
        f32 gain = 0.f;
        bool fadingOut = false;
        bool playing = false;
        bool eof = false; // Datei ganz gelesen (der Rest liegt noch in der Warteschlange)
    };

    void updateAmbience();
    void updateMusic(f32 dt);
    void startNextTrack();
    void feedLoop(Loop& l);
    void feedMusic(MusicVoice& m);
    usize nextTrackIndex();
    f32 nextGap();

    Device dev_;
    const data::AudioDefs* defs_ = nullptr;
    std::string dir_;
    Volumes vol_;

    std::vector<Loop> loops_; // Index = Layer-Index in defs_->layers
    Mix target_;
    Mix cur_;

    MusicVoice music_[2];
    int active_ = 0;          // Index in music_, der gerade (an)laeuft
    f32 gapLeft_ = 0.f;       // Pause bis zum naechsten Titel; laeuft nur, wenn nichts spielt
    usize lastTrack_ = 0;
    u64 rng_ = 0;             // eigener RNG, NIE core/rng.h — die Sim bleibt unberuehrt

    Sound cues_[static_cast<usize>(Cue::Count)];
    std::vector<u32> cueVoices_; // kleiner Pool, reihum vergeben
    usize nextCue_ = 0;

    std::vector<f32> scratch_;
};

} // namespace neuland::audio
