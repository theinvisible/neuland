# 048 — VSync wird ein Schalter (Vulkan), D3D12 bleibt Start-Einstellung

**Auftrag (2026-09-20):** „ok dann plane mal den vsync schalter" — der offene Rest von M23 Punkt 4, direkt nach den
Sanitizer-Läufen ([Devlog 047](047-sanitizer-linux.md)), weil die Linux-Box mit Vulkan jetzt da ist.

Seit M22 war VSync eine **Start-Einstellung**: `GpuDevice::setVsync` lehnte nach `init()` jeden Aufruf ab, weil der
D3D12-Backend für ein Fenster, das schon gezeichnet hat, keine neue Swapchain zulässt (`0x80070005`, das Fenster
bleibt ohne Swapchain, der Prozess stirbt im nächsten Frame; Devlog 032). PLAN.md hielt fest: „auf Vulkan sollte
`SDL_SetGPUSwapchainParameters` durchgehen — dann wird aus der Start-Einstellung ein Schalter."

## Zwei Befunde vor der ersten Zeile Code

**Vulkan kann es, gelesen in der SDL-Quelle.** `VULKAN_SetSwapchainParameters` (`SDL_gpu_vulkan.c`) prüft die
Unterstützung, setzt den Modus und ruft `VULKAN_INTERNAL_RecreateSwapchain`: Gerät idle (`VULKAN_Wait`), In-Flight-Fences
frei, Swapchain-Images weg, Swapchain neu. Kein destruktiver Fehlerpfad wie auf D3D12 — aber zwei Eigenheiten: sie baut
**immer** neu, auch bei unverändertem Modus (und wartet dafür auf das ganze Gerät), und sie zerstört die Images, die
gerade jemand in der Hand hält.

**Das Optionen-Fenster läuft im GPU-Frame.** Das war die Prämisse, die der Plan-Entwurf zuerst falsch hatte:
`hudSettingsPanel()` sitzt in `Game::buildHud(const gfx::Frame&)`, und die wird aus `Game::prepare(f)` gerufen — also
**nach** `gpu_.beginFrame(f)`, mit geholter Swapchain-Textur und offenem Command-Buffer. Ein Umbau direkt im
Checkbox-Handler hätte auf Vulkan das Image zerstört, in das der folgende Render-Pass zeichnet. Ob das ein Validation-
Fehler, ein schwarzes Bild oder ein Absturz geworden wäre, musste nicht ausprobiert werden.

## Der Bau

- **`GpuDevice`** kennt jetzt `canSwitchVsyncLive()` (`driver() != "direct3d12"`), den echten Present-Modus
  (`present_`, `presentModeName()` = `vsync`/`mailbox`/`immediate`) und ein `inFrame_`-Flag zwischen `beginFrame` und
  `endFrame`. `setVsync()` geht nach `init()` nur noch, wo `canSwitchVsyncLive()`, **nie** im offenen Frame (Warnung im
  Log, `false`), und **kurzschließt bei gleichem Modus** — sonst würde jeder Vollbild-Toggle (ruft `applyDisplaySettings`
  mit) die Swapchain grundlos neu bauen und das Gerät stallen. Nach dem Umbau vergleicht er das Swapchain-Format mit
  dem vorherigen: ImGui_ImplSDLGPU3 kennt nur das Format, gleiche Surface + SDR ergibt dasselbe, ein Treiber, der das
  anders sieht, steht wenigstens im Log.
- **`Game`**: `applyDisplaySettings()` merkt sich den Wunsch nur (`vsyncPending_`), **`frame()`** wendet ihn an — das
  läuft in `App::run` vor `gpu_.beginFrame`, genau dort, wo auch `settingsDirty_` abgearbeitet wird. Kennt der Treiber
  keinen Tearing-Modus, bleibt es bei VSync, und der Haken wird zurückgesetzt: er darf nicht lügen.
- **Angleichung beim Start**: `--novsync` ist ein Laufzeit-Override (main.cpp), settings.json bleibt auf `true`. Ohne
  Angleichung zeigte der Haken `an`, das Gerät fuhr `immediate`, und `frame()` hätte auf Vulkan sofort „zurückgeschaltet".
  `Game::init` setzt den Haken darum einmal auf `gpu.vsync()` — **ohne** `settingsDirty_`, geschrieben wird erst beim Klick.
- **Fenster**: der Hinweis unter dem Haken heißt auf Vulkan „… — wirkt sofort"; auf D3D12 bleibt die Warnzeile, jetzt
  mit dem Grund „Direct3D 12 lässt keine neue Swapchain im Betrieb zu". Gleiche Zeilenzahl — die Gruppe „Anzeige"
  ist die längste und kann nicht scrollen.
- **Debug-Panel (F1)**: die GPU-Zeile endet mit dem Present-Modus (`vulkan / x11, immediate`).

## Ist-Stand (Linux, NVIDIA RTX 5070 über Vulkan, XWayland, Debug-Build)

| Schritt | Log | Fenster |
|---|---|---|
| Start (settings `vsync: true`) | `present=vsync` | Haken an, „wirkt sofort" |
| Haken aus | `VSync aus -> Present-Modus immediate` | Haken aus, Spiel läuft weiter |
| Haken an | `VSync an -> Present-Modus vsync` | Haken an |
| Vollbild zweimal umgeschaltet | **keine** weitere VSync-Zeile (Kurzschluss) | — |
| Start mit `--novsync` (settings `true`) | `present=immediate`, keine Umschalt-Zeile | Haken **aus**, settings.json unberührt |
| dort Haken an | `VSync an -> Present-Modus vsync` | settings.json geschrieben, `vsync: true` |

Kein Validation-Fehler (Debug-Build = SDL `debugmode`), kein `WRN` außer den bekannten Szenario-Zeilen, sauberes
`Game shutdown`. Der NVIDIA-Treiber bietet für dieses Fenster **kein MAILBOX**, nur IMMEDIATE — daher „immediate"
statt des bevorzugten Mailbox-Modus; die Reihenfolge MAILBOX > IMMEDIATE > VSYNC ist unverändert.

Die Bildrate im F1-Panel konnte in diesem Lauf nicht abgelesen werden: die Prüfung lief ferngesteuert über `xdotool`, und
SDL bekam unter XWayland zwar die Mausklicks, aber keine XTEST-Tasten (F1, `O`) — der Umschalt-Nachweis ist die Log-Zeile
plus die Sichtprüfung des Fensters. `ctest` (`linux-gcc-debug`) unverändert grün; `neuland_core` ist nicht berührt,
`worldHash` und Save-Format unverändert.

## Offen

- **D3D12** bleibt Start-Einstellung, bis SDL die Swapchain dort im Betrieb neu bauen kann. Der Pfad ist gekapselt: fällt
  die Grenze, ist es ein `strcmp` in `canSwitchVsyncLive()`.
- **Metal** ist nicht gebaut und gilt bis zum Gegenbeweis als umschaltbar.
- fps-Messung vor/nach dem Umschalten am Rechner nachholen (F1-Panel), ebenso der Wechsel im **Fenstermodus** und unter
  **Wayland nativ** (SDL wählte X11).
