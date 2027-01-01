#include "audio/device.h"

#include "core/log.h"

#include <SDL3/SDL.h>

#include <algorithm>

namespace neuland::audio {

bool Device::init() {
    if (dev_ != 0) return true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        log::warn("audio: SDL_INIT_AUDIO fehlgeschlagen: {}", SDL_GetError());
        return false;
    }
    // Wunschformat; SDL rechnet die Quellen ohnehin um, das Geraet darf davon abweichen.
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    spec.freq = 48000;
    dev_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (dev_ == 0) {
        log::warn("audio: kein Ausgabegeraet ({}), das Spiel laeuft stumm", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    SDL_AudioSpec got{};
    int frames = 0;
    if (SDL_GetAudioDeviceFormat(dev_, &got, &frames))
        log::info("audio: Geraet {} Hz, {} Kanaele, {} Frames Puffer", got.freq, got.channels, frames);
    return true;
}

void Device::shutdown() {
    for (VoiceSlot& v : voices_)
        if (v.stream) SDL_DestroyAudioStream(v.stream);
    voices_.clear();
    if (dev_ != 0) {
        SDL_CloseAudioDevice(dev_);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    dev_ = 0;
}

void Device::setMasterGain(f32 g) {
    if (dev_ != 0) SDL_SetAudioDeviceGain(dev_, std::clamp(g, 0.f, 1.f));
}

void Device::setPaused(bool paused) {
    if (dev_ == 0) return;
    if (paused) SDL_PauseAudioDevice(dev_);
    else SDL_ResumeAudioDevice(dev_);
}

u32 Device::openVoice(i32 rate, i32 channels) {
    if (dev_ == 0 || rate <= 0 || channels <= 0) return kInvalidVoice;
    SDL_AudioSpec src{};
    src.format = SDL_AUDIO_F32;
    src.channels = channels;
    src.freq = rate;
    SDL_AudioStream* s = SDL_CreateAudioStream(&src, nullptr); // nullptr = Geraeteformat
    if (!s) {
        log::warn("audio: SDL_CreateAudioStream fehlgeschlagen: {}", SDL_GetError());
        return kInvalidVoice;
    }
    if (!SDL_BindAudioStream(dev_, s)) {
        log::warn("audio: SDL_BindAudioStream fehlgeschlagen: {}", SDL_GetError());
        SDL_DestroyAudioStream(s);
        return kInvalidVoice;
    }
    SDL_SetAudioStreamGain(s, 0.f); // Stimmen starten stumm und werden eingeblendet
    voices_.push_back({s, rate, channels});
    return static_cast<u32>(voices_.size() - 1);
}

const Device::VoiceSlot* Device::slot(u32 voice) const {
    if (voice >= voices_.size() || !voices_[voice].stream) return nullptr;
    return &voices_[voice];
}

void Device::setVoiceGain(u32 voice, f32 g) {
    if (const VoiceSlot* v = slot(voice)) SDL_SetAudioStreamGain(v->stream, std::clamp(g, 0.f, 1.f));
}

void Device::setVoiceFormat(u32 voice, i32 rate, i32 channels) {
    if (voice >= voices_.size() || !voices_[voice].stream) return;
    VoiceSlot& v = voices_[voice];
    if (v.rate == rate && v.channels == channels) return;
    SDL_AudioSpec src{};
    src.format = SDL_AUDIO_F32;
    src.channels = channels;
    src.freq = rate;
    if (SDL_SetAudioStreamFormat(v.stream, &src, nullptr)) {
        v.rate = rate;
        v.channels = channels;
    }
}

usize Device::voiceQueuedFrames(u32 voice) const {
    const VoiceSlot* v = slot(voice);
    if (!v) return 0;
    const int bytes = SDL_GetAudioStreamQueued(v->stream);
    if (bytes <= 0) return 0;
    return static_cast<usize>(bytes) / (sizeof(f32) * static_cast<usize>(v->channels));
}

void Device::pushVoice(u32 voice, const f32* samples, usize count) {
    const VoiceSlot* v = slot(voice);
    if (!v || !samples || count == 0) return;
    SDL_PutAudioStreamData(v->stream, samples, static_cast<int>(count * sizeof(f32)));
}

void Device::clearVoice(u32 voice) {
    if (const VoiceSlot* v = slot(voice)) SDL_ClearAudioStream(v->stream);
}

} // namespace neuland::audio
