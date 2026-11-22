#pragma once
#include "core/types.h"
#include "gfx/svg_raster.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

// M23.2: der SVG-Rasterizer laeuft auf eigenen Threads.
//
// Warum: `SpriteLibrary` rasterte synchron im Frame — der Prewarm einer Nachbar-Zoomstufe kostete ~1 ms
// mitten in `prepare()` (bei 4,17 ms Budget @240 Hz), und ein Wechsel auf eine kalte Stufe fror den Frame
// fuer ~100 Sprites x 1 ms ein (Devlog 017: "die Ruckler beim Zoomwechsel").
//
// Seit Devlog 046 ist es ein **Pool** statt eines einzelnen Threads. M23.2 hatte bewusst einen genommen
// ("es geht um Ruckeln, nicht um Durchsatz"); seit beim Start *alle* acht Zoomstufen vorgewaermt werden,
// ist Durchsatz sehr wohl das Ziel — 1160 Jobs statt ~300. plutosvg traegt das: der Quelltext von
// plutosvg v0.0.8 und plutovg v1.3.3 hat im Renderpfad keinen globalen veraenderlichen Zustand (nur
// const-Tabellen; der FT-Grays-Rasterizer legt seinen Zustand auf den Stack). Jeder Thread bekommt
// trotzdem seinen eigenen `ISvgRasterizer` — THREADING.md R7, und Testdoubles haben Zustand.
//
// Schnitt: der Worker produziert **Bitmaps** (Disk-Cache lesen, sonst plutosvg rastern und Cache schreiben).
// Atlas, Regionen und GPU fasst weiterhin nur der Main-Thread an (`SpriteLibrary::integrate`). Der Mutex
// schuetzt ausschliesslich die beiden Queues — nie Atlas oder Regionen (Analogie zu THREADING.md R11).
// Kein SDL hier: die Datei ist in `sim_tests` kompilierbar, Cache-Pfade bildet der Aufrufer (platform/paths).
// Die Sim ist nicht beteiligt; `worldHash` und Spielstand bleiben per Konstruktion unveraendert.
namespace neuland::gfx {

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
    f64 ms = 0;   // reine Arbeitszeit dieses Jobs
    u32 seq = 0;  // Entnahme-Nummer (aufsteigend, unter dem Mutex vergeben). Macht die Zusage "dringend vor
                  // Hintergrund" pruefbar, ohne sich auf die Fertigstellungsreihenfolge zu verlassen — die
                  // haengt mit mehreren Threads am Scheduling.
};

class RasterWorker {
public:
    struct Stats {
        u32 queuedUrgent = 0, queuedBackground = 0; // wartende Jobs
        u32 done = 0;                               // fertig gestellte Jobs (inkl. Fehlschlaege)
        f64 lastMs = 0;                             // Arbeitszeit des zuletzt fertig gewordenen Jobs
        u32 threads = 0;                            // 0 = inline (--sync-raster)
        bool threaded = false;
    };

    // Voreinstellung fuer die Threadzahl (gemessen, s. .cpp): oberhalb von vier bringt es nichts mehr, weil
    // Disk-Cache und Einpacken in die Atlanten uebernehmen. `hardware_concurrency` entscheidet hier nur ueber
    // Durchsatz, nicht darueber *was* gerechnet wird — THREADING.md R5 ist nicht beruehrt.
    static int defaultThreads();

    RasterWorker() = default;
    ~RasterWorker() { stop(); }
    RasterWorker(const RasterWorker&) = delete;
    RasterWorker& operator=(const RasterWorker&) = delete;

    // `threads == 0` (--sync-raster): submit() arbeitet den Job sofort inline ab — dieselbe Codebahn, die
    // A/B-Referenz und der Debug-Modus, wie `--sync-sim` fuer den Sim-Thread. Sonst ein Rasterizer je
    // Thread, gebaut von `make` (Fabrik statt Instanz: jeder Thread bekommt seinen eigenen, R7).
    void init(std::function<std::unique_ptr<ISvgRasterizer>()> make, int threads);
    void start(); // Threads hoch; Jobs, die vorher eingereiht wurden, warten bis dahin
    void stop();  // wartet die laufenden Jobs ab, verwirft die Warteschlange
    bool threaded() const { return !threads_.empty(); }

    // --- Main-Thread ---
    void submit(RasterJob job);                   // dringend vor Hintergrund, sonst FIFO
    void drain(std::vector<RasterResult>& out);  // fertige Ergebnisse abholen (angehaengt)
    void waitIdle();                              // bis Warteschlange und laufender Job leer sind
    Stats stats() const;

private:
    void loop(usize slot);
    bool next(RasterJob& job, u32& seq); // false = stop
    // `slot` waehlt den Rasterizer dieses Threads; im Inline-Pfad ist es 0 (dort gibt es genau einen).
    void process(usize slot, const RasterJob& job, RasterResult& out) const;

    std::function<std::unique_ptr<ISvgRasterizer>()> make_;
    std::vector<std::unique_ptr<ISvgRasterizer>> rasterers_; // Index = Slot; nur der eigene Thread fasst ihn an
    int wantThreads_ = 0;

    mutable std::mutex mx_; // Queues, Ergebnisse, Stats — nie Bitmaps in Arbeit
    std::condition_variable cvWork_, cvDone_;
    std::vector<std::thread> threads_;
    std::atomic<bool> stop_{false};

    std::deque<RasterJob> urgent_, background_;
    std::vector<RasterResult> results_;
    u32 inFlight_ = 0; // Jobs, die gerade gerechnet werden — waitIdle wartet darauf, dass es 0 wird
    u32 nextSeq_ = 0;
    Stats stats_;
};

// Disk-Cache eines gerasterten Sprites (roher RGBA-Block mit Kopf). Oeffentlich, damit Tests sie pruefen koennen.
bool loadCachedBitmap(const std::string& file, Bitmap& out);
void storeCachedBitmap(const std::string& file, const Bitmap& bmp);

// Wie viele der wartenden Ergebnisse darf `SpriteLibrary::integrate` in diesem Frame in die Atlanten kopieren?
// Gezaehlt wird, bis das Byte-Budget erreicht *oder ueberschritten* ist; das erste Ergebnis zaehlt immer, sonst
// bliebe ein Sprite, das allein schon groesser als das Budget ist, fuer immer liegen. `maxBytes == 0` = alle.
// Frei und zustandslos, damit sim_tests sie ohne GPU pruefen kann.
usize budgetCount(std::span<const RasterResult> pending, usize maxBytes);

} // namespace neuland::gfx
