#include "gfx/sprite_library.h"

#include "core/hash.h"
#include "core/log.h"
#include "platform/paths.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>

namespace fs = std::filesystem;

namespace anno::gfx {

namespace {
bool readAll(const std::string& path, std::vector<u8>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const auto size = f.tellg();
    out.resize(static_cast<usize>(size));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(out.data()), size);
    return f.good();
}
} // namespace

bool SpriteLibrary::init(SDL_GPUDevice* dev, RasterWorker* worker, const std::string& svgRoot) {
    dev_ = dev;
    worker_ = worker;

    std::error_code ec;
    for (fs::recursive_directory_iterator it(svgRoot, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file() || it->path().extension() != ".svg") continue;
        const std::string rel = fs::relative(it->path(), svgRoot, ec).replace_extension().generic_string();
        std::vector<u8> bytes;
        if (!readAll(it->path().string(), bytes)) continue;
        const auto id = static_cast<SpriteId>(names_.size());
        names_.push_back(rel);
        files_.push_back(it->path().generic_string());
        fileHash_.push_back(fnv1a(bytes.data(), bytes.size()));
        byName_[rel] = id;
    }
    stats_.sprites = static_cast<u32>(names_.size());
    log::info("sprites: {} SVGs unter {}", names_.size(), svgRoot);
    return !names_.empty();
}

void SpriteLibrary::shutdown() {
    for (Level& l : levels_) l.atlas.shutdown();
    levels_.clear();
    lastLevel_ = 0;
}

SpriteId SpriteLibrary::find(std::string_view name) const {
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? kInvalidSprite : it->second;
}

RotatedSprite SpriteLibrary::findRotated(std::string_view name) const {
    RotatedSprite out;
    out.id[0] = find(name);
    if (!out.valid()) return out;
    for (int k = 1; k < 4; ++k) {
        const SpriteId v = find(std::string(name) + "_r" + std::to_string(k));
        if (v != kInvalidSprite) {
            out.id[k] = v;
        } else { // Rueckfall: 180 Grad = Basis, 90/270 Grad = Basis gespiegelt (iso.h, Konventionsblock)
            out.id[k] = out.id[0];
            out.mirror[k] = (k & 1) != 0;
        }
    }
    return out;
}

SpriteLibrary::Level& SpriteLibrary::level(f32 scale) {
    const u32 key = static_cast<u32>(std::lround(scale * 256.f));
    // Merker auf die zuletzt getroffene Stufe: get() wird je Frame zehntausendfach mit demselben scale
    // gerufen, und die Linearsuche laeuft ueber grosse Level-Objekte (Atlas + Regionenliste) — also
    // ueber lauter Cache-Misses. Index, nicht Zeiger: emplace_back kann levels_ umziehen.
    if (lastLevel_ < levels_.size() && levels_[lastLevel_].key == key) return levels_[lastLevel_];
    if (Level* l = levelByKey(key)) {
        lastLevel_ = static_cast<usize>(l - levels_.data());
        return *l;
    }
    Level& l = levels_.emplace_back();
    l.key = key;
    l.scale = static_cast<f32>(key) / 256.f;
    // Regionen und Zustand immer anlegen, auch wenn der Atlas gleich scheitert: get() indiziert blind hinein,
    // und eine Stufe ohne diese Listen waere ein Puffer-Ueberlauf statt einer fehlenden Grafik.
    l.regions.resize(names_.size());
    l.state.assign(names_.size(), kMissing);
    lastLevel_ = levels_.size() - 1;
    stats_.levels = static_cast<u32>(levels_.size());
    // Seit Devlog 046 stehen acht Stufen gleichzeitig; geht dem Treiber der Speicher aus, scheitert hier die
    // Textur. Dann einmal laut sagen und keine weitere Stufe mehr versuchen — sonst kaeme je Stufe 145-mal
    // "nicht gerastert" aus integrate(), und der eigentliche Grund ginge darin unter. Gezeichnet wird dann
    // eben nichts: der Batch verwirft ungueltige Regionen ohnehin.
    if (atlasFull_) {
        log::warn("sprites: Stufe {:.4f} bleibt ohne Atlas (Speicher aus)", l.scale);
        return l;
    }
    // Padding 4 statt der Vorgabe 2: die Auswahl-Kontur (gfx/sprite_batch.h kFlagOutline) tastet bis
    // kOutlineRadius Texel *ausserhalb* der Region ab. Zwischen zwei Sprites liegen 2*padding Texel, die
    // Bedingung ist also padding >= kOutlineRadius — 4 laesst Luft, ohne dass die Seite spuerbar voller wird.
    if (!l.atlas.init(dev_, 4096, 4)) {
        atlasFull_ = true;
        log::error("sprites: Atlas-Seite fuer Stufe {:.4f} konnte nicht angelegt werden — keine weiteren Stufen", l.scale);
    }
    log::info("sprites: neue Scale-Stufe {:.4f}", l.scale);
    return l;
}

SpriteLibrary::Level* SpriteLibrary::levelByKey(u32 key) {
    for (Level& l : levels_)
        if (l.key == key) return &l;
    return nullptr;
}

const SpriteLibrary::Level* SpriteLibrary::levelByKey(u32 key) const {
    for (const Level& l : levels_)
        if (l.key == key) return &l;
    return nullptr;
}

std::string SpriteLibrary::cacheFile(SpriteId id, u32 key) const {
    return paths::cache(std::format("atlas/{:016x}_{}.bin", fileHash_[id], key));
}

void SpriteLibrary::request(Level& l, SpriteId id, bool urgent) {
    if (l.regions[id].valid() || l.state[id] != kMissing || !worker_) return;
    l.state[id] = kRequested;
    worker_->submit(RasterJob{id, l.key, l.scale, files_[id], cacheFile(id, l.key), urgent});
}

const SpriteRegion& SpriteLibrary::get(SpriteId id, f32 scale) {
    if (id >= names_.size()) return invalid_;
    Level& l = level(scale);
    SpriteRegion& r = l.regions[id];
    if (r.valid()) return r;
    request(l, id, true); // sichtbar gebraucht: vor allen Hintergrund-Jobs
    return invalid_;
}

// Fertige Bitmaps in die Atlanten packen. Zwei Regeln bestimmen, *wann* und *in welcher Reihenfolge* — und
// beide zusammen entscheiden ueber die Zahl der 4096er-Seiten, also ueber 16 MB CPU + 64 MB GPU je Stueck:
//
//  (1) **Eine Stufe wird erst gepackt, wenn sie vollstaendig ist.** SpriteAtlas::packInto ist ein
//      Shelf-First-Fit: die Regalhoehe legt das *erste* Sprite fest, und wer weniger als zwei Drittel davon
//      misst, wird abgelehnt und eroeffnet ein neues Regal. Absteigende Hoehe ist die klassische
//      Gegenmassnahme (FFDH) — aber sie wirkt nur, wenn sie die *ganze* Stufe ordnet. Gemessen: stapelweise
//      gepackt braucht die oberste Zoomstufe eine zweite Seite (9 statt 8 Seiten, 576 statt 512 MB).
//  (2) **Das Byte-Budget verteilt eine fertig sortierte Stufe ueber mehrere Frames.** Das ist gefahrlos,
//      weil die Packdichte an der *Reihenfolge* der add()-Aufrufe haengt, nicht daran, wie viele davon in
//      einem Frame passieren: die Sortierung ist stabil, der naechste Frame setzt sie einfach fort.
//
// Ausnahmen von (1): Ergebnisse der gerade *gezeigten* Stufe werden sofort gepackt. Zoomt jemand auf eine
// Stufe, die noch nicht durch ist, zaehlt Sichtbarkeit mehr als Packdichte. Ebenso sofort gepackt werden
// Stufen, die nie vorgewaermt wurden (z. B. die HUD-Skala nach einem Regler-Wechsel): sie werden nie
// vollstaendig.
void SpriteLibrary::integrate(f32 urgentScale, usize maxBytes) {
    if (!worker_) return;
    worker_->drain(pending_); // haengt an: was letztes Mal das Budget sprengte, steht noch vorn
    if (pending_.empty()) return;
    const u32 urgentKey = static_cast<u32>(std::lround(urgentScale * 256.f));

    for (Level& l : levels_) l.waiting = 0;
    for (const RasterResult& r : pending_)
        if (Level* l = levelByKey(r.key)) ++l->waiting;
    // Packbar: die gezeigte Stufe (sofort), eine nie vorgewaermte Stufe (sofort, s. u.) oder eine Stufe, der
    // nach diesem Stapel nichts mehr fehlt.
    //
    // Regel (1) setzt voraus, dass die Stufe *irgendwann* vollstaendig wird — das tut nur eine vorgewaermte.
    // Eine Stufe, die nur per get() einzelne Sprites anfordert, wird es nie: typisch die HUD-Skala nach einem
    // Regler-Wechsel zur Laufzeit (175 % liegt auf keiner Zoomstufe, und das HUD fordert nur seine Handvoll
    // Sprites an). Ohne diese Ausnahme blieben deren Ergebnisse fuer immer in pending_, und Panels wie Icons
    // fehlten bis zum Neustart. Packdichte spielt bei so wenigen Sprites keine Rolle.
    const auto packable = [&](const RasterResult& r) {
        if (r.key == urgentKey) return true;
        const Level* l = levelByKey(r.key);
        if (!l) return false;
        return !l->prewarmQueued || l->packed + l->waiting == static_cast<u32>(l->regions.size());
    };
    const auto mid = std::stable_partition(pending_.begin(), pending_.end(), packable);
    std::sort(pending_.begin(), mid, [urgentKey](const RasterResult& a, const RasterResult& b) {
        if ((a.key == urgentKey) != (b.key == urgentKey)) return a.key == urgentKey;
        if (a.key != b.key) return a.key < b.key;              // Stufe fuer Stufe, nicht durcheinander
        if (a.bmp.height != b.bmp.height) return a.bmp.height > b.bmp.height; // FFDH
        return a.id < b.id;                                    // eindeutig, unabhaengig vom Scheduling
    });

    const usize ready = static_cast<usize>(mid - pending_.begin());
    const usize n = budgetCount(std::span<const RasterResult>(pending_.data(), ready), maxBytes);
    for (usize i = 0; i < n; ++i) {
        RasterResult& res = pending_[i];
        Level* l = levelByKey(res.key);
        if (!l || res.id >= l->regions.size()) continue; // Stufen werden nie entfernt; nur zur Sicherheit
        if (l->regions[res.id].valid()) continue;         // Duplikat (kann per state nicht vorkommen)
        ++l->packed;
        if (!res.ok || !l->atlas.add(res.bmp, l->regions[res.id])) {
            l->state[res.id] = kFailed; // nicht jeden Frame erneut versuchen
            ++stats_.failed;
            log::warn("sprites: {} @ {:.4f} nicht gerastert", names_[res.id], l->scale);
            continue;
        }
        l->state[res.id] = kMissing; // Region ist jetzt gueltig, der Zustand ist damit ohne Belang
        if (res.fromCache) ++stats_.cacheHits;
        else ++stats_.rasterized;
    }
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(n));
}

void SpriteLibrary::flush(SDL_GPUCommandBuffer* cmd) {
    for (Level& l : levels_) l.atlas.flush(cmd);
}

void SpriteLibrary::prewarm(f32 scale) {
    Level& l = level(scale);
    if (l.prewarmQueued) return;
    for (SpriteId id = 0; id < names_.size(); ++id) request(l, id, false);
    l.prewarmQueued = true; // Regionen werden nur gueltig, nie ungueltig: einmal einreihen reicht
}

void SpriteLibrary::warmBlocking(f32 scale) {
    Level& l = level(scale);
    for (SpriteId id = 0; id < names_.size(); ++id) request(l, id, true);
    l.prewarmQueued = true;
    if (worker_) worker_->waitIdle();
    integrate(scale, 0); // ohne Deckel: diese Stufe muss stehen, bevor der erste Frame gezeichnet wird
}

u8 SpriteLibrary::alphaAt(SpriteId id, f32 scale, u32 px, u32 py) {
    if (id >= names_.size()) return 0;
    Level& l = level(scale);
    return l.atlas.alphaAt(l.regions[id], px, py);
}

u32 SpriteLibrary::atlasPageSize(f32 scale) { return level(scale).atlas.pageSize(); }

u32 SpriteLibrary::pageCount(f32 scale) { return level(scale).atlas.pageCount(); }

u32 SpriteLibrary::pageCountTotal() const {
    u32 n = 0;
    for (const Level& l : levels_) n += l.atlas.pageCount();
    return n;
}

usize SpriteLibrary::atlasCpuBytes() const {
    usize bytes = 0;
    for (const Level& l : levels_) bytes += static_cast<usize>(l.atlas.pageCount()) * l.atlas.cpuBytesPerPage();
    return bytes;
}

usize SpriteLibrary::atlasGpuBytes() const {
    usize bytes = 0;
    for (const Level& l : levels_) bytes += static_cast<usize>(l.atlas.pageCount()) * l.atlas.gpuBytesPerPage();
    return bytes;
}

bool SpriteLibrary::hasLevel(f32 scale) const { return levelByKey(static_cast<u32>(std::lround(scale * 256.f))) != nullptr; }

bool SpriteLibrary::prewarmDone() const {
    if (levels_.empty()) return false;
    for (const Level& l : levels_) {
        if (!l.prewarmQueued) continue; // Stufe existiert, wurde aber nie ganz angefordert
        for (usize i = 0; i < l.regions.size(); ++i)
            if (!l.regions[i].valid() && l.state[i] != kFailed) return false;
    }
    return true;
}

bool SpriteLibrary::dumpAtlas(f32 scale, u32 page, const std::string& pngPath) {
    return level(scale).atlas.dumpPage(page, pngPath);
}

} // namespace anno::gfx
