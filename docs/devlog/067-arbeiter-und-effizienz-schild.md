# 067 — Sichtbare Arbeiter und ein Effizienz-Schild beim Bauen

**Auftrag (2026-12-15):** „wenn ein fischer platziert wird und aktiv ist soll man ein fischerboot sehen mit einem
mann der fischt, beim holzfäller soll man einen holzfäller sehen der einen baum fällt. beim holzfällerlager und
fischer soll zudem beim bauen des gebäudes schon angezeigt werden wie hoch die effizienz ist". Nachgeschoben: „die
arbeiteranimationen sollen zudem mit der produktionsrate zusammenpassen, heißt also wenn fischer und holzfäller zum
gebäude zurückkehren soll der counter genau hochzählen" und „das effizienz schild soll nur beim bauen angezeigt werden".

![Holzfäller: links kommt er mit dem Stamm heim, rechts geht er 5 s später wieder los](img/067-holzfaeller.png)

## Ergebnis

**Arbeiter.** Solange ein Holzfäller oder Fischer arbeitet (`WorkStatus::Working`), sieht man seinen Arbeiter:

| Phase des Zyklus | Holzfäller | Fischer |
|---|---|---|
| 0 – 0,25 | geht mit der Axt auf der Schulter zu einem Baum seines Radius | rudert vom Wasser am Haus zu einem Fischgrund |
| 0,25 – 0,75 | fünf Hiebe, der Baum zittert, kippt, er jubelt und schultert einen Stamm | wirft aus, wartet, Biss, Fisch in den Korb |
| 0,75 – 1 | trägt den Stamm heim | rudert mit dem Fang zurück |

Die Phase **ist** der Produktionsfortschritt (`workPhase`, `cycles 1`). Bei Phase 1 erreicht `progress` das Ziel, und
die Sim zählt den Ausgangspuffer hoch. Genau dann kommt der Arbeiter am Haus an. Bei 70 % Effizienz läuft er
entsprechend langsamer. Steht der Betrieb (kein Weg, Lager voll, kein Rohstoff), ist kein Arbeiter zu sehen.

![Fischer: hinausrudern, angeln, zurück](img/067-fischer.png)

**Effizienz-Schild.** Im Baumodus steht über dem Geisterbild von Holzfäller, Fischer und Steinmetz ein Schild:
„Effizienz 100 % · 20/20 Wald-Tiles im Radius“, grün ab 100 %, hell ab 50 %, sonst rot („Keine Ressourcen“ bei 0).
Gerechnet wird wie bei der Sim (`sim::resourceEfficiency`, `claimableResourceTiles`), also mit den Tiles, die ältere
Nachbarn schon beanspruchen. Höfe bekommen kein Schild, weil ihre Felder beim Setzen noch nicht existieren. Nach dem
Bauen verschwindet es; dann steht die Effizienz wie bisher im Info-Panel.

![Effizienz-Schild über dem Geisterbild](img/067-effizienz-schild.png)

## Umsetzung

- **`game/workers.{h,cpp}`** (SDL-frei, in den Tests mitkompiliert), ohne Zustand wie `game/anim.h`:
  - `workerCycle(tick, b)` = `tick - progress / efficiency`: der Tick, an dem der Zyklus begann. Er bleibt über den
    ganzen Zyklus gleich, weil `progress` je Arbeits-Tick um genau `efficiency` wächst.
  - `workerTrip` wählt mit diesem Wert und dem Handle eines der Tiles, die der Betrieb beansprucht
    (`sim::claimedResourceTileList`, sein `ClaimGrid` ist `thread_local`). So gibt es je Zyklus einen anderen Baum.
    Losgegangen wird an der Wand, die dem Ziel am nächsten ist, auf dem Wasser vom Wasser-Tile am nächsten am Haus.
  - `workerPose` legt die Lage zur Phase fest. Der Geh-/Ruder-Clip bekommt ganz viele Schritte je Weg, damit die Beine
    beim Losgehen und Ankommen in der Ruhelage stehen und nicht rutschen.
- **Modelle** (`models.json`, neue Schlüssel):
  - `worker:<id>`: der Arbeiter. `trip [out, back]` (0,25/0,75) teilt den Zyklus auf, `reach` ist der Abstand zum Ziel
    (Holzfäller 0,3 Tiles vor dem Baum). Clips: `gehen`/`rudern` (`drive: distance`) und `arbeit` (`drive: work, cycles 1`).
  - `workspot:<id>`: steht am Ziel, beim Holzfäller der Baum, der zu den Hieben zittert und nach +x fällt.
  - Beide gibt es nur, wo ein Modell existiert, es entsteht kein Ersatzquader. Bauskripte:
    `tools/blender/build_worker_woodcutter.py`, `build_workspot_woodcutter.py`, `build_worker_fisher.py`.
- **Renderer** (`game_render3d.cpp`): Je arbeitendem Betrieb im Bild wird der Weg berechnet. Der Arbeiter läuft auf
  `walkHeight`, das Boot auf der Wasserfläche.
- **Schild:** `ui::ghostEfficiency` im Textmodell, gezeichnet von `Game::hudGhostEfficiency`. Für die Sichtprüfung gibt
  es `--place-at id,x,y` (Baumodus, Maus über dem Tile), analog zu `--demolish-at`.

| Modell | Dreiecke | bewegte Teile |
|---|---|---|
| `worker:woodcutter` | 284 | 7 |
| `workspot:woodcutter` | 120 | Baum, Späne |
| `worker:fisher` | 648 | 11 |

## Tests

- `anim: arbeiter geht hin, arbeitet und ist genau dann zurueck, wenn der puffer hochzaehlt`:
  - `workerPose` an den Phasengrenzen: daheim, unterwegs, vor dem Baum, umgedreht, wieder daheim, Beine in Ruhelage.
  - Ein Holzfäller in der Test-Welt über drei Zyklen: Das Ziel bleibt innerhalb eines Zyklus gleich, der Weg beginnt
    an der Wand zum Wald.
- Textmodell: Das Schild zeigt dieselbe Effizienz wie `sim::resourceEfficiency`, mit passendem Ton und Text. Für Höfe
  und außerhalb der Karte erscheint keins.
- Modelle: `worker:woodcutter`/`worker:fisher` haben einen `work`-Clip mit genau einem Umlauf je Zyklus und einen
  `distance`-Clip, `trip` ist gültig, und der Holzfäller bleibt vor dem Baum stehen.
- 318/318 grün. Determinismus unberührt: alles ist Ansicht, die Sim weiß nichts von Arbeitern.

## Stolpersteine

- **„Kein Zustand, nirgends“** (`game/anim.h`): Die erste Idee, je Gebäude einen Zyklus-Zähler im Renderer
  mitzuführen, hätte das gebrochen. `tick - progress / efficiency` liefert dieselbe Information aus dem Snapshot.
- **Nur 48 Stützstellen je Umlauf:** Die Hiebe liegen darum auf ganzen Bildern (14, 17, 20, 23, 26). Baum und
  Holzfäller nutzen dieselben Bilder und bleiben synchron.
- **Zwei Clips, getrennte Objekte:** Die Beine gehören zu `gehen`, Arme und Axt zu `arbeit`. Beim Gehen schwingen
  deshalb nur die Beine. Beim Boot hängen die Riemen an der Wurzel, nicht am schaukelnden Rumpf.

## Offen

- Der Holzfäller geht in gerader Linie durch den Wald, ohne Wegfindung.
- Der gefällte Baum steht zusätzlich zu den ins Gelände gebackenen Bäumen des Tiles. Diese verschwinden nicht.
