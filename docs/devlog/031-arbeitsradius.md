# 031 — Der Arbeitsradius wird unteilbar

*Stand: 2026-09-03. Vorher: [030 Der Bautakt der Gegner-KI](030-ki-bautakt.md) · Zwischenschritt, kein Meilenstein*

## Der Befund

Fischer und Holzfäller haben einen Arbeitsradius, aus dem sie ihre Effizienz ziehen — und man konnte fünf davon
Schulter an Schulter stellen, ohne dass einer etwas verlor. `countResourceTiles` zählte für **jedes** Gebäude
**jedes** Tile im Radius; dass ein Nachbar dasselbe Wasser befischt, kam in der Rechnung nicht vor. Der Radius war
Dekoration.

Ein Test hielt das sogar fest: zwei Holzfäller, ein einziges Waldtile in Radius 3 beider, und beide bei 100 %.

Der Missbrauch ist bei den Höfen noch deutlicher: zwei Getreidefarmen übereinander gestellt ernten dieselben zwölf
Felder **doppelt** — man baut die Felder einmal und bekommt die Produktion zweimal.

## Die Regel in drei Sätzen

1. **Wer zuerst gebaut hat, nimmt zuerst.** Rangfolge `(Building::builtTick, Handle)` — genau die, mit der
   `territoryCheck` seit M20 überlappende Baugebiete entscheidet. Migrierte Stände (< v8) tragen `builtTick 0` und
   fallen auf die Handle-Reihenfolge zurück, dieselbe Fußnote wie dort.
2. **Jeder belegt nur, was er für 100 % braucht** (`resource.tiles`: Holzfäller 20, Fischer und Höfe 12). Der
   Überschuss bleibt liegen — eine große Bucht trägt weiter zwei Fischer, eine kleine nur einen. Das ist der Punkt,
   der die Regel selbstregelnd macht statt bloß streng.
3. **Kein Mindestabstand.** Es gibt keine neue `PlaceError`, Bauen bleibt überall erlaubt; die Strafe ist allein die
   Effizienz. Und es konkurrieren nur **gleiche Defs** — ein Holzfäller nimmt keinem Fischer etwas weg.

Parteiübergreifend gilt sie auch: Wald und Wasser gehören niemandem, ein älterer fremder Betrieb nimmt die Tiles
genauso. Eigene Felder sieht dagegen nur ihr Besitzer — der `owner`-Filter aus M12 („sonst speisten fremde Felder die
eigene Effizienz") bleibt unangetastet, ein fremder Hof kann meine Felder also nie beanspruchen.

## Die Eigenschaft, die den Unterschied macht

Ein Neubau ist immer der **jüngste**. Er nimmt also nur, was übrig ist — und **senkt die Effizienz eines bestehenden
Betriebs nie**. Die Strafe trifft den Neubau, nicht den Bestand. Das war keine Design-Absicht, sondern fällt aus der
Rangfolge heraus; es macht die Regel aber erst zumutbar, weil niemand rückwirkend bestraft wird für etwas, das der
Nachbar gebaut hat. Ein eigener Test hält es fest.

Umgekehrt löst sich ein Anspruch von selbst auf: `produce()` rechnet die Effizienz **pro Tick** neu, also rücken beim
Abriss des Älteren dessen Tiles im nächsten Tick an den Jüngeren. Kein Invalidieren, kein Rückkanal.

## Warum ein Anspruchslauf und nicht paarweise Abrechnung

Wer die Ansprüche für *ein* Gebäude wissen will, muss wissen, was die älteren Nachbarn genommen haben — und das
hängt an *deren* älteren Nachbarn. Die Kette löst sich nicht durch Rekursion auf, sondern durch **Sortieren**: in der
Reihenfolge `(builtTick, Handle)` steht jeder Anspruch fest, sobald der Vorgänger fertig ist.

`resolveResourceClaims` läuft deshalb **einmal je Tick** aus `produce()`, direkt nach `buildIndex`, und schreibt
`Building::efficiency` für alle Betriebe auf einmal. Die alte Zeile in der Gebäudeschleife ist weg — eine Effizienz,
die von den Nachbarn abhängt, kann kein Gebäude für sich allein entscheiden.

Der Aufwand bleibt der von vorher: jedes Gebäude scannt sein `reachRect` genau einmal, dazu ein Gitter-Lookup je
Tile. Der Abbruch bei `resource.tiles` spart sogar Scans — der teuerste Tick der 30-Minuten-Partie sinkt von
**340 auf 310 µs**.

Das Anspruchsgitter ist **Arbeitsspeicher, kein Weltzustand**: ein Tile-indiziertes Array mit Epochen-Stempel, damit
zwischen zwei Def-Gruppen nichts geleert werden muss, `thread_local` wie `checkScratch()` und `ProduceScratch` (R7).
`Tile::reserved0` als Anspruchsbyte war die Versuchung und wäre falsch gewesen: das Byte liegt in der `World`, die in
den Snapshot und in den KI-Sandkasten kopiert wird, und eine *lesende* Abfrage müsste es beschreiben. Kein neues Feld
in `Building` (`sizeof` bleibt 72), kein Save-Bump — `efficiency` trug das Ergebnis schon immer.

Wichtig war eine Kleinigkeit: das Gitter gilt für **genau eine Def**. Mit einem gemeinsamen Gitter über alle Defs
hätte ein Holzfäller dem Fischer sein Tile weggenommen. Die Gruppierung ist nach Def, nicht nach Insel — sonst wäre
„den zweiten Fischer auf die Sandbank gegenüber" ein Schlupfloch geblieben.

## Signaturwechsel mit Absicht

`resourceEfficiency` nimmt jetzt den Def-**Index** statt der `BuildingDef&` (der Auflöser braucht ihn, um die Gruppe
über `b.def == def` zu finden), und es gibt drei neue Fragen dazu:

| Funktion | Frage |
|---|---|
| `resourceEfficiency(w, defs, def, origin, player)` | Was bekäme hier ein **Neubau**? (Ghost, KI-`resourceCheck`) |
| `resourceEfficiencyOf(w, defs, handle)` | Was bekommt dieser **bestehende** Betrieb? (Panel, `placeBuilding`) |
| `claimedResourceTiles` / `claimedResourceTileList` | Wie viele / welche Tiles beansprucht er? (Panel, Overlay) |

Der Unterschied zwischen den ersten beiden ist keine Kosmetik: fragt man für ein bestehendes Gebäude mit `self = 0`,
gilt es selbst als älterer Anspruchsteller und bekommt 0. Genau diese Falle stand nach dem Umbau im Test
`production: effizienz skaliert den ausstoss` — und der Compiler hat jede Fundstelle gezeigt, weil sich der Typ
mitänderte. Ein `resourceEfficiency`, das seine alte Signatur behalten hätte, wäre still bei der alten Semantik
geblieben.

## Die Anzeige durfte nicht lügen

Ohne Nacharbeit hätte im Panel „Effizienz 25 % (30/12 Tiles im Radius 3)" gestanden — die rohe Zahl neben der
beanspruchten Effizienz. Drei Stellen wurden ehrlich gemacht:

- **Panel**: nennt die beanspruchten Tiles und, wenn welche fehlen, „· N an ältere Betriebe". Das ist der Satz, an
  dem der Spieler die Regel lernt.
- **Radius-Overlay**: tönt nur noch grün, was der Betrieb wirklich bekommt. Für das ausgewählte Gebäude und für den
  Ghost; die Overlays für „wo darf ein Feld hin" und „wo darf ich pflanzen" bleiben roh, weil sie eine andere Frage
  beantworten (`coveredByResourceOwner`, nicht Ansprüche).
- **Ghost**: zeigt die Effizienz **vor** dem Bauen. Weil es keine Bauregel gibt, ist das der ganze Warnkanal — ein
  Test prüft, dass Vorschau und gesetztes Gebäude dasselbe sagen, damit die beiden Wege nicht auseinanderdriften.

## Balancing: die erwartete Delle kam nicht

Die Sorge war, die Demo-Siedlung mit ihren dicht gedrängten Fischern bräche in der Nahrung ein und der erste Bürger
käme zu spät. Gemessen:

| | vorher | nachher |
|---|---|---|
| Demo-Fischer (54/18, 66/29, 69/31, 71/35) | 100 / 100 / 100 / 100 % | **unverändert** |
| Nahrung Insel 1 nach 30 min | 78 | **78** |
| erster Bürger | Tick 5753 | **5753** |
| `--no-ai`-Hash | `7c36550235d6c541` | **unverändert** |
| 512²: 5 Fischer | 100 % | **100 %**, erster Bürger 12,2 min |

Der Grund ist Arithmetik, die vorher niemand gemacht hatte: ein Fischer braucht **12** Tiles, sein Radius enthält an
der Küste aber ~40 Wassertiles. Er beansprucht also weniger als ein Drittel seines Fensters — und weil die
Zeilen-Reihenfolge die *nördlichen* Reihen zuerst nimmt, bleibt für einen Nachbarn im Südosten genug übrig. Die Demo
wächst seit immer nach Südosten, weil `buildSettlement` zeilenweise sucht.

Getroffen wird genau der Missbrauch: die **zweite Tabakfarm der KI auf denselben Feldern** fällt auf 75 %. Der
Holzfäller der 512er-Karte steht bei 20 % — der ist aber allein auf seiner Insel, hat also keinen Konkurrenten, und
lag schon vorher dort: es fehlt ihm Wald, nicht Anspruch.

KI nach 90 Minuten:

| | leicht | normal | schwer |
|---|---|---|---|
| Steuern/min vorher | 270,0 | 430,4 | 585,6 |
| Steuern/min nachher | 270,0 | **343,2** | **543,6** |
| Bürgerhäuser | 0 | 3 | 3 |
| Abrisse | 0 | 0 | 0 |

Die leichte KI ist unberührt (ihre zwei Fischer überlappen nicht), normal verliert ein Fünftel, schwer ein
Vierzehntel — sie hatten geteilte Tiles doppelt gezählt. Reihenfolge leicht < normal < schwer bleibt. **0 Abrisse**
auf allen Stufen ist die wichtigste Zahl davon: die Befürchtung, die KI baue einen verhungerten Betrieb, reiße ihn
nach der Karenz ab und baue ihn wieder, hat sich nicht bestätigt — `resourceCheck` (normal/schwer) verwirft solche
Plätze vorher.

## Hash und Determinismus

| Lauf | vorher | nachher |
|---|---|---|
| `sim_headless --minutes 15` | `ad9589c38247ee11` | **`25c0d277dc175a44`** |
| `sim_headless --minutes 30` | `7c959a3dfb186abc` | **`8c9e4b56a5662e4f`** |
| `--minutes 30 --no-ai` | `7c36550235d6c541` | **unverändert** |
| `firstCitizenTick` (mit/ohne KI) | 5751 / 5753 | **unverändert** |

Dass `--no-ai` diesmal stehen bleibt, ist kein Zufall und keine Kontrollprobe wie in Devlog 030: die Demo-Siedlung
hat von jedem Hof nur einen und nur einen Holzfäller, es gibt dort also fast keine gleiche Def, die konkurrieren
könnte — und die Fischer haben, wie gemessen, genug Wasser. Bewegt hat sich der Hash nur bei der KI, die zwei
Holzfäller und zwei Höfe je Sorte baut.

Je dreimal identisch, Debug = Release, Spiel = Headless (`neuland --demo --skip 9000` ⇒ `25c0d277dc175a44`, bitgleich
mit `sim_headless --minutes 15`) und derselbe Wert mit `--sync-sim`, mit `--sync-ai` und mit beiden. 199/199 Tests.

## Angefasste Tests

- **`logistics: lager voll -> ueberschuss verfaellt`** war der interessante Fall: zwei Holzfäller auf **einem**
  Waldtile, und der Test handelt vom vollen Lager, nicht von der Effizienz — mit der neuen Regel hätte der zweite
  nichts produziert und die ganze Überlauf-Rechnung wäre gekippt. Statt die Erwartung zu verbiegen bekommt er ein
  **eigenes** Waldtile bei (9,8), das nur in seinem Radius liegt. Alle Zusagen des Tests bleiben wörtlich stehen.
- **`production: effizienz skaliert den ausstoss`**: die Vorschau-Zeile fragt jetzt `resourceEfficiencyOf` für den
  Betrieb selbst — und prüft zusätzlich, dass ein *Neubau* an derselben Stelle 0 bekommt.
- **`m18: referenz-hashes`** und der Nav-Test: die beiden KI-Hashes umgestellt, alte Werte als Kette im Kommentar.
- **Sieben neue `arbeitsradius:`-Fälle**: die invertierte Kernregel samt Gegenprobe über `builtTick`, der Überschuss
  (100/100/50 bei `tiles 2` und fünf Tiles), „ein Neubau senkt nie" inklusive Abriss, „kein Mindestabstand" (`canPlace`
  bleibt `None`), geteilte Felder zweier Höfe, die fremde Partei, und die Ehrlichkeit der Vorschau.

Unberührt geblieben, weil sie je nur einen Betrieb ihrer Art im Spiel haben: die Feld- und die
Wald-pflanzen-Effizienztests, und die ganze M20/M21-Abnahme.

## Offen geblieben

- **Reihenfolge innerhalb des Radius ist Zeilen-Ordnung.** „Nächstes Tile zuerst" (Offset-Tabelle je Def, nach
  Chebyshev sortiert) wäre symmetrisch und im Panel besser erklärbar — heute wird ein Nachbar im Nordwesten härter
  bestraft als einer im Südosten. Kostet ~10 Zeilen und einen Hash.
- **`resourceCheck` der KI verwirft nur Effizienz 0**, nicht „zu wenig". Ein `eco.resourceMin` in `ai.json`
  (Default 0) wäre der Hebel, damit die KI die zweite Tabakfarm nicht auf 75 % baut.
- **Der Ghost für Felder und Waldpflanzen** sagt nicht, welcher Hof das Feld bekäme. Setzbar bleibt es überall — auch
  auf einem Tile, das der ältere Hof sofort beansprucht.
- **Die Demo setzt weiter 4/5 Fischer und 11/12 Weiden.** Das ist älter als dieser Schritt (Fenster zu eng, siehe
  Devlog 027) und hier bewusst nicht angefasst worden: die Messung zeigt, dass die Siedlung ihre Nahrung behält, und
  ein größeres Fenster hätte die Siedlung verschoben, ohne etwas zu verbessern.
