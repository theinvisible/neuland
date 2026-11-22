# Devlog 015 — M10: Sound & Ambiente

**Datum:** 2026-08-29 · **Stand:** Der POC hat Ton. Vier Musiktitel im Stil des Vorbilds laufen als Playlist mit Pausen,
das Ambiente folgt der Kamera (Meer, Küste, Wald, Wiese, Stadt, Hafen) und arbeitende Betriebe sind als
geschwenkte Punktquellen zu hören — ein Holzfäller ohne Wald verstummt. Alle 23 Klänge lokal mit AudioCraft Plus
erzeugt, 5,6 MB OGG. Keine neue Dependency, kein eigener Mixer, kein Audio-Thread. 80/80 Tests, `worldHash`
unverändert. Zwei Fehler beim Probehören gefunden und behoben: der Aufstiegs-Jingle feuerte im Sekundentakt, und
Klicks in Overlay-Panels kamen seit M8 überhaupt nicht an.

## Anlass

Wunsch des Users: „entspannte Hintergrundmusik passend zu einem Aufbauspiel ähnlich dem Vorbild, dazu entspannte
Soundeffekte — über dem Meer leichte Meergeräusche, über der Stadt oder Produktionsgebäuden wie dem Holzfäller
das Fällen von Bäumen". PLAN.md führte Audio bis dahin zweimal als Nicht-Ziel (`:10` „Audio-Inhalte", `:387`
„Sound bleibt außen vor (nur Hooks)") — und selbst die Hooks gab es nicht, ein Grep über `src/` nach
`audio|sound|mixer|SDL_Open` lieferte null Treffer. M10 hebt das auf.

Vier Entscheidungen vorab beim User abgeholt: volles Asset-Budget (~10 MB, kommt ins Git) · historischer Stil
(Renaissance/Barock) · zusätzlich Bau-/Abriss-One-Shots, Schiffs-/Hafengeräusche und ein Aufstiegs-Jingle,
**keine** UI-Klicks · Lautstärke über HUD-Regler mit Persistenz.

## Was entstand

### Kein Mixer, keine Threads

Der wichtigste Fund der Recherche: **alles war schon da.** SDL3 wird ohne `SDL_AUDIO=OFF` gefetcht, das
Audio-Subsystem liegt also längst in der statischen Lib; `stb_vorbis.c` (1.22) kommt mit dem bereits
eingebundenen `stb`-Target. Neue Abhängigkeiten: null. In `platform/app.cpp` blieb genau eine Zeile zu ändern —
und selbst die nicht, weil `Device::init()` das Subsystem per `SDL_InitSubSystem` selbst hochfährt.

Entscheidend ist, dass SDL3 an ein Logical Device **gebundene Streams selbst mischt**, umrechnet und je Stream
über `SDL_SetAudioStreamGain` regelt. Damit ist jede Stimme ein `SDL_AudioStream`, und der ganze „Mixer" schrumpft
auf: *einmal pro Frame nachfüllen, solange `SDL_GetAudioStreamQueued` unter 0,5 s liegt.* Kein Callback, kein
Thread, kein Lock, keine Ringpuffer — `src/audio/device.cpp` sind 110 Zeilen.

Kurze Clips (Schleifen, One-Shots) liegen komplett als f32 im Speicher, Musik wird gestreamt: ein 2:30-Titel wäre
dekodiert rund 35 MB, mal vier lohnt das nicht.

### Soundscape — was man sieht, hört man

`src/audio/soundscape.{h,cpp}` bildet den Blick auf Ziel-Pegel ab und enthält **kein SDL**. Wie
`src/ui/info_model.cpp` wird die Datei zusätzlich in `sim_tests` mitkompiliert und headless geprüft.

`Game::prepare` berechnet den sichtbaren Kachelbereich ohnehin schon (`game.cpp:390-406`, für das Culling) — genau
die Region-Query, die das Ambiente braucht, also fiel kein einziger zusätzlicher Durchlauf an. Pro Frame:

1. **Terrain-Betten** — sichtbare Kacheln mit Stride 2 abtasten, Anteil je Terrain-Klasse. Anteil → Pegel über
   `curve` (`min` = ab hier hörbar, `max` = ab hier voll, `exp` < 1 lässt den Layer früher aufgehen).
2. **Stadt** — Summe der Einwohner sichtbarer Wohnhäuser, gleiche Kurvenmechanik.
3. **Punktquellen** — sichtbare Gebäude der im Layer genannten Typen, gewichtet mit `(1 − d/radius)²`.
4. **Schiffe** — nur fahrende; ein liegendes Schiff macht keinen Fahrtwind.
5. Unter `buildingMinZoom` (1.0) schweigen alle Gebäude-Layer, die Betten bleiben.
6. Alles gleitet mit `slewPerSecond` (1,4/s) auf sein Ziel zu.

**Nur arbeitende Gebäude klingen** (`WorkStatus::Working`). Das kostete nichts — die Sim setzt den Status ohnehin
jeden Tick — und ist gratis akustisches Feedback: wer den Wald um einen Holzfäller abholzt, hört ihn verstummen,
bevor er das Warn-Icon sieht.

Das Panorama läuft über die **Iso-Achse**, nicht über `tx`. Auf dem Bildschirm ist `x = (tx − ty) · kTileW/2`,
also schwenkt die Differenz. Der erste Wurf nahm `c.x − center.x` und schob alles nach rechts, was weiter südlich
lag — im Test mit drei Gebäuden (rechts/links/mittig versetzt) fiel das sofort auf.

### Musik

Playlist aus `audio.json`, zwei Stimmen für die Überblendung, dazwischen Pausen von 25–70 s. Die Titelreihenfolge
würfelt ein **eigener** RNG mit Wanduhr-Seed — `core/rng.h` gehört der Sim und wird nicht angefasst.

Der erste Entwurf verteilte die Ablauflogik über zwei Stellen (Ausblenden im Frame, Neustart je nach Zustand) und
setzte dabei die gewürfelte Pause jedes Mal auf `gapMin` zurück, womit die Zufallsspanne wirkungslos war. Der zweite
rechnete den nächsten Start aus der Dateilänge aus (`gapLeft_ = (Dauer − xfade) + Pause`) — korrekt, solange
`duration()` stimmt, aber eine stille Abhängigkeit von einer Angabe aus der Datei. Endstand: **der nächste Titel
hängt am Ende des vorigen.** `gapLeft_` zählt nur herunter, wenn keine Stimme mehr spielt; `feedMusic()` setzt
`eof`, sobald der Dekoder nichts mehr liefert, und die Stimme endet, wenn ihre Warteschlange leergelaufen ist. Damit
können zwei Titel konstruktionsbedingt nicht mehr übereinanderliegen, egal was die Datei über ihre Länge behauptet.

### Assets: AudioCraft Plus über die Gradio-API

`tools/gen-audio/` ist das erste Python im Repo — bewusst nur Standardbibliothek plus `ffmpeg`.

- `clips.json` beschreibt alle 23 Clips (Prompt, Dauer, **fester Seed**, Modell, Samplerate, Kanäle, Crossfade,
  OGG-Qualität). Damit ist die ganze Tonspur reproduzierbar und jeder Clip einzeln neu würfelbar.
- `gen.py` ruft die laufende Instanz. Der Queue-Websocket von Gradio 3.50 war gar nicht nötig: `POST /run/predict`
  antwortet direkt. Beide Tabs rufen dieselbe Funktion mit 49 Inputs — `fn_index` 8 = MusicGen, 14 = AudioGen.
  Die App schreibt lokal, die Antwort liefert den Pfad, wir kopieren nur.
- `post.py` macht daraus OGG: Hochpass 35 Hz → `loudnorm` auf −18 LUFS (Reserve, damit mehrere Layer gleichzeitig
  nicht clippen) → Loop-Fold → libvorbis.

**Loop-Fold** ist das Stück, ohne das nichts davon funktioniert: MusicGen und AudioGen liefern keine nahtlosen
Schleifen. Aus einem Clip der Länge `T` mit Crossfade `X` wird

```
concat( acrossfade(tail[T−X..T], head[0..X], d=X), body[X..T−X] )
```

— das Ergebnis ist `T−X` lang und blendet sein Ende in seinen eigenen Anfang. 24 s werden zu 20 s Schleife,
16 s zu 13 s.

Punktquellen bleiben **mono**: sie werden zur Laufzeit geschwenkt, und was schon stereo ist, lässt sich nicht mehr
panoramieren. Die Betten dagegen laufen als „stereo effect" aus AudioCraft und werden unverändert durchgereicht.
Samplerate ist jeweils die native des Modells — AudioGen 16 kHz, MusicGen 32 kHz; höher rechnen bringt keine
Information dazu.

### Bedienung

Vier Regler (Gesamt/Musik/Ambiente/Effekte) im Spielstand-Panel, das damit „Spielstände + Ton" ist. Werte wirken
sofort, gesichert wird beim Loslassen nach `%APPDATA%\neuland\settings.json` (`src/platform/settings.*`) — die
Lautstärke gehört zum Rechner, nicht zum Spielstand. Dazu `--nosound`. Das Debug-Panel (F1) zeigt unter „Ton" alle
Layer mit Pegel und Panorama; ohne diese Anzeige wären die Kurven in `audio.json` nicht abzustimmen gewesen.

One-Shots hängen an vorhandenen Stellen: `Game::buildFeedback` setzt schon den Blitz und den Toast, dort kamen
Bauen/Abriss/Fehler dazu. Der Aufstiegs-Jingle vergleicht `sim::tierStats` mit dem Vortick — **kein Eingriff in
die Sim**, nur Lesen. Gezählt werden dabei die **Häuser** je Stufe, nicht die Einwohner (siehe Stolpersteine), dazu
eine Sperre von 6 s, damit ein Schwung gleichzeitiger Aufstiege einmal klingt und nicht sechsmal.

### Gefundener Altfehler: Overlay-Panels schluckten keine Klicks

Beim Testen der Regler bewegte sich nichts, stattdessen wurde ein Gebäude *hinter* dem Panel ausgewählt. Zwei
Ursachen, beide älter als M10:

- `Hud::contains()` kannte nur `topBar` und `sidebar`. Über einem Overlay-Panel war `wantsMouse()` also falsch und
  der Klick ging in die Welt.
- `hudSavePanel()` meldete `hotspot("saves-bg", box)` **vor** dem Inhalt an. `behave()` vergibt `active_` an das
  erste Widget unter der Maus — der Hintergrund nahm den Druck, jeder Button danach ging leer aus.

Damit waren die Spielstand-Buttons aus M8/M9 nie funktionsfähig; nur F5/F9 und der Autosave liefen. Neu:
`Hud::blockMouse(Rect)` meldet eine Overlay-Fläche an, `contains()` prüft die Rechtecke des Vorframes (Panels
bewegen sich nicht, `Game::event` läuft vor dem HUD-Aufbau). `hotspot` fiel an beiden Stellen weg. Danach
speicherte Slot 1 auf Anhieb.

## Sichtprüfung

![Spielstand- und Ton-Panel mit den vier Reglern, Musik auf 20 Prozent gezogen, Slot 1 gespeichert](img/015-ton-panel.png)

![Debug-Panel über der Siedlung: sea 0.89, town 0.50, woodcutter 0.46 mit Panorama −0.53, mill 0.37, weitere Betriebe leiser](img/015-ton-stadt.png)

![Debug-Panel über offenem Wasser: sea steht auf 1.00, alle anderen Layer exakt 0.00](img/015-ton-meer.png)

Über der Siedlung stehen mehrere Layer nebeneinander, die Betriebe mit negativem Panorama (links vom Hörer, wo die
Siedlung liegt). Ein Sprung aufs offene Meer über die Minimap lässt `sea` auf 1,00 laufen und alles andere exakt
auf 0,00 — genau das angefragte Verhalten.

## Messwerte

| | |
|---|---|
| Assets | 23 OGG, **5,6 MB** — 4 Titel à 2:30 (je ~1,15 MB), 15 Schleifen (39–104 KB), 4 One-Shots (6–31 KB) |
| Erzeugung | 22 Clips in **22,6 min** (1356 s) auf der RTX 4090; MusicGen `large` 150 s ≈ 205–226 s je Titel, AudioGen `medium` 24 s ≈ 37 s, 16 s ≈ 25 s |
| Laufzeit | 21 Stimmen (15 Schleifen + 2 Musik + 6 One-Shot-Pool), Ambiente-Speicher ~16 MB f32 |
| Frame | 234–240 fps, `prepare` 0,71–1,12 ms — Soundscape läuft im vorhandenen Culling-Durchlauf mit, keine messbare Änderung |
| Tests | **80/80** (8 neu), `sim_tests` 3,3–4,3 s |
| Determinismus | `sim_headless --minutes 30` → `worldHash 32ee50c23f28b79a`, identisch zu M9 |
| Code | `src/audio` 5 Dateien, ~640 Zeilen; `soundscape.cpp` davon 160 und SDL-frei |

## Stolpersteine

- **Panorama entlang der falschen Achse.** `c.x − center.x` ist in Iso-Projektion nicht „rechts": Bildschirm-x ist
  `(tx − ty) · 32`. Der Test mit drei gleich weit versetzten Gebäuden (nach +x, nach +y, diagonal) fängt das ab —
  diagonal muss mittig bleiben.
- **Loop-Fold ist Pflicht, nicht Kür.** Die erste Fassung spielte die Rohclips in der Schleife; der Sprung vom Ende
  zum Anfang knackt bei jeder Wiederholung hörbar. Erst das Falten machte die Betten brauchbar.
- **Gradio 3.50 braucht keinen Queue-Websocket.** `enable_queue: true` im Config sah zunächst nach einem
  WebSocket-Client aus (den die stdlib nicht hat). `POST /run/predict` funktioniert trotzdem direkt — ein
  Probelauf mit einem 3-s-Clip war schneller als die Recherche.
- **Testerwartungen zu scharf gezogen.** „Wald voll ⇒ Pegel > 0,9" schlug fehl: der Höchstpegel eines Layers ist
  sein `gain` aus `audio.json` (Wald 0,85). Die Tests prüfen jetzt gegen die Decke des jeweiligen Layers statt
  gegen 1,0 — das ist ohnehin die ehrlichere Aussage.
- **MSVC `#pragma warning(push, 0)` fängt C4701 nicht.** Die Warnung aus `stb_vorbis.c` entsteht erst bei der
  Codeerzeugung, nach dem `pop`. Gelöst über `set_source_files_properties(... COMPILE_OPTIONS "/W0")`, parallel zum
  `-w` für GCC/Clang.
- **„Die Hintergrundmusik läuft mehrmals gleichzeitig versetzt."** Die Rückmeldung des Users beim Probehören, und
  der lehrreichste Fehler des Meilensteins. Erster Verdacht war die Musikplanung (`duration()` liefert 0 ⇒ Titel
  starten übereinander) — eine Logzeile beim Öffnen widerlegte das sofort: 32000 Hz, 2 Kanäle, 150,0 s, alles
  korrekt. Der wirkliche Grund lag beim **Aufstiegs-Jingle**: er verglich `TierStats::residents` mit dem Vortick,
  und diese Zahl wächst schon beim normalen Zuzug, nicht erst beim Aufstieg. In einer wachsenden Siedlung feuerte
  damit im Sekundentakt eine drei Sekunden lange Laute-und-Blockflöten-Fanfare in den sechsstimmigen One-Shot-Pool
  — was sich exakt wie mehrfach versetzt laufende Hintergrundmusik anhört. Jetzt zählt der Vergleich `houses`: ein
  neu gebautes Haus startet immer auf Stufe 0, mehr Häuser auf einer höheren Stufe heißt also tatsächlich
  „aufgestiegen". Lehre: ein Cue braucht ein Ereignis, keinen Zählerstand, der sich auch aus anderen Gründen bewegt.
- **Ambiente lauter als die Musik.** Erste Abmischung war `music 0.5` gegen `ambience 0.75` — das Meeresrauschen
  legte sich damit ueber die Musik statt darunter. Beim Probehoeren sofort als aufdringlich gemeldet. Neu:
  `music 0.6`, `ambience 0.45`, und die Flaechenbetten bekamen zusaetzlich kleinere `gain`-Werte (See 1.0 -> 0.55,
  Wiese 0.6 -> 0.4) waehrend die Arbeitsgeraeusche bei 0.85-1.0 blieben. Effektiv liegt die See jetzt bei 0.25
  gegen 0.60 Musik, der Holzfaeller bei 0.45 -- Betten tragen, Betriebe stechen heraus, Musik fuehrt. Zwei eigene
  Tests hingen an festen Schwellen (`grass > 0.5`) und mussten auf die Layer-Decke umgestellt werden; genau dafuer
  war `atCeiling()` da, ich hatte es nur nicht ueberall benutzt.
- **Die Regler deckten einen Altfehler auf** (siehe oben). Ohne die neuen Widgets im Panel wäre nicht aufgefallen,
  dass dort seit M8 überhaupt keine Klicks ankommen.
- **`.exe` bleibt beim Neubau gesperrt**, wenn das Spiel noch läuft (`LNK1168`) — beim Sichtprüfen zwischendurch
  daran denken.

## Abweichungen vom Plan

- Der Ton-Abschnitt wanderte ins vorhandene Spielstand-Panel statt in ein eigenes Fenster — ein Panel weniger, und
  das Panel wird ohnehin über dieselben zwei Top-Bar-Buttons geöffnet.
- Der geplante echte Crossfade zwischen Titeln ist bei einer Pause von 25–70 s wirkungslos; die zweite Musikstimme
  bleibt trotzdem, damit `gapMin: 0` in `audio.json` überblenden *könnte*.
- Der HUD-Klickfehler war nicht Teil von M10, ließ sich aber nicht umgehen: ohne ihn sind die Regler unbedienbar.
