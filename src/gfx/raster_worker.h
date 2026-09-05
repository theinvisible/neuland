#pragma once
#include "core/types.h"
#include "gfx/svg_raster.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// M23.2: der SVG-Rasterizer laeuft auf einem eigenen Thread.
//
// Warum: `SpriteLibrary` rasterte synchron im Frame — der Prewarm einer Nachbar-Zoomstufe kostete ~1 ms
// mitten in `prepare()` (bei 4,17 ms Budget @240 Hz), und ein Wechsel auf eine kalte Stufe fror den Frame
// fuer ~100 Sprites x 1 ms ein (Devlog 017: "die Ruckler beim Zoomwechsel"). Es geht um Ruckeln, nicht um
// Durchsatz — deshalb genau ein Worker-Thread.
//
// Schnitt: der Worker produziert **Bitmaps** (Disk-Cache lesen, sonst plutosvg rastern und Cache schreiben).
// Atlas, Regionen und GPU fasst weiterhin nur der Main-Thread an (`SpriteLibrary::integrate`). Der Mutex
// schuetzt ausschliesslich die beiden Queues — nie Atlas oder Regionen (Analogie zu THREADING.md R11).
// Kein SDL hier: die Datei ist in `sim_tests` kompilierbar, Cache-Pfade bildet der Aufrufer (platform/paths).
// Die Sim ist nicht beteiligt; `worldHash` und Spielstand bleiben per Konstruktion unveraendert.
namespace anno::gfx {

struct RasterJob {
    u16 id = 0;      // SpriteId
    u32 key = 0;     // Scale-Stufe (scale * 256)
    f32 scale = 1.f;
    std::string svgFile;
    std::string cacheFile; // leer = kein Disk-Cache
    bool urgent = false;   // sichtbar gebraucht (get) statt Vorwaermen (prewarm)
};

struct RasterResult {
    u16 id = 0;
    u32 key = 0;
    Bitmap bmp;
    bool ok = false;
    bool fromCache = false;
    f64 ms = 0; // reine Arbeitszeit dieses Jobs
};

class RasterWorker {
public:
    struct Stats {
        u32 queuedUrgent = 0, queuedBackground = 0; // wartende Jobs
        u32 done = 0;                               // fertig gestellte Jobs (inkl. Fehlschlaege)
        f64 lastMs = 0;                             // Arbeitszeit des letzten Jobs
        bool threaded = false;
    };

    RasterWorker() = default;
    ~RasterWorker() { stop(); }
    RasterWorker(const RasterWorker&) = delete;
    RasterWorker& operator=(const RasterWorker&) = delete;

    // `threaded == false` (--sync-raster): submit() arbeitet den Job sofort inline ab — dieselbe Codebahn,
    // die A/B-Referenz und der Debug-Modus, wie `--sync-sim` fuer den Sim-Thread.
    void init(std::unique_ptr<ISvgRasterizer> raster, bool threaded);
    void start(); // Thread hoch; Jobs, die vorher eingereiht wurden, warten bis dahin
    void stop();  // wartet den laufenden Job ab, verwirft die Warteschlange
    bool threaded() const { return thread_.joinable(); }

    // --- Main-Thread ---
    void submit(RasterJob job);                   // dringend vor Hintergrund, sonst FIFO
    void drain(std::vector<RasterResult>& out);  // fertige Ergebnisse abholen (angehaengt)
    void waitIdle();                              // bis Warteschlange und laufender Job leer sind
    Stats stats() const;

private:
    void loop();
    bool next(RasterJob& job); // false = stop
    void process(const RasterJob& job, RasterResult& out) const;

    std::unique_ptr<ISvgRasterizer> raster_;
    bool wantThread_ = false;

    mutable std::mutex mx_; // Queues, Ergebnisse, Stats — nie Bitmaps in Arbeit
    std::condition_variable cvWork_, cvDone_;
    std::thread thread_;
    std::atomic<bool> stop_{false};

    std::deque<RasterJob> urgent_, background_;
    std::vector<RasterResult> results_;
    bool busy_ = false;
    Stats stats_;
};

// Disk-Cache eines gerasterten Sprites (roher RGBA-Block mit Kopf). Oeffentlich, damit Tests sie pruefen koennen.
bool loadCachedBitmap(const std::string& file, Bitmap& out);
void storeCachedBitmap(const std::string& file, const Bitmap& bmp);

} // namespace anno::gfx
