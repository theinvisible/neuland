#include "audio/audio.h"

#include "core/log.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace neuland::audio {

namespace {

// Wie weit im Voraus jede Stimme gefuellt wird. Reichlich Reserve gegen Frame-Aussetzer,
// aber kurz genug, dass Pegel- und Panorama-Wechsel nicht hoerbar nachhinken.
constexpr f32 kBufferSeconds = 0.5f;
constexpr usize kCueVoices = 6;

// Gleichleistungs-Panorama: bei pan = 0 stehen beide Seiten auf 1/sqrt(2), die Summe
// bleibt ueber den ganzen Schwenk gleich laut.
void panGains(f32 pan, f32& l, f32& r) {
    const f32 a = (std::clamp(pan, -1.f, 1.f) + 1.f) * 0.25f * 3.14159265f; // 0..pi/2
    l = std::cos(a);
    r = std::sin(a);
}

u64 splitmix(u64& s) {
    u64 z = (s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

} // namespace

bool AudioSystem::init(const std::string& assetDir, const data::AudioDefs& defs, const Volumes& vol) {
    dir_ = assetDir;
    vol_ = vol;
    if (!defs.valid) {
        log::info("audio: keine gueltige audio.json, Ton bleibt aus");
        return false;
    }
    if (!dev_.init()) return false;
    defs_ = &defs;
    rng_ = static_cast<u64>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1ull;

    // Ambiente-Schleifen laden. Eine fehlende Datei schaltet nur ihren Layer ab.
    loops_.resize(defs.layers.size());
    usize loaded = 0;
    for (usize i = 0; i < defs.layers.size(); ++i) {
        Loop& l = loops_[i];
        if (!loadSound(dir_ + "/" + defs.layers[i].file, l.sound)) continue;
        // Immer stereo ausgeben: nur so laesst sich eine Mono-Punktquelle schwenken.
        l.voice = dev_.openVoice(l.sound.rate, 2);
        l.active = l.voice != Device::kInvalidVoice;
        if (l.active) ++loaded;
    }

    for (usize i = 0; i < kCueVoices; ++i) {
        const u32 v = dev_.openVoice(22050, 1);
        if (v != Device::kInvalidVoice) cueVoices_.push_back(v);
    }
    const std::string cueFiles[] = {defs.sfxBuild, defs.sfxDemolish, defs.sfxError, defs.sfxLevelUp};
    for (usize i = 0; i < static_cast<usize>(Cue::Count); ++i)
        if (!cueFiles[i].empty()) loadSound(dir_ + "/" + cueFiles[i], cues_[i]);

    for (MusicVoice& m : music_) m.voice = Device::kInvalidVoice;
    gapLeft_ = defs.musicStartDelay;
    lastTrack_ = defs.tracks.size(); // erster Titel darf jeder sein

    dev_.setMasterGain(vol_.master);
    log::info("audio: {} von {} Ambiente-Layern geladen, {} Titel", loaded, defs.layers.size(), defs.tracks.size());
    return true;
}

void AudioSystem::shutdown() {
    for (MusicVoice& m : music_) m.stream.close();
    loops_.clear();
    cueVoices_.clear();
    dev_.shutdown();
    defs_ = nullptr;
}

void AudioSystem::setVolumes(const Volumes& v) {
    vol_ = v;
    dev_.setMasterGain(vol_.master);
}

void AudioSystem::update(const sim::World& w, sim::BuildingDefs bd, const ListenerView& view, f32 dt) {
    if (!ready()) return;
    evaluate(w, bd, *defs_, view, target_);
    slew(cur_, target_, defs_->slewPerSecond, dt);
    updateAmbience();
    updateMusic(dt);
}

void AudioSystem::updateAmbience() {
    for (usize i = 0; i < loops_.size() && i < cur_.count; ++i) {
        Loop& l = loops_[i];
        if (!l.active) continue;
        const f32 gain = cur_.gain[i] * vol_.ambience;
        dev_.setVoiceGain(l.voice, gain);
        if (gain <= 0.0005f) {
            // Stumm: nichts nachschieben. Der Cursor bleibt stehen, die Schleife setzt
            // beim naechsten Einblenden dort fort, wo sie aufgehoert hat.
            continue;
        }
        l.pan = cur_.pan[i];
        feedLoop(l);
    }
}

void AudioSystem::feedLoop(Loop& l) {
    const usize want = static_cast<usize>(static_cast<f32>(l.sound.rate) * kBufferSeconds);
    usize queued = dev_.voiceQueuedFrames(l.voice);
    if (queued >= want) return;

    f32 gl = 1.f, gr = 1.f;
    panGains(l.pan, gl, gr);
    const usize total = l.sound.frames();
    if (total == 0) return;
    const i32 ch = l.sound.channels;

    while (queued < want) {
        const usize chunk = std::min(total - l.cursor, want - queued);
        scratch_.resize(chunk * 2);
        const f32* src = l.sound.samples.data() + l.cursor * static_cast<usize>(ch);
        if (ch == 1) {
            for (usize i = 0; i < chunk; ++i) {
                scratch_[i * 2 + 0] = src[i] * gl;
                scratch_[i * 2 + 1] = src[i] * gr;
            }
        } else {
            // Stereo-Betten werden nicht geschwenkt, nur durchgereicht.
            for (usize i = 0; i < chunk; ++i) {
                scratch_[i * 2 + 0] = src[i * static_cast<usize>(ch) + 0];
                scratch_[i * 2 + 1] = src[i * static_cast<usize>(ch) + 1];
            }
        }
        dev_.pushVoice(l.voice, scratch_.data(), scratch_.size());
        queued += chunk;
        l.cursor += chunk;
        if (l.cursor >= total) l.cursor = 0; // nahtlos: die Dateien sind loop-gefaltet
    }
}

usize AudioSystem::nextTrackIndex() {
    const usize n = defs_->tracks.size();
    if (n <= 1) return 0;
    // Zufaellig, aber nie zweimal derselbe Titel hintereinander.
    usize idx = static_cast<usize>(splitmix(rng_) % (n - 1));
    if (lastTrack_ < n && idx >= lastTrack_) ++idx;
    return idx;
}

void AudioSystem::startNextTrack() {
    if (defs_->tracks.empty()) return;
    const int next = active_ ^ 1;
    MusicVoice& m = music_[next];
    m.stream.close();
    const usize idx = nextTrackIndex();
    if (!m.stream.open(dir_ + "/" + defs_->tracks[idx])) {
        gapLeft_ = defs_->musicGapMin; // Datei kaputt: spaeter erneut versuchen
        return;
    }
    lastTrack_ = idx;
    if (m.voice == Device::kInvalidVoice) m.voice = dev_.openVoice(m.stream.rate(), m.stream.channels());
    else dev_.setVoiceFormat(m.voice, m.stream.rate(), m.stream.channels());
    if (m.voice == Device::kInvalidVoice) {
        gapLeft_ = defs_->musicGapMin;
        return;
    }
    dev_.clearVoice(m.voice);
    m.gain = 0.f;
    m.playing = true;
    m.fadingOut = false;
    m.eof = false;
    music_[active_].fadingOut = music_[active_].playing; // laeuft noch einer, blendet er jetzt ab
    active_ = next;
    gapLeft_ = nextGap(); // gilt erst, wenn dieser Titel durch ist (updateMusic zaehlt nur dann herunter)
}

// Pause zwischen zwei Titeln, in [gapMin, gapMax].
f32 AudioSystem::nextGap() {
    const f32 span = std::max(0.f, defs_->musicGapMax - defs_->musicGapMin);
    return defs_->musicGapMin + (span > 0.f ? static_cast<f32>(splitmix(rng_) % 1000u) / 1000.f * span : 0.f);
}

void AudioSystem::feedMusic(MusicVoice& m) {
    if (!m.stream.isOpen()) return;
    const usize want = static_cast<usize>(static_cast<f32>(m.stream.rate()) * kBufferSeconds);
    usize queued = dev_.voiceQueuedFrames(m.voice);
    const i32 ch = m.stream.channels();
    while (queued < want) {
        const usize chunk = std::min<usize>(want - queued, 8192);
        scratch_.resize(chunk * static_cast<usize>(ch));
        const usize got = m.stream.read(scratch_.data(), chunk);
        if (got == 0) { // Dateiende; updateMusic blendet aus, sobald die Warteschlange leer ist
            m.eof = true;
            break;
        }
        dev_.pushVoice(m.voice, scratch_.data(), got * static_cast<usize>(ch));
        queued += got;
    }
}

void AudioSystem::updateMusic(f32 dt) {
    if (defs_->tracks.empty()) return;
    const f32 xfade = std::max(0.5f, defs_->musicCrossfade);
    const f32 step = dt / xfade;

    bool anyPlaying = false;
    for (MusicVoice& m : music_) {
        if (!m.playing) continue;
        feedMusic(m);
        // Ausblenden, sobald die Datei durch ist, der Titel in seine letzten xfade Sekunden
        // laeuft (nur wenn die Laenge bekannt ist) oder ein neuer ihn ueberblendet.
        const f32 left = m.stream.duration() - m.stream.position();
        const bool nearEnd = m.stream.duration() > 0.f && left <= xfade;
        const bool ending = m.fadingOut || m.eof || nearEnd || !m.stream.isOpen();
        m.gain = ending ? std::max(0.f, m.gain - step) : std::min(1.f, m.gain + step);
        // Fertig, wenn ausgeblendet oder die Warteschlange nach dem Dateiende leergelaufen ist.
        if ((ending && m.gain <= 0.f) || (m.eof && dev_.voiceQueuedFrames(m.voice) == 0)) {
            m.playing = false;
            m.fadingOut = false;
            m.eof = false;
            m.stream.close();
            dev_.clearVoice(m.voice);
            dev_.setVoiceGain(m.voice, 0.f);
            continue;
        }
        anyPlaying = true;
        dev_.setVoiceGain(m.voice, m.gain * vol_.music);
    }

    // Der naechste Titel haengt am Ende des vorigen, nicht an einer aus der Dateilaenge
    // gerechneten Uhr: meldet ein Dekoder die Laenge nicht (duration() == 0), liefen sonst
    // mehrere Titel versetzt uebereinander.
    if (anyPlaying) return;
    gapLeft_ -= dt;
    if (gapLeft_ <= 0.f) startNextTrack();
}

void AudioSystem::play(Cue cue) {
    if (!ready() || cueVoices_.empty()) return;
    const Sound& s = cues_[static_cast<usize>(cue)];
    if (!s.valid()) return;
    const u32 voice = cueVoices_[nextCue_];
    nextCue_ = (nextCue_ + 1) % cueVoices_.size();
    dev_.setVoiceFormat(voice, s.rate, s.channels);
    dev_.clearVoice(voice); // der Pool ist rundlaufend; ein noch klingender Rest wird verworfen
    dev_.setVoiceGain(voice, vol_.sfx);
    dev_.pushVoice(voice, s.samples.data(), s.samples.size());
}

} // namespace neuland::audio
