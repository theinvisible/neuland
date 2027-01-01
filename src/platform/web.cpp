#include "platform/web.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

// Without the visibility event a hidden tab would never get another round: browsers stop requestAnimationFrame there, and the
// game could neither pause nor save.
EM_ASYNC_JS(void, neulandLetBrowserRun, (bool pace), {
    await new Promise(done => {
        if (!pace) {
            const channel = new MessageChannel();
            channel.port1.onmessage = done;
            channel.port2.postMessage(0);
            return;
        }
        let frame = 0;
        const end = () => {
            cancelAnimationFrame(frame);
            document.removeEventListener('visibilitychange', end);
            done();
        };
        frame = requestAnimationFrame(end);
        document.addEventListener('visibilitychange', end);
    });
});

EM_JS(void, neulandReady, (), { Module['onGameReady']?.(); });

EM_JS(void, neulandSetFullscreen, (bool on), {
    const change = on ? document.documentElement.requestFullscreen({navigationUI: 'hide'}).then(() => navigator.keyboard?.lock?.(['Escape']))
                      : document.exitFullscreen();
    change.catch(e => console.log('full screen: ' + e.message));
});
EM_JS(bool, neulandFullscreen, (), { return !!document.fullscreenElement; });

namespace neuland::web {

void letBrowserRun(bool pace) { neulandLetBrowserRun(pace); }
void ready() { neulandReady(); }
void setFullscreen(bool on) { neulandSetFullscreen(on); }
bool fullscreen() { return neulandFullscreen(); }

} // namespace neuland::web
#endif
