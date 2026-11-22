#pragma once
#include "core/types.h"

namespace neuland {

// SplitMix64 — klein, schnell, deterministisch ueber Plattformen.
struct Rng {
    u64 state = 0x9e3779b97f4a7c15ull;

    Rng() = default;
    explicit Rng(u64 seed) : state(seed ^ 0x9e3779b97f4a7c15ull) {}

    u64 next64() {
        state += 0x9e3779b97f4a7c15ull;
        u64 z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    u32 next() { return static_cast<u32>(next64() >> 32); }
    // [0, 1)
    f32 nextF() { return static_cast<f32>(next() >> 8) * (1.f / 16777216.f); }
    // [lo, hi)
    i32 range(i32 lo, i32 hi) { return lo + static_cast<i32>(next64() % static_cast<u64>(hi - lo)); }
};

} // namespace neuland
