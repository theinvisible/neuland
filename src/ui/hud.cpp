#include "ui/hud.h"

#include "core/hash.h"
#include "core/utf8.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace anno::ui {

namespace {
constexpr u32 kPanelBorderLp = 12, kInsetBorderLp = 6, kButtonBorderLp = 8;

Rect rounded(Rect r) { return {std::round(r.x), std::round(r.y), std::round(r.w), std::round(r.h)}; }
Rect shrink(Rect r, f32 d) { return {r.x + d, r.y + d, std::max(0.f, r.w - 2 * d), std::max(0.f, r.h - 2 * d)}; }

u32 toneColor(Tone t) {
    switch (t) {
    case Tone::Dim: return col::textDim;
    case Tone::Ok: return col::textOk;
    case Tone::Warn: return col::textWarn;
    case Tone::Title: return col::textTitle;
    default: return col::text;
    }
}

// Tint mit Faktor (fuer deaktivierte Rahmen), Alpha bleibt
u32 dim(u32 c, u32 f) {
    const u32 r = ((c & 0xFF) * f) / 255, g = (((c >> 8) & 0xFF) * f) / 255, b = (((c >> 16) & 0xFF) * f) / 255;
    return r | (g << 8) | (b << 16) | (c & 0xFF000000u);
}
} // namespace

void Hud::init(gfx::SpriteBatch* batch, gfx::SpriteLibrary* lib, gfx::Font* font, const HudSprites& sprites, const HudMetrics& metrics) {
    batch_ = batch;
    lib_ = lib;
    font_ = font;
    sp_ = sprites;
    m_ = metrics;
}

// --- Events ------------------------------------------------------------------------------------------------------

void Hud::setViewport(u32 fbW, u32 fbH, f32 uiScale) { lay_ = computeLayout(fbW, fbH, uiScale, m_); }

void Hud::onMotion(Vec2 px) {
    pending_.pos = px;
    in_.pos = px; // Hover soll im laufenden Frame stimmen
}

bool Hud::onMouseDown(int btn, Vec2 px) {
    if (btn < 0 || btn > 2) return false;
    pending_.pos = in_.pos = px;
    pending_.down[btn] = true;
    pending_.pressed[btn] = true;
    capture_[btn] = contains(px) || active_ != 0;
    return capture_[btn];
}

bool Hud::onMouseUp(int btn, Vec2 px) {
    if (btn < 0 || btn > 2) return false;
    pending_.pos = in_.pos = px;
    pending_.down[btn] = false;
    pending_.released[btn] = true;
    const bool c = capture_[btn];
    capture_[btn] = false;
    return c;
}

bool Hud::onWheel(f32 dy, Vec2 px) {
    if (!contains(px)) return false;
    pending_.wheel += dy;
    return true;
}

bool Hud::contains(Vec2 px) const {
    if (lay_.topBar.contains(px) || lay_.sidebar.contains(px)) return true;
    for (const Rect& r : blockersPrev_) // Overlay-Panels (Spielstand/Ton, Hotkey-Uebersicht)
        if (r.contains(px)) return true;
    return false;
}
bool Hud::wantsMouse() const { return contains(in_.pos) || active_ != 0 || capture_[0] || capture_[1] || capture_[2]; }

// --- Frame -------------------------------------------------------------------------------------------------------

void Hud::beginFrame(u32 fbW, u32 fbH, f32 uiScale, f32 spriteScale) {
    setViewport(fbW, fbH, uiScale);
    spriteScale_ = spriteScale;
    blockersPrev_.swap(blockers_);
    blockers_.clear();
    in_.pos = pending_.pos;
    for (int b = 0; b < 3; ++b) {
        in_.down[b] = pending_.down[b];
        in_.pressed[b] = pending_.pressed[b];
        in_.released[b] = pending_.released[b];
        pending_.pressed[b] = pending_.released[b] = false;
    }
    in_.wheel = pending_.wheel;
    pending_.wheel = 0.f;
    widgets_ = 0;
    tooltipSet_ = false;
    lastHovered_ = false;
    inScroll_ = false;
    clip_ = {0.f, 0.f, static_cast<f32>(fbW), static_cast<f32>(fbH)};
}

void Hud::endFrame() {
    if (tooltipSet_ && !tooltip_.empty()) {
        const f32 pad = s(m_.pad), maxW = s(m_.tooltipMaxW);
        std::vector<std::pair<std::string, const InfoLine*>> rows;
        f32 w = 0.f, h = 0.f;
        for (const InfoLine& l : tooltip_) {
            const u32 fpx = l.tone == Tone::Title ? titlePx() : smallPx();
            for (std::string& part : wrap(l.text, fpx, maxW - 2 * pad)) {
                w = std::max(w, textWidth(part, fpx));
                h += lineHeight(fpx) + 2.f;
                rows.emplace_back(std::move(part), &l);
            }
        }
        Rect box{in_.pos.x + s(16), in_.pos.y + s(16), w + 2 * pad, h + 2 * pad};
        if (box.right() > lay_.sidebar.x && lay_.sidebar.contains(in_.pos)) box.x = lay_.sidebar.x - box.w - s(4); // links neben die Leiste
        box = rounded(clampToScreen(box, lay_.sidebar.right(), lay_.sidebar.h));
        layerBase_ = 20.f; // ueber allem, auch ueber Overlay-Panels
        panel(box, gfx::kWhite, Layer::PanelBg);
        f32 y = box.y + pad;
        for (const auto& [part, line] : rows) {
            const u32 fpx = line->tone == Tone::Title ? titlePx() : smallPx();
            text(part, box.x + pad, y, fpx, toneColor(line->tone), Layer::Text);
            y += lineHeight(fpx) + 2.f;
        }
        layerBase_ = 0.f;
    }
    // Wenn kein Widget mehr aktiv ist und keine Taste gedrueckt: Capture loslassen (Sicherheit gegen haengende Drags)
    if (!in_.down[0] && active_ != 0 && !in_.pressed[0]) active_ = 0;
}

// --- Primitive ---------------------------------------------------------------------------------------------------

void Hud::nineSlice(gfx::SpriteId id, u32 borderLp, Rect dst, u32 tint, Layer l) {
    dst = rounded(dst);
    if (dst.w <= 0.f || dst.h <= 0.f) return;
    const gfx::SpriteRegion& r = id != gfx::kInvalidSprite ? lib_->get(id, spriteScale_) : gfx::SpriteRegion{};
    if (!r.valid()) { // Fallback: flache Flaeche
        fill(dst, dim(tint, 90), l);
        return;
    }
    const u32 border = static_cast<u32>(std::lround(static_cast<f32>(borderLp) * spriteScale_));
    const NineSlice n = nineSliceRects(dst, r.w, r.h, border);
    for (int k = 0; k < 9; ++k) {
        const Rect& d = n.dst[k];
        const IRect& sr = n.src[k];
        if (d.w <= 0.f || d.h <= 0.f || sr.w <= 0 || sr.h <= 0) continue;
        const gfx::SpriteRegion sub = gfx::sliceRect(r, static_cast<u32>(sr.x), static_cast<u32>(sr.y), static_cast<u32>(sr.right()), static_cast<u32>(sr.bottom()));
        batch_->drawRect(sub, d.x, d.y, d.w, d.h, tint, depth(l));
    }
}

void Hud::panel(Rect r, u32 tint, Layer l) { nineSlice(sp_.panel, kPanelBorderLp, r, tint, l); }
void Hud::inset(Rect r, u32 tint, Layer l) { nineSlice(sp_.panelInset, kInsetBorderLp, r, tint, l); }

void Hud::fill(Rect r, u32 color, Layer l) {
    r = rounded(r);
    if (r.w <= 0.f || r.h <= 0.f || sp_.pixel == gfx::kInvalidSprite) return;
    const gfx::SpriteRegion& p = lib_->get(sp_.pixel, spriteScale_);
    if (!p.valid()) return;
    // Nur den Kern des Pixel-Sprites nehmen (Rand ist durch Padding/Antialias weich)
    const gfx::SpriteRegion core = p.w > 2 && p.h > 2 ? gfx::sliceRect(p, 1, 1, p.w - 1, p.h - 1) : p;
    batch_->drawRect(core, r.x, r.y, r.w, r.h, color, depth(l));
}

void Hud::icon(gfx::SpriteId id, Rect dst, u32 tint, Layer l) {
    if (id == gfx::kInvalidSprite) return;
    const gfx::SpriteRegion& r = lib_->get(id, spriteScale_);
    if (!r.valid() || r.w == 0 || r.h == 0) return;
    const f32 sc = std::min({dst.w / static_cast<f32>(r.w), dst.h / static_cast<f32>(r.h), 1.f});
    const f32 w = std::round(static_cast<f32>(r.w) * sc), h = std::round(static_cast<f32>(r.h) * sc);
    batch_->drawRect(r, dst.x + std::round((dst.w - w) * 0.5f), dst.y + std::round((dst.h - h) * 0.5f), w, h, tint, depth(l));
}

void Hud::image(const gfx::SpriteRegion& r, Rect dst, u32 tint, Layer l) {
    dst = rounded(dst);
    if (!r.valid() || dst.w <= 0.f || dst.h <= 0.f) return;
    batch_->drawRect(r, dst.x, dst.y, dst.w, dst.h, tint, depth(l));
}

void Hud::dots(Vec2 a, Vec2 b, f32 step, f32 size, u32 color, Layer l) {
    const f32 len = length(b - a);
    const int n = std::max(1, static_cast<int>(len / std::max(1.f, step)));
    for (int i = 0; i <= n; ++i) {
        const Vec2 p = lerp(a, b, static_cast<f32>(i) / static_cast<f32>(n));
        fill({p.x - size * 0.5f, p.y - size * 0.5f, size, size}, color, l);
    }
}

bool Hud::hotspot(const char* id, Rect r, bool* hover, bool* held) {
    bool h = false, d = false;
    const bool clicked = behave(makeId(id), r, true, h, d);
    if (hover) *hover = h;
    if (held) *held = d;
    return clicked;
}

f32 Hud::text(std::string_view utf8, f32 x, f32 y, u32 fontPx, u32 color, Layer l) {
    if (!font_ || !font_->valid()) return x;
    return font_->draw(*batch_, utf8, x, y, fontPx, color, depth(l));
}

void Hud::textRight(std::string_view utf8, Rect r, u32 fontPx, u32 color, Layer l) {
    const f32 w = textWidth(utf8, fontPx);
    text(utf8, r.right() - w, r.y + std::round((r.h - lineHeight(fontPx)) * 0.5f), fontPx, color, l);
}

void Hud::textCentered(std::string_view utf8, Rect r, u32 fontPx, u32 color, Layer l) {
    const f32 w = textWidth(utf8, fontPx);
    text(utf8, r.x + std::round((r.w - w) * 0.5f), r.y + std::round((r.h - lineHeight(fontPx)) * 0.5f), fontPx, color, l);
}

f32 Hud::textWidth(std::string_view utf8, u32 fontPx) { return font_ && font_->valid() ? font_->measure(utf8, fontPx).x : 0.f; }
f32 Hud::lineHeight(u32 fontPx) { return font_ && font_->valid() ? font_->metrics(fontPx).lineHeight() : static_cast<f32>(fontPx); }

std::vector<std::string> Hud::wrap(std::string_view utf8, u32 fontPx, f32 maxW) {
    std::vector<std::string> out;
    if (maxW <= 0.f || textWidth(utf8, fontPx) <= maxW) {
        out.emplace_back(utf8);
        return out;
    }
    std::string line;
    usize i = 0;
    while (i < utf8.size()) {
        usize j = utf8.find(' ', i);
        if (j == std::string_view::npos) j = utf8.size();
        const std::string_view word = utf8.substr(i, j - i);
        const std::string trial = line.empty() ? std::string(word) : line + " " + std::string(word);
        if (!line.empty() && textWidth(trial, fontPx) > maxW) {
            out.push_back(line);
            line = std::string(word);
        } else {
            line = trial;
        }
        i = j + 1;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

// --- Cursor-Layout -----------------------------------------------------------------------------------------------

void Hud::beginContent(Rect r) {
    content_ = r;
    cursor_ = {r.x, r.y};
}

Rect Hud::row(f32 hLp) {
    const f32 h = s(hLp);
    const Rect r{content_.x, cursor_.y, content_.w, h};
    cursor_.y += h;
    return r;
}

void Hud::spacing(f32 lp) { cursor_.y += s(lp); }

// --- Widgets -----------------------------------------------------------------------------------------------------

Hud::WidgetId Hud::makeId(const char* id) const {
    const u32 h = static_cast<u32>(fnv1a(std::string_view(id)) & 0xFFFFFFFFu);
    return h ? h : 1u;
}

bool Hud::mouseInClip(Vec2 p) const { return !inScroll_ || clip_.contains(p); }

bool Hud::behave(WidgetId id, Rect r, bool enabled, bool& hover, bool& held) {
    ++widgets_;
    const bool inside = r.contains(in_.pos) && mouseInClip(in_.pos);
    hover = enabled && inside && (active_ == 0 || active_ == id);
    if (hover && in_.pressed[0]) active_ = id;
    held = active_ == id && (in_.down[0] || in_.pressed[0]);
    bool clicked = false;
    if (active_ == id && in_.released[0]) {
        clicked = hover;
        active_ = 0;
        held = false;
    }
    if (hover) hot_ = id;
    lastHovered_ = hover;
    lastRect_ = r;
    return clicked;
}

void Hud::buttonFrame(Rect r, bool enabled, bool hover, bool held, bool toggled) {
    nineSlice(sp_.button, kButtonBorderLp, r, enabled ? gfx::kWhite : dim(gfx::kWhite, 150), Layer::Frame);
    const Rect in = shrink(rounded(r), s(2));
    if (toggled) fill(in, col::selected, Layer::Frame);
    if (held) fill(in, col::pressed, Layer::Frame);
    else if (hover) fill(in, col::hover, Layer::Frame);
}

void Hud::labelRow(std::string_view utf8, u32 color, u32 fontPx) {
    const u32 fpx = fontPx ? fontPx : bodyPx();
    const Rect r = row(m_.rowH);
    const std::string shown = font_ && font_->valid() ? font_->ellipsize(utf8, fpx, r.w) : std::string(utf8);
    text(shown, r.x, r.y + std::round((r.h - lineHeight(fpx)) * 0.5f), fpx, color);
}

void Hud::header(std::string_view utf8) {
    const Rect r = row(m_.rowH + 6);
    text(utf8, r.x, r.y + std::round((r.h - 2.f - lineHeight(titlePx())) * 0.5f), titlePx(), col::textTitle);
    fill({r.x, r.bottom() - 1.f, r.w, 1.f}, col::separator, Layer::Frame);
}

void Hud::separator() {
    const Rect r = row(6);
    fill({r.x, r.y + std::round(r.h * 0.5f), r.w, 1.f}, col::separator, Layer::Frame);
}

void Hud::infoLines(const InfoLines& lines) {
    for (const InfoLine& l : lines) {
        if (l.tone == Tone::Title) {
            header(l.text);
            continue;
        }
        const u32 fpx = bodyPx();
        for (const std::string& part : wrap(l.text, fpx, content_.w)) {
            const Rect r = row(m_.rowH - 2);
            text(part, r.x, r.y + std::round((r.h - lineHeight(fpx)) * 0.5f), fpx, toneColor(l.tone));
        }
        if (l.progress >= 0.f) {
            const Rect r = row(12);
            progress({r.x, r.y + s(2), r.w, r.h - s(4)}, l.progress, l.progress >= 1.f ? col::barFill : (l.tone == Tone::Warn ? col::barFillWarn : col::barFill));
        }
    }
}

bool Hud::button(const char* id, std::string_view label, Rect r, bool enabled, bool toggled, gfx::SpriteId ic) {
    bool hover = false, held = false;
    const bool clicked = behave(makeId(id), r, enabled, hover, held);
    buttonFrame(r, enabled, hover, held, toggled);
    const u32 color = enabled ? col::text : col::textDim;
    if (ic != gfx::kInvalidSprite) {
        const f32 isz = std::min(r.h - s(6), s(m_.iconSz));
        icon(ic, {r.x + s(6), r.y + std::round((r.h - isz) * 0.5f), isz, isz}, enabled ? gfx::kWhite : dim(gfx::kWhite, 140));
        const Rect tr{r.x + s(6) + isz + s(4), r.y, r.w - s(12) - isz - s(4), r.h};
        text(font_ && font_->valid() ? font_->ellipsize(label, bodyPx(), tr.w) : std::string(label), tr.x, tr.y + std::round((tr.h - lineHeight(bodyPx())) * 0.5f), bodyPx(), color);
    } else {
        const std::string shown = font_ && font_->valid() ? font_->ellipsize(label, bodyPx(), r.w - s(8)) : std::string(label);
        textCentered(shown, r, bodyPx(), color);
    }
    return clicked;
}

bool Hud::iconButton(const char* id, gfx::SpriteId ic, Rect r, bool enabled, bool toggled) {
    bool hover = false, held = false;
    const bool clicked = behave(makeId(id), r, enabled, hover, held);
    buttonFrame(r, enabled, hover, held, toggled);
    icon(ic, shrink(r, s(4)), enabled ? gfx::kWhite : dim(gfx::kWhite, 140));
    return clicked;
}

int Hud::tabBar(Rect r, std::span<const char* const> names, std::span<const gfx::SpriteId> icons, int active) {
    const int n = static_cast<int>(names.size());
    if (n == 0) return active;
    const f32 gap = s(2);
    const f32 w = std::floor((r.w - gap * static_cast<f32>(n - 1)) / static_cast<f32>(n));
    for (int i = 0; i < n; ++i) {
        const Rect tr{r.x + static_cast<f32>(i) * (w + gap), r.y, w, r.h};
        bool hover = false, held = false;
        char id[32];
        std::snprintf(id, sizeof id, "tab#%d", i);
        if (behave(makeId(id), tr, true, hover, held)) active = i;
        buttonFrame(tr, true, hover, held, i == active);
        const gfx::SpriteId ic = static_cast<usize>(i) < icons.size() ? icons[static_cast<usize>(i)] : gfx::kInvalidSprite;
        const u32 fpx = smallPx();
        const f32 tw = textWidth(names[static_cast<usize>(i)], fpx);
        const f32 isz = ic != gfx::kInvalidSprite ? std::min(tr.h - s(8), s(18)) : 0.f;
        const f32 total = isz + (isz > 0 ? s(4) : 0.f) + tw;
        f32 x = tr.x + std::round((tr.w - total) * 0.5f);
        if (isz > 0) {
            icon(ic, {x, tr.y + std::round((tr.h - isz) * 0.5f), isz, isz});
            x += isz + s(4);
        }
        text(names[static_cast<usize>(i)], x, tr.y + std::round((tr.h - lineHeight(fpx)) * 0.5f), fpx, i == active ? col::textTitle : col::text);
    }
    return active;
}

void Hud::progress(Rect r, f32 frac, u32 fillColor, std::string_view overlay) {
    r = rounded(r);
    fill(r, col::barBg, Layer::Frame);
    const f32 f = std::clamp(frac, 0.f, 1.f);
    const Rect in = shrink(r, 1.f);
    if (f > 0.f) fill({in.x, in.y, std::round(in.w * f), in.h}, fillColor, Layer::Icon);
    if (!overlay.empty()) textCentered(overlay, r, smallPx(), col::text);
}

bool Hud::sliderInt(const char* id, Rect r, int& value, int min, int max, int step) {
    const WidgetId wid = makeId(id);
    const bool wasActive = active_ == wid;
    bool hover = false, held = false;
    behave(wid, r, true, hover, held);
    static std::unordered_map<WidgetId, int> startValue; // Wert beim Druecken (fuer "geaendert?")
    const f32 knobW = s(12), knobH = std::min(r.h, s(20));
    const Rect track{r.x + knobW * 0.5f, r.y + std::round((r.h - s(6)) * 0.5f), r.w - knobW, s(6)};
    if (active_ == wid && in_.pressed[0]) startValue[wid] = value;
    if (active_ == wid) value = sliderValue(in_.pos.x, track, min, max, step);
    bool fired = false;
    if (wasActive && in_.released[0]) {
        value = sliderValue(in_.pos.x, track, min, max, step);
        fired = startValue.count(wid) == 0 || startValue[wid] != value;
        startValue.erase(wid);
    }
    fill(track, col::barBg, Layer::Frame);
    const f32 kx = sliderKnobX(value, track, min, max);
    const Rect knob{std::round(kx - knobW * 0.5f), r.y + std::round((r.h - knobH) * 0.5f), knobW, knobH};
    if (sp_.sliderKnob != gfx::kInvalidSprite) icon(sp_.sliderKnob, knob, hover || held ? gfx::kWhite : dim(gfx::kWhite, 220), Layer::Icon);
    else fill(knob, hover || held ? col::textTitle : col::text, Layer::Icon);
    return fired;
}

bool Hud::gridCell(const char* id, Rect r, gfx::SpriteId sprite, int hotkey, bool selected, bool enabled) {
    bool hover = false, held = false;
    const bool clicked = behave(makeId(id), r, enabled, hover, held);
    inset(r, gfx::kWhite, Layer::PanelBg);
    const Rect in = shrink(rounded(r), s(3));
    if (selected) fill(in, col::selected, Layer::Frame);
    icon(sprite, shrink(in, s(2)), enabled ? gfx::kWhite : dim(gfx::kWhite, 120));
    if (held) fill(in, col::pressed, Layer::Icon);
    else if (hover) fill(in, col::hover, Layer::Icon);
    if (!enabled) fill(in, col::disabled, Layer::Icon);
    if (hotkey > 0) {
        const f32 b = s(14);
        const Rect badge{r.x + s(3), r.y + s(3), b, b};
        fill(badge, col::badge, Layer::Icon);
        char t[4];
        std::snprintf(t, sizeof t, "%d", hotkey);
        textCentered(t, badge, smallPx(), col::textTitle);
    }
    return clicked;
}

bool Hud::selectableRow(const char* id, Rect r, std::string_view label, bool selected) {
    bool hover = false, held = false;
    const bool clicked = behave(makeId(id), r, true, hover, held);
    if (selected) fill(r, col::selected, Layer::Frame);
    else if (hover) fill(r, col::hover, Layer::Frame);
    text(font_ && font_->valid() ? font_->ellipsize(label, bodyPx(), r.w - s(8)) : std::string(label), r.x + s(4), r.y + std::round((r.h - lineHeight(bodyPx())) * 0.5f), bodyPx(),
         selected ? col::textTitle : col::text);
    return clicked;
}

void Hud::tooltip(const InfoLines& lines) {
    if (!lastHovered_) return;
    tooltip_ = lines;
    tooltipSet_ = true;
    tooltipAnchor_ = lastRect_;
}

// --- Scroll ------------------------------------------------------------------------------------------------------

void Hud::beginScroll(const char* id, Rect r) {
    const WidgetId wid = makeId(id);
    r = rounded(r);
    const f32 contentH = scrollContent_.count(wid) ? scrollContent_[wid] : 0.f;
    const f32 maxOff = std::max(0.f, contentH - r.h);
    f32 off = std::clamp(scroll_.count(wid) ? scroll_[wid] : 0.f, 0.f, maxOff);
    if (r.contains(in_.pos) && in_.wheel != 0.f) {
        off = std::clamp(off - in_.wheel * s(m_.rowH * 3), 0.f, maxOff);
        in_.wheel = 0.f;
    }
    off = std::round(off);
    scroll_[wid] = off;
    batch_->pushClip({static_cast<i32>(r.x), static_cast<i32>(r.y), static_cast<i32>(r.w), static_cast<i32>(r.h)});
    clip_ = r;
    inScroll_ = true;
    scrollCur_ = {wid, r, r.y - off};
    const f32 barSpace = contentH > r.h ? s(m_.scrollBarW) + s(2) : 0.f;
    beginContent({r.x, r.y - off, r.w - barSpace, 1e6f});
}

void Hud::endScroll() {
    if (!inScroll_) return;
    const f32 contentH = cursor_.y - scrollCur_.startY;
    scrollContent_[scrollCur_.id] = contentH;
    batch_->popClip();
    inScroll_ = false;
    const Rect& r = scrollCur_.rect;
    clip_ = {0.f, 0.f, lay_.sidebar.right(), lay_.sidebar.h};
    if (contentH > r.h && r.h > 0.f) {
        const f32 off = scroll_[scrollCur_.id];
        const f32 maxOff = std::max(1.f, contentH - r.h);
        const f32 barH = std::max(s(20), std::round(r.h * r.h / contentH));
        const f32 barY = r.y + std::round((off / maxOff) * (r.h - barH));
        fill({r.right() - s(m_.scrollBarW), barY, s(m_.scrollBarW), barH}, col::scrollBar, Layer::Icon);
    }
    content_ = {r.x, r.bottom(), r.w, 0.f};
    cursor_ = {r.x, r.bottom()};
}

} // namespace anno::ui
