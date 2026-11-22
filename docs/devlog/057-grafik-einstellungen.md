# 057 — Grafik-Einstellungen im Menü

**Auftrag (2026-11-22):** „Plane mal die Grafik-Einstellungen ins Menü und Wasser und Küste besser machen." Dies ist
der erste der beiden Schritte; Wasser und Küste folgen in Devlog 058.

![Einstellungen, Gruppe „Grafik"](img/057-grafik-menue.png)

## Was entstand

Schatten und Kantenglättung gab es nur als Startschalter (`--shadows`, `--msaa`), Texturen nur als Haken im
F1-Panel, und nichts davon wurde gespeichert. Jetzt hat das Einstellungen-Fenster (`O`) eine Gruppe **„Grafik"**:

| Zeile | Auswahl |
|---|---|
| Schatten | Aus · Mittel (2048) · Hoch (4096) |
| Kantenglättung | Aus · 2-fach · 4-fach · 8-fach — nur die Stufen, die die Grafikkarte kann |
| Texturen | an / aus |

- **Alles wirkt sofort** und steht danach in `settings.json` (Block `graphics`).
- **Eigene Gruppe**, weil „Anzeige" schon die längste ist und wegen ihrer Dropdowns nicht scrollen kann.
- **Startschalter haben Vorrang** wie `--size` und `--novsync`: mit `--shadows` oder `--msaa` ist die Zeile gesperrt
  und sagt das.
- **F1-Panel:** die beiden Haken aus Devlog 056 sind wieder weg — eine Stelle schaltet, das Panel zeigt nur noch an
  (`Grafik: MSAA x4 | Schattenkarte 4096 px, …`).

![Alles aus: keine Schatten, keine Texturen, keine Kantenglättung](img/057-alles-aus.png)

## Umschalten im Betrieb

Das Fenster wird mit offenem Render-Pass gezeichnet; Pipelines und Ziele dürfen dort nicht wechseln. Ein Klick merkt
deshalb nur vor (`graphicsPending_`), `Game::frame` wendet vor dem nächsten GPU-Frame an — derselbe Weg wie beim
VSync-Haken (Devlog 048). `Game::applyGraphics3d` ändert nur, was sich geändert hat:

| Einstellung | was neu entsteht |
|---|---|
| Texturen | nichts — ein Uniform; die Vorschaubilder im Bau-Menü werden neu gezeichnet |
| Schatten | die Tiefentextur (`MeshRenderer::setShadowSize`). Das Format bleibt, die Pipelines also auch |
| Kantenglättung | die Ziele des Szene-Passes (`GpuDevice::initScene`), die fünf Szene-Pipelines (`MeshRenderer::setSamples`), der Icon-Atlas |

Chunks, Modellnetz und Texturschichten bleiben in allen Fällen: nichts lädt im Bild nach.

Die Kantenglättung zeigt die größte verfügbare Stufe, die nicht über der gespeicherten liegt — genau die wendet
`initScene` an. Eine `settings.json` von einem Rechner mit 8-fach bleibt auf einem ohne gültig.

## Dateien

| Geändert | Inhalt |
|---|---|
| `platform/settings.{h,cpp}` | `Graphics`, Stufen mit Rundung (`shadowIndex`, `msaaIndex`), Block `graphics` |
| `game/game_settings.cpp` | `hudSettingsGraphics`, fünfte Gruppe |
| `game/game.{h,cpp}`, `game_render3d.cpp` | `gfxMsaa/gfxShadowSize/gfxTextures` (Schalter vor Einstellung), `applyGraphics3d` |
| `gfx/mesh_renderer.*` | `setShadowSize`, `setSamples`; Szene-Pipelines in `createScenePipelines` |
| `gfx/gpu_device.*` | `initScene` wiederholbar, `supportsSceneMsaa` |
| `ui/debug_panel.*`, `game_debug.cpp` | Haken raus, Anzeigezeile |
| `main.cpp` | Vorrang der Schalter, `--settings <gruppe>`, `--gfx-cycle` |

## Tests

Ein neuer Fall, „settings: grafik-stufen runden und klemmen" (294 gesamt): Stufen aufsteigend, jede findet ihren
Index, Zwischenwerte aus einer von Hand bearbeiteten Datei landen auf der nächsten Stufe, Unsinn wird geklemmt.

## Sichtprüfung ohne Maus

Zwei Entwicklerschalter, wie `--select` in Devlog 055:

- **`--settings grafik`** öffnet das Fenster beim Start in dieser Gruppe (auch `allgemein`, `anzeige`, `tasten`,
  `sound`). Das Bild oben ist so entstanden.
- **`--gfx-cycle`** wendet alle zwei Sekunden die nächste von acht Kombinationen an — über `graphicsPending_`, also
  über genau den Weg eines Klicks. Geschrieben wird dabei in die Startschalter des Laufs, nicht in die Einstellungen:
  `settings.json` bleibt unberührt (nachgeprüft).

Gesehen: 4-fach ohne Schatten, wieder Hoch nach einer vollen Runde über 1-, 2- und 8-fach, 1-fach mit Schatten,
und alles aus. Log in allen Läufen ohne Fehler oder Warnung.

## Nicht geprüft

- **Echte Klicks im Fenster.** Das Fenster ist gesehen, das Anwenden über `--gfx-cycle` gelaufen; dass ein Klick auf
  das Dropdown `graphicsPending_` setzt, steht nur im Code.
- **Speichern und Wiederlesen** von `graphics` über einen Neustart: nur die Rundungs-Helfer sind getestet.
- **D3D12:** der Wechsel der Kantenglättung im Betrieb baut dort Pipelines und Ziele neu — ein weiterer ungeprüfter
  Weg. MSVC-Build ebenso offen.
- **2-fach und 8-fach im Bild:** durchlaufen ohne Fehler, aber kein Screenshot genau in diesen Stufen.
