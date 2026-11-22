#pragma once
// Tiefensortierung des SpriteBatch (M23.1, Devlog 049): SDL-frei, damit sim_tests sie gegen std::stable_sort
// pruefen kann. Der Batch sortiert keine Nutzlast mehr, sondern {Schluessel, Index}-Paare; die 36-Byte-Nutzlast
// wird danach in Sortierreihenfolge direkt in den gemappten Transfer-Buffer gesammelt.
#include "core/types.h"

#include <bit>
#include <cstring>
#include <utility>

namespace neuland::gfx {

// Sortierbarer Schluessel eines Tiefen-Floats: unsigned-Ordnung == float-Ordnung. Negative Floats liegen als
// Bitmuster *ueber* den positiven und untereinander verkehrt — Komplement dreht beides; positive bekommen nur das
// Vorzeichenbit gesetzt, damit sie ueber allen negativen landen. NaN kommt im Batch nicht vor (alle Tiefen sind
// Summen endlicher Kachelkoordinaten). -0 und +0 sind fuer stable_sort gleich — hier auch, sonst laege eine
// -0-Tiefe knapp unter 0 statt in der Einfuegereihenfolge.
constexpr u32 depthKey(f32 d) {
    if (d == 0.f) d = 0.f;
    const u32 u = std::bit_cast<u32>(d);
    return (u & 0x80000000u) ? ~u : (u | 0x80000000u);
}

struct SortItem {
    u32 key; // depthKey(depth)
    u32 idx; // Position in der Einfuegereihenfolge (= Index in die Nutzlast)
};

// Stabiles LSD-Radix ueber `key`, 4 Passes x 8 Bit. `a` ist die Eingabe, `b` ein Scratch-Puffer gleicher Laenge;
// zurueck kommt der Puffer, in dem das Ergebnis liegt (a oder b, je nachdem, wie viele Passes gelaufen sind).
// Stabil, weil jeder Pass die Reihenfolge innerhalb eines Buckets beibehaelt — gleiche Schluessel bleiben in
// Einfuegereihenfolge, ohne Index-Tiebreak. Ein Pass, in dem alle Schluessel dasselbe Byte haben, wird uebersprungen
// (die Histogramme aller vier Passes entstehen in einem einzigen Lesedurchgang, das Ueberspringen kostet nichts).
// 4x8 statt 3x11: vier 1-KB-Histogramme bleiben in L1, 2048 Scatter-Ziele wuerden das Write-Combining stoeren.
inline SortItem* radixSortStable(SortItem* a, SortItem* b, u32 n) {
    if (n < 2) return a;
    u32 hist[4][256];
    std::memset(hist, 0, sizeof hist);
    for (u32 i = 0; i < n; ++i) {
        const u32 k = a[i].key;
        ++hist[0][k & 0xFFu];
        ++hist[1][(k >> 8) & 0xFFu];
        ++hist[2][(k >> 16) & 0xFFu];
        ++hist[3][k >> 24];
    }
    for (u32 p = 0; p < 4; ++p) {
        u32* h = hist[p];
        const u32 shift = p * 8;
        if (h[(a[0].key >> shift) & 0xFFu] == n) continue; // alle gleich in diesem Byte: Pass aendert nichts
        u32 sum = 0;
        for (u32 bkt = 0; bkt < 256; ++bkt) { // exklusive Praefixsumme: h[bkt] = erste Zielposition des Buckets
            const u32 c = h[bkt];
            h[bkt] = sum;
            sum += c;
        }
        for (u32 i = 0; i < n; ++i) b[h[(a[i].key >> shift) & 0xFFu]++] = a[i];
        std::swap(a, b);
    }
    return a;
}

} // namespace neuland::gfx
