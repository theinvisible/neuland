#include "core/log.h"

#include <chrono>
#include <cstdio>

namespace anno::log {

namespace {
Level g_minLevel = Level::Debug;

const char* tag(Level l) {
    switch (l) {
    case Level::Debug: return "DBG";
    case Level::Info:  return "INF";
    case Level::Warn:  return "WRN";
    case Level::Error: return "ERR";
    }
    return "???";
}
} // namespace

void setMinLevel(Level level) { g_minLevel = level; }

void write(Level level, std::string_view msg) {
    if (level < g_minLevel) return;
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    const auto ms = duration_cast<milliseconds>(steady_clock::now() - t0).count();
    std::fprintf(level >= Level::Warn ? stderr : stdout, "[%8lld.%03lld] %s %.*s\n",
                 static_cast<long long>(ms / 1000), static_cast<long long>(ms % 1000), tag(level),
                 static_cast<int>(msg.size()), msg.data());
    std::fflush(level >= Level::Warn ? stderr : stdout); // auch bei Redirect sofort sichtbar
}

} // namespace anno::log
