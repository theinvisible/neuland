// sim_headless — Balancing-CLI: Defs + Karte laden, Startkontor, Szenario, N Ticks, Lagertabelle / CSV.
// Kein SDL: nutzt nur anno_core. Pfade relativ zu ANNO_SOURCE_DIR, ueberschreibbar per --defs/--scenario.
#include "core/log.h"
#include "data/defs.h"
#include "data/save.h"
#include "sim/buildings.h"
#include "sim/commands.h"
#include "sim/economy.h"
#include "sim/layout.h"
#include "sim/ai.h"
#include "sim/mapgen.h"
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

using namespace anno;

namespace {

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
              "  --quiet       nur Endtabelle ausgeben");
}

// Spitzenwert des Arbeitsspeichers dieses Prozesses in MiB (0, wenn nicht ermittelbar). Nur hier im Tool —
// anno_core bleibt frei von Plattform-APIs.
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
    std::string defsDir = std::string(ANNO_SOURCE_DIR) + "/assets/defs";
    std::string scenarioFile = std::string(ANNO_SOURCE_DIR) + "/assets/scenarios/demo.json";
    std::string csvFile, saveFile, loadFile, mapFile;
    u64 ticks = 10 * sim::kTicksPerMinute;
    u64 every = 100;
    bool useScenario = true, quiet = false, list = false, report = false, useAi = true, fillRoads = false;
    IVec2 sail{-1, -1}, mapSize{0, 0};

    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        auto next = [&](std::string& out) { if (i + 1 < argc) out = argv[++i]; };
        if (!std::strcmp(a, "--defs")) next(defsDir);
        else if (!std::strcmp(a, "--map")) next(mapFile);
        else if (!std::strcmp(a, "--map-size") && i + 1 < argc) { if (std::sscanf(argv[++i], "%dx%d", &mapSize.x, &mapSize.y) != 2 || mapSize.x <= 0 || mapSize.y <= 0) { usage(); return 2; } }
        else if (!std::strcmp(a, "--scenario")) next(scenarioFile);
        else if (!std::strcmp(a, "--no-scenario")) useScenario = false;
        else if (!std::strcmp(a, "--no-ai")) useAi = false;
        else if (!std::strcmp(a, "--csv")) next(csvFile);
        else if (!std::strcmp(a, "--save")) next(saveFile);
        else if (!std::strcmp(a, "--load")) next(loadFile);
        else if (!std::strcmp(a, "--minutes") && i + 1 < argc) ticks = static_cast<u64>(std::atoll(argv[++i])) * sim::kTicksPerMinute;
        else if (!std::strcmp(a, "--ticks") && i + 1 < argc) ticks = static_cast<u64>(std::atoll(argv[++i]));
        else if (!std::strcmp(a, "--every") && i + 1 < argc) every = static_cast<u64>(std::max(1ll, std::atoll(argv[++i])));
        else if (!std::strcmp(a, "--quiet")) quiet = true;
        else if (!std::strcmp(a, "--list")) list = true;
        else if (!std::strcmp(a, "--report")) report = true;
        else if (!std::strcmp(a, "--fill-roads")) fillRoads = true;
        else if (!std::strcmp(a, "--sail") && i + 1 < argc) { if (std::sscanf(argv[++i], "%d,%d", &sail.x, &sail.y) != 2) { usage(); return 2; } }
        else { usage(); return !std::strcmp(a, "--help") || !std::strcmp(a, "-h") ? 0 : 2; }
    }
    if (quiet) log::setMinLevel(log::Level::Warn);

    data::Defs defs;
    if (!defs.load(defsDir)) return 1;
    if (!mapFile.empty() && !defs.loadIslands(mapFile)) return 1; // andere Karte, dieselben uebrigen Defs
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
        const int kontor = defs.buildingIndex("kontor"), pier = defs.buildingIndex("pier");
        if (kontor < 0 || !sim::placeStartKontor(world, bd, static_cast<u16>(kontor), pier < 0 ? u16{0xFFFF} : static_cast<u16>(pier), 1, 1)) {
            log::error("kein Startkontor");
            return 1;
        }
        // Gegner (M14): je Insel aus ai.json eine KI-Partei mit Kontor, ohne Schiff.
        if (useAi) sim::setupOpponents(world, sd, static_cast<u16>(kontor), pier < 0 ? u16{0xFFFF} : static_cast<u16>(pier));
        const int shipDef = defs.ships().empty() ? -1 : 0;
        ship = shipDef < 0 ? u16{0} : sim::placeStartShip(world, bd, defs.shipDefs(), static_cast<u16>(shipDef), 1);
        if (!ship) log::warn("kein Startschiff");
    }

    std::vector<sim::Command> cmds;
    sim::Scenario sc; // inkl. Zeitleiste (Schiff 1), pro Tick abgefragt
    if (useScenario) {
        if (!defs.loadScenario(scenarioFile, sc)) return 1;
        if (!loaded) cmds = sim::buildSettlement(world, bd, sc); // geladener Stand hat die Siedlung schon
        log::info("szenario: {} Commands, {} Zeitleisten-Schritte", cmds.size(), sc.timeline.size());
    }
    if (sail.x >= 0 && ship) cmds.push_back(sim::MoveShip{ship, sail});
    u64 firstCitizenTick = 0; // erster Tick mit einem bewohnten Haus der Stufe >= 2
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
    auto writeCsv = [&]() {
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
            csv << world.tick << ',' << isl.id << ',' << sim::islandCapacity(world, bd, isl.id, 1) << ',' << world.player(1).money << ',' << residents << ',' << houses << ','
                << working << ',' << idle;
            for (usize g = 0; g < defs.goods().size(); ++g) csv << ',' << isl.city(1).stock[g];
            csv << '\n';
        }
    };
    // --report: je Spielminute eine Zeile Geld / Einwohner je Stufe / Haeuser / Betriebe aktiv
    auto reportRow = [&](bool header) {
        if (!report) return;
        if (header) {
            std::printf("%6s %8s %8s", "Minute", "Gold", "+/-min");
            for (usize t = 0; t < defs.population().tiers.size(); ++t) std::printf(" %10s", defs.population().tiers[t].name.c_str());
            std::printf(" %7s %7s\n", "Haeuser", "aktiv");
            return;
        }
        std::array<sim::TierStats, sim::kMaxTiers> st;
        sim::tierStats(world, sd, st);
        int houses = 0, working = 0, total = 0;
        for (usize i = 1; i < world.buildings.size(); ++i) {
            const sim::Building& b = world.buildings[i];
            if (!b.alive || b.def >= bd.size()) continue;
            if (bd[b.def].residence) ++houses;
            if (bd[b.def].production.active()) { ++total; working += b.status == sim::WorkStatus::Working; }
        }
        const f64 net = static_cast<f64>(sim::taxPerMinuteH(world, sd) - sim::upkeepPerMinuteH(world, bd)) / 100.0;
        std::printf("%6llu %8lld %+8.1f", static_cast<unsigned long long>(world.tick / sim::kTicksPerMinute), static_cast<long long>(world.player(1).money), net);
        for (usize t = 0; t < defs.population().tiers.size(); ++t) std::printf(" %10d", st[t].residents);
        std::printf(" %7d %3d/%-3d\n", houses, working, total);
    };
    reportRow(true);

    // Nur die Tick-Schleife messen; dazu der teuerste einzelne Tick (M18: Spitzen sind schlimmer als Durchsatz)
    // und die Sim-Zaehler (sim/stats.h) ab hier — Aufbau und Szenario zaehlen nicht mit.
    sim::resetSimStats();
    f64 maxTickUs = 0.0;
    u64 maxTick = 0;
    auto stepTimed = [&]() {
        const auto s0 = std::chrono::steady_clock::now();
        sim::step(world, sd, cmds);
        const f64 us = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - s0).count();
        if (us > maxTickUs) { maxTickUs = us; maxTick = world.tick; }
    };
    const auto t0 = std::chrono::steady_clock::now();
    if (ticks > 0) {
        if (ship) sim::timelineCommands(world, sd, sc, world.tick, ship, cmds);
        stepTimed(); // Tick 1 traegt die Szenario-Commands
        if (fillRoads && !loaded) {
            // Stresskarte (M19): jedes freie Land-Tile der Startinsel wird eigene Strasse — misst, was die
            // O(B)-Laeufe je Tick fuer Strassen-Slots bezahlen. Erst nach Tick 1, damit die Siedlung schon steht.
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
        if (t % every == 0) writeCsv();
        if (world.tick % sim::kTicksPerMinute == 0) reportRow(false);
    }
    const f64 sec = std::chrono::duration<f64>(std::chrono::steady_clock::now() - t0).count();

    // Endtabelle je Partei: Geld + Bevoelkerung, dann Lager je besiedelter Insel. Seit M14 spielt nicht mehr
    // nur Partei 1 — ohne die Aufschluesselung waere nicht zu sehen, was die KI zustande bringt.
    for (u8 p = 1; p <= sim::kMaxPlayers; ++p) {
        if (!world.player(p).economic()) continue;
        const char* who = world.player(p).kind == sim::PlayerKind::Human ? "Mensch" : "KI";
        const i64 taxH = sim::taxPerMinuteH(world, sd, p), upkeepH = sim::upkeepPerMinuteH(world, bd, p);
        std::printf("\n== Partei %u (%s): Gold %lld  (Steuern +%.1f, Unterhalt -%.1f je Minute)\n", p, who,
                    static_cast<long long>(world.player(p).money), static_cast<f64>(taxH) / 100.0,
                    static_cast<f64>(upkeepH) / 100.0);
        std::array<sim::TierStats, sim::kMaxTiers> stats;
        sim::tierStats(world, sd, stats, 0, p);
        for (usize t = 0; t < defs.population().tiers.size(); ++t)
            std::printf("  %-10s %3d Haeuser (%d versorgt)  %4d Einwohner\n", defs.population().tiers[t].name.c_str(), stats[t].houses,
                        stats[t].satisfied, stats[t].residents);
        for (const sim::Island& isl : world.islands) { // Steuersaetze gelten je Insel / Stadt
            if (!isl.city(p).kontor) continue;
            std::printf("  Steuer Insel %u '%s':", isl.id, isl.name.c_str());
            for (usize t = 0; t < defs.population().tiers.size(); ++t) std::printf("  %s %u%%", defs.population().tiers[t].name.c_str(), isl.city(p).taxRate[t]);
            std::printf("\n");
        }
        if (p == 1 && firstCitizenTick)
            std::printf("  erster Buerger bei Tick %llu (%.1f Spielminuten)\n", static_cast<unsigned long long>(firstCitizenTick),
                        static_cast<f64>(firstCitizenTick) / sim::kTicksPerMinute);
        for (const sim::Island& isl : world.islands) {
            if (!isl.city(p).kontor) continue; // nur besiedelte Inseln haben ein Lager
            const i32 cap = sim::islandCapacity(world, bd, isl.id, p);
            std::printf("  -- Insel %u '%s'  (Kapazitaet %d pro Ware):", isl.id, isl.name.c_str(), cap);
            for (usize g = 0; g < defs.goods().size(); ++g)
                if (isl.city(p).stock[g] != 0) std::printf("  %s %d", defs.goods()[g].name.c_str(), isl.city(p).stock[g]);
            std::printf("\n");
        }
    }
    // Status-Histogramm pro Def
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
        std::printf("\n== Gebaeude (Liste)\n  %-6s %-14s %-9s %-6s %-5s %-9s %s\n", "Handle", "Def", "Ursprung", "Insel", "Eff.", "Puffer", "Status");
        for (usize i = 1; i < world.buildings.size(); ++i) {
            const sim::Building& b = world.buildings[i];
            if (!b.alive || b.def >= bd.size()) continue;
            char buf[32] = "-";
            if (bd[b.def].production.active()) {
                if (bd[b.def].production.processor()) std::snprintf(buf, sizeof buf, "%d in %d", b.inStock[0], b.outStock);
                else std::snprintf(buf, sizeof buf, "%d", b.outStock);
            } else if (bd[b.def].residence) {
                std::snprintf(buf, sizeof buf, "T%u %uE %d/%d", b.tier, b.residents, b.inStock[0], b.inStock[1]); // Stufe, Einwohner, Vorrat
            }
            std::printf("  %-6u %-14s %3d/%-5d %-6u %3u%%  %-9s %s\n", static_cast<unsigned>(i), bd[b.def].id.c_str(), b.origin.x,
                        b.origin.y, b.island, b.efficiency, buf, sim::workStatusName(b.status));
        }
        int states[sim::kCartStateCount] = {};
        for (const sim::Cart& c : world.carts) ++states[static_cast<usize>(c.state)];
        std::printf("  Karren: %zu (frei %d, unterwegs %d, Rueckweg %d)\n", world.carts.size(), states[0], states[1], states[2]);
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
    }
    // Sim-Zaehler (M18.1): deterministisch und plattformneutral — der Massstab fuer Memo, Index und Pfadgrenze.
    {
        const sim::SimStats& st = sim::simStats();
        usize buildings = 0, roads = 0;
        for (usize i = 1; i < world.buildings.size(); ++i) buildings += world.buildings[i].alive;
        for (const sim::Tile& t : world.tiles) roads += t.roadOwner != 0; // M19: Strassen sind Tile-Bytes
        std::printf("\n== Sim-Zaehler (%llu Ticks, Karte %dx%d, %zu Gebaeude + %zu Strassen, %zu Karren, %zu Schiffe)\n",
                    static_cast<unsigned long long>(ticks), world.size.x, world.size.y, buildings, roads, world.carts.size(), world.ships.size());
        std::printf("  roadReach %llu  roadPath %llu (%llu Tiles)  nav %llu Suchen (%llu Knoten, max %llu)\n",
                    static_cast<unsigned long long>(st.roadReachCalls), static_cast<unsigned long long>(st.roadPathCalls),
                    static_cast<unsigned long long>(st.roadPathNodes), static_cast<unsigned long long>(st.navSearches),
                    static_cast<unsigned long long>(st.navNodes), static_cast<unsigned long long>(st.navMaxNodes));
        std::printf("  Scans: Produzenten %llu  Verbraucher %llu  Hubs %llu\n", static_cast<unsigned long long>(st.producerScans),
                    static_cast<unsigned long long>(st.consumerScans), static_cast<unsigned long long>(st.hubScans));
        usize dead = 0;
        for (usize i = 1; i < world.buildings.size(); ++i) dead += !world.buildings[i].alive;
        std::printf("  Building-Slots %zu (%zu tot)  Strassen-Tiles %zu  sizeof(Tile) %zu  sizeof(Building) %zu\n",
                    world.buildings.size() - 1, dead, roads, sizeof(sim::Tile), sizeof(sim::Building));
        std::printf("  teuerster Tick %llu: %.1f us  |  Peak Working Set %.1f MiB\n", static_cast<unsigned long long>(maxTick), maxTickUs,
                    peakWorkingSetMiB());
    }
    std::printf("\n%llu Ticks (%.1f Spielminuten) in %.3f s = %.0f Ticks/s\nworldHash %016llx\n",
                static_cast<unsigned long long>(world.tick), static_cast<f64>(world.tick) / sim::kTicksPerMinute, sec,
                sec > 0 ? static_cast<f64>(world.tick) / sec : 0.0, static_cast<unsigned long long>(sim::worldHash(world)));
    if (!saveFile.empty()) {
        meta.demoActive = useScenario && !sc.timeline.empty();
        if (!loaded) meta.mapName = defs.mapgen().name; // geladene Staende behalten ihren Namen (v5: "unbekannt")
        if (!data::saveGame(saveFile, world, defs.saveDefs(), meta)) return 1;
        std::error_code ec;
        const auto bytes = std::filesystem::file_size(saveFile, ec);
        std::printf("gespeichert: %s (%llu Bytes)\n", saveFile.c_str(), static_cast<unsigned long long>(ec ? 0 : bytes));
    }
    return 0;
}
