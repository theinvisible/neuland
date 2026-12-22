# 105 — Gemeinsame Felder und Gehege

2026-12-22 · Grafik

**Auftrag:** „werden farmen oder tiergehege nebeneinander gebaut werden sie als ein gemeinsames farmfeld und gehege dargestellt,
derzeit wird jedes als einzelnes kachel gerendert obwohl beinander“.

![Vorher und nachher: Weiden der Demo](img/105-vorher-nachher.png)

## Ergebnis

- Felder und Weiden **derselben Art und Partei**, die eine Kante teilen, sehen aus wie ein Feld: durchgehender Boden, Reihen ohne Lücke,
  ein Zaun außen herum. Das geht in jeder Form, auch mit Ecken und Löchern. Zu welchem Hof eine Kachel gehört, ist egal.
- **Zum eigenen Hof** ist die Fläche offen: kein Zaun auf dieser Seite, der Boden reicht bis an die Hofplatte.
- **Vogelscheuche** mit Krähe, Schmetterlinge und Hummel stehen nur noch auf etwa jeder sechsten Kachel, aber mindestens einmal je
  Feld. Die **Tiere** stehen von Kachel zu Kachel anders.
- Die Böe im **Zuckerrohr** läuft über Kachelgrenzen hinweg durch das ganze Feld.
- Felder, die man gerade aufzieht, wachsen schon im Ghost zusammen.

![Getreide, Zuckerrohr, Alpakas](img/105-formen.png)

Für die Sim bleibt jede Kachel ein eigenes Gebäude: Auswahl, Abriss und Ertrag sind wie bisher, das Format bleibt v17. Alte
Spielstände sehen sofort so aus.

## Umsetzung

- **Modelle in Stücken** (`build_field.py`): Weiter eine `.glb` je Feld, aber der Name eines Knotens sagt, wann er da ist.
  `join:-n+e` heißt: Norden ist offen, im Osten geht das Feld weiter. `yard:<Seite>` ist der Streifen zum Hof, `rare:<Name>` steht nur
  hier und da. Alles, was eine Kachelgrenze kreuzt, wiederholt sich genau alle 5 m. Dafür rückten Reihen und Pflanzen um bis zu 28 cm.
- **47 Formen:** Eine Diagonale zählt nur, wenn beide Kanten daneben verbunden sind (`data::joinShape`). `gfx::ModelSet::add` baut je
  Form ein fertiges Teilnetz aus Boden und Zaun. Ein Feld braucht damit meist eine Instanz mehr als vorher statt etwa neun.
- **Nachbarschaft** (`game/fields3d.h`): eine Funktion des Snapshots, ohne Zustand. Beim Bauen, Abreißen und Laden gibt es nichts
  nachzuführen. Auch „mindestens eine Vogelscheuche“ braucht keine Suche über das Feld: Sie steht überall, wo im Norden und Westen
  kein Feld anschließt, und jedes Feld hat so eine Kachel. Dazu kommt ein festes Muster, jede siebte Kachel.

## Stolpersteine

- Die Grastextur wiederholt sich alle 1,3 Kacheln und hing am Modell. Auf einer großen Weide hätte man jede Kachelgrenze gesehen.
  Rasen nimmt sie jetzt aus der Weltposition (`model.vert.hlsl`), wie das Gelände. Das gilt auch für die Höfe aller Gebäude.
- Ein Feld kann eine Drehung tragen, wenn man es nach einem gedrehten Hof setzt. Seine Reihen lägen dann quer zum Nachbarn. Die Darstellung
  ignoriert die Drehung bei Feldern.
- Die Hofplatte liegt 5 cm tiefer als die Weide. Mit einem flachen Streifen blieb dort eine dunkle Linie, jetzt fällt er zum Hof ab.
- Wessen Pfosten steht auf der Grenze zweier Kacheln? Jede setzt einen halben.

## Messwerte

Demo nach 40 Minuten, gleiche Ansicht (`--demo --skip 24000 --cam3d 35,48,30,126,22`), vorher → nachher:

| | vorher | nachher |
|---|---|---|
| Instanzen | 407 | 447 |
| Draw-Calls | 311 | 357 |
| `Prepare` | 0,35 ms | 0,24 ms |

`Prepare` schwankt zwischen einzelnen Läufen stärker als dieser Unterschied, eine messbare Mehrlast zeigt es nicht. Der `worldHash` ist
derselbe. Jede Form jedes Feldes bleibt bei höchstens 450 Dreiecken je Kachel.

## Tests

Neu ist `tests/test_fields3d.cpp` mit sieben Fällen: wer mit wem zusammengehört, die Hofseite, die Vogelscheuche in rund 9.000 Bildern von
Feldern, der Ghost, Boden und Zaun an allen Rändern in allen 47 Formen aller sechs Feldarten, Warnungen bei falschen Knotennamen und die
Böe. Release und Werror sind grün (je 38 von 38 Testgruppen), die gepinnten Hashes unverändert.
