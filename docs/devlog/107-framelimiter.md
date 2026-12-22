# 107 — Framelimiter bei ausgeschaltetem VSync

2026-12-22 · Einstellungen, Render-Loop

**Anlass:** Ohne VSync lief der Render-Loop ohne jede Bremse, auf der RTX 5070 mit rund 900 fps. Das kostet Strom und Lüfter für Bilder,
die niemand sieht.

## Was entstand

- **Regler „Max. Bildrate“** in der Gruppe „Anzeige“, nur sichtbar bei VSync aus. Vorgabe 60 fps, Bereich 30 bis zur
  Bildwiederholrate des Bildschirms, auf dem das Fenster liegt. Schritt 1, damit auch 144 und 165 genau erreichbar sind. Gespeichert als
  `display.fpsLimit`, wirkt beim Loslassen.
- **`platform/frame_limiter.h`**: reine Rechnung ohne SDL, darum testbar. Die Frames liegen auf einem festen Takt statt „eine Periode ab
  jetzt“: Kleine Verspätungen schieben die folgenden Frames nicht mit. Nach einem Hänger von mehr als einer Periode beginnt der Takt neu.
- **`App::run`** wartet am Anfang der Schleife mit `SDL_DelayPrecise`, vor Uhr und Ereignissen. So zeichnet der Frame die neueste Eingabe.
- **`App::refreshHz`** liest die Rate beim Start und bei Wechsel von Bildschirm oder Modus, gerundet (59,94 → 60). Meldet das System
  keine, ist 60 die Obergrenze.

## Entscheidungen

- **`--novsync` bleibt unbegrenzt.** Die Messläufe in PLAN und Devlogs brauchen die freie Bildrate. Das Fenster zeigt dann statt des Reglers
  einen Hinweis.
- **Maßgeblich ist das Gerät, nicht der Haken.** Auf D3D12 wirkt der VSync-Haken erst nach dem Neustart, bis dahin gilt `gpu.vsync()`.
- **Der gespeicherte Wert bleibt**, wenn der Bildschirm langsamer ist. Gekappt wird nur die Wirkung (`effectiveFpsLimit`).
- Wer VSync schon aus hatte, läuft nach dem Update mit 60 fps. „Unbegrenzt“ gibt es im Fenster nicht.

## Messwerte (Windows, Release, RTX 5070 Laptop, 165 Hz, 1600×900, `--demo`, F1-Panel)

| Treiber | Einstellung | fps | ms |
|---|---|---|---|
| D3D12 | VSync aus, 30 | 30 | 33,33 |
| D3D12 | VSync aus, 60 | 60 | 16,67 |
| D3D12 | VSync aus, 999 von Hand in `settings.json` | 165 | 6,06 |
| D3D12 | `--novsync` | 897 | 0,95 |
| Vulkan | VSync aus, 60 | 60 | 16,67 |
| Vulkan | VSync an, 60 gespeichert | 159 | 6,71 |

## Offen

- **Linux nicht angesehen.** Die Gruppe „Anzeige“ ist dort wegen des Videotreibers länger. Nachgerechnet passt sie, das Fenster wurde dafür
  von 520 auf 560 erhöht.
- Der Wechsel zwischen zwei Bildschirmen mit verschiedener Rate ist nicht ausprobiert.

## Stolperstein

Regler verloren einen Klick, der im selben Frame gedrückt und losgelassen wurde; aufgefallen am künstlichen Klick aus `shot.ps1`. Bei
30 fps ist ein Frame 33 ms lang, ein kurzes Antippen am Touchpad kann da hineinpassen. Der Fehler ist älter als der Limiter.
`Hud::behave` gibt das Widget beim Loslassen sofort wieder frei, `active_` ist danach 0, nur der Rückgabewert meldet den Klick. Knöpfe
nutzten ihn, `Hud::sliderInt` und der Scrollbalken (Klick in die freie Spur) nicht. Der erste Fix löste dafür doppelt aus: Der Balken liegt
über dem rechten Rand der Tastenliste, ein Klick startete die Erfassung und blätterte zugleich. Ein Druck gehört jetzt über `pressTaken_`
genau einem Widget, dem zuerst gezeichneten. Im Spiel mit demselben Klick
geprüft; `hud.cpp` ist nicht in `sim_tests`, einen automatischen Test gibt es dafür nicht.

## Tests

Zwei neue in `tests/test_hud_audio.cpp`: Grenzen von `effectiveFpsLimit`; Takt über 600 Frames mit schwankender Last und zu spätem
Aufwachen, Hänger, Wechsel der Grenze, aus und wieder an.
