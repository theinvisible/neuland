#pragma once
#include "core/types.h"

#include <string>
#include <vector>

struct stb_vorbis;

// OGG-Vorbis lesen. Kurze Clips (Ambiente-Schleifen, One-Shots) werden komplett
// dekodiert, Musik wird gestreamt — ein 2:30-Track waere als f32 rund 35 MB.
namespace neuland::audio {

// Vollstaendig dekodierter Clip, interleaved f32.
struct Sound {
    i32 rate = 0;
    i32 channels = 0;
    std::vector<f32> samples;

    usize frames() const { return channels > 0 ? samples.size() / static_cast<usize>(channels) : 0; }
    bool valid() const { return rate > 0 && channels > 0 && !samples.empty(); }
};

// Laedt eine OGG-Datei komplett. false + Logeintrag bei Fehler.
bool loadSound(const std::string& file, Sound& out);

// Gestreamter Track. Nicht kopierbar, gibt den Dekoder im Destruktor frei.
class MusicStream {
public:
    MusicStream() = default;
    ~MusicStream() { close(); }
    MusicStream(const MusicStream&) = delete;
    MusicStream& operator=(const MusicStream&) = delete;

    bool open(const std::string& file);
    void close();
    bool isOpen() const { return v_ != nullptr; }

    i32 rate() const { return rate_; }
    i32 channels() const { return channels_; }
    // Gesamtlaenge in Sekunden (0, wenn unbekannt) — der Musikplayer plant damit die Ueberblendung.
    f32 duration() const { return duration_; }
    // Bisher gelesene Position in Sekunden.
    f32 position() const { return rate_ > 0 ? static_cast<f32>(read_) / static_cast<f32>(rate_) : 0.f; }

    // Liest bis zu `frames` Frames interleaved nach dst. Rueckgabe: tatsaechlich gelesene Frames
    // (0 = Dateiende). dst muss frames * channels() Werte fassen.
    usize read(f32* dst, usize frames);

private:
    stb_vorbis* v_ = nullptr;
    i32 rate_ = 0;
    i32 channels_ = 0;
    f32 duration_ = 0.f;
    u64 read_ = 0;
};

} // namespace neuland::audio
