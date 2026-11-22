#include "audio/sound.h"

#include "core/log.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>
#undef STB_VORBIS_HEADER_ONLY
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace neuland::audio {

bool loadSound(const std::string& file, Sound& out) {
    out = {};
    int channels = 0;
    int rate = 0;
    short* pcm = nullptr;
    const int frames = stb_vorbis_decode_filename(file.c_str(), &channels, &rate, &pcm);
    if (frames <= 0 || !pcm) {
        if (pcm) free(pcm);
        log::warn("audio: {} nicht ladbar", file);
        return false;
    }
    out.rate = rate;
    out.channels = channels;
    out.samples.resize(static_cast<usize>(frames) * static_cast<usize>(channels));
    for (usize i = 0; i < out.samples.size(); ++i) out.samples[i] = static_cast<f32>(pcm[i]) / 32768.f;
    free(pcm);
    return true;
}

bool MusicStream::open(const std::string& file) {
    close();
    int err = 0;
    v_ = stb_vorbis_open_filename(file.c_str(), &err, nullptr);
    if (!v_) {
        log::warn("audio: {} nicht als Stream oeffenbar (stb_vorbis {})", file, err);
        return false;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(v_);
    rate_ = static_cast<i32>(info.sample_rate);
    channels_ = info.channels;
    duration_ = stb_vorbis_stream_length_in_seconds(v_);
    read_ = 0;
    log::info("audio: Titel {} — {} Hz, {} Kanaele, {:.1f} s", file, rate_, channels_, duration_);
    return true;
}

void MusicStream::close() {
    if (v_) stb_vorbis_close(v_);
    v_ = nullptr;
    rate_ = 0;
    channels_ = 0;
    duration_ = 0.f;
    read_ = 0;
}

usize MusicStream::read(f32* dst, usize frames) {
    if (!v_ || frames == 0) return 0;
    const int got = stb_vorbis_get_samples_float_interleaved(v_, channels_, dst, static_cast<int>(frames) * channels_);
    if (got <= 0) return 0;
    read_ += static_cast<u64>(got);
    return static_cast<usize>(got);
}

} // namespace neuland::audio
