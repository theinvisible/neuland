#pragma once
#include "core/math.h"
#include "core/types.h"
#include "gfx/font.h"
#include "gfx/sprite_batch.h"
#include "gfx/sprite_library.h"
#include "ui/info_model.h"
#include "ui/text_edit.h"
#include "ui/ui_layout.h"

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Sprite-HUD (M8): kleines Immediate-Mode-UI auf dem SpriteBatch — Panels (9-Slice), Buttons, Tabs, Labels
// (gfx::Font), Fortschrittsbalken, Slider, Raster-Zellen, Tooltip, Scrollbereiche (Clip-Stack des Batch).
// Zustand zwischen Frames: hot/active-Widget, Scroll-Offsets, Maus-Flanken. Game::buildHud() zeichnet damit jeden
// Frame Top-Bar und Seitenleiste und wertet die Rueckgaben (Klicks) direkt aus — wie bisher die ImGui-Panels.
// Zeichnet in Tiefenbaendern >= kHudDepth (ueber der Welt, unter ImGui).
namespace neuland::ui {

constexpr f32 kHudDepth = 2e6f;
enum class Layer : u32 { PanelBg = 0, Frame = 1, Icon = 2, Text = 3, TooltipBg = 10, TooltipIcon = 11, TooltipText = 12 };
constexpr f32 layerDepth(Layer l) { return kHudDepth + static_cast<f32>(l); }

// Farben (premultiplied, wo Alpha < 255)
namespace col {
constexpr u32 text = gfx::rgba(238, 228, 205);
constexpr u32 textDim = gfx::rgba(170, 158, 135);
constexpr u32 textOk = gfx::rgba(150, 225, 140);
constexpr u32 textWarn = gfx::rgba(255, 130, 105);
constexpr u32 textTitle = gfx::rgba(255, 236, 190);
constexpr u32 gold = gfx::rgba(255, 210, 90);
constexpr u32 barBg = gfx::rgbaPremul(0, 0, 0, 110);
constexpr u32 barFill = gfx::rgba(120, 190, 90);
constexpr u32 barFillWarn = gfx::rgba(230, 150, 70);
constexpr u32 separator = gfx::rgbaPremul(255, 235, 200, 60);
constexpr u32 hover = gfx::rgbaPremul(255, 255, 255, 40);
constexpr u32 pressed = gfx::rgbaPremul(0, 0, 0, 70);
constexpr u32 selected = gfx::rgbaPremul(255, 200, 80, 90);
constexpr u32 disabled = gfx::rgbaPremul(0, 0, 0, 120);
constexpr u32 badge = gfx::rgbaPremul(40, 30, 20, 220);
constexpr u32 scrollBar = gfx::rgbaPremul(255, 235, 200, 120);
constexpr u32 toast = gfx::rgbaPremul(30, 24, 18, 220);
constexpr u32 rival = gfx::rgba(225, 110, 95); // fremde Partei (Minimap-Kontor, Besitzer-Zeile) — M14
} // namespace col

// Sprite-Ids der UI-Grafik (assets/svg/ui/*.svg), von Game::init aufgeloest. Fehlende Ids = kInvalidSprite -> Fallback.
struct HudSprites {
    gfx::SpriteId panel = gfx::kInvalidSprite;      // 48x48, Rand 12
    gfx::SpriteId panelInset = gfx::kInvalidSprite; // 24x24, Rand 6
    gfx::SpriteId button = gfx::kInvalidSprite;     // 32x32, Rand 8
    gfx::SpriteId pixel = gfx::kInvalidSprite;      // 4x4 weiss (Fuellungen)
    gfx::SpriteId sliderKnob = gfx::kInvalidSprite; // 12x20
    gfx::SpriteId iconCoin = gfx::kInvalidSprite, iconPeople = gfx::kInvalidSprite, iconClock = gfx::kInvalidSprite;
    gfx::SpriteId iconPause = gfx::kInvalidSprite, iconPlay = gfx::kInvalidSprite;
    gfx::SpriteId iconSave = gfx::kInvalidSprite, iconLoad = gfx::kInvalidSprite, iconClose = gfx::kInvalidSprite;
    gfx::SpriteId iconSettings = gfx::kInvalidSprite;
    gfx::SpriteId iconCheck = gfx::kInvalidSprite; // Haekchen der Checkbox (M22), fehlt es -> gefuelltes Kaestchen
    // Kompass-Leiste ueber der Minimap (Kartendrehung, Devlog 034): Drehknoepfe und die Rose je Ausrichtung 0..3
    gfx::SpriteId iconRotateLeft = gfx::kInvalidSprite, iconRotateRight = gfx::kInvalidSprite;
    gfx::SpriteId compass[4] = {gfx::kInvalidSprite, gfx::kInvalidSprite, gfx::kInvalidSprite, gfx::kInvalidSprite};
    gfx::SpriteId tabIcon[4] = {gfx::kInvalidSprite, gfx::kInvalidSprite, gfx::kInvalidSprite, gfx::kInvalidSprite};
};

class Hud {
public:
    void init(gfx::SpriteBatch* batch, gfx::SpriteLibrary* lib, gfx::Font* font, const HudSprites& sprites, const HudMetrics& metrics = {});

    // --- Event-Seite (Game::event). Rueckgabe true = vom HUD verbraucht. ---
    void setViewport(u32 fbW, u32 fbH, f32 uiScale); // Layout fuer contains() aktuell halten
    void onMotion(Vec2 px);
    bool onMouseDown(int btn, Vec2 px); // btn 0 = links, 1 = Mitte, 2 = rechts
    bool onMouseUp(int btn, Vec2 px);
    bool onWheel(f32 dy, Vec2 px);
    // Tastatur (M22): scancode ist ein SDL_Scancode als Zahl — hud.h bleibt dadurch frei von SDL.
    // Rueckgabe true = das HUD behaelt die Taste (Fokus gesetzt, oder Tab/Esc bei offenem Overlay).
    // Tab wirkt sofort (Liste des Vorframes steht noch); alles andere landet wie die Maus-Flanken in
    // der Warteschlange und wird im naechsten beginFrame() fuer die Widgets sichtbar.
    bool onKey(u16 scancode, u32 keycode, bool ctrl, bool shift);
    void onText(std::string_view utf8);        // SDL_EVENT_TEXT_INPUT — nur ein Textfeld verbraucht das
    // Ob gerade ein Textfeld den Fokus hat: `Game` schaltet danach SDL_StartTextInput/StopTextInput
    // (SDL bleibt beim Fensterbesitzer) und gibt keine Buchstaben-Hotkeys mehr weiter.
    bool wantsTextInput() const { return textFocus_; }
    bool contains(Vec2 px) const;              // Top-Bar oder Seitenleiste
    bool wantsMouse() const;                   // Ersatz fuer ImGui WantCaptureMouse (Maus ueber HUD oder Widget aktiv)
    bool wantsKeyboard() const { return focused_ != 0; } // solange ein Widget den Fokus hat, gehoeren Tasten dem HUD
    void clearFocus() { focused_ = 0; }
    const HudLayout& layout() const { return lay_; }

    // --- Frame-Seite (Game::prepare) ---
    void beginFrame(u32 fbW, u32 fbH, f32 uiScale, f32 dt);
    void endFrame(); // Tooltip zeichnen, Flanken loeschen
    // Overlay (schwebende Panels wie Hilfe/Spielstaende): hebt alle Baender um 10 an, damit Panel + Widgets ueber der
    // Seitenleiste liegen; Tooltips liegen nochmal darueber (+20).
    void beginOverlay() { layerBase_ = 10.f; }
    // Overlay-Panel: Flaeche fuer die Maus sperren, damit Klicks und Mausrad nicht in die Welt
    // durchschlagen. Wirkt ab dem naechsten Frame (contains() fragt die Rechtecke des Vorframes
    // ab, weil Game::event vor dem HUD-Aufbau laeuft) — Panels bewegen sich nicht, das faellt nicht auf.
    void blockMouse(Rect r) { blockers_.push_back(r); }
    void endOverlay() { layerBase_ = 0.f; }
    f32 s(f32 lp) const { return ui::lp(lp, lay_.uiScale); } // logische px -> Framebuffer-px
    u32 px(u32 lp) const { return static_cast<u32>(std::lround(static_cast<f32>(lp) * lay_.uiScale)); }
    const HudMetrics& metrics() const { return m_; }
    Vec2 mouse() const { return in_.pos; }

    // --- Primitive (Masse in Framebuffer-px) ---
    void panel(Rect r, u32 tint = gfx::kWhite, Layer l = Layer::PanelBg);
    void inset(Rect r, u32 tint = gfx::kWhite, Layer l = Layer::Frame);
    void fill(Rect r, u32 color, Layer l = Layer::Frame);
    void icon(gfx::SpriteId id, Rect dst, u32 tint = gfx::kWhite, Layer l = Layer::Icon); // eingepasst, zentriert
    // Dasselbe fuer einen Ausschnitt, der nicht aus der SpriteLibrary kommt (Modellbilder aus gfx::IconAtlas).
    void icon(const gfx::SpriteRegion& r, Rect dst, u32 tint = gfx::kWhite, Layer l = Layer::Icon);
    void image(const gfx::SpriteRegion& r, Rect dst, u32 tint = gfx::kWhite, Layer l = Layer::Icon); // gestreckt (Minimap)
    void dots(Vec2 a, Vec2 b, f32 step, f32 size, u32 color, Layer l = Layer::Icon); // gepunktete Linie aus Fuellungen
    // Klick-/Hover-Flaeche ohne eigene Grafik (Minimap). Rueckgabe = geklickt.
    bool hotspot(const char* id, Rect r, bool* hover = nullptr, bool* held = nullptr);
    f32 text(std::string_view utf8, f32 x, f32 y, u32 fontPx, u32 color, Layer l = Layer::Text);
    void textRight(std::string_view utf8, Rect r, u32 fontPx, u32 color, Layer l = Layer::Text);
    void textCentered(std::string_view utf8, Rect r, u32 fontPx, u32 color, Layer l = Layer::Text);
    f32 textWidth(std::string_view utf8, u32 fontPx);
    f32 lineHeight(u32 fontPx);
    u32 bodyPx() const { return px(m_.fontBody); }
    u32 smallPx() const { return px(m_.fontSmall); }
    u32 titlePx() const { return px(m_.fontTitle); }

    // --- Cursor-Layout (vertikal, innerhalb eines Content-Rects) ---
    void beginContent(Rect r);
    Rect row(f32 hLp);          // reserviert eine Zeile ueber die Content-Breite, rueckt den Cursor vor
    void spacing(f32 lp = 4.f);
    f32 cursorY() const { return cursor_.y; }
    void setCursorY(f32 y) { cursor_.y = y; }
    Rect content() const { return content_; }

    // --- Widgets ---
    void labelRow(std::string_view utf8, u32 color = col::text, u32 fontPx = 0); // eine Zeile, ellipsiert
    void header(std::string_view utf8);                                          // Titel + Trennlinie
    void separator();
    // Lines with tone, wrapping and bar; a line with a good gets that good's icon from `goodIcons` in front (Devlog 090)
    void infoLines(const InfoLines& lines, std::span<const gfx::SpriteId> goodIcons = {});
    bool button(const char* id, std::string_view label, Rect r, bool enabled = true, bool toggled = false, gfx::SpriteId icon = gfx::kInvalidSprite);
    bool iconButton(const char* id, gfx::SpriteId icon, Rect r, bool enabled = true, bool toggled = false);
    int tabBar(Rect r, std::span<const char* const> names, std::span<const gfx::SpriteId> icons, int active);
    void progress(Rect r, f32 frac, u32 fillColor = col::barFill, std::string_view overlay = {});
    bool sliderInt(const char* id, Rect r, int& value, int min, int max, int step); // true beim Loslassen mit Aenderung
    // `note`: small text along the lower edge, e.g. how far a locked building is (Devlog 081)
    bool gridCell(const char* id, Rect r, const gfx::SpriteRegion& image, int hotkey, bool selected, bool enabled, std::string_view note = {});
    bool selectableRow(const char* id, Rect r, std::string_view label, bool selected);
    // Checkbox (M22): Kaestchen + Beschriftung, kippt `value` beim Klick. Rueckgabe = geaendert.
    bool checkbox(const char* id, Rect r, std::string_view label, bool& value, bool enabled = true);
    // Auswahlfeld mit aufklappender Liste; true, sobald ein anderer Eintrag gewaehlt wurde. Spart die
    // Zeilen einer ausgeschriebenen Liste. Die offene Liste zeichnet auf der Tooltip-Ebene ueber alles,
    // was nach ihr kommt, und nimmt diesen Widgets den Klick weg (behave -> popupBlocks).
    // **Nicht in einem beginScroll benutzen** — dessen Schere schnitte die Liste ab.
    // placeholder steht im Feld, solange index auf keinen Eintrag zeigt (< 0).
    bool combo(const char* id, Rect r, std::span<const std::string> items, int& index,
               std::string_view placeholder = {}, bool enabled = true);
    // Texteingabe (M22): einzeilig, Caret/Auswahl/Zwischenablage; `text` wird direkt gepflegt.
    // Rueckgabe true bei Enter (Bestaetigen). `maxBytes` kappt an der UTF-8-Zeichengrenze.
    bool textField(const char* id, Rect r, std::string& value, usize maxBytes = 64, std::string_view placeholder = {});
    void tooltip(const InfoLines& lines); // fuer das zuletzt behandelte Widget (nur wenn es gehovert ist)
    bool lastHovered() const { return lastHovered_; }

    // Scrollbereich: Clip + Rad-Offset; Inhaltshoehe stammt aus dem vorigen Frame (Cursor-Ende).
    void beginScroll(const char* id, Rect r);
    void endScroll();

    u32 widgets() const { return widgets_; }

private:
    using WidgetId = u32;
    WidgetId makeId(const char* id) const;
    f32 depth(Layer l) const { return layerDepth(l) + layerBase_; }
    f32 layerBase_ = 0.f;
    std::vector<Rect> blockers_;     // in diesem Frame angemeldete Overlay-Flaechen
    std::vector<Rect> blockersPrev_; // die des Vorframes, danach fragt contains()
    // IM-Kern: hover/held/click fuer ein Rechteck. Setzt lastHovered_/lastRect_.
    bool behave(WidgetId id, Rect r, bool enabled, bool& hover, bool& held);
    // Fokus (M22): jedes bedienbare Widget meldet sich in Aufrufreihenfolge an; ob es den Fokus hat,
    // sagt die Rueckgabe. Tab laeuft ueber diese Liste — die des zuletzt gezeichneten Frames, weil
    // Game::event vor dem HUD-Aufbau liegt (gleiches Prinzip wie scrollContent_/blockersPrev_).
    bool focusable(WidgetId id, Rect r, bool enabled);
    void advanceFocus(int step);                    // Tab / Shift+Tab, wirkt zur Event-Zeit
    bool takeKey(u16 scancode, bool ctrl = false);  // passende Taste aus keys_ entnehmen (einmalig)
    bool activated(WidgetId id);                    // Space/Enter auf dem fokussierten Widget
    void focusRing(Rect r);
    void nineSlice(gfx::SpriteId id, u32 borderLp, Rect dst, u32 tint, Layer l);
    void buttonFrame(Rect r, bool enabled, bool hover, bool held, bool toggled);
    std::vector<std::string> wrap(std::string_view utf8, u32 fontPx, f32 maxW);
    bool mouseInClip(Vec2 p) const;
    bool popupBlocks(Vec2 p) const; // Punkt liegt unter einer offenen Combo-Liste

    gfx::SpriteBatch* batch_ = nullptr;
    gfx::SpriteLibrary* lib_ = nullptr;
    gfx::Font* font_ = nullptr;
    HudSprites sp_;
    HudMetrics m_;
    HudLayout lay_;

    struct Mouse {
        Vec2 pos;
        bool down[3]{}, pressed[3]{}, released[3]{};
        f32 wheel = 0.f;
    } in_, pending_;
    bool capture_[3]{};
    // Tastatur/Fokus (M22). `keys_` ist die Liste dieses Frames, `keysPending_` sammelt aus Game::event.
    struct Key {
        u16 scancode = 0;
        bool ctrl = false, shift = false;
    };
    std::vector<Key> keys_, keysPending_;
    std::string textPending_, textIn_; // UTF-8 aus SDL_EVENT_TEXT_INPUT, gesammelt / dieses Frames
    std::unordered_map<WidgetId, TextEdit> edits_; // Caret + Auswahl je Textfeld
    bool textFocus_ = false;                       // im Vorframe hatte ein Textfeld den Fokus
    bool textFocusNow_ = false;                    // in diesem Frame gesehen
    std::unordered_map<WidgetId, f32> editScroll_; // waagrechter Versatz je Textfeld (Caret sichtbar halten)
    f32 caretBlink_ = 0.f;                         // 0..1 s, laeuft in beginFrame mit
    WidgetId focused_ = 0;
    std::vector<WidgetId> focusables_;                  // Reihenfolge dieses Frames (Tab-Ordnung)
    // Ist ein schwebendes Fenster offen, endet die Tab-Runde in ihm: Overlay-Widgets kommen im Frame
    // zuletzt, deshalb genuegt der Index des ersten. Ohne Overlay laeuft Tab ueber das ganze HUD.
    usize focusOverlayFirst_ = 0;
    bool focusHasOverlay_ = false;
    WidgetId active_ = 0, hot_ = 0;
    bool pressTaken_ = false; // a widget already took this frame's press: one press belongs to one widget only
    bool lastHovered_ = false;
    Rect lastRect_{};
    u32 widgets_ = 0;

    Rect content_{};
    Vec2 cursor_{};
    std::unordered_map<WidgetId, f32> scroll_;        // Offset je Scrollbereich
    std::unordered_map<WidgetId, f32> scrollContent_; // Inhaltshoehe des vorigen Frames
    std::unordered_map<WidgetId, f32> scrollGrab_;    // Greifpunkt am Daumen, solange gezogen wird (M22)
    std::unordered_map<WidgetId, int> sliderStart_;   // Wert beim Druecken je Slider (war ein funktionslokales static)
    struct ScrollState { WidgetId id; Rect rect; f32 startY; } scrollCur_{};
    bool inScroll_ = false;
    Rect clip_{}, clipPrev_{}; // clipPrev_: Stand vor beginScroll — endScroll setzt darauf zurueck (M22;
                               // vorher hart auf die Seitenleiste, falsch fuer Overlay-Panels)

    // Offene Combo-Liste (hoechstens eine). comboSeen_ faellt auf false, wenn ihr Widget einen Frame lang
    // nicht gezeichnet wurde (Fenster zu, Gruppe gewechselt) — dann klappt sie von selbst zu.
    WidgetId comboOpen_ = 0;
    Rect comboPopup_{};
    bool comboDrawing_ = false, comboSeen_ = false;

    InfoLines tooltip_;
    bool tooltipSet_ = false;
};

} // namespace neuland::ui
