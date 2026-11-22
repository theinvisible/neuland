# 030 — Der Bautakt der Gegner-KI

*Stand: 2026-09-03. Vorher: [029 Flüsse und Brücken](029-fluesse-und-bruecken.md) · Zwischenschritt, kein Meilenstein*

Der Befund kam aus dem Spiel, nicht aus einer Messung: die Gegner bauen zu schnell. Dieser Schritt bremst sie über
alle drei Schwierigkeitsgrade — mit **drei Zahlen** in `assets/defs/ai.json` und keiner Zeile C++.

## Erst messen: wie schnell ist „zu schnell"?

`sim_headless --minutes 14 --ai-profile <stufe> --report-all`, Zeilen der KI-Partei — *Häuser* und die **Gesamtzahl
Betriebe** (der Nenner der Spalte `aktiv`):

| Spielminute | leicht | normal | schwer |
|---|---|---|---|
| 1 | 2 H / 4 Betr. | 3 H / 8 | **6 H / 10** |
| 2 | 3 H / 8 | 6 H / 9 | **8 H / 13** ← fertig |
| 3 | 4 H / 9 | **7 H / 11** ← fertig | 8 H / 13 |
| 8 | **5 H / 9** ← fertig | 7 H / 11 | 8 H / 13 |
| 14 | 5 H / 9 | 7 H / 14 | 8 H / 16 |

Das ist die ganze Diagnose. Die KI ist nach **2 bis 4 Spielminuten fertig aufgebaut** und verwaltet danach nur noch;
was zwischen Minute 12 und 90 noch dazukommt, sind ein paar Kolonie-Betriebe. Für den Menschen, der in Minute 2 noch
seine erste Straße zieht, ist das kein Wettlauf, sondern ein Ergebnis.

**Geld war nicht die Bremse.** Die normale KI hielt in den Minuten 3–10 durchweg 3 000–3 900 Gold. Gebremst haben sie
die **Denkrunden**: sie setzte in ~30 Runden alles, was ihre Regeln erlaubten.

## Warum `thinkTicks` der einzige echte Hebel ist

Die entscheidende Stelle steht in der Wachstumsphase (`src/sim/ai.cpp:623-641`): nach einem erfolgreichen `place()`
folgt `done = true; break;`, und `if (done) break;` verlässt die Inselschleife. Eine Denkrunde setzt also **null oder
ein** Gebäude (plus dessen Straßenpaket) — nie mehr. Damit gilt schlicht

    Baurate = 1 Gebaeude / thinkTicks

und die Aufbaudauer ist annähernd linear in `thinkTicks`. Ein zusätzlicher Deckel „Gebäude je Runde" wäre ein No-op
gewesen: der Deckel ist längst 1. Das war der Punkt, an dem der Plan sich vereinfachte.

Zwei naheliegende Alternativen sind aus gutem Grund liegen geblieben:

- **`maxCommands` senken** bremst die Baurate *nicht* — sie ist schon 1 je Runde. Es tötet nur die Bauten, deren
  Straßenweg lang ist, denn Gebäude und Weg sind ein Paket (`ai.cpp:241`, `:304`, `:331`: passt der Weg nicht ins
  Budget, wird gar nicht gebaut). Und weil die Bauregeln **am Ende** der Phasenkette stehen, verhungern sie zuerst.
- **`reserveMoney` erhöhen** wirkt bis ~3 000 überhaupt nicht (so viel hat die KI ohnehin) und blockiert darüber das
  Kolonie-Kontor (`ai.cpp:446`) und die Straßenpakete. Das ist Stillstand, nicht Langsamkeit.

Also nur der Takt:

| Stufe | `thinkTicks` alt | neu | Bauintervall | Runden/90 min |
|---|---|---|---|---|
| leicht (`economy[0]`) | 60 | **120** | 6,0 s → 12,0 s | 900 → 450 |
| normal (Grundwert) | 40 | **80** | 4,0 s → 8,0 s | 1350 → 675 |
| schwer (`economy[2]`) | 30 | **60** | 3,0 s → 6,0 s | 1800 → 900 |

Die Verhältnisse 2 : 1,5 : 1 bleiben, also auch die Reihenfolge leicht < normal < schwer. `maxCommands`,
`reserveMoney`, `spotSamples`, `fieldTarget`, `buildRange` und `resourceCheck` sind unangetastet: das sind die Regler
für **Entscheidungsqualität**. Die KI wird langsamer, nicht dümmer — dieselbe Linie wie M20 („Schwierigkeit ist nie
Cheating") und dieselbe wie „leicht = längerer Takt".

## Nachher

| Spielminute | leicht | normal | schwer |
|---|---|---|---|
| 1 | 0 H / 2 Betr. | 1 H / 3 | **2 H / 6** |
| 2 | 2 H / 4 | 3 H / 8 | 6 H / 10 |
| 3 | 2 H / 8 | 5 H / 8 | **8 H / 13** ← fertig |
| 6 | **4 H / 9** ← fertig | **7 H / 11** ← fertig | 8 H / 13 |
| 16 | 5 H / 9 | 7 H / 14 | 8 H / 16 |

(Das fünfte Haus der leichten KI kommt erst in Minute 16 — Häuser hängen am Bevölkerungswachstum, nicht am Bautakt.)

Der Unterschied, der zählt, steht in Zeile 1: die schwere KI hat nach einer Spielminute **2 statt 6** Häuser, die
normale 1 statt 3. Genau dort wird das Rennen entschieden.

Endstand nach 90 Minuten (`--ai-timing`):

| | leicht | normal | schwer |
|---|---|---|---|
| Steuern/min vorher | 270,0 | 352,8 | 678,0 |
| Steuern/min nachher | 270,0 | **430,4** | 585,6 |
| Bürgerhäuser | 0 | 2 | 5 |
| Runden | 450 | 675 | 900 |
| `Bauplaetze` | 68 809 (vorher 143 637) | 436 562 (882 328) | 709 422 (1 432 820) |

Zwei Überraschungen. Erstens: **normal verdient mehr als vorher** (353 → 430). Wer langsamer baut, überbaut weniger und
steht am Ende besser da — das Balancing hat sich also nicht nur verschoben, es ist an einer Stelle gesünder geworden.
Zweitens: die Platzsuche halbiert sich mit dem Takt, ein Nebengewinn von rund 450 k gesparten geprüften Tiles bei
normal. Die 90-min-Partie läuft messbar billiger.

## Die Sorge, die sich nicht bestätigt hat

Beim Planen war die größte Befürchtung, der halbe Takt drücke den See-Automaten in `AiSeaPhase::Failed` und die KI
käme nie mehr zur Kolonie — womit die M20-Abnahme („die KI erreicht Bürger über See") gefallen wäre. Sie hat sich beim
Nachlesen aufgelöst: **alle** Phasenfristen sind absolut in Ticks, keine zählt Runden, `Sailing`/`Founding` zählen
`sea.tries` erst, wenn das Schiff tatsächlich steht (`ai.cpp:514`, `:529`) — und `Colonizing`/`Trading`, die Phase, die
wirklich auf die Bauregeln wartet, hat gar **keinen** Timeout (`ai.cpp:550-589` prüft `timedOut` nie). Gegen
`phaseTimeoutTicks` 6000/4000 stehen zwei bis drei Runden à 120 Ticks: Faktor 20 Luft. Dasselbe für
`demolishAfterTicks`/`demolishCooldown` — absolute Ticks, sie werden nur seltener geprüft.

Folge: die 90-Minuten-Tests brauchten **keinen** längeren Horizont. Beide Abnahmen bleiben unverändert grün, normal und
schwer erreichen ihre Bürgerhäuser weiterhin deutlich innerhalb des Fensters.

## Hash und Determinismus

Der Hash bricht absichtlich — es ist KI-Verhalten:

| Lauf | vorher | nachher |
|---|---|---|
| `sim_headless --minutes 15` | `04064303312fd940` | **`ad9589c38247ee11`** |
| `sim_headless --minutes 30` | `a842243a1ecb0c9a` | **`7c959a3dfb186abc`** |
| `--minutes 30 --no-ai` | `7c36550235d6c541` | **unverändert** |
| `firstCitizenTick` (mit/ohne KI) | 5751 / 5753 | **unverändert** |

Die letzten zwei Zeilen sind die Kontrollprobe: `aiCommands` kehrt bei `!d.ai` sofort zurück (`ai.cpp:152`), der
`--no-ai`-Lauf ist also strukturell immun. Hätte er sich bewegt, wäre die Änderung falsch gewesen.

Gegengeprüft, je dreimal identisch: Debug = Release, Spiel = Headless
(`neuland --demo --skip 9000` ⇒ `ad9589c38247ee11`, bitgleich mit `sim_headless --minutes 15`) und derselbe Wert mit
`--sync-sim`, mit `--sync-ai` und mit beiden — die A/B-Referenzen aus M15/M16. Kein Save-Bump: `AiEconomyDef` sind
Def-Daten, kein Weltzustand. 192/192 Tests.

## Angefasste Tests

- `m20: ai.json — grundwerte tragen alle drei stufen`: die vier `thinkTicks`-Literale (80 / 120 / 60 und der
  „leerer Block = Grundwert"-Fall). Die 60/30 im zweiten Teil bleiben — die stammen aus der synthetischen Kopie, die
  der Test selbst schreibt, nicht aus `ai.json`.
- `m18: referenz-hashes der 160er-karte sind gepinnt` und der Nav-Test: die beiden KI-Hashes umgestellt, die alten
  Werte wie üblich als Kette im Kommentar behalten.

Nicht angefasst, weil sie auf den synthetischen Defs (`makeTestAi`, `makeBehaviourAi`, `makeAiDefs`) laufen und nicht
auf `ai.json`: alle `m14`/`m16`-Fälle, Abriss, Abriss-Cooldown, `resourceCheck`, Zähler, M21-Dorfhandel.

## Offen geblieben

- **512² nicht neu vermessen.** Der Wert `24742b3e7ab3d393` in PLAN.md ist von keinem Test gepinnt, und der
  CLI-Pfad ist dem Testpfad dort nicht äquivalent (`defaultMatch` unterscheidet sich).
- **Der Aufbau endet weiterhin an der Regeldecke, nicht am Takt.** Ab Minute 6 (schwer) ist `thinkTicks` wirkungslos,
  weil die `atMost`-Deckel und das Bevölkerungswachstum limitieren. Wer die KI *später* fertig haben will, muss an die
  Bauregeln, nicht an den Takt — dort liegt der nächste Hebel.
- **Faktor 3 wäre auch gegangen** (180/120/90) und war die Empfehlung aus der Planung; entschieden wurde Faktor 2. Es
  sind dieselben drei Zahlen, falls es im Spiel noch zu schnell wirkt.
- Ein runden-basierter Regler `buildEvery` (Bauregeln nur jede N-te Runde) wäre der chirurgische Schnitt, falls die KI
  je zu träge auf kaputte Straßen reagiert. Falle für später: er müsste **ungerade** sein, weil die Inselrotation in
  `ai.cpp:172` Periode 2 hat — bei geradem `buildEvery` sähe die Bauphase immer dieselbe Inselreihenfolge und die
  Kolonie käme nie zuerst dran.
