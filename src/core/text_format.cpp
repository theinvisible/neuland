#include "core/text_format.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace neuland {

namespace {

struct Spec {
    int arg = -1; // 0-based; -1 = next one in line
    bool left = false, plus = false, space = false, zero = false;
    int width = 0, precision = -1;
    char conv = 0;
};

constexpr bool digit(char c) { return c >= '0' && c <= '9'; }

int number(std::string_view s, usize& i) {
    int v = 0;
    while (i < s.size() && digit(s[i])) v = std::min(v * 10 + (s[i++] - '0'), 999);
    return v;
}

// s[i] stands behind the '%'. On success i moves behind the specification, otherwise it stays where it was.
bool parseSpec(std::string_view s, usize& i, Spec& out) {
    usize k = i;
    if (k < s.size() && digit(s[k]) && s[k] != '0') { // "2$" or already the width
        usize p = k;
        const int n = number(s, p);
        if (p < s.size() && s[p] == '$') {
            out.arg = n - 1;
            k = p + 1;
        }
    }
    for (; k < s.size(); ++k) {
        if (s[k] == '-') out.left = true;
        else if (s[k] == '+') out.plus = true;
        else if (s[k] == ' ') out.space = true;
        else if (s[k] == '0') out.zero = true;
        else break;
    }
    out.width = number(s, k);
    if (k < s.size() && s[k] == '.') {
        ++k;
        out.precision = number(s, k);
    }
    while (k < s.size() && (s[k] == 'l' || s[k] == 'h' || s[k] == 'z' || s[k] == 'j' || s[k] == 't')) ++k;
    if (k >= s.size()) return false;
    switch (s[k]) {
    case 'd': case 'i': case 'u': case 'x': case 'X': case 'f': case 's': out.conv = s[k]; break;
    default: return false;
    }
    i = k + 1;
    return true;
}

void pad(std::string& out, std::string_view sign, std::string_view body, const Spec& sp, bool numeric) {
    const usize len = sign.size() + body.size();
    const usize fill = static_cast<usize>(sp.width) > len ? static_cast<usize>(sp.width) - len : 0;
    const bool zeros = numeric && sp.zero && !sp.left;
    if (fill && !sp.left && !zeros) out.append(fill, ' ');
    out += sign;
    if (zeros) out.append(fill, '0');
    out += body;
    if (fill && sp.left) out.append(fill, ' ');
}

std::string_view signOf(bool negative, const Spec& sp) { return negative ? "-" : sp.plus ? "+" : sp.space ? " " : ""; }

void putInt(std::string& out, bool negative, u64 magnitude, const Spec& sp) {
    char buf[24];
    const bool hex = sp.conv == 'x' || sp.conv == 'X';
    const auto r = std::to_chars(buf, buf + sizeof buf, magnitude, hex ? 16 : 10);
    if (sp.conv == 'X')
        for (char* c = buf; c != r.ptr; ++c)
            if (*c >= 'a') *c = static_cast<char>(*c - 'a' + 'A');
    pad(out, signOf(negative, sp), {buf, static_cast<usize>(r.ptr - buf)}, sp, true);
}

void putFloat(std::string& out, f64 v, int precision, const Spec& sp) {
    char buf[400]; // a double has at most 309 digits before the point
    const auto r = std::to_chars(buf, buf + sizeof buf, std::fabs(v), std::chars_format::fixed, std::clamp(precision, 0, 60));
    pad(out, signOf(std::signbit(v), sp), {buf, static_cast<usize>(r.ptr - buf)}, sp, std::isfinite(v));
}

void put(std::string& out, const FormatArg& a, const Spec& sp) {
    switch (a.kind) {
    case FormatArg::Kind::Text:
        pad(out, "", sp.conv == 's' && sp.precision >= 0 ? a.s.substr(0, static_cast<usize>(sp.precision)) : a.s, sp, false);
        break;
    case FormatArg::Kind::Float: putFloat(out, a.f, sp.conv == 'f' ? (sp.precision < 0 ? 6 : sp.precision) : 0, sp); break;
    case FormatArg::Kind::Int:
        if (sp.conv == 'f') putFloat(out, static_cast<f64>(a.i), sp.precision < 0 ? 6 : sp.precision, sp);
        else putInt(out, a.i < 0, a.i < 0 ? u64{0} - static_cast<u64>(a.i) : static_cast<u64>(a.i), sp);
        break;
    case FormatArg::Kind::Uint:
        if (sp.conv == 'f') putFloat(out, static_cast<f64>(a.u), sp.precision < 0 ? 6 : sp.precision, sp);
        else putInt(out, false, a.u, sp);
        break;
    }
}

} // namespace

std::string formatArgs(std::string_view f, const FormatArg* args, usize count) {
    std::string out;
    out.reserve(f.size() + count * 8);
    usize i = 0, next = 0;
    while (i < f.size()) {
        const usize pct = f.find('%', i);
        if (pct == std::string_view::npos) {
            out += f.substr(i);
            break;
        }
        out += f.substr(i, pct - i);
        i = pct + 1;
        if (i < f.size() && f[i] == '%') {
            out += '%';
            ++i;
            continue;
        }
        Spec sp;
        if (!parseSpec(f, i, sp)) {
            out += '%';
            continue;
        }
        const usize index = sp.arg >= 0 ? static_cast<usize>(sp.arg) : next++;
        if (index < count) put(out, args[index], sp);
        else out += '?';
    }
    return out;
}

std::string formatSignature(std::string_view f) {
    std::string sig;
    usize i = 0, next = 0;
    while ((i = f.find('%', i)) != std::string_view::npos) {
        ++i;
        if (i < f.size() && f[i] == '%') {
            ++i;
            continue;
        }
        Spec sp;
        if (!parseSpec(f, i, sp)) continue;
        const usize index = sp.arg >= 0 ? static_cast<usize>(sp.arg) : next++;
        if (sig.size() <= index) sig.resize(index + 1, '-');
        // Integers differ only in how they look, the argument brings its own sign.
        sig[index] = sp.conv == 'i' || sp.conv == 'u' ? 'd' : sp.conv == 'X' ? 'x' : sp.conv;
    }
    return sig;
}

} // namespace neuland
