#pragma once
#include "data/defs.h"
#include "data/save.h"
#include "sim/commands.h"
#include "sim/roads.h"
#include "sim/snapshot.h"
#include "sim/world.h"

#include <span>
#include <string>

namespace anno {

// Einziger Besitzer der lebenden `sim::World` (M13). Nach aussen gibt es nur `const sim::Snapshot&` —
// dass kein Leser die lebende Welt anfasst, ist damit eine **Compiler**-Zusage und keine Disziplinfrage
// (THREADING.md R2/R11, dieselbe Begruendung wie beim Anti-Cheat aus M12).
//
// Jede Methode, die die Welt aendert, endet mit publish(). Ein Snapshot ist deshalb nie veraltet, und die
// frueheren Gueltigkeitsmarken (Game::statsTick_) entfallen. In M15 werden aus genau diesen Methoden
// Anfragen an den Sim-Thread — die Aufrufer aendern sich dann nicht mehr (THREADING.md §10).
class SimHost {
public:
    // `defs` muss den Host ueberleben (gehoert Game). `viewPlayer` = Partei, deren Kennzahlen der
    // Snapshot traegt (Gold, Steuern, Lager) — der Rest der Welt ist fuer alle gleich.
    // `ai` = Gegner aus ai.json aufsetzen und denken lassen (--no-ai schaltet sie ab).
    void init(const data::Defs* defs, u8 viewPlayer, bool ai = true);

    // Frische Welt: Karte, Wirtschaft, Startkontor + Anleger, Startschiff. Genau der Startzustand.
    void reset();

    // Spielstand laden. Bei Fehler bleiben Welt und Snapshot unveraendert (worldFromJson tauscht erst
    // bei Erfolg), es wird also auch nicht neu veroeffentlicht.
    data::LoadError load(const std::string& path, data::SaveMeta& meta);

    // Speichern liest den **Snapshot**, nicht die Welt: in M15 laeuft das Schreiben nebenlaeufig zum
    // Sim-Thread, und der Snapshot ist der Zustand an der Tick-Grenze.
    bool save(const std::string& path, const data::SaveMeta& meta) const;

    // Ein Sim-Tick. `cmds` sind die Commands von `player` (M12: Absender-Huelle in sim::step).
    void step(std::span<const sim::Command> cmds, u8 player);

    const sim::Snapshot& snapshot() const { return snap_; }
    // Dauer des letzten publish() in ms — nur fuer das F1-Panel. Reine Messung, nichts entscheidet danach.
    f64 lastPublishMs() const { return publishMs_; }
    u8 viewPlayer() const { return viewPlayer_; }

private:
    void publish();
    sim::SimDefs simDefs() const; // mit oder ohne KI, je nach aiEnabled_

    const data::Defs* defs_ = nullptr;
    sim::World world_;         // die lebende Welt — privat, niemand sonst sieht sie
    sim::Snapshot snap_;       // was alle anderen lesen
    sim::RoadScratch scratch_; // Arbeitsspeicher fuer publish(); gehoert dem Host (THREADING.md R7)
    u8 viewPlayer_ = 1;
    bool aiEnabled_ = true;
    f64 publishMs_ = 0.0;
};

} // namespace anno
