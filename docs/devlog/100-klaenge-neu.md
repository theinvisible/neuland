# 100 — Neue Musik und Klänge aus dem gamesound-MCP

2026-12-20 · Assets, kein Code

**Anlass:** Die Playlist aus Devlog 023 war kleine Renaissance-Kammermusik (Laute, Blockflöte, Cembalo), vier Titel à
150 s. Gewünscht war etwas Entspannteres, Orchestrales, das zum ruhigen Aufbauspiel passt. Mit dem lokalen gamesound-MCP
stehen zwei stärkere Modelle bereit: **ACE-Music-V1-Flash** für Musik und **Stable Audio 3 Medium** für Geräusche. Also wurde
alles neu erzeugt: Musik, Ambiente und Effekte.

## Was entstand

| Teil | Vorher | Jetzt |
|---|---|---|
| Musik | 4 Titel, ACE-Step 1.5, ~150 s, 9,0 MB | **6 Titel**, ACE-Music-V1-Flash, 204–210 s, 18 MB |
| Ambiente | 15 Schleifen, SA3 small-sfx | 15 Schleifen, SA3 Medium (gleiche Längen: 20 s Betten, 13 s Werkstätten) |
| Effekte | build/demolish/error SA3 small, Fanfare ACE-Step | build/demolish/error SA3 Medium, Fanfare ACE-Music (Horn + Streicher, 5,5 s) |

Die Playlist, alle sanft orchestral mit leichtem Epochen-Anklang, ohne Schlagwerk und ohne Gesang:

| Datei | Tonart, Tempo | Besetzung |
|---|---|---|
| `morgen` | G-Dur, 72 | Streicher, Flöte, Harfe, Laute |
| `pastorale` | F-Dur, 76 | Oboe, Streicher, Cembalo, Horn |
| `seefahrt` | D-Dur, 6/8, 84 | Klarinette, Streicher, Harfe |
| `adagio` | a-Moll, 56 | Cello, Bratschen, ferne Hörner |
| `menuett` | C-Dur, 3/4, 90 | Kammerorchester, Pizzicato, Fagott, Cembalo |
| `abend` | Es-Dur, 60 | Solovioline, Harfe, Streicher, Flöte |

`kammer.ogg` und `ballade.ogg` sind weg; `pastorale.ogg` und `adagio.ogg` tragen alte Namen, sind aber neu.
`audio.json` führt die sechs Titel, sonst ist dort nichts geändert.

## Ablauf

1. **Prompts:** ACE-Music mit `exact_prompt: true` und vier ganzen Sätzen je Titel (Gattung, Besetzung, Stimmung, Verlauf).
   Ohne den Schalter schreibt das Modell den Prompt erst selbst um und driftet. „no drums, no percussion and no vocals“ steht
   in jedem Musik-Prompt. SA3 Medium bekam dichte Sätze nach dem Muster Quelle, Material, Raum, Verlauf.
2. **Kandidaten:** je Titel 2 Seeds, je Geräusch 3 Variationen, Fanfare 2. Zusammen 68 Dateien, rund 45 min Rechenzeit,
   fast alles Musik (ein Titel ≈ 3,5 min). Der Server stellt Aufträge in eine Warteschlange, man kann alle auf einmal abschicken.
3. **Vorhören wie im Spiel:** Jeder Kandidat lief durch `post.py` (eine eigene `--clips`-Datei mit Ausgabe nach
   `raw/preview/`), dazu eine lokale HTML-Seite mit Auswahlknöpfen. Schleifen laufen dort mit `loop`, so hört man die Naht.
4. **Auswahl** durch den User, danach `raw/<id>.wav` = gewählte Fassung, Seed in `clips.json`, `post.py --force`.

`clips.json` ist jetzt englisch kommentiert und führt `backend` `acemusic`/`sa3m` mit `bpm`, `key`, `exact_prompt`.
`gen.py` (Pinokio-HTTP) ist entfallen; erzeugt wird über die MCP-Werkzeuge, `clips.json` hält alles, was man dafür braucht.
`post.py` ist unverändert.

## Messwerte

Integrierte Lautheit (EBU R128) der fertigen Dateien:

| Datei | LUFS | LRA | True Peak |
|---|---|---|---|
| morgen | −17,4 | 5,8 | −2,2 |
| pastorale | −16,9 | 6,2 | −3,8 |
| seefahrt | −18,7 | 7,2 | −5,0 |
| adagio | −16,7 | 10,3 | −2,9 |
| menuett | −17,9 | 2,5 | −3,4 |
| abend | −19,0 | 5,5 | −4,2 |

Die alten Titel lagen bei −17,3 bis −18,7 LUFS. Die Ambiente-Schleifen weichen höchstens 1,5 LU vom alten Stand ab, in
beide Richtungen. `volumes` in `audio.json` blieb deshalb unverändert. Alle Spitzen liegen unter −1 dBFS; bei zwölf der
Schleifen und Effekte zog `post.py` den Pegel nach (bis −2,2 dB).

## Stolpersteine

- **Dateinamen:** Der Server macht aus `_` im Namen `-` (`music_morgen-a` → `music-morgen-a.wav`), Variationen bekommen
  `-01`, `-02`, `-03`. `post.py` erwartet `raw/<id>.wav` mit Unterstrich: Die gewählte Fassung wird dorthin kopiert.
- **Seeds der Variationen:** Variation n hat Seed `seed + n − 1`. Der Server legt neben jede Datei ein JSON mit dem Seed;
  die eingetragenen Seeds wurden dagegen geprüft.
- **Fanfare:** ACE-Music spielt auch bei „very short“ einen ganzen Clip. Fassung b steigt ab 2 s an, hat ihren Höhepunkt
  bei 4–6 s und ist bei 8 s verklungen, also `start: 2.0`, `trim: 5.5`. Fassung a war durchgehend Musik ohne Schluss.
- **Lautheit:** Der Server normalisiert Musik schon auf −16 LUFS; `post.py` normalisiert ohnehin noch einmal, das schadet nicht.
- **ffmpeg unter Linux** fehlte für `post.py` und musste nachinstalliert werden.

## Lizenz

- **ACE-Music-V1-Flash:** Code unter Apache 2.0, Gewichte unter der „ACE Music v1 Flash Community License“. Laut
  Sekundärquellen ist die kommerzielle Nutzung der erzeugten Musik erlaubt, nur ein Musikdienst für Dritte braucht eine eigene
  Lizenz. **Den Lizenztext im Hugging-Face-Repo vor dem nächsten Release selbst lesen.**
- **Stable Audio 3 Medium:** Stability AI Community License wie bisher small-sfx, der Hinweis „Powered by Stability AI“ bleibt.

`assets/audio/LICENSE-audio.md` ist umgeschrieben (jetzt englisch); ACE-Step 1.5 und AudioCraft stehen dort als nicht mehr
verwendet.
