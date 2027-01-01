#pragma once
#include "audio/sound.h"
#include "core/types.h"

#include <vector>

struct SDL_AudioStream;

namespace neuland::audio {

// Ausgabegeraet plus die daran gebundenen Stimmen.
//
// Alle Stimmen sind eigene SDL_AudioStreams an einem Logical Device: SDL mischt sie
// selbst, rechnet die Samplerate um und regelt je Stimme den Pegel
// (SDL_SetAudioStreamGain). Deshalb gibt es hier keinen eigenen Mixer, keinen
// Callback und keinen Thread — nachgefuellt wird einmal pro Frame aus dem Main-Thread.
class Device {
public:
    bool init();
    void shutdown();
    bool ready() const { return dev_ != 0; }

    void setMasterGain(f32 g);
    void setPaused(bool paused); // keeps what is queued

    // Legt eine Stimme an (Quellformat f32, `channels` Kanaele, `rate` Hz) und bindet sie.
    // Rueckgabe: Handle, kInvalidVoice bei Fehler.
    static constexpr u32 kInvalidVoice = 0xFFFFFFFFu;
    u32 openVoice(i32 rate, i32 channels);

    void setVoiceGain(u32 voice, f32 g);
    // Quellformat einer Stimme umstellen (One-Shot-Pool: derselbe Stream spielt Clips
    // unterschiedlicher Rate). Verwirft nichts, was schon in der Warteschlange liegt.
    void setVoiceFormat(u32 voice, i32 rate, i32 channels);
    // Bereits gepufferte, noch nicht gespielte Frames dieser Stimme.
    usize voiceQueuedFrames(u32 voice) const;
    void pushVoice(u32 voice, const f32* samples, usize count);
    void clearVoice(u32 voice);

private:
    struct VoiceSlot {
        SDL_AudioStream* stream = nullptr;
        i32 rate = 0;
        i32 channels = 0;
    };

    const VoiceSlot* slot(u32 voice) const;

    u32 dev_ = 0;
    std::vector<VoiceSlot> voices_;
};

} // namespace neuland::audio
