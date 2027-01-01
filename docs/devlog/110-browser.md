# 110 — Neuland im Browser (M24)

2027-01-01 · Plattform, Build, Shader

**Anlass:** Das Spiel soll ohne Installation laufen. Der lotro-viewer hat den Weg schon erprobt: SDL_GPU auf WebGPU, derselbe C++-Code als
WebAssembly.

## Was entstand

- **Dasselbe Spiel, dritte Plattform.** Presets `web-debug` und `web-release`, `tools\build-web.cmd`. SDL kommt dort aus dem Main-Branch
  (fester Commit) mit dem Patch des lotro-viewers; Windows und Linux bleiben bei 3.4.22.
- **`platform/web.*`** bündelt, was der Browser anders will: `letBrowserRun` gibt einmal je Bild die Kontrolle ab (JSPI), dazu Vollbild
  und das Zeichen „erstes Bild steht“. Der Rest des Spiels kennt nur `web::kWeb`.
- **Threads wie am Desktop:** Sim-Thread und KI-Planer laufen als Worker. Der Pool steht fest auf 8 (THREADING.md §13).
- **WGSL** ist die dritte Fassung jedes Shaders, aus dem SPIR-V über tint (`tools/make-wgsl.mjs`). Die erste Zeile trägt den Hash des
  SPIR-V. `cmake/CheckWgsl.cmake` bricht den Web-Build ab, wenn jemand ohne tint einen Shader geändert hat.
- **Spielstände und Einstellungen** liegen im Browser-Speicher (IDBFS mit `autoPersist`). Format und Pfade sind dieselben.
- **Musik** (18 von 25 MB) lädt die Seite erst, wenn das Spiel schon läuft.
- **Verdeckter Tab:** Pause, Autosave, Ton aus. Beim Zurückkommen läuft es im alten Tempo weiter.
- **Ausliefern:** `tools/deploy-web.mjs` und `packaging/web/` (nginx hinter Traefik). Jeder Build liegt in einem Ordner mit seinem Hash,
  `index.html` kommt zuletzt.

## Entscheidungen

- **Erst die Sim, dann das Bild.** `sim_tests` laufen als WebAssembly unter Node, mit 32-Bit-Zeigern und anderer libm. Alle 38 Einträge
  waren auf Anhieb grün, samt Golden-Hashes und Thread-Tests.
- **`-fwasm-exceptions` für alles.** Emscripten schaltet Exceptions sonst ab, und jeder kaputte Spielstand bräche das Programm ab.
- **Kein Export von Spielständen.** Wer die Websitedaten löscht, verliert sie. Die Seite bittet den Browser um dauerhaften Speicher.
- **In „Anzeige“ bleibt nur Vollbild.** Größe, VSync und Grafikkarte bestimmt der Browser.

## Messwerte (Windows 11, RTX 4090, 1600×900, Release)

`worldHash` ist auf allen Karten bitgleich mit der Windows-Fassung, auch mit `--sync-sim`:

| Lauf | `worldHash` | Browser ohne Bremse | Speicher von Chrome |
|---|---|---|---|
| `--demo --skip 600` | `fd892176829e6dcb` | – | 1,1 GB |
| `--demo --skip 6000` (160²) | `493bbebd75e86f2f` | 792 fps | 1,1 GB |
| 512², 6000 Ticks | `613c36f0a01afb13` | 614 fps | 1,1 GB |
| 768², 6000 Ticks | `95426d8a37e8732a` | 824 fps | 1,2 GB |
| 768², sieben schwere Gegner, 3000 Ticks | `04e466cc6b4e4770` | – (238 fps am 240-Hz-Schirm) | 1,4 GB |

- Die Windows-Fassung kam mit `--novsync` auf 240 fps: Dort begrenzte der Mailbox-Modus auf den 240-Hz-Schirm. Ein Vergleich beider
  Zahlen sagt also nichts.
- **Erstes Bild** nach rund 1 s, vom eigenen Rechner geladen.
- **Download** bis zum Start: 11,6 MB, mit gzip 5,6 MB. Danach 18,6 MB Musik.
- **Bildvergleich** mit D3D12 in vier Ansichten: im Mittel 0,1 bis 2,3 von 255 Stufen Abstand, der Rest ist die Phase der Animationen.
- **Vom Server** (HTTPS, gzip): erstes Bild nach 1,6 s in Firefox und 4,4 s in Chrome, einmal gemessen, beide zugleich geladen.
- **Firefox 162** (sichtbares Fenster): 240 Bilder/s am 240-Hz-Schirm, gleicher Hash.

## Stolpersteine

- **`+` und `-` zoomten auf QWERTZ nicht.** SDL lernt die Tastatur im Browser Taste für Taste, hält sie für nicht lateinisch und nimmt
  dann die US-Belegung. `SDL_HINT_KEYCODE_OPTIONS = none` behebt es, auch für AZERTY.
- **„Auf der Seite bleiben“ hätte das Spiel beendet:** SDL schickt `SDL_EVENT_QUIT`, sobald die Seite nachfragt. Die Web-Fassung überhört es.
- **Der Autosave des verdeckten Tabs** merkte sich die Pause als Tempo. Geladen stand das Spiel still. Jetzt zählt das Tempo davor.
- **Vollbild über SDL** verstellte nach einer Ablehnung des Browsers Bildgröße und Haken. Jetzt geht die ganze Seite ins Vollbild, und das
  Fenster folgt ihr.
- **Rechtsklick-Menü:** Beim Loslassen nach dem Ziehen mit der rechten Taste öffnete der Browser sein Kontextmenü. Die Seite unterdrückt es,
  solange das Spiel zu sehen ist (`web/index.html`).
- **Zwei Testläufe zugleich** (Release und WebAssembly) überschrieben sich gegenseitig die Spielstände in `build/`. `test_threads` sah
  dadurch nach gebrochenem Determinismus aus. Jeder Prozess von `sim_tests` hat jetzt einen eigenen Ordner (`scratchDir`).
- **Automatisch prüfbar ist Vollbild nur in Firefox.** Chrome und Edge lehnen es unter Fernsteuerung sogar auf einer leeren Seite ab.

## Offen

- Vollbild in Chrome und Edge hat noch niemand von Hand angeklickt, ebenso wenig Esc darin (dort soll es beim Spiel bleiben).
- Ton ist nur so weit geprüft, dass Gerät und Musikdateien da sind. Gehört hat ihn noch niemand.
- Der CI-Job `linux-gcc` fiel einmal auf einem langsamen Runner durch (Tests 255 s statt rund 130 s). Vermutet, nicht belegt: ein
  Zeitbudget. Der Faktor steht dort jetzt auf 1,5 wie unter Windows; danach war der Lauf grün, aber auf einem schnellen Runner.
- Safari, Linux und schwächere Grafikkarten sind nicht getestet.
- SDL 3.6 bringt das WebGPU-Backend mit. Dann prüfen, was vom Patch noch nötig ist.

## Tests

Der CI-Job `web` baut die Fassung mit Emscripten 7.0.5 und fährt `sim_tests` unter Node, der erste Lauf war grün (rund 4 min).

`tools/web-check.mjs` prüft in einer halben Minute in Chrome oder Edge, was es nur im Browser gibt: gleiche Welt mit und ohne Threads,
F5/F9, Zoom auf QWERTZ, Musik, verdeckter Tab, „Bleiben“, Spielstände nach dem Neuladen. `tools/web-shot.mjs` macht Bildschirmfotos. Ein
Wächter beendet den Browser ab 6 GB.
