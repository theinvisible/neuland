// sim_headless — balancing CLI: load defs + map, starting trading post, scenario, N ticks, stock table / CSV.
// No SDL: uses neuland_core only. Paths are relative to NEULAND_SOURCE_DIR, override with --defs/--scenario.
#include "core/log.h"
#include "data/defs.h"
#include "data/save.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/economy.h"
#include "sim/layout.h"
#include "sim/ai.h"
#include "sim/mapgen.h"
#include "sim/match.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/roads.h"
#include "sim/scenario.h"
#include "sim/ship.h"
#include "sim/stats.h"
#include "sim/world.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

using namespace neuland;

namespace {

// Upgrade level for the hub line (Devlog 065): level 1 = "+1" (Trading post II).
const char* fmtLevel(u8 level) {
    static thread_local char buf[8];
    std::snprintf(buf, sizeof buf, "+%u", static_cast<unsigned>(level));
    return buf;
}

void usage() {
    std::puts("sim_headless [--defs <dir>] [--map <islands.json>] [--map-size WxH] [--scenario <json>|--no-scenario]\n"
              "             [--minutes N | --ticks N] [--csv <file>] [--every N] [--list] [--quiet]\n"
              "  --map <json>  Karte (Inseldefinition) statt <defs>/islands.json — z. B. islands_512.json (M18)\n"
              "  --map-size WxH nur die Kartengroesse ueberschreiben (Inselzentren sind relativ; Scratch-/Speichermessung)\n"
              "  --minutes N   Spielminuten (600 Ticks/Minute, Tick = 0,1 s). Default 10\n"
              "  --ticks N     alternativ exakte Tick-Zahl\n"
              "  --csv <file>  pro --every Ticks eine Zeile: tick,island,capacity,<waren...>\n"
              "  --every N     CSV-Intervall in Ticks (Default 100)\n"
              "  --list        alle Gebaeude mit Handle, Ursprung, Status, Effizienz auflisten\n"
              "  --report      je Spielminute eine Zeile: Gold, Bilanz, Einwohner je Stufe, Haeuser, Betriebe aktiv\n"
              "  --fill-roads  Stresskarte (M19): nach Tick 1 jedes freie Land-Tile der Startinsel als eigene Strasse\n"
              "  --sail X,Y    Schiff bei Tick 1 nach X,Y schicken (Land -> naechstes Wasser)\n"
              "  --save <file> Spielstand am Ende schreiben (data/save.h, JSON)\n"
              "  --load <file> Spielstand statt Neuaufbau laden (Szenario-Zeitleiste laeuft weiter, --ticks 0 = nur pruefen)\n"
              "  --no-ai       keine Gegner aufsetzen (Balancing ohne KI-Rauschen messen)\n"
              "  --no-villages keine Eingeborenendoerfer (M21: Kontrollkarte ohne Handel)\n"
              "  --village N[:profil]  Dorf auf Insel N (trade.json-Profil, Default village_south) statt der Doerfer der Karte; mehrfach\n"
              "  --walkers     Auslastung der Einwohner auf ihren Wegen, gemittelt ueber die letzten 10 Spielminuten\n"
              "  --quiet       nur Endtabelle ausgeben");
}

// Peak memory of this process in MiB (0 if it cannot be determined). Only here in the tool —
// neuland_core stays free of platform APIs.
f64 peakWorkingSetMiB() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return static_cast<f64>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    return 0.0;
#else
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("VmHWM:", 0) == 0) return static_cast<f64>(std::atoll(line.c_str() + 6)) / 1024.0;
    return 0.0;
#endif
}

} // namespace

int main(int argc, char** argv) {
    std::string defsDir = std::string(NEULAND_SOURCE_DIR) + "/assets/defs";
    std::string scenarioFile = std::string(NEULAND_SOURCE_DIR) + "/assets/scenarios/demo.json";
    std::string csvFile, csvAllFile, saveFile, loadFile, mapFile, aiProfile;
    u64 ticks = 10 * sim::kTicksPerMinute;
    u64 every = 100;
    bool useScenario = true, quiet = false, list = false, report = false, reportAll = false, useAi = true, fillRoads = false, aiTiming = false, walkers = false;
    int humanIsland = 0;
    std::vector<std::pair<int, std::string>> opponents; // (island, preset ID or empty)
    IVec2 sail{-1, -1}, mapSize{0, 0};
    bool noVillages = false;                                   // M21: leave out the villages of the map (control map)
    bool noRivers = false;                                     // Devlog 029: leave out the rivers of the map (control map)
    std::vector<std::pair<int, std::string>> villages;         // M21: --village N[:profile] replaces the villages of the map

    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        auto next = [&](std::string& out) { if (i + 1 < argc) out = argv[++i]; };
        if (!std::strcmp(a, "--defs")) next(defsDir);
        else if (!std::strcmp(a, "--map")) next(mapFile);
        else if (!std::strcmp(a, "--map-size") && i + 1 < argc) { if (std::sscanf(argv[++i], "%dx%d", &mapSize.x, &mapSize.y) != 2 || mapSize.x <= 0 || mapSize.y <= 0) { usage(); return 2; } }
        else if (!std::strcmp(a, "--scenario")) next(scenarioFile);
        else if (!std::strcmp(a, "--no-scenario")) useScenario = false;
        else if (!std::strcmp(a, "--no-ai")) useAi = false;
        else if (!std::strcmp(a, "--no-villages")) noVillages = true;
        else if (!std::strcmp(a, "--no-rivers")) noRivers = true;
        else if (!std::strcmp(a, "--village") && i + 1 < argc) {
            const std::string spec = argv[++i];
            const size_t colon = spec.find(':');
            villages.emplace_back(std::atoi(spec.substr(0, colon).c_str()), colon == std::string::npos ? std::string() : spec.substr(colon + 1));
        }
        else if (!std::strcmp(a, "--csv")) next(csvFile);
        else if (!std::strcmp(a, "--save")) next(saveFile);
        else if (!std::strcmp(a, "--load")) next(loadFile);
        else if (!std::strcmp(a, "--minutes") && i + 1 < argc) ticks = static_cast<u64>(std::atoll(argv[++i])) * sim::kTicksPerMinute;
        else if (!std::strcmp(a, "--ticks") && i + 1 < argc) ticks = static_cast<u64>(std::atoll(argv[++i]));
        else if (!std::strcmp(a, "--every") && i + 1 < argc) every = static_cast<u64>(std::max(1ll, std::atoll(argv[++i])));
        else if (!std::strcmp(a, "--quiet")) quiet = true;
        else if (!std::strcmp(a, "--list")) list = true;
        else if (!std::strcmp(a, "--report")) report = true;
        else if (!std::strcmp(a, "--report-all")) report = reportAll = true;
        else if (!std::strcmp(a, "--csv-all")) next(csvAllFile);
        else if (!std::strcmp(a, "--ai-timing")) aiTiming = true;
        else if (!std::strcmp(a, "--walkers")) walkers = true;
        else if (!std::strcmp(a, "--ai-profile")) next(aiProfile);
        else if (!std::strcmp(a, "--human-island") && i + 1 < argc) humanIsland = std::atoi(argv[++i]);
        else if (!std::strcmp(a, "--opponent") && i + 1 < argc) {
            const std::string spec = argv[++i];
            const size_t colon = spec.find(':');
            opponents.emplace_back(std::atoi(spec.substr(0, colon).c_str()), colon == std::string::npos ? std::string() : spec.substr(colon + 1));
        }
        else if (!std::strcmp(a, "--fill-roads")) fillRoads = true;
        else if (!std::strcmp(a, "--sail") && i + 1 < argc) { if (std::sscanf(argv[++i], "%d,%d", &sail.x, &sail.y) != 2) { usage(); return 2; } }
        else { usage(); return !std::strcmp(a, "--help") || !std::strcmp(a, "-h") ? 0 : 2; }
    }
    if (quiet) log::setMinLevel(log::Level::Warn);

    data::Defs defs;
    if (!defs.load(defsDir)) return 1;
    if (!mapFile.empty() && !defs.loadIslands(mapFile)) return 1; // another map, the same other defs
    if (noRivers) defs.disableRivers(); // Devlog 029
    sim::MapGenConfig mapgen = defs.mapgen();
    if (mapSize.x > 0) mapgen.size = mapSize;
    const sim::BuildingDefs bd = defs.buildingDefs();
    const sim::SimDefs sd = useAi ? defs.simDefs() : defs.simDefsNoAi();

    sim::World world;
    data::SaveMeta meta;
    const bool loaded = !loadFile.empty();
    u16 ship = 0;
    if (loaded) {
        const data::LoadError e = data::loadGame(loadFile, defs.saveDefs(), world, meta);
        if (e != data::LoadError::None) {
            log::error("laden fehlgeschlagen: {} ({})", loadFile, data::loadErrorName(e));
            return 1;
        }
        ship = world.ships.empty() ? u16{0} : u16{1};
        std::printf("geladen: %s — Tick %llu, Karte '%s' %dx%d%s, worldHash %016llx\n", loadFile.c_str(), static_cast<unsigned long long>(world.tick),
                    meta.mapName.c_str(), meta.mapSize.x, meta.mapSize.y, meta.migrated ? " (migriert)" : "",
                    static_cast<unsigned long long>(sim::worldHash(world)));
    } else {
        sim::generateWorld(world, mapgen);
        sim::initEconomy(world, defs.population());
        // Starting sequence as in SimHost::reset (M20: sim/match.h): human on island 1 with trading post + ship 1, opponents from ai.json.
        const int kontor = defs.buildingIndex("kontor"), pier = defs.buildingIndex("pier");
        sim::MatchSetup m = sim::defaultMatch(sd, useAi, mapgen); // including the villages of the map (M21)
        if (noVillages) m.villages.clear();
        if (!villages.empty()) {
            m.villages.clear();
            for (const auto& [island, id] : villages) {
                const int vd = id.empty() ? defs.villageIndex("village_south") : defs.villageIndex(id);
                if (vd < 0) { log::warn("unbekanntes Dorf-Profil '{}'", id); continue; }
                m.villages.push_back({static_cast<u8>(std::clamp(island, 1, 255)), static_cast<u16>(vd)});
            }
        }
        if (humanIsland > 0) m.humanIsland = static_cast<u8>(std::clamp(humanIsland, 1, 255));
        auto presetOf = [&](const std::string& id) {
            sim::AiProfile p{};
            if (!defs.hasAi()) return p;
            const sim::AiDef::Preset* pr = defs.ai().preset(id.empty() ? std::string("normal") : id);
            if (pr) return pr->profile;
            log::warn("unbekanntes KI-Preset '{}', normal", id);
            return p;
        };
        if (useAi && !opponents.empty()) {
            m.opponents.clear();
            for (const auto& [island, preset] : opponents) m.opponents.push_back({static_cast<u8>(std::clamp(island, 1, 255)), presetOf(preset.empty() ? aiProfile : preset)});
        } else if (useAi && !aiProfile.empty()) {
            for (sim::OpponentSetup& o : m.opponents) o.profile = presetOf(aiProfile);
        }
        if (kontor < 0 || sim::setupMatch(world, sd, m, static_cast<u16>(kontor), pier < 0 ? u16{0xFFFF} : static_cast<u16>(pier)) < 0) {
            log::error("kein Startkontor");
            return 1;
        }
        ship = world.ships.empty() ? u16{0} : u16{1};
        if (!ship) log::warn("kein Startschiff");
    }

    std::vector<sim::Command> cmds;
    sim::Scenario sc; // including the timeline (ship 1), queried every tick
    if (useScenario) {
        if (loaded && meta.scenario) { // the savegame brings its timeline along (SaveMeta::scenario) — as when loading in the game
            sc = *meta.scenario;
            if (!meta.demoActive) sc.timeline.clear(); // was not running (any more) in the savegame: not here either
        } else if (!defs.loadScenario(scenarioFile, sc)) {
            return 1;
        }
        if (!loaded) cmds = sim::buildSettlement(world, bd, sc); // a loaded savegame already has the settlement
        log::info("szenario: {} Commands, {} Zeitleisten-Schritte", cmds.size(), sc.timeline.size());
    }
    if (sail.x >= 0 && ship) cmds.push_back(sim::MoveShip{ship, sail});
    u64 firstCitizenTick = 0; // first tick with an inhabited house of tier >= 2
    auto checkCitizen = [&]() {
        if (firstCitizenTick) return;
        for (usize i = 1; i < world.buildings.size(); ++i)
            if (world.buildings[i].alive && world.buildings[i].tier >= 2 && world.buildings[i].residents > 0) { firstCitizenTick = world.tick; return; }
    };

    std::ofstream csv;
    if (!csvFile.empty()) {
        csv.open(csvFile);
        if (!csv) {
            log::error("kann {} nicht schreiben", csvFile);
            return 1;
        }
        csv << "tick,island,capacity,money,residents,houses,working,idle";
        for (const data::GoodDef& g : defs.goods()) csv << ',' << g.id;
        csv << '\n';
    }
    std::ofstream csvAll;
    if (!csvAllFile.empty()) { // M20: one line per (island, party with a trading post) — the old CSV stays as it is (comparisons!)
        csvAll.open(csvAllFile);
        if (!csvAll) {
            log::error("kann {} nicht schreiben", csvAllFile);
            return 1;
        }
        csvAll << "tick,player,island,capacity,money,residents,houses,working,idle";
        for (const data::GoodDef& g : defs.goods()) csvAll << ',' << g.id;
        csvAll << '\n';
    }
    auto writeCsvAll = [&]() {
        if (!csvAll) return;
        for (u8 p = 1; p <= sim::kMaxPlayers; ++p) {
            if (!world.player(p).economic()) continue;
            for (const sim::Island& isl : world.islands) {
                if (!isl.city(p).kontor) continue;
                i64 residents = 0;
                int houses = 0, working = 0, idle = 0;
                for (usize i = 1; i < world.buildings.size(); ++i) {
                    const sim::Building& b = world.buildings[i];
                    if (!b.alive || b.island != isl.id || b.owner != p || b.def >= bd.size()) continue;
                    residents += b.residents;
                    if (bd[b.def].residence) ++houses;
                    if (bd[b.def].production.active()) (b.status == sim::WorkStatus::Working ? working : idle)++;
                }
                csvAll << world.tick << ',' << static_cast<int>(p) << ',' << static_cast<int>(isl.id) << ',' << sim::islandCapacity(world, bd, isl.id, p) << ',' << world.player(p).money << ','
                       << residents << ',' << houses << ',' << working << ',' << idle;
                for (usize g = 0; g < defs.goods().size(); ++g) csvAll << ',' << isl.city(p).stock[g];
                csvAll << '\n';
            }
        }
    };
    auto writeCsv = [&]() {
        writeCsvAll();
        if (!csv) return;
        for (const sim::Island& isl : world.islands) {
            i64 residents = 0;
            int houses = 0, working = 0, idle = 0;
            for (usize i = 1; i < world.buildings.size(); ++i) {
                const sim::Building& b = world.buildings[i];
                if (!b.alive || b.island != isl.id || b.def >= bd.size()) continue;
                residents += b.residents;
                if (bd[b.def].residence) ++houses;
                if (bd[b.def].production.active()) (b.status == sim::WorkStatus::Working ? working : idle)++;
            }
            csv << world.tick << ',' << static_cast<int>(isl.id) << ',' << sim::islandCapacity(world, bd, isl.id, 1) << ',' << world.player(1).money << ',' << residents << ',' << houses << ','
                << working << ',' << idle;
            for (usize g = 0; g < defs.goods().size(); ++g) csv << ',' << isl.city(1).stock[g];
            csv << '\n';
        }
    };
    // --report: one line per game minute with money / residents per tier / houses / active workshops
    auto reportRow = [&](bool header) {
        if (!report) return;
        if (header) {
            if (reportAll) std::printf("%2s ", "P");
            std::printf("%6s %8s %8s", "Minute", "Gold", "+/-min");
            for (usize t = 0; t < defs.population().tiers.size(); ++t) std::printf(" %10s", defs.population().tiers[t].name.c_str());
            std::printf(" %7s %7s\n", "Haeuser", "aktiv");
            return;
        }
        // Without --report-all the old line: money of party 1, residents/houses over **all** parties (comparable with earlier
        // runs); with --report-all one line per economic party, everything filtered by owner (M20).
        for (u8 p = 1; p <= (reportAll ? sim::kMaxPlayers : u8{1}); ++p) {
            if (reportAll && !world.player(p).economic()) continue;
            const u8 owner = reportAll ? p : u8{0};
            std::array<sim::TierStats, sim::kMaxTiers> st;
            sim::tierStats(world, sd, st, 0, owner);
            int houses = 0, working = 0, total = 0;
            for (usize i = 1; i < world.buildings.size(); ++i) {
                const sim::Building& b = world.buildings[i];
                if (!b.alive || b.def >= bd.size() || (owner && b.owner != owner)) continue;
                if (bd[b.def].residence) ++houses;
                if (bd[b.def].production.active()) { ++total; working += b.status == sim::WorkStatus::Working; }
            }
            const f64 net = static_cast<f64>(sim::taxPerMinuteH(world, sd, owner) - sim::upkeepPerMinuteH(world, bd, owner)) / 100.0;
            if (reportAll) std::printf("%2u ", p);
            std::printf("%6llu %8lld %+8.1f", static_cast<unsigned long long>(world.tick / sim::kTicksPerMinute), static_cast<long long>(world.player(p).money), net);
            for (usize t = 0; t < defs.population().tiers.size(); ++t) std::printf(" %10d", st[t].residents);
            std::printf(" %7d %3d/%-3d\n", houses, working, total);
        }
    };
    reportRow(true);

    // Time the tick loop only, plus the most expensive single tick (M18: spikes are worse than throughput) and the sim
    // counters (sim/stats.h) from here on — setup and scenario do not count.
    sim::resetSimStats();
    f64 maxTickUs = 0.0;
    u64 maxTick = 0;
    // --ai-timing (M20): the path of the game — plan the parties one by one (aiPlanFor), apply the plans, then the tick without
    // an AI def. Bit-identical to sim::step with AI by construction (M16); here with a clock around every plan (measure, never
    // decide — R5).
    std::array<f64, sim::kMaxPlayers> aiMs{};
    std::array<u64, sim::kMaxPlayers> aiRounds{};
    std::vector<u8> aiSlotBuf;
    std::vector<sim::AiPlan> aiPlans;
    std::vector<sim::PlayerCommand> merged;
    const sim::SimDefs sdNoAi = defs.simDefsNoAi();
    auto stepTimed = [&]() {
        const auto s0 = std::chrono::steady_clock::now();
        if (aiTiming && useAi) {
            sim::aiSlots(world, sd, aiSlotBuf);
            if (aiSlotBuf.size() > aiPlans.size()) aiPlans.resize(aiSlotBuf.size());
            for (usize k = 0; k < aiSlotBuf.size(); ++k) {
                const auto a0 = std::chrono::steady_clock::now();
                sim::aiPlanFor(world, sd, aiSlotBuf[k], aiPlans[k]);
                aiMs[aiSlotBuf[k] - 1] += std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - a0).count();
                ++aiRounds[aiSlotBuf[k] - 1];
            }
            merged.clear();
            u32 seq = 0;
            for (const sim::Command& c : cmds) merged.push_back(sim::PlayerCommand{1, c, seq++});
            sim::aiApply(world, std::span<const sim::AiPlan>{aiPlans.data(), aiSlotBuf.size()}, merged);
            sim::step(world, sdNoAi, std::span<const sim::PlayerCommand>{merged});
        } else {
            sim::step(world, sd, cmds);
        }
        const f64 us = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - s0).count();
        if (us > maxTickUs) { maxTickUs = us; maxTick = world.tick; }
    };
    // --walkers: each house has one resident who fetches everything on foot. How much of the time are they under way? Sampled
    // once per second over the last ten minutes, per house — the mean hides the houses at the rim that cannot keep up.
    constexpr u64 kWalkerWindow = 10 * sim::kTicksPerMinute, kWalkerStep = 10;
    const u64 endTick = world.tick + ticks;
    std::vector<u32> walkerBusy, walkerSeen; // index = building handle
    auto sampleWalkers = [&]() {
        if (!walkers || world.tick % kWalkerStep != 0 || world.tick + kWalkerWindow < endTick) return;
        walkerBusy.resize(world.buildings.size());
        walkerSeen.resize(world.buildings.size());
        for (const sim::Cart& c : world.carts) {
            const sim::Building* b = world.building(c.home);
            if (!b || !bd[b->def].residence || b->residents == 0) continue;
            ++walkerSeen[c.home];
            walkerBusy[c.home] += c.state != sim::CartState::Idle;
        }
    };
    const auto t0 = std::chrono::steady_clock::now();
    if (ticks > 0) {
        if (ship) sim::timelineCommands(world, sd, sc, world.tick, ship, cmds);
        stepTimed(); // tick 1 carries the scenario commands
        if (fillRoads && !loaded) {
            // Stress map (M19): every free land tile of the starting island becomes an own road — measures what the O(B)
            // passes per tick cost for road slots. Only after tick 1, so that the settlement is already there.
            const i32 road = sim::roadDefIndex(bd);
            usize filled = 0;
            if (road >= 0)
                for (i32 y = 0; y < world.size.y; ++y)
                    for (i32 x = 0; x < world.size.x; ++x) {
                        const sim::Tile& t = world.at(x, y);
                        if (t.island != 1 || t.building != 0 || t.roadOwner != 0 || !(bd[static_cast<usize>(road)].terrainMask & sim::terrainBit(t.terrain))) continue;
                        if (sim::placeRoad(world, {x, y}, 1)) ++filled;
                    }
            std::printf("fill-roads: %zu Strassen auf Insel 1\n", filled);
        }
        writeCsv();
    }
    for (u64 t = 1; t < ticks; ++t) {
        cmds.clear();
        if (ship) sim::timelineCommands(world, sd, sc, world.tick, ship, cmds);
        stepTimed();
        checkCitizen();
        sampleWalkers();
        if (t % every == 0) writeCsv();
        if (world.tick % sim::kTicksPerMinute == 0) reportRow(false);
    }
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();

    // Final table per party: money + population, then the stock per settled island. Since M14 party 1 is not the only one
    // that plays — without the breakdown one could not see what the AI achieves.
    for (u8 p = 1; p <= sim::kMaxPlayers; ++p) {
        if (!world.player(p).economic()) continue;
        const char* who = world.player(p).kind == sim::PlayerKind::Human ? "Mensch" : "KI";
        const i64 taxH = sim::taxPerMinuteH(world, sd, p), upkeepH = sim::upkeepPerMinuteH(world, bd, p);
        std::printf("\n== Partei %u (%s): Gold %lld  (Steuern +%.1f, Unterhalt -%.1f je Minute)\n", p, who,
                    static_cast<long long>(world.player(p).money), static_cast<f64>(taxH) / 100.0,
                    static_cast<f64>(upkeepH) / 100.0);
        if (world.player(p).kind == sim::PlayerKind::Ai) { // M20: profile, sea automaton and work of the party
            const sim::AiState& st = world.aiState(p);
            const sim::AiDef::Preset* pr = defs.hasAi() ? defs.ai().presetFor(st.profile) : nullptr;
            const sim::AiPartyStats& ps = sim::simStats().ai[p - 1];
            std::printf("  Profil %s (W%u E%u K%u)  |  See: %s (Insel %u)  |  Runden %llu, Commands %llu, Bauplaetze %llu, Kandidaten %llu, Abrisse %llu, See-Befehle %llu, Wald geschont %llu, Felder gequert %llu, Ketten %llu/%llu/%llu (Suchen/Fenster/direkt)\n",
                        pr ? pr->id.c_str() : "frei", st.profile.economy, st.profile.expansion, st.profile.combat, sim::aiSeaPhaseName(st.sea.phase), st.sea.island,
                        static_cast<unsigned long long>(ps.rounds), static_cast<unsigned long long>(ps.commands), static_cast<unsigned long long>(ps.placeTries),
                        static_cast<unsigned long long>(ps.spotSamples), static_cast<unsigned long long>(ps.demolishes), static_cast<unsigned long long>(ps.seaCommands),
                        static_cast<unsigned long long>(ps.forestSpared), static_cast<unsigned long long>(ps.fieldCrossings), static_cast<unsigned long long>(ps.chainSearches),
                        static_cast<unsigned long long>(ps.chainHits), static_cast<unsigned long long>(ps.chainDirect));
            std::printf("  Ziel: %s %s (Fehlversuche %u)\n", sim::aiGoalName(st.goal), st.goalDef < bd.size() ? bd[st.goalDef].id.c_str() : "-", st.fails);
            // Production chains (Devlog 037): how close do the processors of the party stand to their producers? "direkt" means
            // what the cart needs: an own producer of the (first) input within fetchRadius **and** a road there.
            {
                sim::RoadScratch rs;
                sim::roadReach(world, bd, rs);
                std::vector<IVec2> path;
                int processors = 0, direct = 0, distSum = 0, orphans = 0;
                for (usize i = 1; i < world.buildings.size(); ++i) {
                    const sim::Building& b = world.buildings[i];
                    if (!b.alive || b.owner != p || b.def >= bd.size() || !bd[b.def].production.processor()) continue;
                    const sim::BuildingDef& d = bd[b.def];
                    const IVec2 bfp = sim::footprintOf(bd, b);
                    ++processors;
                    int bestDist = -1;
                    bool anyDirect = false;
                    for (usize j = 1; j < world.buildings.size(); ++j) {
                        const sim::Building& q = world.buildings[j];
                        if (!q.alive || q.owner != p || q.island != b.island || q.def >= bd.size()) continue;
                        const sim::BuildingDef& qd = bd[q.def];
                        if (!qd.production.active() || qd.production.outputGood != d.production.inputs[0].first) continue;
                        const IVec2 qfp = sim::footprintOf(bd, q);
                        const int dist = sim::footprintDistance(b.origin, bfp, q.origin, qfp);
                        if (bestDist < 0 || dist < bestDist) bestDist = dist;
                        if (!anyDirect && dist <= d.fetchRadius && sim::roadPath(world, bd, b.origin, bfp, q.origin, qfp, b.island, p, rs, path))
                            anyDirect = true;
                    }
                    if (bestDist < 0) ++orphans;
                    else distSum += bestDist;
                    if (anyDirect) ++direct;
                    if (list && !anyDirect)
                        std::printf("    Kette ohne direkten Weg: %s @%d/%d (Insel %u), naechster Produzent %d entfernt\n", d.id.c_str(), b.origin.x, b.origin.y, b.island, bestDist);
                }
                if (processors > 0)
                    std::printf("  Ketten: %d Verarbeiter, %d mit direktem Weg zum Produzenten, mittlerer Abstand %.1f, %d ohne Produzenten auf der Insel\n",
                                processors, direct, processors > orphans ? static_cast<f64>(distSum) / static_cast<f64>(processors - orphans) : 0.0, orphans);
            }
            // Colonies (Devlog 101): one without a single building beside trading post and pier is a founding gone wrong
            for (const sim::Island& isl : world.islands) {
                if (!isl.city(p).kontor || isl.id == sim::homeIslandOf(world, p)) continue;
                int n = 0;
                for (usize i = 1; i < world.buildings.size(); ++i) {
                    const sim::Building& b = world.buildings[i];
                    n += b.alive && b.owner == p && b.island == isl.id && b.def < bd.size() && !bd[b.def].pier && !bd[b.def].field && !bd[b.def].hub;
                }
                int others = 0; // parties it shares the island with (Devlog 103)
                for (u8 q = 1; q <= sim::kMaxPlayers; ++q) others += q != p && world.player(q).economic() && isl.city(q).kontor != 0;
                std::printf("  Kolonie Insel %u: %d Gebaeude, %d andere Parteien\n", isl.id, n, others);
            }
            int fleet = 0, yards = 0; // Devlog 108
            for (const sim::Ship& own : world.ships) fleet += own.owner == p;
            for (usize i = 1; i < world.buildings.size(); ++i) {
                const sim::Building& b = world.buildings[i];
                yards += b.alive && b.owner == p && b.def < bd.size() && bd[b.def].production.ship >= 0;
            }
            std::printf("  Flotte: %d Schiffe, %d Werften\n", fleet, yards);
            if (aiTiming && aiRounds[p - 1] > 0)
                std::printf("  Denkzeit %.1f ms gesamt, %.3f ms je Runde (%llu Runden)\n", aiMs[p - 1], aiMs[p - 1] / static_cast<f64>(aiRounds[p - 1]),
                            static_cast<unsigned long long>(aiRounds[p - 1]));
        }
        // Houses without a cart route to an own hub: they stay at "input missing" forever although the island stock is
        // full. "Within the radius" does not mean "on the same road network" (Devlog 033) — roadReach chains across the
        // footprints of market houses, roadPath does not walk over them. hasRoadAccess does not see that.
        {
            sim::RoadScratch hrs;
            sim::roadReach(world, bd, hrs);
            std::vector<IVec2> hpath;
            int homes = 0, stranded = 0;
            for (usize i = 1; i < world.buildings.size(); ++i) {
                const sim::Building& b = world.buildings[i];
                if (!b.alive || b.owner != p || b.def >= bd.size() || !bd[b.def].residence || b.residents == 0) continue;
                ++homes;
                // The same criterion as dispatch since Devlog 043: any own hub of the island that can be reached by
                // road. Whoever shows up here never gets goods and (counted as "connected") keeps the share floor
                // of their city at 0.
                if (sim::roadPathToHub(world, bd, b.origin, sim::footprintOf(bd, b), b.island, p, hrs, hpath)) continue;
                ++stranded;
                if (list)
                    std::printf("    Wohnhaus ohne Karrenweg zum Hub: @%d/%d (Insel %u, Stufe %u, %u Einwohner, Vorrat %d/%d/%d)\n",
                                b.origin.x, b.origin.y, b.island, b.tier, b.residents, b.needStock[0], b.needStock[1], b.needStock[2]);
            }
            if (stranded > 0)
                std::printf("  Wohnhaeuser: %d bewohnt, davon %d ohne Karrenweg zu einem eigenen Hub\n", homes, stranded);
        }
        // Workshops whose goods are left lying (Devlog 044). "Storage full" alone does not say why, and the two causes
        // call for opposite answers:
        //  * **transport jam** — buffer full although the island stock has room for the good. Nobody collects it;
        //    another hub (more carts, shorter ways) is exactly the remedy.
        //  * **overproduction** — the stock is at capacity, and then pickProducer blocks collection anyway.
        //    A market house changes nothing about that, it brings storage 0.
        // So only the first case is counted. Plus the cross-check "does any hub cart reach this workshop at all?" —
        // the same condition as in pickProducer/dispatch: within the radius of the hub **and** a road from the hub
        // there (roadPath does not cross hub footprints, roadReach does).
        {
            sim::RoadScratch prs;
            sim::roadReach(world, bd, prs);
            std::vector<IVec2> ppath;
            int prods = 0, jammed = 0, unreachable = 0;
            for (usize i = 1; i < world.buildings.size(); ++i) {
                const sim::Building& b = world.buildings[i];
                if (!b.alive || b.owner != p || b.def >= bd.size()) continue;
                const sim::BuildingDef& d = bd[b.def];
                if (!d.production.active()) continue;
                ++prods;
                const IVec2 bfp = sim::footprintOf(bd, b);
                bool served = false;
                for (usize h = 1; h < world.buildings.size() && !served; ++h) {
                    const sim::Building& hb = world.buildings[h];
                    if (!hb.alive || hb.owner != p || hb.island != b.island || hb.def >= bd.size()) continue;
                    const sim::BuildingDef& hd = bd[hb.def];
                    if (!hd.hub || h >= prs.hubActive.size() || !prs.hubActive[h]) continue;
                    const IVec2 hfp = sim::footprintOf(bd, hb);
                    if (sim::footprintDistance(hb.origin, hfp, b.origin, bfp) > hd.radius) continue;
                    if (sim::roadPath(world, bd, hb.origin, hfp, b.origin, bfp, b.island, p, prs, ppath)) served = true;
                }
                if (!served) ++unreachable;
                const usize g = static_cast<usize>(d.production.outputGood);
                const int cap = sim::islandCapacity(world, bd, b.island, p, prs.hubActive);
                const int stock = world.city(b.island, p).stock[g];
                const bool jam = b.status == sim::WorkStatus::StorageFull && stock < cap;
                if (jam) ++jammed;
                if (list && (jam || !served))
                    std::printf("    Betrieb ohne Abholung: %s @%d/%d (Insel %u, %s, Puffer %d/%d, Lager %d/%d)%s\n",
                                d.id.c_str(), b.origin.x, b.origin.y, b.island, defs.goods()[g].name.c_str(),
                                b.outStock, d.buffer, stock, cap, served ? "" : "  kein Hub-Karrenweg");
            }
            if (prods > 0 && (jammed > 0 || unreachable > 0))
                std::printf("  Betriebe: %d aktiv, davon %d mit vollem Puffer trotz Platz im Lager, %d ohne Karrenweg von einem eigenen Hub\n",
                            prods, jammed, unreachable);
            // Hub load: how many workshops depend on how many carts? That is the number another market house lowers —
            // the radius alone says nothing about throughput.
            if (list) {
                for (const sim::Island& isl : world.islands) {
                    if (!isl.city(p).kontor) continue;
                    bool any = false;
                    for (usize h = 1; h < world.buildings.size(); ++h) {
                        const sim::Building& hb = world.buildings[h];
                        if (!hb.alive || hb.owner != p || hb.island != isl.id || hb.def >= bd.size()) continue;
                        const sim::BuildingDef& hd = bd[hb.def];
                        if (!hd.hub || h >= prs.hubActive.size() || !prs.hubActive[h]) continue;
                        const IVec2 hfp = sim::footprintOf(bd, hb);
                        int served = 0;
                        for (usize i = 1; i < world.buildings.size(); ++i) {
                            const sim::Building& b = world.buildings[i];
                            if (!b.alive || b.owner != p || b.island != isl.id || b.def >= bd.size()) continue;
                            const sim::BuildingDef& d = bd[b.def];
                            if (!d.production.active()) continue;
                            const IVec2 bfp = sim::footprintOf(bd, b);
                            if (sim::footprintDistance(hb.origin, hfp, b.origin, bfp) > hd.radius) continue;
                            if (sim::roadPath(world, bd, hb.origin, hfp, b.origin, bfp, isl.id, p, prs, ppath)) ++served;
                        }
                        if (!any) std::printf("    Hub-Last Insel %u:", isl.id);
                        any = true;
                        // Plus the measured load of the carts (Devlog 059, world.h: hubCartLoad).
                        std::printf("  %s%s @%d/%d %d Betriebe/%d Karren %d%%", hd.id.c_str(), hb.level ? fmtLevel(hb.level) : "", hb.origin.x, hb.origin.y, served,
                                    sim::cartsAt(hd, hb.level),
                                    sim::hubCartLoadPercent(hb));
                    }
                    if (any) std::printf("\n");
                }
            }
        }
        std::array<sim::TierStats, sim::kMaxTiers> stats;
        sim::tierStats(world, sd, stats, 0, p);
        for (usize t = 0; t < defs.population().tiers.size(); ++t)
            std::printf("  %-10s %3d Haeuser (%d versorgt)  %4d Einwohner\n", defs.population().tiers[t].name.c_str(), stats[t].houses,
                        stats[t].satisfied, stats[t].residents);
        for (usize t = 0; walkers && t < defs.population().tiers.size(); ++t) {
            f64 sum = 0.0, worst = 0.0;
            int houses = 0, busy80 = 0;
            for (usize i = 1; i < world.buildings.size() && i < walkerSeen.size(); ++i) {
                const sim::Building& b = world.buildings[i];
                if (!b.alive || b.owner != p || b.tier != t || walkerSeen[i] == 0 || !bd[b.def].residence) continue;
                const f64 share = 100.0 * walkerBusy[i] / walkerSeen[i];
                sum += share;
                worst = std::max(worst, share);
                busy80 += share >= 80.0;
                ++houses;
            }
            if (houses) std::printf("  Wege %-10s Einwohner zu %.1f %% unterwegs, hoechstens %.1f %%, %d von %d Haeusern ab 80 %%\n",
                                    defs.population().tiers[t].name.c_str(), sum / houses, worst, busy80, houses);
        }
        for (const sim::Island& isl : world.islands) { // tax rates apply per island / city
            if (!isl.city(p).kontor) continue;
            std::printf("  Steuer Insel %u '%s':", isl.id, isl.name.c_str());
            for (usize t = 0; t < defs.population().tiers.size(); ++t) std::printf("  %s %u%%", defs.population().tiers[t].name.c_str(), isl.city(p).taxRate[t]);
            std::printf("\n");
        }
        if (p == 1 && firstCitizenTick)
            std::printf("  erster Buerger bei Tick %llu (%.1f Spielminuten)\n", static_cast<unsigned long long>(firstCitizenTick),
                        static_cast<f64>(firstCitizenTick) / sim::kTicksPerMinute);
        for (const sim::Island& isl : world.islands) {
            if (!isl.city(p).kontor) continue; // only settled islands have a stock
            const i32 cap = sim::islandCapacity(world, bd, isl.id, p);
            std::printf("  -- Insel %u '%s'  (Kapazitaet %d pro Ware):", isl.id, isl.name.c_str(), cap);
            for (usize g = 0; g < defs.goods().size(); ++g)
                if (isl.city(p).stock[g] != 0) std::printf("  %s %d", defs.goods()[g].name.c_str(), isl.city(p).stock[g]);
            std::printf("\n");
        }
    }
    // Native villages (M21): stock and trade volume
    for (usize i = 1; i < world.buildings.size(); ++i) {
        const sim::Building& b = world.buildings[i];
        if (!b.alive || b.def >= bd.size() || !bd[b.def].village.active) continue;
        std::printf("\n== Dorf '%s' auf Insel %u (Partei %u): ", bd[b.def].name.c_str(), b.island, b.owner);
        for (const sim::BuildingDef::Village::Good& g : bd[b.def].village.goods)
            std::printf(" %s %s %d/%d", g.sell ? "verkauft" : "kauft", defs.goodName(g.good), world.city(b.island, b.owner).stock[static_cast<usize>(g.good)], g.limit);
        std::printf("\n  angeschlossen:");
        bool any = false;
        for (u8 p = 1; p <= sim::kMaxPlayers; ++p)
            if (world.player(p).economic() && world.city(b.island, p).kontor && sim::villageLinked(world, bd, b, p)) { std::printf(" Partei %u", p); any = true; }
        std::printf("%s\n", any ? "" : " niemand");
    }
    if (sim::simStats().tradeBought || sim::simStats().tradeSold)
        std::printf("  Handel gesamt: %llu Einheiten gekauft, %llu verkauft\n", static_cast<unsigned long long>(sim::simStats().tradeBought),
                    static_cast<unsigned long long>(sim::simStats().tradeSold));
    for (u8 p = 1; p <= sim::kMaxPlayers; ++p)
        if (const u64 n = sim::simStats().declines[p - 1]) std::printf("  Partei %u: %llu Abstiege\n", p, static_cast<unsigned long long>(n));
    // Status histogram per def
    std::printf("\n== Gebaeude (Status)\n");
    for (usize d = 0; d < bd.size(); ++d) {
        int count[sim::kWorkStatusCount] = {};
        int total = 0;
        for (usize i = 1; i < world.buildings.size(); ++i) {
            const sim::Building& b = world.buildings[i];
            if (!b.alive || b.def != d) continue;
            ++total;
            ++count[static_cast<usize>(b.status)];
        }
        if (!total || !bd[d].production.active()) continue;
        std::printf("  %-14s x%-3d", bd[d].name.c_str(), total);
        for (int s = 1; s < sim::kWorkStatusCount; ++s)
            if (count[s]) std::printf("  %s:%d", sim::workStatusName(static_cast<sim::WorkStatus>(s)), count[s]);
        std::printf("\n");
    }
    if (list) {
        std::printf("\n== Gebaeude (Liste)\n  %-6s %-14s %-9s %-6s %-5s %-13s %s\n", "Handle", "Def", "Ursprung", "Insel", "Eff.", "Puffer", "Status");
        for (usize i = 1; i < world.buildings.size(); ++i) {
            const sim::Building& b = world.buildings[i];
            if (!b.alive || b.def >= bd.size()) continue;
            char buf[96] = "-";
            if (bd[b.def].production.active()) {
                if (bd[b.def].production.processor()) std::snprintf(buf, sizeof buf, "%d in %d", b.inStock[0], b.outStock);
                else std::snprintf(buf, sizeof buf, "%d", b.outStock);
            } else if (bd[b.def].residence) {
                // Tier, residents, stock per need — all needs of the tier, otherwise the distribution is only half measurable
                int n = std::snprintf(buf, sizeof buf, "T%u %uE ", b.tier, b.residents);
                const usize needs = defs.population().slots();
                for (usize k = 0; k < needs && n > 0 && n < static_cast<int>(sizeof buf); ++k)
                    n += std::snprintf(buf + n, sizeof buf - static_cast<usize>(n), "%s%u", k ? "/" : "", b.needStock[k]);
            }
            std::printf("  %-6u %-14s %3d/%-5d %-6u %3u%%  %-13s %s\n", static_cast<unsigned>(i), bd[b.def].id.c_str(), b.origin.x,
                        b.origin.y, b.island, b.efficiency, buf, sim::workStatusName(b.status));
        }
        int states[sim::kCartStateCount] = {};
        for (const sim::Cart& c : world.carts) ++states[static_cast<usize>(c.state)];
        std::printf("  Karren: %zu (frei %d, unterwegs %d, Rueckweg %d)\n", world.carts.size(), states[0], states[1], states[2]);
        // Where the moving ones are right now (tile) — for visual checks: point --cam3d yaw,pitch,distance,x,z there.
        for (const sim::Cart& c : world.carts) {
            if (c.state == sim::CartState::Idle || c.path.empty()) continue;
            const sim::Building* home = world.building(c.home);
            if (!home || home->def >= bd.size()) continue;
            const usize hop = std::min<usize>(c.progress / 100, c.path.size() - 1);
            const IVec2 t = c.path[c.state == sim::CartState::ToHome ? c.path.size() - 1 - hop : hop];
            std::printf("    %-8s von %-12s @%d/%d  bei %d/%d  (%s)\n", bd[home->def].residence ? "Laeufer" : "Karren", bd[home->def].id.c_str(),
                        home->origin.x, home->origin.y, t.x, t.y, c.state == sim::CartState::ToHome ? "Rueckweg" : "Hinweg");
        }
    }
    for (usize i = 0; i < world.ships.size(); ++i) {
        const sim::Ship& s = world.ships[i];
        const IVec2 t = sim::posTile(s.pos);
        std::printf("\n== Schiff %zu '%s': %s bei %d/%d (Heading %u%s)", i + 1, defs.ships()[s.def].name.c_str(), sim::shipStateName(s.state), t.x, t.y,
                    s.heading, s.noPath ? ", kein Weg" : "");
        if (s.state == sim::ShipState::Moving) std::printf(", Ziel %d/%d, %zu Wegpunkte offen", s.target.x, s.target.y, s.path.size() - s.pathIdx);
        std::printf("\n  Laderaum:");
        bool any = false;
        for (const sim::HoldSlot& h : s.hold)
            if (h.good >= 0 && h.amount > 0) { std::printf(" %s %d", defs.goodName(h.good), h.amount); any = true; }
        std::printf("%s\n", any ? "" : " leer");
        if (s.route.active) { // M21: route with all stops
            std::printf("  Route:");
            for (usize k = 0; k < s.route.stops.size(); ++k) {
                const sim::RouteStop& st = s.route.stops[k];
                std::printf("%s Insel %u", k == s.route.next ? " >" : " ", st.island);
                if (st.waitGood >= 0) std::printf(" (wartet auf %s %d)", defs.goodName(st.waitGood), st.waitAmount);
            }
            std::printf("\n");
        }
    }
    // Rivers and bridges (Devlog 029) per island
    for (const sim::Island& isl : world.islands) {
        u32 river = 0, bridges = 0;
        for (i32 y = isl.bbox.y; y < isl.bbox.bottom(); ++y)
            for (i32 x = isl.bbox.x; x < isl.bbox.right(); ++x) {
                const sim::Tile& t = world.at(x, y);
                if (t.island != isl.id || !sim::isRiver(t.terrain)) continue;
                ++river;
                bridges += t.roadOwner != 0;
            }
        if (river) std::printf("  Fluss Insel %u '%s': %u Tiles, %u Bruecken\n", isl.id, isl.name.c_str(), river, bridges);
    }
    // Sim counters (M18.1): deterministic and platform-neutral — the yardstick for memo, index and path limit.
    {
        const sim::SimStats& st = sim::simStats();
        usize buildings = 0, roads = 0;
        for (usize i = 1; i < world.buildings.size(); ++i) buildings += world.buildings[i].alive;
        for (const sim::Tile& t : world.tiles) roads += t.roadOwner != 0; // M19: roads are tile bytes
        std::printf("\n== Sim-Zaehler (%llu Ticks, Karte %dx%d, %zu Gebaeude + %zu Strassen, %zu Karren, %zu Schiffe)\n",
                    static_cast<unsigned long long>(ticks), world.size.x, world.size.y, buildings, roads, world.carts.size(), world.ships.size());
        std::printf("  roadReach %llu  roadPath %llu (%llu Tiles)  nav %llu Suchen (%llu Knoten, max %llu)\n",
                    static_cast<unsigned long long>(st.roadReachCalls), static_cast<unsigned long long>(st.roadPathCalls),
                    static_cast<unsigned long long>(st.roadPathNodes), static_cast<unsigned long long>(st.navSearches),
                    static_cast<unsigned long long>(st.navNodes), static_cast<unsigned long long>(st.navMaxNodes));
        std::printf("  Scans: Produzenten %llu  Verbraucher %llu  Hubs %llu\n", static_cast<unsigned long long>(st.producerScans),
                    static_cast<unsigned long long>(st.consumerScans), static_cast<unsigned long long>(st.hubScans));
        std::printf("  Lager-Rennen: Leerfahrten %llu  Teilladungen %llu  Dispatch gebremst %llu\n",
                    static_cast<unsigned long long>(st.cartLoadsEmpty), static_cast<unsigned long long>(st.cartLoadsShort),
                    static_cast<unsigned long long>(st.cartBlockedShare));
        usize dead = 0;
        for (usize i = 1; i < world.buildings.size(); ++i) dead += !world.buildings[i].alive;
        usize stone = 0;
        for (const sim::Tile& t : world.tiles) stone += t.roadOwner != 0 && t.roadType == sim::kRoadStone;
        std::printf("  Building-Slots %zu (%zu tot)  Strassen-Tiles %zu (davon Stein %zu)  sizeof(Tile) %zu  sizeof(Building) %zu\n",
                    world.buildings.size() - 1, dead, roads, stone, sizeof(sim::Tile), sizeof(sim::Building));
        std::printf("  teuerster Tick %llu: %.1f us  |  Peak Working Set %.1f MiB\n", static_cast<unsigned long long>(maxTick), maxTickUs,
                    peakWorkingSetMiB());
    }
    std::printf("\n%llu Ticks (%.1f Spielminuten) in %.3f s = %.0f Ticks/s\nworldHash %016llx\n",
                static_cast<unsigned long long>(world.tick), static_cast<f64>(world.tick) / sim::kTicksPerMinute, sec,
                sec > 0 ? static_cast<f64>(world.tick) / sec : 0.0, static_cast<unsigned long long>(sim::worldHash(world)));
    if (!saveFile.empty()) {
        meta.demoActive = useScenario && !sc.timeline.empty();
        meta.scenario = useScenario ? sc : sim::Scenario{};
        if (!loaded) meta.mapName = defs.mapgen().name; // loaded savegames keep their name (v5: "unbekannt")
        if (!data::saveGame(saveFile, world, defs.saveDefs(), meta)) return 1;
        std::error_code ec;
        const auto bytes = std::filesystem::file_size(saveFile, ec);
        std::printf("gespeichert: %s (%llu Bytes)\n", saveFile.c_str(), static_cast<unsigned long long>(ec ? 0 : bytes));
    }
    return 0;
}
