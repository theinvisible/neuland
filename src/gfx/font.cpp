#include "gfx/font.h"

#include "core/log.h"
#include "core/utf8.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <stb_truetype.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

namespace neuland::gfx {

Font::Font() = default;
Font::~Font() { shutdown(); }

bool Font::init(SDL_GPUDevice* dev, const std::string& ttfPath, u32 pageSize) {
    std::ifstream f(ttfPath, std::ios::binary);
    if (!f) {
        log::error("font: kann {} nicht oeffnen", ttfPath);
        return false;
    }
    ttf_.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    info_ = new stbtt_fontinfo{};
    if (!stbtt_InitFont(info_, ttf_.data(), stbtt_GetFontOffsetForIndex(ttf_.data(), 0))) {
        log::error("font: {} ist keine lesbare TTF", ttfPath);
        ttf_.clear();
        delete info_;
        info_ = nullptr;
        return false;
    }
    if (!atlas_.init(dev, pageSize, 1)) return false;
    log::info("font: {} ({} KB), Glyph-Atlas {}x{}", ttfPath, ttf_.size() / 1024, pageSize, pageSize);
    return true;
}

void Font::shutdown() {
    atlas_.shutdown();
    sizes_.clear();
    kernUnits_.clear();
    ttf_.clear();
    delete info_;
    info_ = nullptr;
}

Font::SizeCache& Font::size(u32 px) {
    for (SizeCache& s : sizes_)
        if (s.px == px) return s;
    SizeCache s;
    s.px = px;
    s.scale = stbtt_ScaleForPixelHeight(info_, static_cast<f32>(px));
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(info_, &ascent, &descent, &lineGap);
    s.metrics.ascent = std::ceil(static_cast<f32>(ascent) * s.scale);
    s.metrics.descent = std::floor(static_cast<f32>(descent) * s.scale);
    s.metrics.lineGap = std::round(static_cast<f32>(lineGap) * s.scale);
    sizes_.push_back(std::move(s));
    return sizes_.back();
}

Font::Metrics Font::metrics(u32 px) {
    if (!valid()) return {};
    return size(px).metrics;
}

const Font::Glyph& Font::glyph(u32 codepoint, u32 px) {
    if (!valid()) return empty_;
    SizeCache& s = size(px);
    if (auto it = s.glyphs.find(codepoint); it != s.glyphs.end()) return it->second;

    int index = stbtt_FindGlyphIndex(info_, static_cast<int>(codepoint));
    if (index == 0 && codepoint != '?') index = stbtt_FindGlyphIndex(info_, '?'); // fehlendes Zeichen -> '?'
    Glyph g;
    g.index = index;
    int advance = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(info_, index, &advance, &lsb);
    g.advance = static_cast<f32>(advance) * s.scale;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBox(info_, index, s.scale, s.scale, &x0, &y0, &x1, &y1);
    const int w = x1 - x0, h = y1 - y0;
    if (w > 0 && h > 0) {
        std::vector<u8> cov(static_cast<usize>(w) * static_cast<usize>(h));
        stbtt_MakeGlyphBitmap(info_, cov.data(), w, h, w, s.scale, s.scale, index);
        Bitmap bmp;
        bmp.width = static_cast<u32>(w);
        bmp.height = static_cast<u32>(h);
        bmp.pixels.resize(cov.size() * 4);
        for (usize i = 0; i < cov.size(); ++i) { // Coverage -> premultiplied Weiss
            bmp.pixels[i * 4 + 0] = cov[i];
            bmp.pixels[i * 4 + 1] = cov[i];
            bmp.pixels[i * 4 + 2] = cov[i];
            bmp.pixels[i * 4 + 3] = cov[i];
        }
        if (!atlas_.add(bmp, g.region)) log::warn("font: Glyph-Atlas voll (U+{:04X} @ {} px)", codepoint, px);
        g.xoff = static_cast<f32>(x0);
        g.yoff = static_cast<f32>(y0);
        ++glyphs_;
    }
    return s.glyphs.emplace(codepoint, g).first->second;
}

f32 Font::kern(u32 px, int glyphA, int glyphB) {
    if (!valid() || glyphA == 0 || glyphB == 0) return 0.f;
    // stbtt_GetGlyphKernAdvance sucht bei Inter in der GPOS-Tabelle — teuer, und ellipsize/measure/wrap fragen jedes
    // Paar jedes Labels jeden Frame. Der Wert in Font-Einheiten haengt nicht von der Groesse ab: ein Cache fuer alle.
    const u64 key = (static_cast<u64>(static_cast<u32>(glyphA)) << 32) | static_cast<u32>(glyphB);
    auto it = kernUnits_.find(key);
    if (it == kernUnits_.end()) it = kernUnits_.emplace(key, stbtt_GetGlyphKernAdvance(info_, glyphA, glyphB)).first;
    return static_cast<f32>(it->second) * size(px).scale;
}

Vec2 Font::measure(std::string_view utf8, u32 px) {
    if (!valid()) return {};
    f32 x = 0.f;
    int prev = 0;
    usize i = 0;
    while (i < utf8.size()) {
        const u32 cp = utf8Next(utf8, i);
        const Glyph& g = glyph(cp, px);
        if (prev) x += kern(px, prev, g.index);
        x += g.advance;
        prev = g.index;
    }
    return {std::round(x), metrics(px).lineHeight()};
}

f32 Font::draw(SpriteBatch& batch, std::string_view utf8, f32 x, f32 yTop, u32 px, u32 color, f32 depth) {
    if (!valid()) return x;
    const f32 baseline = std::round(yTop) + size(px).metrics.ascent;
    int prev = 0;
    usize i = 0;
    while (i < utf8.size()) {
        const u32 cp = utf8Next(utf8, i);
        const Glyph& g = glyph(cp, px);
        if (prev) x += kern(px, prev, g.index);
        if (g.region.valid()) batch.draw(g.region, x + g.xoff, baseline + g.yoff, color, depth);
        x += g.advance;
        prev = g.index;
    }
    return x;
}

std::string Font::ellipsize(std::string_view utf8, u32 px, f32 maxW) {
    if (!valid() || measure(utf8, px).x <= maxW) return std::string(utf8);
    const f32 dots = measure("…", px).x;
    std::string out;
    f32 x = 0.f;
    int prev = 0;
    usize i = 0;
    while (i < utf8.size()) {
        const usize start = i;
        const u32 cp = utf8Next(utf8, i);
        const Glyph& g = glyph(cp, px);
        const f32 adv = (prev ? kern(px, prev, g.index) : 0.f) + g.advance;
        if (x + adv + dots > maxW) break;
        x += adv;
        prev = g.index;
        out.append(utf8.substr(start, i - start));
    }
    return out + "…";
}

} // namespace neuland::gfx
