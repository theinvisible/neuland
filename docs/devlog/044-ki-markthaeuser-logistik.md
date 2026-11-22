# 044 — Markthäuser aus Logistikgründen (und der Hub, der an einem Betrieb hängenblieb)

**Auftrag:** „sieh dir mal den spielstand rene22 an. der normale KI Gegner hat im süden straßen seines
kontores probleme alle waren von den betrieben abzuholen, hier müsste er sonst zusätzliche markthäuser
bauen" — nachgeschoben: „muss aber natürlich auch für leichte und schwere ki gegner gelten" und
„markthäuser sollen auch 2 karren erhalten". Ausdrücklich ein **neuer** Spielstand; der gleichnamige
Befund aus Devlog 039 gilt hier nicht.

## Der Befund

`sim_headless --load rene22.sav --minutes 30 --list`. Partei 2 „normal" auf Insel 3 „Ostwacht",
Kontor 392/144 (Radius 12), Markthäuser 397/132 und 391/122 (Radius 10):

| | vorher |
|---|---|
| Pionierhäuser | 13, davon **3 versorgt** |
| Bäckereien „Lager voll" | **4 von 6** — bei **0 Brot** im Insel-Lager |
| Nahrung im Lager | **3 / 100**, gleichzeitig Fischer mit vollem Puffer |

Der Südast hängt allein am Kontor: sieben Betriebe (Fischer 396/151, 399/156, 402/156, 405/156,
Holzfäller 399/151, Mühle 396/145, Bäckerei 405/153) liegen in **keinem** Markthausradius. Insgesamt
fallen 17 der 24 Betriebe in den Kontorradius — mit **2 Karren**, während jedes Markthaus einen eigenen
mitbrachte und nur 3–10 Betriebe bediente.

Kein Betrieb stand auf „Nicht verbunden". Der *Radius* war also nie das Problem — **Durchsatz und
Weglänge** waren es.

## Die Unterscheidung, an der alles hängt

„Lager voll" hat zwei Ursachen, und nur eine davon heilt ein Markthaus:

* **Transportstau** — Puffer voll, **Insel-Lager hat Platz**. Niemand holt ab.
* **Überproduktion** — das Lager steht auf 100/100; dann sperrt `pickProducer` (`logistics.cpp:148`) die
  Abholung ohnehin. Ein Markthaus ändert daran nichts, es hat `storage: 0`.

Die Gegenprobe lieferte die **leichte** KI auf Insel 5: dort war „Lager voll" bei Fischer, Schaffarm und
Weberei durch Nahrung 100/100, Wolle 98/100 und Stoff 100/100 erklärt — nur die Bäckereien (Brot 0 im
Lager) waren echter Stau. Ein Kriterium ohne diese Unterscheidung baut Markthäuser gegen ein Problem,
das keins ist.

## Drei Ursachen, drei Antworten

### 1. Der Hub blieb an einem unerreichbaren Betrieb hängen (der große Posten)

`dispatch` wählt für einen Hub **genau einen** Betrieb (größter freier Puffer, Gleichstand kleinster
Handle). Führte dorthin kein `roadPath`, gab er auf — und weil die Wahl deterministisch ist, traf er im
nächsten Versuch **dieselbe**. Ein einziger unerreichbarer Betrieb legte die komplette Abholung eines
Hubs still, während daneben Ware verdarb. Die Rückfälle aus Devlog 033/043 greifen hier nicht:
`nextReachableHub` steigt bei `!fromStock` sofort aus, `pickStockFallback` gilt nur für Verarbeiter.

„Angebunden" ist kein Schutz: `roadReach` kettet über Hub-Footprints, `roadPath` läuft nicht darüber.
Der Betrieb meldet also **„Aktiv"** und ist trotzdem für keinen Karren erreichbar. Im Spielstand ist das
`fisher @415/151` im Radius des Markthauses @408/143, dauerhaft auf Puffer 4/4.

`pickProducer` bekommt einen **Cursor** `(afterAvail, afterHandle)` in seiner eigenen Auswahlordnung —
dieselbe Bauform wie `nextHub` aus Devlog 043. `dispatch` hängt sich daran entlang, bis ein Betrieb mit
Weg gefunden ist. Mit den Vorgabewerten ist nichts ausgeschlossen, der alte Pfad bleibt bitgleich.

### 2. Ein Markthaus hatte einen Karren, das Kontor zwei

Reine Daten: `markthaus.carts: 2` in `buildings.json`. Das verdoppelt den Abholdurchsatz jedes
Markthauses und wirkt **auch dort, wo längst eines steht** — der einzige Hebel, der das tut.

**Der Haken, der fast durchgerutscht wäre:** Karren entstehen ausschließlich beim Setzen des Gebäudes
(`buildings.cpp:330`) und liegen danach als Sim-Zustand im Spielstand. Ohne Weiteres hätten nur
**neu gebaute** Markthäuser zwei bekommen; die drei bestehenden in rene22 wären für immer bei einem
geblieben. `worldFromJson` gleicht Karren deshalb beim Laden an die Defs an — **hinter** der
`worldHash`-Prüfung, sonst würde jeder ältere Stand als `HashMismatch` abgewiesen. Idempotent, also
bleibt Speichern/Laden hash-gleich; kein Save-Bump, `kSaveVersion` bleibt 9.

### 3. Ein Markthaus aus Logistikgründen war unbaubar

Phase 2c (`ai.cpp`) baut Hubs ausschließlich nach **Landgewinn**:
`if (hubGain(...) < r.minGain) continue;`. `hubGain` zählt Bautiles in *niemandes* Gebiet — innerhalb des
eigenen Kontorradius ist das **0**, und genau dort lag der Süden. Ein Test hielt das längst fest
(`hubGain == 0`, „Radius 10 komplett im Kontorradius 12"). Und keine KI-Phase las je „mein Betrieb ist
voll, niemand holt ab": Phase 0 reagiert nur auf `NoResource`, Phase 1 nur auf `NoRoad`, `StorageFull`
kam in `ai.cpp` nicht vor.

**`hubRelief`** (`sim/buildings.h`, neben `hubGain`) ist das logistische Gegenstück: eigene Betriebe im
Radius, die auf `WorkStatus::StorageFull` stehen, Straßenzugang haben **und deren Ware im Insel-Lager
noch Platz hat**. Die letzte Bedingung ist die aus dem Abschnitt oben. Phase 2c baut jetzt bei
`gain >= minGain` **oder** `relief >= minRelief`, und die Platzbewertung rechnet Stau in dieselbe Währung
wie Land (`reliefWeight` Tiles je Betrieb).

Die Insel-Obergrenze bleibt: `minGain` war der Deckel, `minRelief` ist ein **Regelkreis** und deckelt
sich selbst — sobald der neue Hub abholt, stehen die Betriebe nicht mehr auf `StorageFull`.

**Für alle drei Stufen.** Es gibt genau eine Markthaus-Regel, `minEconomy: 1`, und die Zahlen stehen
bewusst auf keiner Profil-Achse — dieselbe Linie wie Devlog 033. Der Stufenunterschied bleibt der Takt.

## Zahlen

**rene22, 30 Spielminuten, Partei 2 „normal" (Insel 3), Hebel einzeln zugeschaltet:**

| | Steuern/min | Einwohner | versorgt | gestaut |
|---|---|---|---|---|
| Ausgangsstand | 2560 | 730 | 37/60 | 9 |
| + Hub-Rückfall (1) | 3048 | 851 | 53/63 | 5 |
| + zweiter Karren (2) | **3586** | **1002** | **69/71** | 4 |
| + Abholnot-Regel (3) | 3586 | 1002 | 69/71 | 4 |

Mehl im Lager 0 → 38, Stoff 59 → 82, Betriebe ohne Karrenweg 1 → 0. Bei der leichten KI (Insel 5) fällt
der Stau 4 → 1; ihre Bevölkerung bleibt gleich, weil sie an etwas anderem hängt (143 k geprüfte
Bauplätze, 3 Kandidaten — die Insel ist zugebaut, nicht schlecht versorgt).

**Ehrlich gesagt: Baustein 3 trägt auf rene22 nichts bei** — die ersten beiden lösen das Problem dort
vollständig. Er greift auf der Standardkarte bei **normal nach 60 min**: Markthäuser 3 → 7, Stau 2 → 0,
Einwohner 420 → 435, Steuern 1714 → 1750 bei 40 Unterhalt mehr (Gold netto −2,6 %). `minRelief` 4 und
höher lösen nie aus, 3 ist der einzige wirksame Wert. Er bleibt, weil er eine strukturelle Lücke
schließt und inert ist, wo er nicht gebraucht wird — aber er ist der kleinste der drei Hebel, nicht der
größte. Der größte ist der Hub-Rückfall.

**Standardkarte, keine Regression:** teuerster Tick 18,5 → 18,3 ms (der Ausschlag ist die
Koloniegründung und lag vorher schon an), `firstCitizenTick` 5751 unverändert.

## Die Diagnose, die es vorher nicht gab

`sim_headless --list` zeigt jetzt je Partei das Spiegelbild der Wohnhaus-Diagnose aus Devlog 043:

```
Betrieb ohne Abholung: bakery @405/153 (Insel 3, Nahrung, Puffer 4/4, Lager 9/100)
Betrieb ohne Abholung: fisher @415/151 (Insel 3, Nahrung, Puffer 4/4, Lager 9/100)  kein Hub-Karrenweg
Hub-Last Insel 3:  kontor @392/144 17 Betriebe/2 Karren  markthaus @397/132 10 Betriebe/2 Karren  ...
Betriebe: 26 aktiv, davon 4 mit vollem Puffer trotz Platz im Lager, 0 ohne Karrenweg von einem eigenen Hub
```

Ohne sie war das Problem nur als Nebenwirkung („Lager voll") sichtbar, und zwar ununterscheidbar von
Überproduktion. Sie hat den Auftrag überhaupt erst messbar gemacht — und sie ist hash-neutral.

## Determinismus und Format

Hash **absichtlich gebrochen**, alle drei: 15 min `e687813120e35127` → **`88a0da3e33ea6b87`**,
30 min `b9a54ad89716d61d` → **`f8302b6a78946b38`**, `--no-ai` `751da207cb6df018` →
**`df1e7446f9c4e8a0`**. Der `--no-ai`-Bruch ist der zweite Karren: er ändert die Logistik jeder Partie,
Mensch eingeschlossen. Vier Fixture-Hashes (v5/v6/v7/v8) brechen durch den Karren-Abgleich beim Laden.
`neuland --demo --skip 9000` mit Threads und mit `--sync-sim --sync-ai` beide `88a0da3e33ea6b87`.
`kSaveVersion` bleibt 9.

## Der Nebenbefund: `chainRadii` musste nachziehen

`kette: abnahme` fiel — und zwar nachweislich durch den **zweiten Karren**, nicht durch die neue Regel
(einzeln gegengeprüft). Mit dichterer Siedlung ist der enge Ring öfter voll, und der Sprung von 9 auf 12
kostete wieder Abstand: schwer 3,9 bei 8 von 9 direkten Wegen. `[5, 7, 9, 11, 12]` bringt **2,9 bei 9 von
9** zurück — zwischen 9 und 12 fehlte eine Stufe. Erste Versuche (`[3, 5, 7, 9]`) reparierten `kette`
und brachen dafür `m20: profil-wirkung`; beide Tests zusammen zu prüfen war der einzige Weg, der nicht
im Kreis lief.

## Tests

264 (vorher 261), drei neue:

- `markthaus: hubRelief zaehlt gestaute betriebe — aber keine ueberproduktion` — inklusive der
  Kern-Gegenprobe (Lager auf Kapazität ⇒ 0), ohne Straßenzugang, außerhalb des Radius, fremde Partei,
  Nicht-Hub-Def.
- `markthaus: die ki baut auch ohne landgewinn, wenn ware liegenbleibt` — Insel vollständig im
  Kontorradius (`hubGain` überall 0), drei gestaute Betriebe; ohne `minRelief` entsteht nichts und
  `st.fails` bleibt 0, mit `minRelief` entsteht das Markthaus.
- `logistik: der hub ueberspringt einen unerreichbaren betrieb statt aufzugeben` — an genau der
  Topologie, die es braucht (zwei Straßennetze, verbunden nur über das Markthaus-Gebäude; der gestaute
  Betrieb im Kontorradius, aber außerhalb des Markthausradius). Scheitert am alten Code.

Angepasst: `markthaus.carts == 2`, vier Fixture-Hashes, die Referenz-Hashes, `chainRadii`-Pin. Der
v8-Test prüft zusätzlich, dass jedes Markthaus nach dem Laden zwei Karren hat und das erneute Laden
nichts hinzufügt (Idempotenz).

## Offen

- **Überproduktion.** Nahrung 100/100 und Stoff 100/100 auf Insel 5: die KI produziert an der
  Inselkapazität vorbei. Eigene Balancing-Frage (`belowStock`-Regeln, `storage`) — und der zweite Grund,
  warum ein Markthaus dort nichts ausrichtet.
- **Die leichte KI auf Insel 5 wächst nicht mehr** (150 Runden, 10 Commands, 143 k geprüfte Bauplätze,
  3 Kandidaten). Das ist kein Logistikproblem, sondern eine zugebaute Insel — eigener Blick wert.
- **Nahrungsbilanz:** 10 Fischer ≈ 25 Nahrung/min gegen ~730 Einwohner ≈ 29/min. Insel 3 ist auch bei
  perfekter Logistik knapp; gehört zu den `perHouses`-Zahlen aus Devlog 042.
- **Straßen-Topologie:** dass `roadPath` keine Hub-Footprints quert, erzeugt immer wieder Betriebe, die
  „angebunden" heißen und für Karren unerreichbar sind. Der Rückfall lindert das, beseitigt es nicht.
