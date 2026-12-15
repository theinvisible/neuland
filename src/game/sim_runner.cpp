#include "game/sim_runner.h"

#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace neuland {
namespace {
using Clock = std::chrono::steady_clock;
constexpr int kMaxCatchupTicks = 8; // Nachhol-Bremse, Ersatz fuer den 8-Tick-Cap des alten Akkumulators
} // namespace

void SnapshotLease::release() {
    if (runner_ && slot_ >= 0) runner_->releaseSlot(slot_);
    runner_ = nullptr;
    slot_ = -1;
    snap_ = nullptr;
}

// --- Aufbau -------------------------------------------------------------------------------------

void SimRunner::init(const data::Defs* defs, u8 viewPlayer, bool ai, bool threaded, bool syncAi) {
    defs_ = defs;
    viewPlayer_ = viewPlayer;
    aiEnabled_ = ai;
    wantThread_ = threaded;
    syncAi_ = syncAi || !threaded; // ohne Sim-Thread gibt es auch keine KI-Threads
    sim::Snapshot* target = nullptr;
    const int slot = reserveBlocking(target);
    host_.init(defs, viewPlayer, ai, *target);
    commitWorldChange(slot, *target, false);
    dispatchPlanning(*target);
}

void SimRunner::start() {
    if (!wantThread_ || thread_.joinable()) return;
    stop_.store(false, std::memory_order_relaxed);
    thread_ = std::thread([this] { loop(); });
}

void SimRunner::stop() {
    // Erst der Sim-Thread, dann die Planer: der Sim-Thread stoesst in `tickOnce` selbst Planungsrunden an
    // (`dispatchPlanning`) und schreibt dabei `planCount_`/`planners_`. Liefe `stopPlanners` vorher, raeumte
    // der Main-Thread diese Felder, waehrend der Sim-Thread sie noch benutzt — ein Data Race und ggf. ein
    // Planer, der schon beendet ist, waehrend seine Runde noch als offen gilt.
    if (thread_.joinable()) {
        {
            // unter `mx_`: sonst kann ein Wartender das Signal zwischen Praedikat und Blockieren verpassen
            std::lock_guard<std::mutex> lk(mx_);
            stop_.store(true, std::memory_order_relaxed);
        }
        cvWork_.notify_all();
        cvSlot_.notify_all();
        cvDone_.notify_all();
        thread_.join();
    }
    stopPlanners(); // jetzt allein auf der Buchhaltung; sammelt eine offene Runde noch ein
}

f64 SimRunner::nowSeconds() const {
    return std::chrono::duration<f64>(Clock::now() - t0_).count();
}

// --- Puffer-Ring --------------------------------------------------------------------------------
//
// Der Mutex schuetzt ausschliesslich die Uebergabe-Buchhaltung (welcher Slot ist veroeffentlicht, wer
// haelt ihn) und die Queues — **nie die Welt** (THREADING.md R11). Er wird fuer Nanosekunden gehalten;
// `sim::publish` selbst laeuft ausserhalb, in einen Slot, den ausser dem Sim-Thread niemand sehen kann.

int SimRunner::reserve(sim::Snapshot*& target) {
    std::lock_guard<std::mutex> lk(mx_);
    for (int i = 0; i < kSlots; ++i)
        if (i != published_ && pool_[i].refs == 0) {
            target = &pool_[i].snap;
            return i;
        }
    ++stats_.skippedPublishes;
    target = &spare_;
    return -1;
}

int SimRunner::reserveBlocking(sim::Snapshot*& target) {
    std::unique_lock<std::mutex> lk(mx_);
    for (;;) {
        for (int i = 0; i < kSlots; ++i)
            if (i != published_ && pool_[i].refs == 0) {
                target = &pool_[i].snap;
                return i;
            }
        // Bei drei Slots und einem Leser (Game haelt ein Lease je Frame, kurzzeitig zwei beim Wechsel)
        // ist immer einer frei. Das Warten ist die Absicherung, kein erwarteter Fall.
        cvSlot_.wait_for(lk, std::chrono::milliseconds(1));
        if (stop_.load(std::memory_order_relaxed)) {
            target = &spare_;
            return -1;
        }
    }
}

void SimRunner::releaseSlot(int slot) {
    {
        std::lock_guard<std::mutex> lk(mx_);
        if (slot >= 0 && slot < kSlots && pool_[slot].refs > 0) --pool_[slot].refs;
    }
    cvSlot_.notify_all();
}

SnapshotLease SimRunner::acquire() {
    std::lock_guard<std::mutex> lk(mx_);
    if (published_ < 0) return {};
    ++pool_[published_].refs;
    return SnapshotLease(this, published_, &pool_[published_].snap, pool_[published_].stamp);
}

void SimRunner::commit(int slot, const sim::Snapshot& snap, std::vector<sim::Command>& applied) {
    std::lock_guard<std::mutex> lk(mx_);
    if (slot >= 0) {
        pool_[slot].stamp = nowSeconds();
        published_ = slot;
    }
    // Journal: die Commands eines Ticks liegen unter dem Tick, in dem sie **angewendet** wurden —
    // sim::step erhoeht world.tick am Ende, der laufende Tick ist also tick - 1.
    if (!applied.empty() && snap.world.tick > 0) {
        if (journal_.size() >= kJournalMaxTicks) {
            journalOverflow_ = true;
        } else {
            journal_.push_back(JournalEntry{snap.world.tick - 1, applied});
            stats_.journalCommands += applied.size();
        }
    }
    stats_.journalTicks = journal_.size();
    ++stats_.ticks;
    stats_.stepMs = stats_.stepMs * 0.9 + host_.lastStepMs() * 0.1;
    stats_.publishMs = stats_.publishMs * 0.9 + host_.lastPublishMs() * 0.1;
    for (const TickEvent& e : host_.events()) events_.push_back(e);
    host_.events().clear();
}

void SimRunner::newOriginLocked(const sim::Snapshot& snap, bool queuedSettlement) {
    origin_ = snap.world;
    originTick_ = snap.world.tick;
    originScenario_ = host_.scenario();
    originScenarioActive_ = host_.scenarioActive();
    originQueuedSettlement_ = queuedSettlement;
    journal_.clear();
    journalOverflow_ = false;
    stats_.journalCommands = 0;
    stats_.journalTicks = 0;
}

void SimRunner::commitWorldChange(int slot, const sim::Snapshot& snap, bool queuedSettlement) {
    std::lock_guard<std::mutex> lk(mx_);
    if (slot >= 0) {
        pool_[slot].stamp = nowSeconds();
        published_ = slot;
    }
    newOriginLocked(snap, queuedSettlement);
    host_.events().clear(); // Ereignisse eines Weltwechsels gehoeren zur alten Welt
    // Ebenso Commands, die gegen die alte Welt gepostet, aber noch nicht getickt wurden — sonst landen
    // Bauauftraege und Schiffsbefehle im ersten Tick der neuen Welt (und treffen dort das Schiff mit
    // derselben Nummer). Ein fehlgeschlagenes Laden kommt hier nicht vorbei: die alte Welt behaelt sie.
    inbox_.clear();
}

// --- Main-Thread-Seite --------------------------------------------------------------------------

void SimRunner::post(std::span<const sim::Command> cmds) {
    if (cmds.empty()) return;
    {
        std::lock_guard<std::mutex> lk(mx_);
        inbox_.insert(inbox_.end(), cmds.begin(), cmds.end());
    }
    cvWork_.notify_all();
}

void SimRunner::setTimeScale(f32 s) {
    timeScale_.store(std::max(0.f, s), std::memory_order_relaxed);
    cvWork_.notify_all();
}

f32 SimRunner::alphaFor(f64 stamp) const {
    const f32 ts = timeScale_.load(std::memory_order_relaxed);
    if (ts <= 0.f) return -1.f; // Pause: der Aufrufer haelt seinen letzten Wert, sonst springen Karren zurueck
    if (!thread_.joinable()) return static_cast<f32>(accumulator_ / sim::kTickSeconds);
    const f64 age = nowSeconds() - stamp;
    return static_cast<f32>(std::clamp(age * static_cast<f64>(ts) / sim::kTickSeconds, 0.0, 1.0));
}

u64 SimRunner::submit(Request r) {
    if (!thread_.joinable()) { // Sync-Modus oder vor start(): sofort ausfuehren
        execute(r);
        return 0;
    }
    u64 id;
    {
        std::lock_guard<std::mutex> lk(mx_);
        id = ++nextId_;
        r.id = id;
        requests_.push_back(std::move(r));
    }
    cvWork_.notify_all();
    return id;
}

void SimRunner::waitFor(u64 id) {
    if (id == 0) return;
    std::unique_lock<std::mutex> lk(mx_);
    cvDone_.wait(lk, [&] { return doneId_ >= id || stop_.load(std::memory_order_relaxed); });
}

void SimRunner::requestReset() {
    Request r;
    r.kind = Request::Kind::Reset;
    submit(std::move(r));
}

void SimRunner::requestReset(const sim::MatchSetup& setup) {
    Request r;
    r.kind = Request::Kind::Reset;
    r.setup = setup;
    r.hasSetup = true;
    submit(std::move(r));
}

void SimRunner::requestLoad(std::string path, sim::Scenario timeline) {
    Request r;
    r.kind = Request::Kind::Load;
    r.path = std::move(path);
    r.scenario = std::move(timeline);
    submit(std::move(r));
}

void SimRunner::requestScenario(sim::Scenario sc, bool active, bool queueSettlement) {
    Request r;
    r.kind = Request::Kind::Scenario;
    r.scenario = std::move(sc);
    r.scenarioActive = active;
    r.queueSettlement = queueSettlement;
    submit(std::move(r));
}

void SimRunner::runTicks(u64 n) {
    if (n == 0) return;
    Request r;
    r.kind = Request::Kind::RunTicks;
    r.ticks = n;
    waitFor(submit(std::move(r)));
}

// Wartet, bis der Sim-Thread wirklich still ist: keine offene Anfrage **und** kein laufender Tick.
// Der zweite Teil ist der wichtige — ein Tick, der beim Pausieren schon begonnen hat, laeuft zu Ende,
// und wer danach den Weltzustand liest, wuerde ihn sonst noch einmal wandern sehen.
void SimRunner::waitIdle() {
    if (!thread_.joinable()) return;
    std::unique_lock<std::mutex> lk(mx_);
    cvDone_.wait(lk, [&] { return (requests_.empty() && !busy_) || stop_.load(std::memory_order_relaxed); });
}

bool SimRunner::poll(TickEvent& out) {
    std::lock_guard<std::mutex> lk(mx_);
    if (events_.empty()) return false;
    out = events_.front();
    events_.erase(events_.begin());
    return true;
}

bool SimRunner::pollLoadResult(LoadResult& out) {
    std::lock_guard<std::mutex> lk(mx_);
    if (results_.empty()) return false;
    out = std::move(results_.front());
    results_.erase(results_.begin());
    return true;
}

bool SimRunner::save(const std::string& path, const data::SaveMeta& meta, const sim::Snapshot& snap) const {
    return host_.save(path, meta, snap); // liest nur den uebergebenen Snapshot, nie die Welt
}

SimRunner::Stats SimRunner::stats() const {
    std::lock_guard<std::mutex> lk(mx_);
    return stats_;
}

// --- KI-Planer (M16) ----------------------------------------------------------------------------
//
// Nach jedem publish anstossen, vor jedem Tick einsammeln. Weil der Sim-Thread zwischen diesen beiden
// Punkten keinen Snapshot-Puffer schreibt, lesen die Planer eine Welt, die garantiert stillsteht —
// ein Lease braucht es dafuer nicht.

void SimRunner::dispatchPlanning(const sim::Snapshot& snap) {
    collectPlans(); // eine Runde ist immer hoechstens offen
    sim::aiSlots(snap.world, host_.simDefs(), aiSlotBuf_);
    planCount_ = aiSlotBuf_.size();
    if (planCount_ == 0) return; // bei thinkTicks 80 der Normalfall: 79 von 80 Ticks denkt niemand

    if (syncAi_) { // --sync-ai: dieselbe Rechnung, nur inline auf dem Sim-Thread
        const auto t0 = Clock::now();
        for (usize i = 0; i < planCount_; ++i) {
            const auto ti = Clock::now();
            sim::aiPlanFor(snap.world, host_.simDefs(), aiSlotBuf_[i], plans_[i]);
            planners_[i].ms = std::chrono::duration<f64, std::milli>(Clock::now() - ti).count();
            planners_[i].player = aiSlotBuf_[i];
        }
        std::lock_guard<std::mutex> lk(mx_);
        stats_.aiThinkMs = stats_.aiThinkMs * 0.9 + std::chrono::duration<f64, std::milli>(Clock::now() - t0).count() * 0.1;
        for (usize i = 0; i < planCount_; ++i)
            if (sim::validPlayer(planners_[i].player)) {
                f64& m = stats_.aiThinkMsBy[planners_[i].player - 1];
                m = m * 0.9 + planners_[i].ms * 0.1;
            }
        return;
    }

    while (plannerCount_ < planCount_) { // ein Thread je planender Partei, beim ersten Bedarf angelegt
        const usize i = plannerCount_++;
        planners_[i].th = std::thread([this, i] { plannerLoop(i); });
    }
    {
        std::lock_guard<std::mutex> lk(aiMx_);
        for (usize i = 0; i < planCount_; ++i) {
            planners_[i].player = aiSlotBuf_[i];
            planners_[i].snap = &snap;
            planners_[i].pending = true;
        }
    }
    aiWork_.notify_all();
}

void SimRunner::collectPlans() {
    if (planCount_ == 0 || syncAi_) return;
    const auto t0 = Clock::now();
    {
        std::unique_lock<std::mutex> lk(aiMx_);
        aiDone_.wait(lk, [&] {
            for (usize i = 0; i < planCount_; ++i)
                if (planners_[i].pending) return false;
            return true;
        });
    }
    f64 slowest = 0;
    for (usize i = 0; i < planCount_; ++i) slowest = std::max(slowest, planners_[i].ms);
    std::lock_guard<std::mutex> lk(mx_);
    // Die Wartezeit an der Barriere gehoert ins F1-Panel: sie muss ~0 sein. Waere sie es nicht, braeuchte
    // die KI mehr als eine Tickluecke — und "wer nicht fertig ist, wird uebersprungen" waere nicht
    // deterministisch (R5). Also blockiert der Sim-Thread lieber sichtbar.
    stats_.barrierMs = stats_.barrierMs * 0.9 + std::chrono::duration<f64, std::milli>(Clock::now() - t0).count() * 0.1;
    stats_.aiThinkMs = stats_.aiThinkMs * 0.9 + slowest * 0.1;
    stats_.aiThreads = static_cast<u32>(plannerCount_);
    for (usize i = 0; i < planCount_; ++i)
        if (sim::validPlayer(planners_[i].player)) {
            f64& m = stats_.aiThinkMsBy[planners_[i].player - 1];
            m = m * 0.9 + planners_[i].ms * 0.1;
        }
}

void SimRunner::plannerLoop(usize i) {
    for (;;) {
        const sim::Snapshot* snap = nullptr;
        u8 player = 0;
        {
            std::unique_lock<std::mutex> lk(aiMx_);
            aiWork_.wait(lk, [&] { return planners_[i].pending || aiStop_.load(std::memory_order_relaxed); });
            if (!planners_[i].pending) return; // Abbruch
            snap = planners_[i].snap;
            player = planners_[i].player;
        }
        const auto t0 = Clock::now();
        jitterSleep(); // Testhilfe: kuenstliche Verzoegerung, die auch die Barriere trifft
        sim::aiPlanFor(snap->world, host_.simDefs(), player, plans_[i]); // plans_[i] gehoert nur diesem Thread
        const f64 ms = std::chrono::duration<f64, std::milli>(Clock::now() - t0).count();
        {
            std::lock_guard<std::mutex> lk(aiMx_);
            planners_[i].ms = ms;
            planners_[i].pending = false;
        }
        aiDone_.notify_all();
    }
}

void SimRunner::stopPlanners() {
    if (plannerCount_ == 0) return;
    collectPlans();
    {
        // Under aiMx_, as in stop(): a planner that has checked the predicate but does not sleep yet would otherwise
        // miss the signal, and join() would wait forever (seen once in sim_tests, devlog 070).
        std::lock_guard<std::mutex> lk(aiMx_);
        aiStop_.store(true, std::memory_order_relaxed);
    }
    aiWork_.notify_all();
    for (usize i = 0; i < plannerCount_; ++i)
        if (planners_[i].th.joinable()) planners_[i].th.join();
    plannerCount_ = 0;
    planCount_ = 0;
    aiStop_.store(false, std::memory_order_relaxed);
}

// --- Sim-Thread ---------------------------------------------------------------------------------

void SimRunner::jitterSleep() {
    const u32 max = jitter_.load(std::memory_order_relaxed);
    if (max == 0) return;
    // Sim-Thread und jeder Planer-Thread schlafen hier nebenlaeufig: ein gemeinsamer Zaehler waere ein
    // Data Race (TSan-Fund M23). Deshalb thread_local (R7 erlaubt das), pro Thread aus der Thread-Id
    // gesaet — eigener Strom, nie core/rng.h. Der Wert steuert nur die Schlafdauer, nie die Sim.
    thread_local u32 state = static_cast<u32>(std::hash<std::thread::id>{}(std::this_thread::get_id())) ^ 0x9e3779b9u;
    state = state * 1664525u + 1013904223u;
    std::this_thread::sleep_for(std::chrono::microseconds(state % (max + 1)));
}

void SimRunner::tickOnce() {
    host_.setAutosaveTicks(autosaveTicks_.load(std::memory_order_relaxed));
    collectPlans(); // Barriere: alle KI-Slots haben ihre (evtl. leere) Liste abgegeben
    {
        std::lock_guard<std::mutex> lk(mx_);
        work_.swap(inbox_); // inbox_ bekommt den geleerten Puffer zurueck: nach dem Aufwaermen ohne Allokation
    }
    sim::Snapshot* target = nullptr;
    const int slot = reserve(target);
    host_.stepWithPlans(work_, viewPlayer_, std::span<const sim::AiPlan>{plans_.data(), planCount_}, *target);
    planCount_ = 0;
    commit(slot, *target, work_);
    work_.clear();
    dispatchPlanning(*target); // fuer den naechsten Tick — die KI hat bis dahin die ganze Tickluecke
}

void SimRunner::execute(Request& r) {
    sim::Snapshot* target = nullptr;
    switch (r.kind) {
    case Request::Kind::Reset: {
        const int slot = reserveBlocking(target);
        if (r.hasSetup) host_.reset(r.setup, *target);
        else host_.reset(*target);
        commitWorldChange(slot, *target, false);
        dispatchPlanning(*target); // die neue Welt braucht sofort einen Plan fuer ihren ersten Tick
        break;
    }
    case Request::Kind::Load: {
        const int slot = reserveBlocking(target);
        LoadResult res;
        res.path = r.path;
        res.error = host_.load(r.path, res.meta, *target);
        if (res.error == data::LoadError::None) {
            // Die Zeitleiste laeuft weiter (Ticks sind absolut), aber es wird **keine** neue Siedlung
            // eingereiht — der geladene Stand hat seine schon.
            // Die Zeitleiste des Stands gewinnt (seit Review 2026-09 im Spielstand): mitgeschickt wird nur noch der
            // Rueckfall fuer aeltere Staende ohne sie. Sonst liefe ein Stand aus `--scenario X` in einer anderen
            // Sitzung mit der Zeitleiste *dieser* Sitzung weiter — anders als ohne Unterbrechung.
            host_.setScenario(res.meta.scenario ? *res.meta.scenario : r.scenario, res.meta.demoActive, false, *target);
            res.scenarioActive = host_.scenarioActive();
            commitWorldChange(slot, *target, false);
            dispatchPlanning(*target);
        }
        // Bei Fehler bleibt die alte Welt stehen und der reservierte Slot unveroeffentlicht.
        {
            std::lock_guard<std::mutex> lk(mx_);
            results_.push_back(std::move(res));
        }
        break;
    }
    case Request::Kind::Scenario: {
        // Neu veroeffentlichen (dieselbe Welt, neuer Szenario-Stand): Snapshot::scenarioActive muss stimmen, und der
        // Replay-Ursprung kommt so aus einem frischen Snapshot. Vorher war es pool_[published_] — nach einem
        // uebersprungenen Publish (Notpuffer spare_) ein aelterer Stand als die Host-Welt, und verifyReplay meldete
        // eine Abweichung, die es nicht gab. `target` ist nie der Slot, den die KI-Planer gerade lesen (reserve
        // schliesst published_ aus); dispatchPlanning sammelt deren Runde ein und plant auf dem neuen Snapshot neu —
        // gleiche Welt, also gleiche Plaene.
        const int slot = reserveBlocking(target);
        host_.setScenario(r.scenario, r.scenarioActive, r.queueSettlement, *target);
        {
            std::lock_guard<std::mutex> lk(mx_);
            if (slot >= 0) {
                pool_[slot].stamp = nowSeconds();
                published_ = slot;
            }
            newOriginLocked(*target, r.queueSettlement);
        }
        dispatchPlanning(*target);
        break;
    }
    case Request::Kind::RunTicks: {
        // Vorspulen: die Ereignisse dabei gehoeren zu Zwischenzustaenden, die es nie zu sehen gab.
        host_.setEventsEnabled(false);
        for (u64 i = 0; i < r.ticks && !stop_.load(std::memory_order_relaxed); ++i) tickOnce();
        host_.setEventsEnabled(true);
        std::lock_guard<std::mutex> lk(mx_);
        events_.clear();
        break;
    }
    }
}

bool SimRunner::drainRequests() {
    std::vector<Request> local;
    {
        std::lock_guard<std::mutex> lk(mx_);
        if (requests_.empty()) return false;
        local.swap(requests_);
        busy_ = true; // requests_ ist jetzt leer, aber der Thread arbeitet noch — sonst kaeme waitIdle zu frueh zurueck
    }
    u64 last = 0;
    for (Request& r : local) {
        execute(r);
        last = r.id;
    }
    {
        std::lock_guard<std::mutex> lk(mx_);
        doneId_ = std::max(doneId_, last);
        busy_ = false;
    }
    cvDone_.notify_all();
    return true;
}

void SimRunner::loop() {
    auto next = Clock::now();
    while (!stop_.load(std::memory_order_relaxed)) {
        if (drainRequests()) {
            next = Clock::now();
            continue;
        }
        const f32 ts = timeScale_.load(std::memory_order_relaxed);
        if (ts <= 0.f) { // Pause: nicht ticken, aber die Uhr nachfuehren, sonst holt sie danach auf
            std::unique_lock<std::mutex> lk(mx_);
            if (requests_.empty() && !stop_.load(std::memory_order_relaxed))
                cvWork_.wait_for(lk, std::chrono::milliseconds(5));
            next = Clock::now();
            continue;
        }
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<f64>(sim::kTickSeconds / static_cast<f64>(ts)));
        const auto now = Clock::now();
        if (now < next) {
            std::this_thread::sleep_for(next - now);
            continue; // nach dem Schlafen erst wieder Anfragen pruefen
        }
        {
            // Tempo **unter demselben Schloss** noch einmal pruefen wie `busy_` gesetzt wird: sonst
            // koennte waehrend des Schlafens oben eine Pause eingetroffen sein, und waitIdle kaeme
            // zurueck, bevor der dann doch noch startende Tick sichtbar ist.
            std::lock_guard<std::mutex> lk(mx_);
            if (timeScale_.load(std::memory_order_relaxed) <= 0.f || !requests_.empty()) continue;
            stats_.lagSeconds = std::chrono::duration<f64>(now - next).count();
            busy_ = true;
        }
        jitterSleep();
        tickOnce();
        {
            std::lock_guard<std::mutex> lk(mx_);
            busy_ = false;
        }
        cvDone_.notify_all();
        next += period;
        if (next < Clock::now() - kMaxCatchupTicks * period) next = Clock::now();
    }
}

void SimRunner::pump(f64 dt) {
    if (thread_.joinable()) return; // im Thread-Modus tickt die Sim selbst
    const f32 ts = timeScale_.load(std::memory_order_relaxed);
    if (ts <= 0.f) return;
    accumulator_ += dt * static_cast<f64>(ts);
    int n = 0;
    while (accumulator_ >= sim::kTickSeconds) {
        tickOnce();
        accumulator_ -= sim::kTickSeconds;
        if (++n >= kMaxCatchupTicks) {
            accumulator_ = std::fmod(accumulator_, sim::kTickSeconds);
            break;
        }
    }
}

// --- Replay -------------------------------------------------------------------------------------

bool SimRunner::verifyReplay(u64& liveHash, u64& replayHash, u64& tick) {
    sim::World origin;
    sim::Scenario sc;
    bool active = false, queued = false;
    u64 startTick = 0, liveTick = 0;
    std::vector<JournalEntry> journal;
    {
        std::lock_guard<std::mutex> lk(mx_);
        if (published_ < 0 || journalOverflow_) return false;
        origin = origin_;
        sc = originScenario_;
        active = originScenarioActive_;
        queued = originQueuedSettlement_;
        startTick = originTick_;
        liveTick = pool_[published_].snap.world.tick;
        liveHash = sim::worldHash(pool_[published_].snap.world);
        journal = journal_;
    }
    if (liveTick < startTick) return false;

    // Zweiter Host auf dem Ursprung. Er bekommt dieselben Defs, dieselbe Sicht-Partei und dieselbe
    // KI-Einstellung — die KI selbst braucht kein Journal, ihr Zustand liegt seit M14 in World::ai.
    SimHost host;
    sim::Snapshot snap;
    host.init(defs_, viewPlayer_, aiEnabled_, snap);
    host.setEventsEnabled(false);
    host.adoptWorld(origin, snap);
    host.setScenario(sc, active, queued, snap);

    usize ji = 0;
    for (u64 t = startTick; t < liveTick; ++t) {
        std::span<const sim::Command> cmds = sim::kNoCommands;
        if (ji < journal.size() && journal[ji].tick == t) cmds = journal[ji++].cmds;
        host.step(cmds, viewPlayer_, snap);
    }
    replayHash = sim::worldHash(snap.world);
    tick = liveTick;
    return true;
}

} // namespace neuland
