#pragma once
#include "core/types.h"

#include <string>
#include <string_view>
#include <type_traits>

// printf-style formatting for player-visible text. Unlike printf, every argument carries its own type: a format string
// from a language file (data/lang.h) can be wrong, but it can never read past an argument or crash.
//
// Understood: %d %i %u %x %X %f %s %% with flags (- + space 0), width, precision and length modifiers (ignored, the
// argument knows its size). On top of that "%2$s" picks an argument by position, so a translation may reorder words.
// No length limit, no locale. Anything else that follows a '%' is printed as it stands.
namespace neuland {

struct FormatArg {
    enum class Kind : u8 { Int, Uint, Float, Text };
    Kind kind;
    union {
        i64 i;
        u64 u;
        f64 f;
    };
    std::string_view s;

    template <class T>
        requires(std::is_integral_v<T> && std::is_signed_v<T>)
    FormatArg(T v) : kind(Kind::Int), i(v) {}
    template <class T>
        requires(std::is_integral_v<T> && std::is_unsigned_v<T>)
    FormatArg(T v) : kind(Kind::Uint), u(v) {}
    FormatArg(f32 v) : kind(Kind::Float), f(static_cast<f64>(v)) {}
    FormatArg(f64 v) : kind(Kind::Float), f(v) {}
    FormatArg(const char* v) : kind(Kind::Text), u(0), s(v ? v : "(null)") {}
    FormatArg(const std::string& v) : kind(Kind::Text), u(0), s(v) {}
    FormatArg(std::string_view v) : kind(Kind::Text), u(0), s(v) {}
};

std::string formatArgs(std::string_view format, const FormatArg* args, usize count);

template <class... A>
std::string fmt(const char* format, const A&... args) {
    if constexpr (sizeof...(A) == 0) return formatArgs(format, nullptr, 0);
    else {
        const FormatArg list[] = {FormatArg(args)...};
        return formatArgs(format, list, sizeof...(A));
    }
}

// Which argument gets printed how, independent of the order in the text: "%d of %s" and "%2$s: %1$d" are both "ds".
// Two texts with the same signature can stand in for each other. Arguments that are never printed show as '-'.
std::string formatSignature(std::string_view format);

} // namespace neuland
