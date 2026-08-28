#include "ui/ship_panel.h"

#include "data/defs.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <imgui.h>

namespace anno::ui {

ShipPanelAction drawShipPanel(const data::Defs& defs, const sim::World& world, u16 ship) {
    ShipPanelAction a;
    if (ship == 0 || ship > world.ships.size()) return a;
    const sim::Ship& s = world.ships[ship - 1];
    const sim::ShipDef* d = s.def < defs.ships().size() ? &defs.ships()[s.def] : nullptr;
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(10.f, io.DisplaySize.y - 10.f), ImGuiCond_Always, ImVec2(0.f, 1.f)); // unten links, wie "Gebaeude"
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("Schiff", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
        ImGui::Text("%s (Schiff %u)", d ? d->name.c_str() : "?", ship);
        const IVec2 t = sim::posTile(s.pos);
        ImGui::Text("Zustand: %s", sim::shipStateName(s.state));
        ImGui::Text("Position: %d/%d  Heading %u", t.x, t.y, s.heading);
        if (s.state == sim::ShipState::Moving) {
            ImGui::Text("Ziel: %d/%d  (%zu Wegpunkte offen)", s.target.x, s.target.y, s.path.size() - s.pathIdx);
        } else if (s.noPath) {
            ImGui::TextColored(ImVec4(1.f, 0.5f, 0.4f, 1.f), "Kein Weg zum letzten Ziel");
        }
        if (d) {
            ImGui::Text("Geschwindigkeit: %.1f Tiles/s", static_cast<f64>(d->speedQ) / sim::kPosScale / sim::kTickSeconds);
            ImGui::TextDisabled("Laderaum: %d Slots x %d (ab M7)", d->holdSlots, d->slotCapacity);
        }
        ImGui::TextDisabled("Rechtsklick auf Wasser: fahren");
        ImGui::Separator();
        if (ImGui::Button("Stopp")) a.stop = true;
        ImGui::SameLine();
        if (ImGui::Button("Zum Anleger")) a.toPier = true;
        ImGui::SameLine();
        if (ImGui::Button("Schliessen")) a.close = true;
    }
    ImGui::End();
    return a;
}

} // namespace anno::ui
