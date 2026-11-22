#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/atlas.h"
#include "gfx/sprite_batch.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct stbtt_fontinfo;

namespace neuland::gfx {

// TTF-Text fuers HUD (M8): stb_truetype rastert Glyphen lazy pro (Pixelgroesse, Codepoint) in einen eigenen
// SpriteAtlas (kleine Seite, premultiplied Weiss -> Tint per Farbe). Positionen ganzzahlig, Glyphen 1:1 texelgenau.
// UTF-8-Eingabe (core/utf8.h), Kerning aus der Schrift. Kein Zeilenumbruch — der Aufrufer zeichnet zeilenweise.
class Font {
public:
    struct Glyph {
        SpriteRegion region;   // leer bei Leerzeichen
        f32 xoff = 0.f, yoff = 0.f; // Bitmap-Versatz relativ zum Pen auf der Baseline (px)
        f32 advance = 0.f;
        int index = 0;         // stb-Glyph-Index (Kerning)
    };
    struct Metrics {
        f32 ascent = 0.f, descent = 0.f, lineGap = 0.f; // descent negativ
        f32 lineHeight() const { return ascent - descent + lineGap; }
    };

    Font();
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    bool init(SDL_GPUDevice* dev, const std::string& ttfPath, u32 pageSize = 1024);
    void shutdown();
    bool valid() const { return !ttf_.empty(); }

    Metrics metrics(u32 px);
    const Glyph& glyph(u32 codepoint, u32 px);
    f32 kern(u32 px, int glyphA, int glyphB);

    // Breite/Hoehe einer Zeile in px (Hoehe = lineHeight).
    Vec2 measure(std::string_view utf8, u32 px);
    // Zeichnet ab (x, yTop); Baseline = yTop + ascent. Liefert das End-x des Pens.
    f32 draw(SpriteBatch& batch, std::string_view utf8, f32 x, f32 yTop, u32 px, u32 color, f32 depth);
    // Kuerzt mit "…", wenn die Zeile breiter als maxW waere.
    std::string ellipsize(std::string_view utf8, u32 px, f32 maxW);

    // Atlas-Upload — vor dem Render-Pass, neben SpriteLibrary::flush.
    void flush(SDL_GPUCommandBuffer* cmd) { atlas_.flush(cmd); }
    u32 pageCount() const { return atlas_.pageCount(); }
    u32 glyphCount() const { return glyphs_; }
    bool dumpPage(u32 page, const std::string& png) { return atlas_.dumpPage(page, png); } // liest die GPU zurueck (F2)

private:
    struct SizeCache {
        u32 px = 0;
        f32 scale = 1.f;
        Metrics metrics;
        std::unordered_map<u32, Glyph> glyphs;
    };
    SizeCache& size(u32 px);

    std::vector<u8> ttf_;
    stbtt_fontinfo* info_ = nullptr;
    SpriteAtlas atlas_;
    std::vector<SizeCache> sizes_;
    std::unordered_map<u64, int> kernUnits_; // (GlyphA << 32 | GlyphB) -> Kerning in Font-Einheiten, groessenunabhaengig
    u32 glyphs_ = 0;
    Glyph empty_{};
};

} // namespace neuland::gfx
