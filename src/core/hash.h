#pragma once
#include "core/types.h"

#include <string_view>

namespace neuland {

// FNV-1a 64 bit
constexpr u64 fnv1a(const void* data, usize len, u64 seed = 0xcbf29ce484222325ull) {
    const auto* p = static_cast<const u8*>(data);
    u64 h = seed;
    for (usize i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

constexpr u64 fnv1a(std::string_view s, u64 seed = 0xcbf29ce484222325ull) {
    u64 h = seed;
    for (const char c : s) {
        h ^= static_cast<u8>(c);
        h *= 0x100000001b3ull;
    }
    return h;
}

} // namespace neuland
