#pragma once
#include "game/sim_host.h"
#include "sim/commands.h"
#include "sim/scenario.h"
#include "sim/snapshot.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

// M15: die Sim laeuft auf einem eigenen Thread mit **eigener Uhr**.
//
// Warum ueberhaupt: nicht wegen der Geschwindigkeit (ein Tick kostet ~3,4 us von 100 ms, Devlog 017),
// sondern weil M16 (KI-Threads mit Barriere) und M17 (Netzwerk-Lockstep) einen sim-eigenen Takt
// brauchen — ein Akkumulator im Render-Loop kann keine Barriere tragen. Nebeneffekt: die Sim tickt
// jetzt waehrend `SDL_WaitAndAcquireGPUSwapchainTexture`, also in Wartezeit, die bisher brachlag.
//
// Die Arbeitsteilung ist scharf: `SimHost` beantwortet, *was* ein Tick ist (ohne jede
// Threading-Primitive, synchron testbar), `SimRunner` entscheidet, *wann* und *auf welchem Thread*.
// Threading-Primitive stehen nur hier — nie in `neuland_core` (THREADING.md R1).
namespace neuland {

class SimRunner;

// Ein gehaltener Snapshot. Solange das Lease lebt, wird sein Puffer nicht ueberschrieben — der Leser
// sieht also einen stehenden Zustand, auch wenn die Sim nebenher weitertickt. `Game` haelt genau eines
// je Frame, damit `event()`, `frame()`, `gui()` und `prepare()` dieselbe Welt sehen.
class SnapshotLease {
public:
    SnapshotLease() = default;
    SnapshotLease(SimRunner* runner, int slot, const sim::Snapshot* snap, f64 stamp)
        : runner_(runner), slot_(slot), snap_(snap), stamp_(stamp) {}
    ~SnapshotLease() { release(); }
    SnapshotLease(SnapshotLease&& o) noexcept { moveFrom(o); }
    SnapshotLease& operator=(SnapshotLease&& o) noexcept {
        if (this != &o) {
            release();
            moveFrom(o);
        }
        return *this;
    }
    SnapshotLease(const SnapshotLease&) = delete;
    SnapshotLease& operator=(const SnapshotLease&) = delete;

    bool valid() const { return snap_ != nullptr; }
    const sim::Snapshot& operator*() const { return *snap_; }
    const sim::Snapshot* operator->() const { return snap_; }
    // Echtzeit (Sekunden seit Runner-Start), zu der dieser Snapshot veroeffentlicht wurde — daraus
    // berechnet der Renderer `alpha`, seit die Sim ihre eigene Uhr hat.
    f64 stamp() const { return stamp_; }
    void release();

private:
    void moveFrom(SnapshotLease& o) {
        runner_ = o.runner_;
        slot_ = o.slot_;
        snap_ = o.snap_;
        stamp_ = o.stamp_;
        o.runner_ = nullptr;
        o.slot_ = -1;
        o.snap_ = nullptr;
    }
    SimRunner* runner_ = nullptr;
    int slot_ = -1;
    const sim::Snapshot* snap_ = nullptr;
    f64 stamp_ = 0.0;
};

class SimRunner {
public:
    struct Stats {
        f64 stepMs = 0, publishMs = 0;
        u64 ticks = 0;
        u64 skippedPublishes = 0; // kein freier Puffer: Welt tickt weiter, der Leser sieht sie einen Tick spaeter
        f64 lagSeconds = 0;       // Rueckstand der Sim-Uhr auf ihren Sollzeitpunkt
        u64 journalTicks = 0, journalCommands = 0;
        // KI-Threads (M16): Denkzeit der langsamsten Partei je Runde, Wartezeit des Sim-Threads an der
        // Barriere (muss ~0 sein) und wie viele Planer-Threads laufen.
        f64 aiThinkMs = 0, barrierMs = 0;
        u32 aiThreads = 0;
        // M20: Denkzeit je Partei (Index = Partei - 1, exponentiell gemittelt) — fuer das F1-Panel.
        std::array<f64, sim::kMaxPlayers> aiThinkMsBy{};
    };
    struct LoadResult {
        data::LoadError error = data::LoadError::None;
        data::SaveMeta meta;
        bool scenarioActive = false; // laeuft die Zeitleiste nach dem Laden? Die Sim-Regel (mit Schiff), nicht geraten
        std::string path;
    };

    SimRunner() = default;
    ~SimRunner() { stop(); }
    SimRunner(const SimRunner&) = delete;
    SimRunner& operator=(const SimRunner&) = delete;

    // `threaded == false` (--sync-sim) laesst alles inline im Aufrufer-Thread laufen: die A/B-Referenz
    // fuer jeden Determinismusvergleich und der Debug-Modus, wenn etwas wackelt.
    // `syncAi` (--sync-ai) laesst die KI-Parteien inline auf dem Sim-Thread planen statt auf eigenen
    // Threads — die A/B-Referenz fuer M16, genau wie `threaded == false` fuer M15.
    void init(const data::Defs* defs, u8 viewPlayer, bool ai, bool threaded, bool syncAi = false);
    void start(); // Thread hoch — erst nach dem Weltaufbau inkl. --skip (THREADING.md §10)
    void stop();
    bool threaded() const { return thread_.joinable(); }

    // --- Main-Thread ---
    void post(std::span<const sim::Command> cmds); // Spieler-Commands, FIFO, landen im naechsten Tick
    void pump(f64 dt);                             // nur im Sync-Modus: die Uhr des Aufrufers
    void setTimeScale(f32 s);
    f32 timeScale() const { return timeScale_.load(std::memory_order_relaxed); }
    void setAutosaveTicks(u64 t) { autosaveTicks_.store(t, std::memory_order_relaxed); }
    // Anteil des laufenden Ticks fuer die Interpolation — seit M15 aus dem Alter des gehaltenen
    // Snapshots statt aus einem Akkumulator im Render-Loop.
    f32 alphaFor(f64 stamp) const;

    void requestReset();
    void requestReset(const sim::MatchSetup& setup); // M20: Partie aus dem Hauptmenue (Startinsel, Gegner, Profile)
    void requestLoad(std::string path, sim::Scenario timeline);
    void requestScenario(sim::Scenario sc, bool active, bool queueSettlement);
    void runTicks(u64 n); // synchrones Vorspulen; wartet, bis der Sim-Thread durch ist
    void waitIdle();

    SnapshotLease acquire();
    bool poll(TickEvent& out);
    bool pollLoadResult(LoadResult& out);
    bool save(const std::string& path, const data::SaveMeta& meta, const sim::Snapshot& snap) const;

    // Journal nachfahren: zweiter Host auf dem Ursprung, dieselben Commands zu denselben Ticks. Damit ist
    // auch eine **live gespielte** Sitzung reproduzierbar und der Satz "der Thread hat nichts veraendert"
    // nicht nur fuer Skript-Laeufe belegbar.
    bool verifyReplay(u64& liveHash, u64& replayHash, u64& tick);
    Stats stats() const;

    // Testhilfe (THREADING.md §9, Punkt 4): kuenstliche, variable Verzoegerung im Sim-Thread. Nutzt einen
    // eigenen Zufallsstrom, nie `core/rng.h` — die Sim darf davon nichts merken.
    void setJitter(u32 maxMicros) { jitter_.store(maxMicros, std::memory_order_relaxed); }

private:
    friend class SnapshotLease;
    static constexpr int kSlots = 3;

    struct Slot {
        sim::Snapshot snap;
        f64 stamp = 0.0;
        int refs = 0;
    };
    struct Request {
        enum class Kind : u8 { Reset, Load, Scenario, RunTicks };
        Kind kind = Kind::Reset;
        std::string path;
        sim::MatchSetup setup; // Reset: Partie-Setup (M20), nur wenn hasSetup
        bool hasSetup = false;
        sim::Scenario scenario;
        bool scenarioActive = false;
        bool queueSettlement = false;
        u64 ticks = 0;
        u64 id = 0;
    };
    struct JournalEntry {
        u64 tick = 0;
        std::vector<sim::Command> cmds;
    };

    void releaseSlot(int slot);
    void loop();
    // KI-Planung (M16): nach jedem publish anstossen, vor jedem Tick einsammeln.
    void dispatchPlanning(const sim::Snapshot& snap);
    void collectPlans();
    void plannerLoop(usize i);
    void stopPlanners();
    bool drainRequests(); // true = es lag etwas an
    void execute(Request& r);
    void tickOnce();
    int reserve(sim::Snapshot*& target);         // freier Slot, sonst -1 (dann laeuft es in den Notpuffer)
    int reserveBlocking(sim::Snapshot*& target); // Weltwechsel: wartet auf einen freien Slot
    void commit(int slot, const sim::Snapshot& snap, std::vector<sim::Command>& applied);
    void commitWorldChange(int slot, const sim::Snapshot& snap, bool queuedSettlement);
    void newOriginLocked(const sim::Snapshot& snap, bool queuedSettlement);
    u64 submit(Request r);
    void waitFor(u64 id);
    void jitterSleep();
    f64 nowSeconds() const;

    SimHost host_;
    const data::Defs* defs_ = nullptr;
    u8 viewPlayer_ = 1;
    bool aiEnabled_ = true;
    bool wantThread_ = false;

    mutable std::mutex mx_; // schuetzt Uebergabe-Buchhaltung, Queues, Journal, Stats — nie die Welt (R11)
    std::condition_variable cvWork_, cvDone_, cvSlot_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<f32> timeScale_{1.f};
    std::atomic<u32> jitter_{0};
    std::atomic<u64> autosaveTicks_{0};

    std::array<Slot, kSlots> pool_;
    // Notpuffer: findet der Sim-Thread keinen freien Slot (alle vom Leser gehalten), tickt die Welt
    // hierhin weiter, statt einen gehaltenen Puffer unter dem Leser wegzuziehen. Wird dann nicht
    // veroeffentlicht und in `skippedPublishes` gezaehlt. Bleibt bei einem Leser praktisch ungenutzt.
    sim::Snapshot spare_;
    int published_ = -1;

    std::vector<sim::Command> inbox_, work_;
    std::vector<Request> requests_;
    std::vector<TickEvent> events_;
    std::vector<LoadResult> results_;
    u64 nextId_ = 0, doneId_ = 0;
    // true, solange der Sim-Thread wirklich arbeitet (Tick oder Anfrage). `waitIdle` braucht das: ohne
    // diese Marke koennte es zurueckkehren, waehrend noch ein Tick laeuft, den Pause nicht mehr
    // verhindern konnte — der Aufrufer saehe dann eine Welt, die sich noch einmal bewegt.
    bool busy_ = false;

    // Journal (M15): Ursprungswelt beim letzten Weltwechsel plus die Spieler-Commands je Tick. Die
    // Zeitleiste und die KI stehen nicht darin — beide sind aus Ursprung und Szenario reproduzierbar.
    sim::World origin_;
    u64 originTick_ = 0;
    sim::Scenario originScenario_;
    bool originScenarioActive_ = false;
    bool originQueuedSettlement_ = false;
    bool journalOverflow_ = false;
    std::vector<JournalEntry> journal_;
    static constexpr usize kJournalMaxTicks = 200000;

    // --- KI-Planer (M16): ein Thread je planender Partei ---------------------------------------------
    //
    // Kein Lease noetig: zwischen "publish + anstossen" und "einsammeln + naechster Tick" schreibt der
    // Sim-Thread keinen Snapshot-Puffer. Die Planer lesen also einen Puffer, der garantiert stillsteht.
    struct Planner {
        std::thread th;
        u8 player = 0;
        const sim::Snapshot* snap = nullptr;
        bool pending = false;
        f64 ms = 0;
    };
    mutable std::mutex aiMx_;
    std::condition_variable aiWork_, aiDone_;
    std::atomic<bool> aiStop_{false};
    std::array<Planner, sim::kMaxPlayers> planners_;
    std::array<sim::AiPlan, sim::kMaxPlayers> plans_; // Planer i schreibt ausschliesslich plans_[i]
    std::vector<u8> aiSlotBuf_;                       // Slots dieser Runde, aufsteigend
    usize planCount_ = 0;                             // wie viele Plaene diese Runde erwartet werden
    usize plannerCount_ = 0;                          // wie viele Threads laufen
    bool syncAi_ = false;

    Stats stats_;
    std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
    f64 accumulator_ = 0.0; // nur im Sync-Modus
};

} // namespace neuland
