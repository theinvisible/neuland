#include "ui/hud.h"

#include "core/hash.h"
#include "core/utf8.h"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace neuland::ui {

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

// Fokus weiterschalten (M22). Laeuft zur Event-Zeit: `focusables_` traegt dann noch die Liste des
// zuletzt gezeichneten Frames — beginFrame() leert sie erst danach. Deshalb wirkt Tab sofort, und eine
// Taste, die im selben Frame nachkommt (Pfeil am Regler), findet den neuen Fokus schon vor.
void Hud::advanceFocus(int step) {
    const auto first = focusables_.begin() + static_cast<std::ptrdiff_t>(focusHasOverlay_ ? focusOverlayFirst_ : 0);
    if (first == focusables_.end()) return;
    const auto it = std::find(first, focusables_.end(), focused_);
    const int n = static_cast<int>(focusables_.end() - first);
    int next = 0;
    if (it == focusables_.end()) {
        next = step > 0 ? 0 : n - 1; // ohne Fokus: vorne bzw. hinten anfangen
    } else {
        next = static_cast<int>(it - first) + step;
        next = (next % n + n) % n; // rundherum
    }
    focused_ = *(first + next);
}

// Der Zehnerblock meldet immer die KP-*Scancodes* (KP_6 = 94, nicht RIGHT = 79); ohne NumLock ist der
// *Keycode* aber SDLK_RIGHT. Da das HUD ueber Scancodes arbeitet, wird hier darauf normiert. Mit
// NumLock an bleibt SDLK_KP_6 stehen — die KP-Scancodes gelten unten ohnehin als Zweitbelegung.
static u16 navScancode(u16 scancode, u32 keycode) {
    switch (keycode) {
    case SDLK_LEFT: return SDL_SCANCODE_LEFT;
    case SDLK_RIGHT: return SDL_SCANCODE_RIGHT;
    case SDLK_UP: return SDL_SCANCODE_UP;
    case SDLK_DOWN: return SDL_SCANCODE_DOWN;
    case SDLK_HOME: return SDL_SCANCODE_HOME;
    case SDLK_END: return SDL_SCANCODE_END;
    case SDLK_PAGEUP: return SDL_SCANCODE_PAGEUP;
    case SDLK_PAGEDOWN: return SDL_SCANCODE_PAGEDOWN;
    case SDLK_DELETE: return SDL_SCANCODE_DELETE;
    case SDLK_RETURN: return SDL_SCANCODE_RETURN;
    default: return scancode;
    }
}

bool Hud::onKey(u16 scancodeIn, u32 keycode, bool ctrl, bool shift) {
    const u16 scancode = navScancode(scancodeIn, keycode);
    bool mine = false;
    switch (scancode) {
    case SDL_SCANCODE_TAB:
        // Tab bleibt im Spiel "naechstes Schiff"; nur in einem schwebenden Fenster wandert der Fokus.
        mine = focusHasOverlay_ || focused_ != 0;
        break;
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_RIGHT:
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_HOME:
    case SDL_SCANCODE_END:
    case SDL_SCANCODE_PAGEUP:
    case SDL_SCANCODE_PAGEDOWN:
    // Der Zehnerblock zaehlt als Zweitbelegung der Navigation (mit NumLock an meldet SDL KP_4/KP_6
    // statt LEFT/RIGHT). Ziffern tippen laeuft ueber SDL_EVENT_TEXT_INPUT und bleibt davon unberuehrt.
    case SDL_SCANCODE_KP_4:
    case SDL_SCANCODE_KP_6:
    case SDL_SCANCODE_KP_8:
    case SDL_SCANCODE_KP_2:
    case SDL_SCANCODE_KP_7:
    case SDL_SCANCODE_KP_1:
    case SDL_SCANCODE_KP_9:
    case SDL_SCANCODE_KP_3:
    case SDL_SCANCODE_ESCAPE:
        mine = focused_ != 0;
        break;
    default:
        mine = false;
        break;
    }
    if (!mine) return false;
    if (scancode == SDL_SCANCODE_ESCAPE) { // Fokus abgeben, ohne die Taste weiterzugeben
        focused_ = 0;
        return true;
    }
    if (scancode == SDL_SCANCODE_TAB) {
        advanceFocus(shift ? -1 : 1);
        return true;
    }
    keysPending_.push_back({scancode, ctrl, shift});
    return true;
}

// Systemtastatur: SDL uebergibt fertige UTF-8-Stuecke (auch aus einer IME). Nur ein fokussiertes
// Textfeld verbraucht sie; sonst verfallen sie beim naechsten beginFrame.
void Hud::onText(std::string_view utf8) {
    if (textFocus_) textPending_.append(utf8);
}

bool Hud::contains(Vec2 px) const {
    if (lay_.topBar.contains(px) || lay_.sidebar.contains(px)) return true;
    for (const Rect& r : blockersPrev_) // Overlay-Panels (Spielstand/Ton, Hotkey-Uebersicht)
        if (r.contains(px)) return true;
    return false;
}
bool Hud::wantsMouse() const { return contains(in_.pos) || active_ != 0 || capture_[0] || capture_[1] || capture_[2]; }

// --- Frame -------------------------------------------------------------------------------------------------------

void Hud::beginFrame(u32 fbW, u32 fbH, f32 uiScale, f32 dt) {
    setViewport(fbW, fbH, uiScale);
    caretBlink_ = std::fmod(caretBlink_ + std::max(0.f, dt), 1.f); // Caret blinkt im Sekundentakt
    blockersPrev_.swap(blockers_);
    blockers_.clear();
    in_.pos = pending_.pos;
    for (int b = 0; b < 3; ++b) {
        in_.down[b] = pending_.down[b];
        in_.pressed[b] = pending_.pressed[b];
        in_.released[b] = pending_.released[b];
        pending_.pressed[b] = pending_.released[b] = false;
    }
    pressTaken_ = false;
    in_.wheel = pending_.wheel;
    pending_.wheel = 0.f;
    keys_.swap(keysPending_);
    keysPending_.clear();
    textIn_.swap(textPending_);
    textPending_.clear();
    textFocus_ = textFocusNow_;
    textFocusNow_ = false;
    focusables_.clear();
    focusOverlayFirst_ = 0;
    focusHasOverlay_ = false;
    widgets_ = 0;
    tooltipSet_ = false;
    lastHovered_ = false;
    if (!comboSeen_) comboOpen_ = 0; // ihr Widget kam nicht mehr vor
    comboSeen_ = false;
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

    // Fokus (M22): einen Fokus aufgeben, dessen Widget in diesem Frame nicht mehr aufgetreten ist
    // (Panel zu, Tab gewechselt, Liste kuerzer geworden). Tab selbst wirkt schon in onKey().
    const auto first = focusables_.begin() + static_cast<std::ptrdiff_t>(focusHasOverlay_ ? focusOverlayFirst_ : 0);
    if (focused_ != 0 && std::find(first, focusables_.end(), focused_) == focusables_.end()) focused_ = 0;
    keys_.clear();
    textIn_.clear();
}

// --- Primitive ---------------------------------------------------------------------------------------------------

void Hud::nineSlice(gfx::SpriteId id, u32 borderLp, Rect dst, u32 tint, Layer l) {
    dst = rounded(dst);
    if (dst.w <= 0.f || dst.h <= 0.f) return;
    const gfx::SpriteRegion& r = id != gfx::kInvalidSprite ? lib_->get(id) : gfx::SpriteRegion{};
    if (!r.valid()) { // Fallback: flache Flaeche
        fill(dst, dim(tint, 90), l);
        return;
    }
    const u32 border = static_cast<u32>(std::lround(static_cast<f32>(borderLp) * lay_.uiScale));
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
    const gfx::SpriteRegion& p = lib_->get(sp_.pixel);
    if (!p.valid()) return;
    // Nur den Kern des Pixel-Sprites nehmen (Rand ist durch Padding/Antialias weich)
    const gfx::SpriteRegion core = p.w > 2 && p.h > 2 ? gfx::sliceRect(p, 1, 1, p.w - 1, p.h - 1) : p;
    batch_->drawRect(core, r.x, r.y, r.w, r.h, color, depth(l));
}

void Hud::icon(gfx::SpriteId id, Rect dst, u32 tint, Layer l) {
    if (id == gfx::kInvalidSprite) return;
    icon(lib_->get(id), dst, tint, l);
}

void Hud::icon(const gfx::SpriteRegion& r, Rect dst, u32 tint, Layer l) {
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

// Solange eine Combo-Liste offen ist, gehoert ihre Flaeche ihr allein — sonst bekaeme das Widget
// darunter denselben Klick. Waehrend die Liste selbst zeichnet (comboDrawing_) gilt das nicht.
bool Hud::popupBlocks(Vec2 p) const { return comboOpen_ != 0 && !comboDrawing_ && comboPopup_.contains(p); }

// Fokus-Anmeldung (M22). Die Reihenfolge dieser Liste ist die Tab-Ordnung (ausgewertet in onKey);
// hier faellt nur ab, ob dieses Widget gerade den Fokus hat — und der Rahmen, damit man es sieht.
bool Hud::focusable(WidgetId id, Rect r, bool enabled) {
    if (!enabled) return false;
    if (layerBase_ > 0.f && !focusHasOverlay_) { // erstes Widget eines schwebenden Fensters
        focusHasOverlay_ = true;
        focusOverlayFirst_ = focusables_.size();
    }
    focusables_.push_back(id);
    if (focused_ != id) return false;
    focusRing(r);
    return true;
}

void Hud::focusRing(Rect r) {
    r = rounded(shrink(r, -s(1)));
    const f32 t = std::max(1.f, s(1));
    fill({r.x, r.y, r.w, t}, col::textTitle, Layer::Icon);
    fill({r.x, r.bottom() - t, r.w, t}, col::textTitle, Layer::Icon);
    fill({r.x, r.y, t, r.h}, col::textTitle, Layer::Icon);
    fill({r.right() - t, r.y, t, r.h}, col::textTitle, Layer::Icon);
}

bool Hud::takeKey(u16 scancode, bool ctrl) {
    for (usize i = 0; i < keys_.size(); ++i)
        if (keys_[i].scancode == scancode && keys_[i].ctrl == ctrl) {
            keys_.erase(keys_.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    return false;
}

bool Hud::activated(WidgetId id) {
    if (focused_ != id) return false;
    return takeKey(SDL_SCANCODE_SPACE) || takeKey(SDL_SCANCODE_RETURN) || takeKey(SDL_SCANCODE_KP_ENTER);
}

bool Hud::behave(WidgetId id, Rect r, bool enabled, bool& hover, bool& held) {
    ++widgets_;
    const bool inside = r.contains(in_.pos) && mouseInClip(in_.pos) && !popupBlocks(in_.pos);
    hover = enabled && inside && (active_ == 0 || active_ == id);
    if (hover && in_.pressed[0] && !pressTaken_) { // a press makes the widget active and gives it the focus (M22)
        active_ = focused_ = id;
        // active_ alone does not protect a tap: it is 0 again after the release below, and a widget drawn later at the
        // same spot (the scroll bar over a row) would take the same press once more.
        pressTaken_ = true;
    }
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

void Hud::infoLines(const InfoLines& lines, std::span<const gfx::SpriteId> goodIcons) {
    for (const InfoLine& l : lines) {
        if (l.tone == Tone::Title) {
            header(l.text);
            continue;
        }
        const u32 fpx = bodyPx();
        const gfx::SpriteId ic = l.good >= 0 && static_cast<usize>(l.good) < goodIcons.size() ? goodIcons[static_cast<usize>(l.good)] : gfx::kInvalidSprite;
        const f32 isz = s(m_.rowH - 6), indent = ic != gfx::kInvalidSprite ? isz + s(6) : 0.f;
        bool firstRow = true;
        for (const std::string& part : wrap(l.text, fpx, content_.w - indent)) {
            const Rect r = row(m_.rowH - 2);
            if (firstRow && ic != gfx::kInvalidSprite) icon(ic, {r.x, r.y + std::round((r.h - isz) * 0.5f), isz, isz});
            firstRow = false;
            text(part, r.x + indent, r.y + std::round((r.h - lineHeight(fpx)) * 0.5f), fpx, toneColor(l.tone));
        }
        if (l.progress >= 0.f) {
            const Rect r = row(12);
            progress({r.x, r.y + s(2), r.w, r.h - s(4)}, l.progress, l.progress >= 1.f ? col::barFill : (l.tone == Tone::Warn ? col::barFillWarn : col::barFill));
        }
    }
}

bool Hud::button(const char* id, std::string_view label, Rect r, bool enabled, bool toggled, gfx::SpriteId ic) {
    const WidgetId wid = makeId(id);
    bool hover = false, held = false;
    bool clicked = behave(wid, r, enabled, hover, held);
    if (focusable(wid, r, enabled) && activated(wid)) clicked = true; // Space/Enter (M22)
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
    const WidgetId wid = makeId(id);
    bool hover = false, held = false;
    bool clicked = behave(wid, r, enabled, hover, held);
    if (focusable(wid, r, enabled) && activated(wid)) clicked = true;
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
    // Pressed and released within one frame (touchpad tap, low frame rate): behave() has already let go of the widget
    // again, only its return value tells.
    const bool tapped = behave(wid, r, true, hover, held) && !wasActive;
    const f32 knobW = s(12), knobH = std::min(r.h, s(20));
    const Rect track{r.x + knobW * 0.5f, r.y + std::round((r.h - s(6)) * 0.5f), r.w - knobW, s(6)};
    if ((active_ == wid || tapped) && in_.pressed[0]) sliderStart_[wid] = value;
    if (active_ == wid) value = sliderValue(in_.pos.x, track, min, max, step);
    bool fired = false;
    if ((wasActive || tapped) && in_.released[0]) {
        value = sliderValue(in_.pos.x, track, min, max, step);
        fired = sliderStart_.count(wid) == 0 || sliderStart_[wid] != value;
        sliderStart_.erase(wid);
    }
    fill(track, col::barBg, Layer::Frame);
    // Tastatur (M22): der Maus-Pfad meldet erst beim Loslassen, jeder Tastendruck meldet sofort.
    if (focusable(wid, r, true)) {
        const int st = std::max(1, step), before = value;
        while (takeKey(SDL_SCANCODE_LEFT) || takeKey(SDL_SCANCODE_KP_4)) value -= st;
        while (takeKey(SDL_SCANCODE_RIGHT) || takeKey(SDL_SCANCODE_KP_6)) value += st;
        while (takeKey(SDL_SCANCODE_PAGEDOWN) || takeKey(SDL_SCANCODE_KP_3)) value -= 10 * st;
        while (takeKey(SDL_SCANCODE_PAGEUP) || takeKey(SDL_SCANCODE_KP_9)) value += 10 * st;
        if (takeKey(SDL_SCANCODE_HOME) || takeKey(SDL_SCANCODE_KP_7)) value = min;
        if (takeKey(SDL_SCANCODE_END) || takeKey(SDL_SCANCODE_KP_1)) value = max;
        value = std::clamp(value, min, max);
        if (value != before) fired = true;
    }
    const f32 kx = sliderKnobX(value, track, min, max);
    const Rect knob{std::round(kx - knobW * 0.5f), r.y + std::round((r.h - knobH) * 0.5f), knobW, knobH};
    if (sp_.sliderKnob != gfx::kInvalidSprite) icon(sp_.sliderKnob, knob, hover || held ? gfx::kWhite : dim(gfx::kWhite, 220), Layer::Icon);
    else fill(knob, hover || held ? col::textTitle : col::text, Layer::Icon);
    return fired;
}

bool Hud::gridCell(const char* id, Rect r, const gfx::SpriteRegion& image, int hotkey, bool selected, bool enabled, std::string_view note) {
    const WidgetId wid = makeId(id);
    bool hover = false, held = false;
    bool clicked = behave(wid, r, enabled, hover, held);
    if (focusable(wid, r, enabled) && activated(wid)) clicked = true;
    inset(r, gfx::kWhite, Layer::PanelBg);
    const Rect in = shrink(rounded(r), s(3));
    if (selected) fill(in, col::selected, Layer::Frame);
    icon(image, shrink(in, s(2)), enabled ? gfx::kWhite : dim(gfx::kWhite, 120));
    if (held) fill(in, col::pressed, Layer::Icon);
    else if (hover) fill(in, col::hover, Layer::Icon);
    if (!note.empty()) {
        const f32 h = s(15);
        const Rect strip{in.x, in.bottom() - h, in.w, h};
        fill(strip, col::badge, Layer::Icon);
        textCentered(note, strip, smallPx(), col::textWarn);
    }
    if (hotkey > 0) {
        const f32 b = s(14);
        const Rect badge{r.x + s(3), r.y + s(3), b, b};
        fill(badge, col::badge, Layer::Icon);
        textCentered(std::to_string(hotkey), badge, smallPx(), col::textTitle);
    }
    return clicked;
}

// Checkbox (M22). Vorher war An/Aus ein `button(..., toggled)` mit Textwechsel — die ganze Zeile ist
// die Klickflaeche, damit auch die Beschriftung trifft.
bool Hud::checkbox(const char* id, Rect r, std::string_view label, bool& value, bool enabled) {
    const WidgetId wid = makeId(id);
    bool hover = false, held = false;
    bool clicked = behave(wid, r, enabled, hover, held);
    if (focusable(wid, r, enabled) && activated(wid)) clicked = true;
    const Rect box = rounded(checkBoxRect(r, s(m_.checkBox)));
    inset(box, enabled ? gfx::kWhite : dim(gfx::kWhite, 150), Layer::Frame);
    const Rect in = shrink(box, s(2));
    if (held) fill(in, col::pressed, Layer::Frame);
    else if (hover) fill(in, col::hover, Layer::Frame);
    if (value) {
        const u32 tint = enabled ? col::textTitle : dim(col::textTitle, 150);
        if (sp_.iconCheck != gfx::kInvalidSprite) icon(sp_.iconCheck, box, tint, Layer::Icon);
        else fill(shrink(box, s(4)), tint, Layer::Icon);
    }
    if (!label.empty()) {
        const f32 tx = box.right() + s(6);
        const f32 maxW = std::max(0.f, r.right() - tx);
        text(font_ && font_->valid() ? font_->ellipsize(label, bodyPx(), maxW) : std::string(label), tx,
             r.y + std::round((r.h - lineHeight(bodyPx())) * 0.5f), bodyPx(), enabled ? col::text : col::textDim);
    }
    if (clicked) value = !value;
    return clicked;
}

// Texteingabe (M22). Der Kern (Caret, Auswahl, UTF-8) sitzt in ui/text_edit.h und ist headless
// geprueft; hier kommt nur dazu, was die Schrift braucht: Caret-x, Rollen und der Klick auf ein Byte.
// Auswahlfeld. Zu ist es eine Zeile; offen liegt die Liste auf der Tooltip-Ebene darueber, damit sie die
// folgenden Zeilen verdeckt statt sie zu verschieben. Ein Klick daneben schliesst wieder.
bool Hud::combo(const char* id, Rect r, std::span<const std::string> items, int& index, std::string_view placeholder, bool enabled) {
    const WidgetId wid = makeId(id);
    r = rounded(r);
    bool hover = false, held = false;
    bool clicked = behave(wid, r, enabled, hover, held);
    if (focusable(wid, r, enabled) && activated(wid)) clicked = true;
    buttonFrame(r, enabled, hover, held, comboOpen_ == wid);

    const f32 arrowW = s(8), arrowH = s(4), gap = s(8);
    const bool hasSel = index >= 0 && index < static_cast<int>(items.size());
    const std::string cur = hasSel ? items[static_cast<usize>(index)] : std::string(placeholder);
    const u32 curCol = !enabled ? col::textDim : (hasSel ? col::text : col::textDim);
    text(font_ && font_->valid() ? font_->ellipsize(cur, bodyPx(), r.w - s(12) - arrowW - gap) : cur, r.x + s(6),
         r.y + std::round((r.h - lineHeight(bodyPx())) * 0.5f), bodyPx(), curCol);
    // Dreieck aus Fuellungen statt eines Glyphs: das HUD-Font fuehrt kein verlaessliches Pfeilzeichen.
    const f32 ax = r.right() - gap - arrowW, ay = r.y + std::round((r.h - arrowH) * 0.5f);
    const int steps = std::max(1, static_cast<int>(std::lround(arrowH)));
    for (int i = 0; i < steps; ++i) {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(steps);
        fill({ax + arrowW * 0.5f * t, ay + static_cast<f32>(i), arrowW * (1.f - t), 1.f}, col::textDim, Layer::Icon);
    }

    if (clicked && enabled) comboOpen_ = comboOpen_ == wid ? 0 : wid;
    if (!enabled) comboOpen_ = comboOpen_ == wid ? 0 : comboOpen_;
    if (comboOpen_ != wid || items.empty()) return false;
    comboSeen_ = true;

    // Nach unten aufklappen, wenn dort Platz ist, sonst nach oben.
    const f32 pad = s(2), popH = r.h * static_cast<f32>(items.size()) + 2 * pad;
    Rect pop{r.x, r.bottom() + pad, r.w, popH};
    if (pop.bottom() > lay_.viewport.bottom()) pop.y = std::max(0.f, r.y - pad - popH);
    comboPopup_ = pop;
    comboDrawing_ = true;
    panel(pop, gfx::kWhite, Layer::TooltipBg);
    blockMouse(pop);

    bool changed = false;
    for (usize i = 0; i < items.size(); ++i) {
        const Rect rr{pop.x + pad, pop.y + pad + static_cast<f32>(i) * r.h, pop.w - 2 * pad, r.h};
        const WidgetId rid = (wid ^ (0x9E3779B9u * static_cast<u32>(i + 1))) | 1u;
        bool rh = false, rheld = false;
        const bool rclick = behave(rid, rr, true, rh, rheld);
        const bool sel = static_cast<int>(i) == index;
        if (sel) fill(rr, col::selected, Layer::TooltipIcon);
        else if (rh) fill(rr, col::hover, Layer::TooltipIcon);
        text(font_ && font_->valid() ? font_->ellipsize(items[i], bodyPx(), rr.w - s(8)) : items[i], rr.x + s(4),
             rr.y + std::round((rr.h - lineHeight(bodyPx())) * 0.5f), bodyPx(), sel ? col::textTitle : col::text,
             Layer::TooltipText);
        if (rclick) {
            changed = static_cast<int>(i) != index;
            index = static_cast<int>(i);
            comboOpen_ = 0;
        }
    }
    comboDrawing_ = false;
    // Klick weder in die Liste noch auf das Feld: zuklappen.
    if (in_.pressed[0] && !pop.contains(in_.pos) && !r.contains(in_.pos)) comboOpen_ = 0;
    return changed;
}

bool Hud::textField(const char* id, Rect r, std::string& value, usize maxBytes, std::string_view placeholder) {
    const WidgetId wid = makeId(id);
    bool hover = false, held = false;
    behave(wid, r, true, hover, held);
    const bool focus = focusable(wid, r, true);
    if (focus) textFocusNow_ = true;

    bool committed = false;
    TextEdit& ed = edits_[wid];
    if (ed.text != value) { // von aussen gesetzt (Panel gibt einen Namen vor)
        ed.text = value;
        clampCaret(ed);
    }
    const u32 fpx = bodyPx();
    const f32 pad = s(6);
    const Rect box = rounded(r);
    const Rect inner{box.x + pad, box.y, std::max(0.f, box.w - 2 * pad), box.h};

    // x-Position einer Byte-Position und umgekehrt — beides ueber font_->measure des Praefixes.
    auto caretX = [&](usize bytes) { return font_ && font_->valid() ? font_->measure(std::string_view(ed.text).substr(0, bytes), fpx).x : 0.f; };
    auto byteAtX = [&](f32 x) {
        usize best = 0;
        f32 bestD = std::abs(x);
        for (usize i = 0; i <= ed.text.size();) {
            const f32 d = std::abs(caretX(i) - x);
            if (d < bestD) { bestD = d; best = i; }
            if (i == ed.text.size()) break;
            utf8Next(ed.text, i);
        }
        return best;
    };

    if (focus) {
        // Maus: Klick setzt den Caret, Ziehen waehlt aus
        if (in_.pressed[0] && hover) {
            ed.caret = ed.sel = byteAtX(in_.pos.x - inner.x + editScroll_[wid]);
        } else if (held) {
            ed.caret = byteAtX(in_.pos.x - inner.x + editScroll_[wid]);
        }
        for (const Key& k : keys_) { // Reihenfolge zaehlt, deshalb nicht ueber takeKey
            const bool sh = k.shift;
            switch (k.scancode) {
            case SDL_SCANCODE_LEFT: moveLeft(ed, k.ctrl, sh); break;
            case SDL_SCANCODE_RIGHT: moveRight(ed, k.ctrl, sh); break;
            case SDL_SCANCODE_HOME: moveHome(ed, sh); break;
            case SDL_SCANCODE_END: moveEnd(ed, sh); break;
            case SDL_SCANCODE_BACKSPACE: backspace(ed); break;
            case SDL_SCANCODE_DELETE: del(ed); break;
            case SDL_SCANCODE_A:
                if (k.ctrl) selectAll(ed);
                break;
            case SDL_SCANCODE_C:
                if (k.ctrl && hasSelection(ed)) SDL_SetClipboardText(selectedText(ed).c_str());
                break;
            case SDL_SCANCODE_X:
                if (k.ctrl && hasSelection(ed)) {
                    SDL_SetClipboardText(selectedText(ed).c_str());
                    deleteSelection(ed);
                }
                break;
            case SDL_SCANCODE_V:
                if (k.ctrl) {
                    if (char* clip = SDL_GetClipboardText()) {
                        std::string one(clip);
                        SDL_free(clip);
                        std::replace(one.begin(), one.end(), '\n', ' '); // einzeilig
                        std::replace(one.begin(), one.end(), '\r', ' ');
                        insert(ed, one, maxBytes);
                    }
                }
                break;
            case SDL_SCANCODE_RETURN:
            case SDL_SCANCODE_KP_ENTER: committed = true; break;
            default: break;
            }
        }
        keys_.clear(); // ein fokussiertes Textfeld verbraucht alle Tasten dieses Frames
        if (!textIn_.empty()) insert(ed, textIn_, maxBytes);
    }

    // Rollen: der Caret muss sichtbar bleiben
    f32& off = editScroll_[wid];
    const f32 cx = caretX(ed.caret);
    if (inner.w > 0.f) {
        off = std::min(off, cx);
        off = std::max(off, cx - inner.w + s(2));
        off = std::clamp(off, 0.f, std::max(0.f, caretX(ed.text.size()) - inner.w + s(2)));
    }

    inset(box, focus ? gfx::kWhite : dim(gfx::kWhite, 200), Layer::Frame);
    if (hover && !focus) fill(shrink(box, s(2)), col::hover, Layer::Frame);
    const f32 ty = box.y + std::round((box.h - lineHeight(fpx)) * 0.5f);
    batch_->pushClip({static_cast<i32>(inner.x), static_cast<i32>(box.y), static_cast<i32>(inner.w), static_cast<i32>(box.h)});
    if (hasSelection(ed)) {
        const f32 a = caretX(selMin(ed)) - off, b = caretX(selMax(ed)) - off;
        fill({inner.x + a, box.y + s(3), b - a, box.h - s(6)}, col::selected, Layer::Frame);
    }
    if (ed.text.empty() && !placeholder.empty()) text(placeholder, inner.x, ty, fpx, col::textDim);
    else text(ed.text, inner.x - off, ty, fpx, col::text);
    // Caret blinkt im Sekundentakt; caretBlink_ laeuft in beginFrame mit der Frame-Zeit mit
    if (focus && caretBlink_ < 0.5f) fill({inner.x + cx - off, box.y + s(3), std::max(1.f, s(1)), box.h - s(6)}, col::textTitle, Layer::Icon);
    batch_->popClip();

    value = ed.text;
    return committed;
}

bool Hud::selectableRow(const char* id, Rect r, std::string_view label, bool selected) {
    const WidgetId wid = makeId(id);
    bool hover = false, held = false;
    bool clicked = behave(wid, r, true, hover, held);
    if (focusable(wid, r, true) && activated(wid)) clicked = true;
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
    clipPrev_ = clip_;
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
    clip_ = clipPrev_; // vorher hart die Seitenleiste — falsch, sobald ein Overlay-Panel scrollt
    if (contentH > r.h && r.h > 0.f) {
        const WidgetId sid = scrollCur_.id;
        const f32 barW = s(m_.scrollBarW);
        f32 off = scroll_[sid];
        Rect thumb = scrollThumb(r, contentH, off, barW, s(20));
        // Greiffläche breiter als der gezeichnete Balken — 4 lp trifft niemand.
        const f32 grabW = std::max(barW, s(12));
        const Rect bar{r.right() - grabW, r.y, grabW, r.h};
        // behave() setzt lastHovered_/lastRect_; hier darf es das nicht, sonst haengt ein tooltip()
        // nach endScroll() am Balken statt am letzten echten Widget.
        const bool hovPrev = lastHovered_;
        const Rect rectPrev = lastRect_;
        const WidgetId tid = sid ^ 0x9E3779B9u ? sid ^ 0x9E3779B9u : 1u;
        bool hover = false, held = false;
        const bool clicked = behave(tid, bar, true, hover, held); // also true for a press and release within one frame
        lastHovered_ = hovPrev;
        lastRect_ = rectPrev;
        if ((active_ == tid || clicked) && in_.pressed[0]) {
            if (in_.pos.y >= thumb.y && in_.pos.y < thumb.bottom()) {
                scrollGrab_[sid] = in_.pos.y - thumb.y; // ab hier zieht der Daumen mit
            } else { // Klick in die freie Spur: eine Seite weiter, kein Ziehen
                const f32 maxOff = std::max(0.f, contentH - r.h);
                off = std::clamp(off + (in_.pos.y < thumb.y ? -r.h : r.h), 0.f, maxOff);
                scroll_[sid] = std::round(off);
                scrollGrab_.erase(sid);
            }
        }
        if (held && scrollGrab_.count(sid)) {
            off = scrollOffsetFromThumb(in_.pos.y, scrollGrab_[sid], r, contentH, thumb.h);
            scroll_[sid] = off;
        }
        if (in_.released[0]) scrollGrab_.erase(sid);
        thumb = scrollThumb(r, contentH, scroll_[sid], barW, s(20));
        fill(thumb, hover || held ? col::text : col::scrollBar, Layer::Icon);
    } else {
        scrollGrab_.erase(scrollCur_.id);
    }
    content_ = {r.x, r.bottom(), r.w, 0.f};
    cursor_ = {r.x, r.bottom()};
}

} // namespace neuland::ui
