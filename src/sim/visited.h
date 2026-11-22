#pragma once
#include "core/types.h"

#include <algorithm>
#include <vector>

namespace neuland::sim {

// "Besucht"-Markierung fuer die Suchen auf dem Tile-Gitter (roads.h, pathfind.h).
//
// Statt die Arbeitsfelder vor jeder Suche zu loeschen, traegt jedes Tile die Nummer des Laufs, in dem es
// zuletzt angefasst wurde. Ein Eintrag gilt nur, wenn diese Nummer die aktuelle ist — `begin()` erhoeht sie
// und entwertet damit den gesamten alten Inhalt in O(1). Wirklich genullt wird nur beim ersten Lauf, bei
// einem Kartenwechsel und beim (praktisch nie erreichten) Ueberlauf.
//
// Der Grund: `roadPath` und `findWaterPath` loeschten bisher je Aufruf die ganze Karte. Bei 160x160 sind das
// 100 KB, bei 1024x1024 schon 4 MB — und `dispatch()` sucht mehrmals pro Tick.
//
// Determinismus-neutral: es aendert sich nur, wie "unbesucht" kodiert wird, nicht die Besuchsreihenfolge.
// Der Zaehler lebt im Scratch, nicht in der World — Weltkopien in Tests koennen ihn also nicht entwerten
// (anders als ein welt-bezogener Versionszaehler, siehe Devlog 006).
struct Visited {
    std::vector<u32> mark;
    u32 run = 0;

    void begin(usize n) {
        if (mark.size() != n) {
            mark.assign(n, 0);
            run = 0;
        }
        if (++run == 0) { // Ueberlauf: einmal echt loeschen, dann wieder bei 1 anfangen
            std::fill(mark.begin(), mark.end(), 0u);
            run = 1;
        }
    }
    bool seen(usize i) const { return mark[i] == run; }
    void set(usize i) { mark[i] = run; }
};

} // namespace neuland::sim
