#pragma once
#include <format>
#include <string_view>
#include <utility>

namespace neuland::log {

enum class Level { Debug, Info, Warn, Error };

void write(Level level, std::string_view msg);
void setMinLevel(Level level);

template <class... A>
void debug(std::format_string<A...> fmt, A&&... a) { write(Level::Debug, std::format(fmt, std::forward<A>(a)...)); }
template <class... A>
void info(std::format_string<A...> fmt, A&&... a) { write(Level::Info, std::format(fmt, std::forward<A>(a)...)); }
template <class... A>
void warn(std::format_string<A...> fmt, A&&... a) { write(Level::Warn, std::format(fmt, std::forward<A>(a)...)); }
template <class... A>
void error(std::format_string<A...> fmt, A&&... a) { write(Level::Error, std::format(fmt, std::forward<A>(a)...)); }

} // namespace neuland::log
