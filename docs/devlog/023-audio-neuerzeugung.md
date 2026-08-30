# Devlog 023 — Ton neu erzeugt: AudioCraft raus, ACE-Step und Stable Audio 3 rein

**Datum:** 2026-08-30 · **Stand:** Alle 23 Klang-Assets stammen aus lizenzfreundlichen Modellen und laufen
jetzt in voller Bandbreite — Musik 48 kHz statt 32, Ambiente und Effekte 44,1 kHz statt 16. `assets/audio`
wächst von 5,8 auf 11,4 MB. **Kein C++ geändert, `assets/defs/audio.json` unangetastet**, alle Dateinamen
gleich. Erzeugung dauert jetzt 114 s statt 22,6 min. 120/120 Tests, `worldHash 36801cf12a4f7d9b` unverändert.

## Anlass

Wunsch des Users: „derzeit ist das audio (also musik und sfx) mit audiocraft_plus erzeugt worden was aber
probleme mit der lizenz gibt wenn ich es mal verkaufen will."

Berechtigt. Die Gewichte von MusicGen und AudioGen stehen unter **CC-BY-NC 4.0** — nicht-kommerziell. Für
einen POC egal, für einen Verkauf ein Ausschlusskriterium. Der Code von AudioCraft ist MIT, aber der Code hat
die Klänge nicht gemacht. In Pinokio lagen bereits zwei Ersatz-Apps bereit:

| Backend | Modell | Lizenz der **Gewichte** | Rolle |
|---|---|---|---|
| `acestep` | ACE-Step 1.5 turbo | **MIT**, ausdrücklich „commercial-ready" | 4 Titel + Aufstiegs-Fanfare |
| `sa3` | Stable Audio 3 `small-sfx` | **Stability AI Community License** | 15 Schleifen + 3 One-Shots |

Die Stability-Lizenz ist kein Freifahrtschein, aber tragbar: die Ausgaben gehören dem Erzeuger, kommerziell
frei bis 1 Mio. USD Jahresumsatz, darüber Enterprise-Lizenz — und beim Vertrieb ein sichtbares
**„Powered by Stability AI"**. Der Hinweis steht jetzt in `assets/audio/LICENSE-audio.md` und im README, damit
er nicht erst am Verkaufstag auffällt.

Drei Entscheidungen vorab beim User abgeholt: volle Bandbreite statt Größe sparen (~12 MB Budget) ·
Stable Audio nutzen und die Attribution sofort eintragen · Prompts inhaltlich gleich lassen, aber je Modell
passend formulieren.

## Was entstand

### `gen.py` spricht jetzt zwei Backends

Der AudioCraft-Pfad — eine 49 Elemente lange Positionsliste für `predict_full`, `fn_index` 8 und 14 — ist
ersatzlos weg. Das Feld `backend` je Clip entscheidet, `--backend acestep|sa3` filtert. Stdlib-only bleibt es:
beide Apps sprechen HTTP, `gradio_client` wird nicht gebraucht.

**ACE-Step** nutzt die FastAPI-Routen, die `--enable-api` auf den Gradio-Server legt: `POST /release_task`
liefert eine `task_id`, `POST /query_result` wird gepollt, die fertige Datei hängt an `GET /v1/audio?path=…`.
Den Port vergibt Pinokio dynamisch (zuletzt 42003), deshalb sucht `gen.py` ihn über `/v1/models` ab —
`/health` allein taugt nicht, das könnte auch ein anderer Dienst beantworten.

**Stable Audio** ist Gradio 6 mit `api_name="/generate"`, fest auf 7860, angesprochen über
`POST /gradio_api/call/generate` und den SSE-Strom hinterher.

### Die Argumentliste wird nicht mehr abgeschrieben

Der wichtigste Unterschied zur alten Fassung: `gen.py` baut den Payload für Stable Audio aus
`/gradio_api/info` auf und überschreibt nur über **Parameternamen**. Das hat sich sofort ausgezahlt. Die
README der App nennt als Defaults `steps=250`, `cfg_scale=6.0`, `sampler="dpmpp-3m-sde"`. Die laufende Instanz
meldet für `small-sfx` etwas völlig anderes:

```
steps 8 · cfg_scale 1.0 · sampler_type "pingpong"
```

Das Modell ist destilliert. Mit den README-Werten hätte man es weit neben seinem Arbeitspunkt betrieben — und
es hätte niemand gemerkt, weil trotzdem eine WAV-Datei herauskommt. Die Werte stehen jetzt als
`defaults.sa3` in `clips.json`, mit einem Kommentar, woher sie kommen.

### `post.py`: eine Pegeldecke an der fertigen Datei

Die Kette ist unverändert — Hochpass 35 Hz, `loudnorm` auf −18 LUFS, Loop-Fold, libvorbis. Neu ist eine Stufe
dahinter: der Spitzenwert der **fertigen OGG** wird gemessen und die Datei nötigenfalls einmal mit statischer
Verstärkung unter −1 dBFS gezogen. Dazu unten mehr — das war der teuerste Fund des Tages.

Dazu ein optionales Feld `start` für `kind: "shot"`, weil ACE-Steps Mindestdauer bei 10 s liegt und die
3-Sekunden-Fanfare irgendwo aus diesem Block geschnitten werden muss.

## Messwerte

| | vorher (AudioCraft) | jetzt |
|---|---|---|
| Erzeugung, 23 Clips | 1356 s (22,6 min) | **114 s** — ACE-Step 4×150 s in 97 s, Stable Audio 18 Clips in 12 s |
| Assets gesamt | 5,79 MB | **11,42 MB** |
| Musik | 4 × ~1,18 MB, 32 kHz | 4 × ~2,1 MB, **48 kHz** stereo |
| Terrain-Betten | 6 × ~92 KB, 16 kHz | 6 × ~205 KB, **44,1 kHz** stereo |
| Arbeitsschleifen | 9 × ~48 KB, 16 kHz mono | 9 × ~118 KB, **44,1 kHz** mono |
| One-Shots | 4 × 6–32 KB | 4 × 9–56 KB |

Gleiche Hardware (RTX 4090), also ein ehrlicher Vergleich: **12× schneller**. ACE-Step turbo braucht 23–25 s
für einen 150-s-Titel, Stable Audio `small-sfx` rund eine Sekunde je Clip.

Sample-Spitzen aller 23 Dateien liegen zwischen −0,7 und −2,9 dBFS, die Musik zwischen −17,3 und −18,7 LUFS.
Die Engine meldet beim Start `15 von 15 Ambiente-Layern geladen, 4 Titel`, keine Warnung.

## Stolpersteine

1. **`use_cot_caption` frisst den Prompt.** ACE-Step lässt das 5-Hz-LM den Caption per Chain-of-Thought
   umschreiben — Vorgabewert `true`. Damit ist der feste Seed wertlos: derselbe Aufruf liefert morgen etwas
   anderes, weil vorher ein Sprachmodell den Prompt neu gedichtet hat. `use_cot_caption: false` und
   `use_cot_language: false` sind deshalb nicht optional, sondern die Bedingung für Reproduzierbarkeit.

2. **Der 29. Eingang, den niemand meldet.** `/gradio_api/info` listet für `/generate` 28 Parameter, der
   Handler verlangt 29: *„didn't receive enough input values (needed: 29, got: 28)"*. Der Fehlende ist eine
   `gr.State` (`dist_shift`), und State-Komponenten tauchen im API-Schema grundsätzlich nicht auf. Die wahre
   Zahl kennt nur `/config`. `gen.py` holt sie dort und füllt die Differenz mit `null` — was inhaltlich genau
   richtig ist: `stable_audio_3/model.py:336` fällt bei `None` auf `model.sampling_dist_shift` zurück, also
   auf das, was die Oberfläche ohnehin mitgeschickt hätte.

3. **Zwei Server, zwei Arten kaputter Datei-URLs.** ACE-Step gibt in `result.file` keinen Pfad einer Route,
   sondern den nackten Windows-Pfad (`H:\pinokio\…`) — urllib liest das `H:` als Portangabe. Gradio wiederum
   liefert ein absolutes `url`, aber mit unkodiertem Dateinamen: Leerzeichen und Backslashes, weil das
   `file_naming: "verbose"` den ganzen Prompt in den Dateinamen schreibt. Beide Male ist die Lösung dieselbe:
   die Adresse selbst aus dem Pfad bauen und prozentkodieren, statt dem Server zu glauben.

4. **libvorbis schießt über — und das Spiel clippt es hart ab.** Die fertigen Mono-Dateien lagen bei
   +0,9 bis +1,6 dBFS, obwohl `loudnorm` mit `TP=-2.0` lief. Das ist kein Schönheitsfehler: `loadSound()`
   dekodiert über `stb_vorbis_decode_filename()`, und das gibt **int16** zurück (`sound.cpp:22`) — alles über
   Vollaussteuerung wird dort abgeschnitten. Betroffen wären alle 15 Schleifen und die One-Shots gewesen;
   die Musik nicht, die läuft über den Float-Pfad des `MusicStream`.

   Der Weg dahin war eine Kette von Irrtümern, die es wert sind, aufgeschrieben zu werden:
   - **`ebur128=peak=true` ist der True Peak, `astats` der Sample-Peak.** Die beiden können mehrere dB
     auseinanderliegen. Wer sie verwechselt, diagnostiziert das falsche Problem.
   - **`alimiter=limit=0.891:level=disabled` tut nichts.** `level=disabled` ist kein gültiger Wert; die
     Voreinstellung `level=true` normalisiert das Ergebnis anschließend wieder hoch, und das Limit verpufft
     spurlos. Erst `level=false` greift.
   - **Vor dem Kodieren zu messen hilft nicht.** Der Filtergraph liefert saubere −2,0 dBFS. Der Ausschlag von
     bis zu 3,4 dB entsteht erst im Encoder, bei transientem Mono-Material (Axtschlag, Hammer, Webstuhl).

   Deshalb misst `post.py` jetzt die **fertige** Datei und kodiert bei Bedarf ein zweites Mal mit einer
   statischen Reserve von 1,9 bis 2,6 dB. Ein Limiter wäre der falsche Griff gewesen: er hätte die
   Hüllkurve verbogen, genau bei den Klängen, die von ihrem Anschlag leben.

5. **Zweipass-`loudnorm` löst das Problem nicht.** Naheliegend, aber ein Irrweg: der Messlauf verspricht
   `output_tp: -2.00`, der Anwendungslauf mit `linear=true` fällt bei diesem Material trotzdem in den
   dynamischen Modus zurück und landet wieder über 0 dBFS. Die Messung an der fertigen Datei ist der einzige
   Weg, der bei einem verlustbehafteten Codec verlässlich ist.

## Was offen bleibt

**Die Arbeitsgeräusche sind leiser geworden.** Terrain-Betten und Musik liegen innerhalb von ±2 dB zum alten
Stand, die impulsiven Punktquellen aber deutlich darunter:

| | Delta |
|---|---|
| `bakery` | −7,4 dB |
| `distillery` | −7,2 dB |
| `demolish` | −5,7 dB |
| `weaver` | −5,1 dB |
| `mill` | −4,6 dB |
| `woodcutter` | −4,5 dB |

Das ist kein Fehler in der Kette, sondern Physik: ein Klang aus wenigen scharfen Anschlägen lässt sich nicht
auf −18 LUFS bringen, ohne über 0 dBFS zu laufen. Die Folge ist trotzdem eine Aussage, die dem in M10
festgehaltenen Willen widerspricht — „die Flächenbetten liegen bewusst **unter** den Arbeitsgeräuschen".
Rechnerisch lag der Holzfäller vorher 1,9 dB über dem Meeresbett, jetzt 2,6 dB darunter.

`assets/defs/audio.json` ist bewusst **nicht** angefasst worden: die `gain`-Werte hat der User in M10 nach
Gehör eingestellt, nachdem ihm das Ambiente zu aufdringlich war (Devlog 015, Stolperstein 7). Eine Korrektur
um 5 dB ist eine Mischentscheidung, die ans Ohr gehört, nicht an den Taschenrechner. Zwei Hebel stehen bereit:
die `gain` der Betten senken (`sea` 0,55 → ~0,31 usw.), oder die `gain` der Arbeitslayer über 1,0 heben —
`defs.cpp:626` begrenzt nur nach unten, und das Produkt wird ohnehin auf [0,1] geklemmt. Der zweite Weg macht
allerdings die Zusage kaputt, dass `gain` zugleich der Höchstpegel des Layers ist.

**Die alten AudioCraft-Dateien stehen weiter in der Git-Historie.** Der Arbeitsbaum ist sauber, die Historie
nicht. Wer sie auch sauber will, braucht vor einer Veröffentlichung einen Rewrite oder einen Squash — das ist
eine eigene Entscheidung und war nicht Teil dieses Laufs.
