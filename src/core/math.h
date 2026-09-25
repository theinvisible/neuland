#pragma once
#include "core/types.h"

#include <algorithm>
#include <cmath>

namespace anno {

struct Vec2 {
    f32 x = 0, y = 0;
    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(f32 s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(f32 s) const { return {x / s, y / s}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    constexpr bool operator==(const Vec2&) const = default;
};

struct IVec2 {
    i32 x = 0, y = 0;
    constexpr IVec2 operator+(IVec2 o) const { return {x + o.x, y + o.y}; }
    constexpr IVec2 operator-(IVec2 o) const { return {x - o.x, y - o.y}; }
    constexpr bool operator==(const IVec2&) const = default;
};

struct Rect {
    f32 x = 0, y = 0, w = 0, h = 0;
    constexpr f32 right() const { return x + w; }
    constexpr f32 bottom() const { return y + h; }
    constexpr bool contains(Vec2 p) const { return p.x >= x && p.y >= y && p.x < right() && p.y < bottom(); }
};

struct IRect {
    i32 x = 0, y = 0, w = 0, h = 0;
    constexpr i32 right() const { return x + w; }
    constexpr i32 bottom() const { return y + h; }
    constexpr bool contains(IVec2 p) const { return p.x >= x && p.y >= y && p.x < right() && p.y < bottom(); }
    constexpr bool operator==(const IRect&) const = default;
};

constexpr f32 lerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }
constexpr Vec2 lerp(Vec2 a, Vec2 b, f32 t) { return {lerp(a.x, b.x, t), lerp(a.y, b.y, t)}; }
inline f32 length(Vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
inline Vec2 normalize(Vec2 v) { const f32 l = length(v); return l > 0 ? v / l : Vec2{}; }
constexpr Vec2 toVec2(IVec2 v) { return {static_cast<f32>(v.x), static_cast<f32>(v.y)}; }

// Vierteldrehung eines *Richtungs*vektors um r Viertel (r mod 4): 1 -> (dy, -dx), 2 -> (-dx, -dy), 3 -> (-dy, dx).
// Das ist der lineare Teil der Kartendrehung (gfx::ViewRot); hier in core, damit der Ton (audio/soundscape.cpp)
// das Panorama ohne gfx-Include mitdrehen kann.
constexpr IVec2 rotQuarter(IVec2 d, int r) {
    switch (r & 3) {
    case 1: return {d.y, -d.x};
    case 2: return {-d.x, -d.y};
    case 3: return {-d.y, d.x};
    default: return d;
    }
}
constexpr Vec2 rotQuarter(Vec2 d, int r) {
    switch (r & 3) {
    case 1: return {d.y, -d.x};
    case 2: return {-d.x, -d.y};
    case 3: return {-d.y, d.x};
    default: return d;
    }
}

} // namespace anno
