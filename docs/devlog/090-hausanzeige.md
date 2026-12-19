# 090 — Anzeige der Einwohnerregel

2026-12-19 · Schritt 2.5 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Die Regel aus [Devlog 089](089-einwohnerregel.md) sichtbar machen: was jede Ware im Haus bringt, was fehlt,
womit es aufsteigt und wann ein Abstieg droht. Dazu die Bauinfo des Hauses je Stufe.

**Entschieden (2026-12-19):**
- Das Warnschild über einem Haus steht nur noch, wenn es Leute verliert.
- Droht ein Abstieg, kommt **einmal** eine Meldung oben im Bild.

Die Sim bleibt unberührt. Kein Hash, kein Spielstand und keine KI ändert sich.

## Haus-Info

![Pionierhaus, Siedlerhaus ohne Filzhüte, volles Bürgerhaus](img/090-hausinfo.png)

- **Stufe und Steuer** in einer Zeile.
- **Zusammenfassung** „13 von 15 Einwohnern · es fehlt: Filzhüte“ (gelb), „… · es ziehen noch welche ein“ oder einfach
  „25 von 25 Einwohnern“ (grün). Die Zahl hinter „von“ ist das Maximum der Stufe, mit Zusatzwaren entsprechend mehr.
- **Je Ware eine Zeile** mit ihrem Symbol, dem Vorrat und dem, was sie bringt:
  - „Brot 1/6 · +3 Einwohner“
  - Aufstiegsware: „Räucherfisch 0/6 · für den Aufstieg zu Siedler“
  - Zusatzware: „(freiwillig)“
  - Dafür hat `InfoLine` ein Feld `good` bekommen. `Hud::infoLines` zeichnet davor das Warensymbol und rückt den Text ein.
    Tooltip und Debug-Panel übergehen das Feld.
  - Was eine Stufe noch nicht will, fehlt in der Liste. Pioniere sehen kein Brot.
- **Aufstieg:**
  - Der Balken steht nur, solange das Haus wirklich aufsteigt. Bisher stand er immer da, meist bei 0.
  - Sonst sagt eine Zeile, was fehlt: „Aufstieg zu Siedler, wenn voll und mit Räucherfisch“.
- **Abstieg:** Statt „Grundbedarf fehlt seit 340 Ticks (Abstieg bei 1200)“ kommt jetzt „Abstieg zu Pioniere in 86 s: die
  Waren reichen nur für 7 Einwohner, nötig sind 8“, dazu ein Balken. Welche Waren fehlen, steht schon in der Zusammenfassung.
- **Steuer:** Eine Zeile erscheint nur, wenn sie stört: „Steuer über 120 %: niemand zieht ein“ oder „… alle ziehen aus“.
- **Träger:** Die Zeile hieß „Einwohner: 2 (0 unterwegs)“ und stand damit im Widerspruch zu den 15 Einwohnern darüber. Jetzt
  heißt sie „Träger: 2 (0 unterwegs)“.

**Passt die Liste bei 10 Waren?** Ein volles Bürgerhaus mit 6 Waren und 3 Trägern endet bei 1600×1000 auf halber Höhe der
Seitenleiste (y ≈ 510 von ≈ 700). Vier Waren mehr sind vier Zeilen, rund 100 px, das passt noch. Auf kleineren Fenstern
scrollt die Leiste, wie bei jedem langen Tab.

## Bauinfo des Hauses

![Tooltip des Hauses im Baumenü](img/090-bauinfo.png)

Statt „Wohnhaus: Pioniere, bis 8 Einwohner“ steht jede Stufe mit dem, was sie neu will, und dem, womit sie aufsteigt:

- Pioniere, bis 8 Einwohner: Fisch +5, Stoff +3
  - Aufstieg mit Räucherfisch
- Siedler, bis 15 Einwohner: dazu Brot +3, Räucherfisch +2, Filzhüte +2
  - Aufstieg mit Alkohol/Tabak
- Bürger, bis 25 Einwohner: dazu Alkohol/Tabak +10

Zusatzwaren bekommen ab 3.5 eine eigene Zeile „freiwillig: …“. Die Trägerzeile des Hauses lautet „Träger: 1, einer mehr
je 10 Einwohner“ statt „Karren: 1“.

## Warnschild und Meldung

- **Schild:**
  - Bisher stand das gelbe Schild über jedem Haus, dem eine Grundware fehlte. Seit 2.4 trifft das in den ersten zehn
    Minuten jedes Pionierhaus, weil Tuch erst ab 20 Pionieren frei wird. So sagte das Schild nichts mehr.
  - Jetzt entscheidet `sim::houseInDanger`: Ein Abstieg läuft (`unmet > 0`), oder Bewohner ziehen aus (Bit `kMovingOut` im
    Zeitgeber, dafür ist es aus `population.cpp` in den Header gewandert).
  - Ein Haus, das nur noch nicht voll ist, bleibt ohne Schild.
  - `Building::status` bleibt, wie er war: Die KI und die Stufenstatistik lesen ihn.
- **Meldung:**
  - `ui::newlyDeclining` arbeitet nach dem Muster von `newlyExhausted`. Ein eigenes Haus meldet sich, sobald es die halbe
    Abstiegszeit erreicht, also nach einer Minute.
  - Ein Flag je Gebäude verhindert, dass es sich wiederholt. Es fällt erst, wenn das Haus wieder sicher ist (`unmet == 0`).
  - Kurzes Flackern meldet also nichts, ein neuer Engpass später wieder.
  - Mehrere Häuser im selben Bild kommen in eine Meldung: „2 Häuser auf Nordland steigen bald ab (es fehlt: Fisch)“. Ohne
    Anschluss steht „keine Straße zum Markt“ statt der Waren.

## Tests

- **Neu `tests/test_house_info.cpp` (7 Fälle):**
  - Zusammenfassung mit fehlender Ware, Warenzeilen mit Symbol und Ton
  - Aufstiegsware und Aufstiegshinweis, Balken nur beim Aufsteigen
  - Abstieg mit Sekunden, Grund und Balken; Steuerzeilen
  - Zusatzware in einer kopierten `population.json`, in der Haus-Info und in der Bauinfo
  - Bauinfo je Stufe
  - `houseInDanger`, auch an einem laufenden Haus, das ohne Fisch auszieht
  - `newlyDeclining`: erster Blick ohne Meldung, einmal je Engpass, wieder nach Entwarnung, nie für fremde Häuser
- **`test_hud_audio`:** Der Hausteil prüft Stufe, Zusammenfassung und Warensymbol, den Aufstiegsbalken nur noch bei `advance > 0`.

## Stolpersteine

- Der Hausvorrat ist 6, nicht 4 (`houseBuffer`). Die ersten Erwartungen im Test stimmten deshalb nicht.
- Eine fehlende Aufstiegsware war zuerst rot wie eine fehlende Grundware. Für Pioniere, deren Räucherei noch gesperrt ist, sah
  das nach einem Fehler aus. Jetzt ist sie grau: Sie ist eine Möglichkeit, kein Mangel.
