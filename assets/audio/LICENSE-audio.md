# Herkunft und Lizenz der Klang-Assets

Alle Dateien unter `assets/audio/` sind lokal mit offenen Modellen erzeugt worden. Die Prompts,
Seeds und Parameter liegen vollständig in [`tools/gen-audio/clips.json`](../../tools/gen-audio/clips.json),
die Kette selbst in `tools/gen-audio/gen.py` und `post.py`.

## ACE-Step 1.5 — MIT

| Dateien | |
|---|---|
| `music/kammer.ogg`, `music/pastorale.ogg`, `music/ballade.ogg`, `music/adagio.ogg` | Playlist |
| `sfx/levelup.ogg` | Aufstiegs-Fanfare |

Modell: [`ACE-Step/Ace-Step1.5`](https://huggingface.co/ACE-Step/Ace-Step1.5), Gewichte und Code unter
der **MIT-Lizenz**. Keine Auflagen für die kommerzielle Nutzung der erzeugten Musik.

## Stable Audio 3 Small SFX — Stability AI Community License

| Dateien | |
|---|---|
| `amb/*.ogg` (15 Schleifen) | Terrain-Betten und Gebäude-Punktquellen |
| `sfx/build.ogg`, `sfx/demolish.ogg`, `sfx/error.ogg` | Rückmeldungs-Klänge |

Modell: [`stabilityai/stable-audio-3-small-sfx`](https://huggingface.co/stabilityai/stable-audio-3-small-sfx)
(lokal über den Spiegel `cocktailpeanut/stable-audio-3-small-sfx` geladen), Gewichte unter der
[**Stability AI Community License**](https://stability.ai/community-license-agreement).

Was das konkret heißt:

- **Die Ausgaben gehören dem Erzeuger.** Die erzeugten Klänge dürfen kommerziell verwendet und
  weitergegeben werden.
- **Kommerziell frei bis 1 Mio. USD Jahresumsatz.** Darüber verlangt Stability eine
  Enterprise-Lizenz.
- **Attributionspflicht beim Vertrieb.** Deshalb steht der Hinweis unten in dieser Datei und im
  [README](../../README.md).

> **Powered by Stability AI**
>
> Teile der Klang-Assets dieses Projekts wurden mit Stable Audio 3 Small SFX erzeugt, lizenziert
> unter der Stability AI Community License, Copyright © Stability AI Ltd.

## Nicht mehr verwendet: AudioCraft

Bis August 2026 stammten alle Klänge aus AudioCraft Plus (MusicGen `large`, AudioGen `medium`).
Deren Gewichte stehen unter **CC-BY-NC 4.0** und schließen die kommerzielle Nutzung aus — deshalb
die Neuerzeugung. Im Arbeitsbaum liegt davon nichts mehr; in der **Git-Historie** stehen die alten
Dateien weiterhin (siehe `docs/devlog/023-audio-neuerzeugung.md`).
