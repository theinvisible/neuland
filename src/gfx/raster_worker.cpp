#include "gfx/raster_worker.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>

namespace neuland::gfx {

namespace {
constexpr u32 kCacheMagic = 0x53564741; // "AGVS"
struct CacheHeader {
    u32 magic;
    u32 width;
    u32 height;
    u32 reserved;
};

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

bool loadCachedBitmap(const std::string& file, Bitmap& out) {
    std::vector<u8> bytes;
    if (!readAll(file, bytes) || bytes.size() < sizeof(CacheHeader)) return false;
    CacheHeader h{};
    std::memcpy(&h, bytes.data(), sizeof h);
    if (h.magic != kCacheMagic) return false;
    const usize expect = static_cast<usize>(h.width) * h.height * 4;
    if (bytes.size() != sizeof(CacheHeader) + expect) return false;
    out.width = h.width;
    out.height = h.height;
    out.pixels.assign(bytes.begin() + sizeof(CacheHeader), bytes.end());
    return true;
}

// Direkt in die Zieldatei, ohne Temp+Rename — obwohl seit Devlog 046 mehrere Threads schreiben. Beides
// gemessen: ueber eine Temp-Datei kostet ein kalter Start ~0,3 s mehr (1160 zusaetzliche Dateianlagen und
// Umbenennungen, +30 %), und der Schutz waere umsonst:
//  - Ein abgebrochener Lauf hinterlaesst eine Datei falscher Laenge. loadCachedBitmap prueft die Laenge
//    exakt, lehnt sie ab, und der Job rastert neu und ueberschreibt — selbstheilend.
//  - Zwei Schreiber treffen denselben Pfad nur bei *inhaltsgleichen* SVGs (der Schluessel ist der Hash des
//    Dateiinhalts plus die Stufe). Dann schreiben beide dieselben Bytes; verschraenkt sich das, kommt
//    wieder derselbe Inhalt heraus.
void storeCachedBitmap(const std::string& file, const Bitmap& bmp) {
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    if (!f) return;
    const CacheHeader h{kCacheMagic, bmp.width, bmp.height, 0};
    f.write(reinterpret_cast<const char*>(&h), sizeof h);
    f.write(reinterpret_cast<const char*>(bmp.pixels.data()), static_cast<std::streamsize>(bmp.pixels.size()));
}

usize budgetCount(std::span<const RasterResult> pending, usize maxBytes) {
    if (maxBytes == 0) return pending.size();
    usize bytes = 0, n = 0;
    for (const RasterResult& r : pending) {
        bytes += r.bmp.pixels.size();
        ++n;
        if (bytes >= maxBytes) break;
    }
    return n;
}

// --- Aufbau -------------------------------------------------------------------------------------

int RasterWorker::defaultThreads() {
    const unsigned hw = std::thread::hardware_concurrency();
    if (hw <= 1) return 1;
    // Gemessen (Devlog 046, kalter Cache, 1160 Jobs): 1 Thread 0,72 s, 2 -> 0,56 s, 4 -> 0,53 s, 8 -> 0,57 s,
    // 15 -> 0,59 s. Oberhalb von vier bringt es nichts mehr — der Rest haengt am Schreiben des Disk-Caches
    // und am Einpacken in die Atlanten, und das laeuft auf dem Main-Thread. Ein Kern bleibt ihm frei.
    return static_cast<int>(std::min(hw - 1u, 4u));
}

void RasterWorker::init(std::function<std::unique_ptr<ISvgRasterizer>()> make, int threads) {
    make_ = std::move(make);
    wantThreads_ = std::max(0, threads);
    stats_.threaded = wantThreads_ > 0;
    stats_.threads = static_cast<u32>(wantThreads_);
    // Inline-Pfad (--sync-raster): genau ein Rasterizer, benutzt vom Main-Thread in submit().
    rasterers_.clear();
    const int n = wantThreads_ > 0 ? wantThreads_ : 1;
    for (int i = 0; i < n; ++i) rasterers_.push_back(make_ ? make_() : nullptr);
}

void RasterWorker::start() {
    if (wantThreads_ <= 0 || !threads_.empty()) return;
    stop_.store(false, std::memory_order_relaxed);
    threads_.reserve(static_cast<usize>(wantThreads_));
    for (int i = 0; i < wantThreads_; ++i) {
        const usize slot = static_cast<usize>(i);
        threads_.emplace_back([this, slot] { loop(slot); });
    }
}

void RasterWorker::stop() {
    if (threads_.empty()) return;
    {
        // unter `mx_`: ein Worker in `next()`, der das Praedikat schon geprueft hat, aber noch nicht
        // blockiert, wuerde das notify sonst verpassen — und `join()` hinge fuer immer
        std::lock_guard<std::mutex> lk(mx_);
        stop_.store(true, std::memory_order_relaxed);
    }
    cvWork_.notify_all();
    for (std::thread& t : threads_) t.join();
    threads_.clear();
    std::lock_guard<std::mutex> lk(mx_);
    urgent_.clear();
    background_.clear();
    stats_.queuedUrgent = stats_.queuedBackground = 0;
}

// --- Main-Thread --------------------------------------------------------------------------------

void RasterWorker::submit(RasterJob job) {
    if (wantThreads_ <= 0) { // --sync-raster: dieselbe Rechnung, nur inline
        RasterResult r;
        process(0, job, r);
        std::lock_guard<std::mutex> lk(mx_);
        r.seq = nextSeq_++;
        ++stats_.done;
        stats_.lastMs = r.ms;
        results_.push_back(std::move(r));
        return;
    }
    {
        std::lock_guard<std::mutex> lk(mx_);
        if (job.urgent) {
            urgent_.push_back(std::move(job));
            ++stats_.queuedUrgent;
        } else {
            background_.push_back(std::move(job));
            ++stats_.queuedBackground;
        }
    }
    cvWork_.notify_one();
}

void RasterWorker::drain(std::vector<RasterResult>& out) {
    std::lock_guard<std::mutex> lk(mx_);
    if (results_.empty()) return;
    if (out.empty()) {
        out.swap(results_);
    } else {
        for (RasterResult& r : results_) out.push_back(std::move(r));
        results_.clear();
    }
}

void RasterWorker::waitIdle() {
    if (threads_.empty()) return; // inline oder noch nicht gestartet: nichts laeuft nebenher
    std::unique_lock<std::mutex> lk(mx_);
    cvDone_.wait(lk, [this] {
        // inFlight_ statt eines bool: mit mehreren Threads koennen mehrere Jobs gleichzeitig laufen
        return (urgent_.empty() && background_.empty() && inFlight_ == 0) || stop_.load(std::memory_order_relaxed);
    });
}

RasterWorker::Stats RasterWorker::stats() const {
    std::lock_guard<std::mutex> lk(mx_);
    return stats_;
}

// --- Worker-Thread ------------------------------------------------------------------------------

bool RasterWorker::next(RasterJob& job, u32& seq) {
    std::unique_lock<std::mutex> lk(mx_);
    cvWork_.wait(lk, [this] {
        return stop_.load(std::memory_order_relaxed) || !urgent_.empty() || !background_.empty();
    });
    if (stop_.load(std::memory_order_relaxed)) return false;
    if (!urgent_.empty()) {
        job = std::move(urgent_.front());
        urgent_.pop_front();
        --stats_.queuedUrgent;
    } else {
        job = std::move(background_.front());
        background_.pop_front();
        --stats_.queuedBackground;
    }
    // Die Entnahme-Nummer wird hier unter dem Mutex vergeben, nicht bei der Fertigstellung: sie haelt die
    // Zusage "dringend vor Hintergrund, sonst FIFO" fest, auch wenn die Jobs danach unterschiedlich lange
    // laufen und in beliebiger Reihenfolge fertig werden.
    seq = nextSeq_++;
    ++inFlight_;
    return true;
}

void RasterWorker::loop(usize slot) {
    RasterJob job;
    u32 seq = 0;
    while (next(job, seq)) {
        RasterResult r;
        process(slot, job, r);
        r.seq = seq;
        {
            std::lock_guard<std::mutex> lk(mx_);
            ++stats_.done;
            stats_.lastMs = r.ms;
            results_.push_back(std::move(r));
            --inFlight_;
        }
        cvDone_.notify_all();
    }
}

void RasterWorker::process(usize slot, const RasterJob& job, RasterResult& out) const {
    const auto t0 = std::chrono::steady_clock::now();
    out.id = job.id;
    out.key = job.key;
    ISvgRasterizer* raster = slot < rasterers_.size() ? rasterers_[slot].get() : nullptr;
    if (!job.cacheFile.empty() && loadCachedBitmap(job.cacheFile, out.bmp)) {
        out.ok = true;
        out.fromCache = true;
    } else if (raster && raster->rasterize(job.svgFile, job.scale, out.bmp)) {
        out.ok = true;
        if (!job.cacheFile.empty()) storeCachedBitmap(job.cacheFile, out.bmp);
    }
    out.ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace neuland::gfx
