#include "ui/building_panel.h"

#include "data/defs.h"
#include "sim/population.h"
#include "sim/production.h"
#include "sim/world.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace anno::ui {

void drawBuildingInfo(const data::Defs& defs, const sim::World& world, sim::BuildingDefs bd, const sim::Building& b, u16 handle) {
    if (b.def >= bd.size()) return;
    const sim::BuildingDef& d = bd[b.def];
    ImGui::SeparatorText(d.name.c_str());
    ImGui::Text("%dx%d Tiles, Insel %u, Handle %u%s", d.footprint.x, d.footprint.y, b.island, handle,
                d.indestructible ? "  [unzerstoerbar]" : "");
    if (d.hub) {
        int inReach = 0;
        for (usize i = 1; i < world.buildings.size(); ++i) {
            const sim::Building& o = world.buildings[i];
            if (!o.alive || i == handle || o.island != b.island || o.def >= bd.size() || bd[o.def].road) continue;
            if (sim::footprintDistance(b.origin, d.footprint, o.origin, bd[o.def].footprint) <= d.radius) ++inReach;
        }
        if (b.status == sim::WorkStatus::NoRoad) {
            ImGui::Text("Strasse zum Kontor: nein  -> inaktiv (kein Bauradius, keine Anbindung, kein Lager)");
            ImGui::TextDisabled("Bauradius %d  (Gebaeude im Radius: %d)", d.radius, inReach);
        } else {
            if (!d.kontor) ImGui::Text("Strasse zum Kontor: ja");
            ImGui::Text("Bauradius %d  (Gebaeude im Radius: %d)", d.radius, inReach);
        }
        ImGui::Text("Lager +%d je Ware  (Insel gesamt %d)", d.storage, sim::islandCapacity(world, bd, b.island));
    }
    if (d.production.active()) {
        std::string in;
        for (const sim::GoodAmount& g : d.production.inputs) {
            if (!in.empty()) in += " + ";
            in += std::to_string(g.second) + " " + defs.goodName(g.first);
        }
        ImGui::Text("Produktion: %s -> %d %s / %.1f s", in.empty() ? "-" : in.c_str(), d.production.outputAmount,
                    defs.goodName(d.production.outputGood), static_cast<f64>(d.production.cycleTicks) * sim::kTickSeconds);
        ImGui::Text("Status: %s", sim::workStatusName(b.status));
        if (d.resource.active())
            ImGui::Text("Effizienz: %u %%  (%d/%d Tiles im Radius %d)", b.efficiency,
                        sim::countResourceTiles(world, bd, b.origin, d.footprint, d.resource), d.resource.tiles, d.resource.radius);
        const f32 goal = static_cast<f32>(d.production.cycleTicks) * static_cast<f32>(sim::kProgressScale);
        ImGui::ProgressBar(static_cast<f32>(b.progress) / goal, ImVec2(200.f, 0.f));
        ImGui::Text("Puffer: %d/%d %s%s", b.outStock, d.buffer, defs.goodName(d.production.outputGood),
                    b.outReserved > 0 ? "  (Karren unterwegs)" : "");
        for (usize k = 0; k < d.production.inputs.size() && k < sim::kMaxInputs; ++k)
            ImGui::Text("Eingang: %d/%d %s", b.inStock[k], d.inputBuffer, defs.goodName(d.production.inputs[k].first));
        if (!d.hub) ImGui::TextDisabled("braucht Strasse zu Kontor/Markthaus");
    }
    // Wohnhaus: Stufe, Einwohner, Beduerfnisse, Aufstieg
    const sim::PopulationDef& pop = defs.population();
    if (d.residence && pop.active() && b.tier < pop.tiers.size()) {
        const sim::PopulationDef::Tier& t = pop.tiers[b.tier];
        ImGui::Text("Stufe: %s  (%u/%d Einwohner)  Steuer %u %%", t.name.c_str(), b.residents, t.maxResidents, world.taxRate[b.tier]);
        ImGui::Text("Status: %s", sim::workStatusName(b.status));
        for (usize k = 0; k < t.needs.size() && k < sim::kMaxInputs; ++k) {
            std::string names;
            for (const i32 g : t.needs[k].goods) {
                if (!names.empty()) names += "/";
                names += defs.goodName(g);
            }
            const bool met = sim::needMet(b, k);
            ImGui::TextColored(met ? ImVec4(0.7f, 1.f, 0.7f, 1.f) : ImVec4(1.f, 0.6f, 0.6f, 1.f), "%s %s: Vorrat %d/%d%s", met ? "[ok]" : "[!!]",
                               names.c_str(), b.inStock[k], pop.houseBuffer, t.needs[k].forAdvance ? "  (fuer Aufstieg)" : "");
        }
        if (b.tier + 1u < pop.tiers.size()) {
            ImGui::Text("Aufstieg zu %s:", pop.tiers[b.tier + 1].name.c_str());
            ImGui::SameLine();
            ImGui::ProgressBar(static_cast<f32>(b.advance) / static_cast<f32>(std::max(1, pop.advanceTicks)), ImVec2(160.f, 0.f));
        }
        if (!(d.resource.active()) && b.unmet > 0) ImGui::TextDisabled("Grundbedarf fehlt seit %u Ticks (Abstieg bei %d)", b.unmet, pop.declineTicks);
        ImGui::TextDisabled("Einwohner holen beim Kontor/Markthaus im Radius ab (Strasse noetig)");
    }
    // Karren dieses Gebaeudes (Hub, Verarbeiter oder Einwohner eines Hauses)
    const char* who = d.residence ? "Einwohner" : "Karren";
    int total = 0, busy = 0;
    for (const sim::Cart& c : world.carts)
        if (c.home == handle) { ++total; if (c.state != sim::CartState::Idle) ++busy; }
    if (total > 0) {
        ImGui::Text("%s: %d (%d unterwegs)", who, total, busy);
        for (const sim::Cart& c : world.carts) {
            if (c.home != handle) continue;
            const sim::Building* src = world.building(c.source);
            const char* srcName = src && src->def < bd.size() ? bd[src->def].name.c_str() : "?";
            switch (c.state) {
            case sim::CartState::Idle: ImGui::TextDisabled("  frei"); break;
            case sim::CartState::ToSource:
                ImGui::TextDisabled("  unterwegs zu %s (holt %s)", srcName, c.good >= 0 ? defs.goodName(c.good) : "?");
                break;
            case sim::CartState::ToHome:
                if (c.amount > 0) ImGui::TextDisabled("  bringt %d %s", c.amount, defs.goodName(c.good));
                else ImGui::TextDisabled("  kehrt leer zurueck");
                break;
            }
        }
    }
}

BuildingPanelAction drawBuildingPanel(const data::Defs& defs, const sim::World& world, sim::BuildingDefs bd, u16 handle) {
    BuildingPanelAction a;
    const sim::Building* b = world.building(handle);
    if (!b || b->def >= bd.size()) return a;
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(10.f, io.DisplaySize.y - 10.f), ImGuiCond_Always, ImVec2(0.f, 1.f));
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("Gebaeude", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
        drawBuildingInfo(defs, world, bd, *b, handle);
        ImGui::Separator();
        const sim::BuildingDef& d = bd[b->def];
        // Rohstoff-Aktionen: Holzfaeller pflanzt Wald, Hoefe legen Felder/Weiden an (Bau nur in ihrem Radius)
        if (d.resource.terrainMask & sim::terrainBit(sim::Terrain::Forest)) {
            if (ImGui::Button("Wald pflanzen")) a.plant = true;
            ImGui::SameLine();
        }
        for (usize i = 0; i < bd.size(); ++i)
            if (bd[i].field && bd[i].fieldFor == static_cast<i32>(b->def)) {
                char label[64];
                std::snprintf(label, sizeof label, "%s anlegen", bd[i].name.c_str());
                if (ImGui::Button(label)) a.selectDef = static_cast<int>(i);
                ImGui::SameLine();
            }
        ImGui::BeginDisabled(d.indestructible);
        if (ImGui::Button("Abreissen")) a.demolish = true;
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Schliessen")) a.close = true;
        ImGui::SameLine();
        ImGui::TextDisabled("Esc/Rechtsklick: abwaehlen");
    }
    ImGui::End();
    return a;
}

} // namespace anno::ui
