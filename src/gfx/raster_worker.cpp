#include "gfx/raster_worker.h"

#include <chrono>
#include <cstring>
#include <fstream>

namespace anno::gfx {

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

void storeCachedBitmap(const std::string& file, const Bitmap& bmp) {
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    if (!f) return;
    const CacheHeader h{kCacheMagic, bmp.width, bmp.height, 0};
    f.write(reinterpret_cast<const char*>(&h), sizeof h);
    f.write(reinterpret_cast<const char*>(bmp.pixels.data()), static_cast<std::streamsize>(bmp.pixels.size()));
}

// --- Aufbau -------------------------------------------------------------------------------------

void RasterWorker::init(std::unique_ptr<ISvgRasterizer> raster, bool threaded) {
    raster_ = std::move(raster);
    wantThread_ = threaded;
    stats_.threaded = threaded;
}

void RasterWorker::start() {
    if (!wantThread_ || thread_.joinable()) return;
    stop_.store(false, std::memory_order_relaxed);
    thread_ = std::thread([this] { loop(); });
}

void RasterWorker::stop() {
    if (!thread_.joinable()) return;
    stop_.store(true, std::memory_order_relaxed);
    cvWork_.notify_all();
    thread_.join();
    std::lock_guard<std::mutex> lk(mx_);
    urgent_.clear();
    background_.clear();
    stats_.queuedUrgent = stats_.queuedBackground = 0;
}

// --- Main-Thread --------------------------------------------------------------------------------

void RasterWorker::submit(RasterJob job) {
    if (!wantThread_) { // --sync-raster: dieselbe Rechnung, nur inline
        RasterResult r;
        process(job, r);
        std::lock_guard<std::mutex> lk(mx_);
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
    if (!thread_.joinable()) return; // inline oder noch nicht gestartet: nichts laeuft nebenher
    std::unique_lock<std::mutex> lk(mx_);
    cvDone_.wait(lk, [this] {
        return (urgent_.empty() && background_.empty() && !busy_) || stop_.load(std::memory_order_relaxed);
    });
}

RasterWorker::Stats RasterWorker::stats() const {
    std::lock_guard<std::mutex> lk(mx_);
    return stats_;
}

// --- Worker-Thread ------------------------------------------------------------------------------

bool RasterWorker::next(RasterJob& job) {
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
    busy_ = true;
    return true;
}

void RasterWorker::loop() {
    RasterJob job;
    while (next(job)) {
        RasterResult r;
        process(job, r);
        {
            std::lock_guard<std::mutex> lk(mx_);
            ++stats_.done;
            stats_.lastMs = r.ms;
            results_.push_back(std::move(r));
            busy_ = false;
        }
        cvDone_.notify_all();
    }
}

void RasterWorker::process(const RasterJob& job, RasterResult& out) const {
    const auto t0 = std::chrono::steady_clock::now();
    out.id = job.id;
    out.key = job.key;
    if (!job.cacheFile.empty() && loadCachedBitmap(job.cacheFile, out.bmp)) {
        out.ok = true;
        out.fromCache = true;
    } else if (raster_ && raster_->rasterize(job.svgFile, job.scale, out.bmp)) {
        out.ok = true;
        if (!job.cacheFile.empty()) storeCachedBitmap(job.cacheFile, out.bmp);
    }
    out.ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

} // namespace anno::gfx
