#include "ui/ship_panel.h"

#include "data/defs.h"
#include "sim/buildings.h"
#include "sim/production.h"
#include "sim/ship.h"
#include "sim/world.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace anno::ui {

namespace {
// Liegt im foundRadius um das Schiffs-Tile Land einer Insel ohne Kontor? Liefert deren Nummer, sonst 0.
u8 unsettledIslandNear(const sim::World& w, IVec2 tile, i32 radius) {
    for (i32 dy = -radius; dy <= radius; ++dy)
        for (i32 dx = -radius; dx <= radius; ++dx) {
            const sim::Island* isl = w.islandAt(tile.x + dx, tile.y + dy);
            if (isl && isl->kontor == 0) return isl->id;
        }
    return 0;
}
} // namespace

ShipPanelAction drawShipPanel(const data::Defs& defs, const sim::World& world, u16 ship) {
    ShipPanelAction a;
    if (ship == 0 || ship > world.ships.size()) return a;
    const sim::Ship& s = world.ships[ship - 1];
    const sim::ShipDef* d = s.def < defs.ships().size() ? &defs.ships()[s.def] : nullptr;
    const sim::BuildingDefs bd = defs.buildingDefs();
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
        if (d) ImGui::Text("Geschwindigkeit: %.1f Tiles/s", static_cast<f64>(d->speedQ) / sim::kPosScale / sim::kTickSeconds);
        ImGui::TextDisabled("Rechtsklick auf Wasser: fahren");

        // Laderaum
        ImGui::SeparatorText("Laderaum");
        const i32 slots = d ? sim::holdSlotsUsable(*d) : 0;
        for (i32 k = 0; k < slots; ++k) {
            const sim::HoldSlot& h = s.hold[static_cast<usize>(k)];
            if (h.good >= 0 && h.amount > 0) ImGui::Text("Slot %d: %s %d/%d", k + 1, defs.goodName(h.good), h.amount, d->slotCapacity);
            else ImGui::TextDisabled("Slot %d: leer", k + 1);
        }

        // Umladen am Kontor-Anleger
        const u8 island = sim::dockedIsland(world, bd, s);
        if (island != 0 && d) {
            const sim::Island& isl = world.islands[island - 1];
            const i32 cap = sim::islandCapacity(world, bd, island);
            char title[96];
            std::snprintf(title, sizeof title, "Umladen - Lager %s (Kapazitaet %d)", isl.name.c_str(), cap);
            ImGui::SeparatorText(title);
            if (ImGui::BeginTable("transfer", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Ware");
                ImGui::TableSetupColumn("Lager", ImGuiTableColumnFlags_WidthFixed, 45.f);
                ImGui::TableSetupColumn("Schiff", ImGuiTableColumnFlags_WidthFixed, 45.f);
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 230.f);
                ImGui::TableHeadersRow();
                for (usize g = 0; g < defs.goods().size(); ++g) {
                    const i32 gi = static_cast<i32>(g);
                    const i32 onShip = sim::holdTotal(s, gi);
                    if (isl.stock[g] <= 0 && onShip <= 0) continue;
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(defs.goods()[g].name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", isl.stock[g]);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", onShip);
                    ImGui::TableNextColumn();
                    ImGui::PushID(gi);
                    const bool canLoad = isl.stock[g] > 0 && sim::holdFree(s, *d, gi) > 0;
                    const bool canUnload = onShip > 0 && isl.stock[g] < cap;
                    ImGui::BeginDisabled(!canLoad);
                    if (ImGui::SmallButton("+10")) a.transfers.push_back({gi, 10});
                    ImGui::SameLine();
                    if (ImGui::SmallButton("+50")) a.transfers.push_back({gi, 50});
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    ImGui::TextDisabled("|");
                    ImGui::SameLine();
                    ImGui::BeginDisabled(!canUnload);
                    if (ImGui::SmallButton("-10")) a.transfers.push_back({gi, -10});
                    ImGui::SameLine();
                    if (ImGui::SmallButton("alle")) a.transfers.push_back({gi, -onShip});
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::TextDisabled("+ = Lager -> Schiff, - = Schiff -> Lager");
        }

        // Kontor gruenden
        const i32 kontorDef = sim::kontorDefIndex(bd);
        if (s.state != sim::ShipState::Moving && kontorDef >= 0) {
            const u8 near = unsettledIslandNear(world, t, defs.nav().foundRadius);
            if (near != 0) {
                ImGui::SeparatorText("Unbesiedelte Insel in Reichweite");
                const sim::BuildingDef& kd = bd[static_cast<usize>(kontorDef)];
                ImGui::Text("%s", world.islands[near - 1].name.c_str());
                const bool has = sim::holdHas(s, kd.cost.materials);
                ImGui::TextColored(has ? ImVec4(0.6f, 1.f, 0.6f, 1.f) : ImVec4(1.f, 0.5f, 0.4f, 1.f), "Kontor braucht an Bord:");
                for (const sim::GoodAmount& m : kd.cost.materials) {
                    ImGui::SameLine();
                    ImGui::Text("%d %s", m.second, defs.goodName(m.first));
                }
                if (kd.cost.money > 0) { ImGui::SameLine(); ImGui::Text("(+%d Gold)", kd.cost.money); }
                if (ImGui::Button("Kontor gruenden")) a.found = true;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ghost an der Kueste im Umkreis von %d Tiles um das Schiff setzen", defs.nav().foundRadius);
            }
        }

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
