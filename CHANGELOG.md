# Changelog

Was sich zwischen den Releases geändert hat, das Neueste oben. Der Release-Workflow veröffentlicht den Abschnitt
der Version, die er baut, und lehnt eine Version ohne Abschnitt ab (siehe `RELEASE.md`). Wer an etwas arbeitet,
das noch nicht veröffentlicht ist, schreibt es unter `[Unreleased]`. Die technischen Details stehen in den
Devlogs (`docs/devlog/`); hier steht, was ein Spieler merkt.

## [Unreleased]

## [0.1.0] - 2026-12-15

Die erste Testversion, für Windows (Setup) und Linux (Flatpak, Paket für Ubuntu 26.04).

### Spiel

- **Inseln besiedeln.** Mit einem Schiff und einem Kontor beginnt die Siedlung. Wald, Berge, Flüsse und
  Fischgründe bestimmen, was wo wächst. Mehrere Inseln, wahlweise auf einer großen Karte (512²).
- **Produktionsketten** nach dem Vorbild von Anno 1602: Holz, Fisch, Getreide → Mehl → Nahrung, Wolle → Stoff,
  Tabak, Zuckerrohr → Alkohol, Ziegel vom Steinmetz. Karren holen die Waren über Straßen und Brücken ab.
- **Drei Bevölkerungsstufen:** Pionier, Siedler, Bürger. Jede Stufe will neue Waren und zahlt mehr Steuern.
- **Ausbaustufen:** Kontor I–IV (mehr Lager, mehr Karren) und Markthaus I–III, freigeschaltet über die
  Bevölkerung.
- **Computergegner** in drei Stärken, die nach denselben Regeln bauen, roden, handeln und ausbauen.
- **Handel:** Schiffe mit Handelsrouten (2 bis 8 Stops), eine kleine Werft und Eingeborenendörfer, die über Land
  handeln.
- **Spielstände** mit freien Namen; F5 speichert schnell, F9 lädt.

### Ansicht und Bedienung

- Frei dreh- und zoombare 3D-Ansicht mit Schatten, Wasser und Küste.
- Alle Gebäude als Modelle mit einer verspielten Animation. Holzfäller und Fischer sieht man bei der Arbeit.
- Beim Bauen zeigt ein Schild, wie effizient Holzfäller, Fischer und Steinmetz an dieser Stelle arbeiten würden.
- Einstellungen für Grafik, Ton und Tasten (frei belegbar); `H` blendet die Tastenübersicht ein.

### Bekannt

- Es ist ein Prototyp: kein Spielende, keine Kampagne, kein Tutorial.
- Werkzeug lässt sich noch nicht herstellen; es gibt nur den Vorrat aus dem Startlager.
- Setup und Spiel sind nicht signiert. Windows warnt deshalb beim ersten Start (siehe Installationshinweise).
