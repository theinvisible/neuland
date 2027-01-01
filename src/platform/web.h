#pragma once

// What the browser version does differently (devlog 110). Everything else is the same program.
namespace neuland::web {

#ifdef __EMSCRIPTEN__
inline constexpr bool kWeb = true;
// Gives control back to the browser. It shows a picture and handles input only while nobody is running, so the render loop
// calls this in every round. Returns when the next picture is due or the tab is hidden or shown; `pace` = false (--novsync,
// measuring runs) only goes once around.
void letBrowserRun(bool pace);
// Tells the page that the first picture is there (web/index.html, tools/web-shot.mjs).
void ready();
// The whole page, not SDL's canvas: the window follows the page anyway, and if the browser says no nothing has changed. Only
// possible shortly after a click or a key. Esc stays with the game where the browser allows it (Chrome, Edge).
void setFullscreen(bool on);
bool fullscreen();
#else
inline constexpr bool kWeb = false;
inline void letBrowserRun(bool) {}
inline void ready() {}
inline void setFullscreen(bool) {}
inline bool fullscreen() { return false; }
#endif

} // namespace neuland::web
