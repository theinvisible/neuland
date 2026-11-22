#pragma once
#include "core/types.h"

#include <string_view>

// Antrieb einer Animation — kein SDL und kein gfx, damit neuland_core ihn kennen darf. Seit Devlog 054 nur noch
// von den Rotoren der 3D-Modelle benutzt (data/model_defs.h); die Sprite-Bildfolgen aus animations.json, fuer
// die diese Datei entstand (Devlog 045), sind mit dem Sprite-Renderer entfallen.
namespace neuland::data {

// Woher die Phase 0..1 einer Drehung kommt. Die Rechnung dazu steht in game/anim.h.
enum class AnimDriveDef : u8 {
    Work,     // Produktionsfortschritt des Gebaeudes (Muehlenfluegel)
    Distance, // zurueckgelegte Strecke einer Einheit (Karrenrad)
    Time,     // freilaufende Echtzeit mit Versatz je Objekt (Flagge)
};
// "work" / "distance" / "time"; unbekannte Namen liefern `def`.
AnimDriveDef animDriveByName(std::string_view name, AnimDriveDef def);

} // namespace neuland::data
