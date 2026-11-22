# 043 — Warenverteilung: deterministisches Zyklieren statt Wettrennen

**Auftrag (2026-09-13):** „die resourcenverteilung unter den häusern/einwohnern soll besser distributed
werden. derzeit kann es sein das ein haus zb 6 nahrung auf lager hat und ein anderes aber 0." Dazu die
Vorgabe, das als **Stufenplan pro Insel** zu bauen — „bevor nicht jedes haus 1 nahrung hat darf kein haus
eine 2. nahrung holen" — und ein Blick darauf, wie Farthest Frontier es löst.

## Der Befund: kein Versorgungsproblem

Demo-Karte, 30 Spielminuten, `sim_headless --list`. Auf der KI-Insel lagen **98 von 100** Nahrung im
Lager, und trotzdem standen **5 von 26 bewohnten Häusern auf null**. Auf der Menscheninsel saß in der
knappen Variante ein Haus auf 6/6, während das Nachbarhaus bei 1/0 stand und **eine Stufe abgestiegen**
war. Die Ware war da, sie kam nur nicht an.

Vier Ursachen, alle in `sim/logistics.cpp`, alle in dieselbe Richtung:

1. **Keine Lager-Reservierung.** `dispatch` reservierte nur im Zweig `!fromStock`; Einwohner sind immer
   `fromStock`. `pickForResident` prüfte `city.stock > 0` — ein wertloses Versprechen, wenn N Karren auf
   dieselbe Einheit losfahren. Wer zuerst ankam, nahm; der Rest fuhr die volle Strecke leer zurück.
2. **Entfernung entschied.** Die Ware wird erst bei *Ankunft* genommen, Rundfahrt `(L+1)·20` Ticks. Ein
   Haus zwei Kacheln vom Markt holt **siebenmal** so oft aus demselben Topf wie eines zwanzig Kacheln weit.
3. **Keine Hysterese.** Ein Haus mit 5/6 fuhr genauso los wie eines mit 0/6.
4. **Phasen-Lock.** `(tick + cartIndex) % retryTicks`, und alle `cycleTicks` sind Vielfache von
   `retryTicks` = 10 — deshalb gewann immer *dasselbe* Haus, statt dass es durchwechselte.

## Was Farthest Frontier beisteuert (wenig, und das ist der Punkt)

FF hat dasselbe Problem schlimmer. Häuser haben dort einen eigenen Vorrat mit Soll-Stack je Ware, der mit
der Ausbaustufe wächst (Zantai/Crate: *„the full desired stack of every item the villagers need… depends
on the tier of the shelter"*). Wer beliefert wird, entscheidet aber eine **je Nachfüllvorgang neu
gewürfelte Prioritätsliste**; dazu bevorzugen Träger Quellen mit großen Beständen. Kein Round-Robin, kein
„leerstes zuerst", keine Distanzabwägung. Ein Modder, der den dekompilierten Code liest: *„they might pick
up greens, mushrooms, and preserved vegetables, while ignoring all proteins, fruits, grain, and dairy
completely… part of the reason why houses get randomly stuck unable to upgrade."* Bei Knappheit gleicht FF
nicht aus; Crate nennt Einzelverluste ausdrücklich erwartet.

Interessant ist deshalb nicht FF, sondern sein meistgenutzter Fix: der Mod **„Balanced Diet"** ersetzt die
Zufallsliste durch **deterministisches Zyklieren** und bevorzugt, was unterrepräsentiert ist — mit messbar
mehr aufstiegsfähigen Häusern. Genau dieses Prinzip steckt im Stufenplan: „wer am ärmsten ist, bestellt
zuerst" rotiert von selbst, weil der Gewinner danach nicht mehr der Ärmste ist. Mitgenommen wurde außerdem
eine **Warnung**: Markt-Lagerquoten gab es in FF schon einmal und sie flogen wegen einer
Endlos-Transportschleife wieder raus — die Gegenmaßnahme dafür ist die Hysterese (`houseReorder`).

Quellen: [Zantai zu „Fully Stocked Shelters"](https://forums.crateentertainment.com/t/131466),
[Olleus' Code-Analyse und Balanced-Diet-Mod](https://forums.crateentertainment.com/t/144607),
[Markt-Quoten-Endlosschleife v0.9.1a](https://forums.crateentertainment.com/t/133891).

## Der eigentliche Bug kam zuerst

Bevor irgendein Verteilverfahren greifen kann, muss jedes Haus überhaupt bedienbar sein. Es war nicht:
`pickHub` nimmt den **nächsten** Hub im Radius, `dispatch` suchte den Karrenweg dorthin — und gab auf,
wenn keiner existierte. „Im Radius" heißt aber nicht „auf demselben Straßennetz": `roadReach` kettet über
Markthaus-Footprints, `roadPath` läuft nicht darüber (der in `dispatch` schon dokumentierte
Devlog-033-Fall). Gemessen: fünf Häuser lagen im Radius von Hub A, hatten aber nur zu Hub B einen Weg —
und dort standen sie außerhalb des Radius. Sie hungerten dauerhaft bei vollem Lager.

Am Insel-Lager hängen **alle** eigenen Hubs einer Stadt gleich (`World::city` je Insel und Partei). Also
geht `dispatch` jetzt zum nächsten Hub weiter und fällt zuletzt auf `roadPathToHub` zurück — den nächsten
per Straße erreichbaren eigenen Hub, ohne Radiusgrenze. Der Radius entscheidet, wo gebaut werden darf; der
Weg entscheidet, woher die Ware kommt. Allein das brachte **390 → 447 Einwohner** und **+1130 → +1350
Gold/min**, und die Zahl der Häuser auf null fiel von 5 auf 1 (das verbliebene war jeweils ein frisch
gebautes).

## Die drei Regeln

**Anspruch.** Ein Lager-Karren bucht beim Losfahren, was er nehmen wird. Träger ist `Cart::reserved` — das
Feld war bei `fromStock` immer 0, wird aber längst gehasht (`world.cpp`) und gespeichert (`save.cpp`).
**Deshalb kostet der Anspruch kein neues Feld, keine Save-Version und keine neue Hash-Fläche.** Der Index
darüber (Summe und Anzahl je Insel/Partei/Ware, dazu `inbound` je Haus und Slot) liegt im `ProduceScratch`
und wird je Tick **bedingungslos** neu gebaut — ein Tick-Vergleich wäre die Falle aus Devlog 006/017.

Das Gate geht auf die Anspruchs**zahl**, nicht die Menge: `stock > Karren`. Auf die Menge zu prüfen wäre zu
scharf — bei 3 Einheiten dürfte nur *ein* Haus losfahren und nähme alle drei mit. `city.stock` wird nicht
abgebucht, sonst sähe die Erhaltungsprüfung den Anspruch als Schwund.

**Rationierung.** Reicht der Bestand nicht für alle Ansprüche, teilt `load()` integer-proportional auf,
mindestens 1 je Karren. Bei genau einem Karren ist das bitgleich zum alten `min(want, stock)` — deshalb
wackelte kein einziger bestehender Ein-Karren-Test.

**Stufenplan.** `level = Hausvorrat + schon unterwegs`; der Boden ist das Minimum über alle *bedienbaren*
Häuser der Stadt; niemand läuft dem Boden um mehr als `houseShareStep` voraus. `inbound` mitzuzählen ist
Pflicht, sonst nagelt ein Haus bei 0 mit fahrendem Karren den Boden für bis zu 420 Ticks fest.

## Zwei Dinge, die die Messung erzwungen hat

**Aufstiegswaren sind ausgenommen.** Mit dem Stufenplan über *alle* Bedarfe erreichte die normale KI
plötzlich **gar keine Bürger** mehr (`m20: profil-wirkung` fiel um). Der Grund ist lehrreich: knappen
Alkohol gleichmäßig zu verteilen heißt, dass jedes Haus ein Stück bekommt, es verbraucht — und **keines**
ihn die `advanceTicks` am Stück hält. Fair verteilter Mangel verhindert den Aufstieg für alle, statt ihn
wenigstens einem zu erlauben. `forAdvance`-Bedarfe senken den Boden deshalb nicht und unterliegen dem
Gate nicht: der Stufenplan soll Hunger verhindern, nicht Aufstiege.

**Stufe 1 wäre eine Falle.** Der Wert deckelt zugleich die Lademenge je Fahrt, ist also direkt ein
Durchsatz-Limit. Ein volles Bürgerhaus braucht 2,0 Waren/min; bei Weg 20 und Stufe 1 schafft sein Karren
**1,43/min** — strukturell unversorgbar, also genau der Karren-Engpass zurück, den Devlog 014 und 042
beseitigt haben. Gesetzt ist deshalb `houseShareStep 4` (= `walkerCapacity`, 5,71/min auch fern). Für den
Auftrag zählt ohnehin nicht perfekte Gleichheit, sondern dass **kein Haus auf 0 fällt, solange Ware da
ist** — `needMet` ist `inStock > 0`, und erst die 0 löst `unmet` und den Abstieg aus. Das leistet jede
Stufe ≥ 1, weil immer das ärmste Haus zuerst bestellt.

`houseReorder 4` ist die Hysterese dazu. Nebenbefund: weil `houseReorder ≤ houseShareStep`, kann das Gate
in `pickForResident` rechnerisch nie greifen — der Stufenplan wirkt hier ausschließlich als Lade-Deckel.
Der Zähler `cartBlockedShare` zählt deshalb dort, wo er tatsächlich bindet.

## Ist-Stand (Demo, 160er-Karte, 30 Spielminuten)

| | vorher | nachher |
|---|---|---|
| Leerfahrten | 22 | **0** |
| Einwohner gesamt (alle Parteien) | 29 / 261 / 100 = **390** | 32 / 371 / 100 = **503** |
| Gold je min gesamt | +1130,2 | **+1543,4** |
| Häuser gesamt | 32 | 34 |
| KI-Insel: Häuser mit 0 Nahrung | **5 von 26** | **0 von 29** |
| KI-Insel: Verteilung Nahrung | 5×0, 3×5, 18×6 | 2×3, 12×4, 6×5, 9×6 |
| Mensch (ohne KI), vier Bürgerhäuser | — | 4/6/5 · 5/5/6 · 4/4/5 · 4/4/4, je 25 Einwohner |

Unter künstlicher Knappheit (Verbrauchsraten von vor Devlog 042): Menscheninsel vorher 1/2/3/6, jetzt
2/3/4/4; Leerfahrten 218 → 0; `cartBlockedShare` 202, das heißt die Stufe bindet genau dann, wenn es knapp
wird — bei normaler Versorgung ist sie 0. Die verbleibenden Häuser auf 0 auf der KI-Insel sind dort echter
Mangel: das Lager steht auf 7 von 100.

**Ketten nachgezogen:** Die dichtere, größere Siedlung ließ die Platzwahl der schweren KI wieder auf das
ganze Baugebiet springen (`kette: abnahme` fiel um, Ø 3,3 → 3,9 Tiles). `chainRadii` von `[5, 8, 12]` auf
`[5, 7, 9, 12]` — Ø **2,89** bei **9 von 9** direkten Wegen, der beste bisher gemessene Wert. Reiner
Datenwert in `ai.json`.

**Neuer Test:** `logistics: knappe ware verteilt sich auf nahe und ferne haeuser` — vier Häuser an einem
Kontor mit Weg 1/5/9/11, geprüft werden Spanne, Erhaltung, Puffer-Deckel und dass im Dauerbetrieb niemand
Einwohner verliert. Ohne Stufenplan fällt er an genau diesen Stellen um. Es gab bis hierher **keinen
einzigen** Test mit mehr als einem Haus am selben Hub — genau deshalb fiel das nie auf.

## Hash (Verifikation 7)

15 min `9c9e40eada07ed22` → `e687813120e35127`, 30 min `ba250e292b67e995` → `b9a54ad89716d61d`,
30 min `--no-ai` `3c75568bcac2419a` → `751da207cb6df018`. Beide `firstCitizenTick` (5751 / 5753) bleiben
stehen. **Save-Format unberührt** — `Cart::reserved` existierte schon im Format; ein Altstand bringt dort
bei Lager-Karren 0 mit, diese eine Fahrt läuft ohne eigenen Anspruch, danach ist alles im Takt.

Gegenprobe: `neuland --demo --skip 9000` liefert mit Sim- und KI-Threads denselben Hash wie mit
`--sync-sim --sync-ai`; `sim_headless` stimmt mit `playHeadless` überein. 261 Testfälle grün, Debug und Release.

## Offen

- Die Wahl zwischen **Alternativ-Waren** (Alkohol *oder* Tabak) nimmt weiter die erste vorrätige in
  JSON-Reihenfolge. Messbar einseitig: über je 1800 Ticks wächst Tabak um ~10 und Alkohol nur um ~3,
  praktisch der ganze Slot-Verbrauch geht auf Alkohol, Tabak ist totes Lager. Bewusst offen gelassen, weil
  das Warensystem möglicherweise überarbeitet wird.
- **Soll-Vorrat je Stufe und Ware** statt einer globalen `houseBuffer` 6 (FFs Modell) — eigene
  Balancing-Änderung mit eigener Messung.
- **Mehrere Waren je Karrenfahrt.** Ein Bürgerhaus braucht drei Rundfahrten für drei Bedarfe; FF hat
  dieselbe Schwäche („ein Träger, ein Auftrag"). Kostet neue `Cart`-Felder und damit eine Save-Version.
- **Anti-Phasen-Lock** geprüft, nicht gebraucht: mit dem Stufenplan entscheidet „wer am ärmsten ist", und
  der Gewinner ist danach nicht mehr der Ärmste — es rotiert von selbst. Die Formel, falls doch:
  `(w.tick + ci + w.tick / retry) % retry == 0` (bei `retryTicks == 1` unverändert `true`).
