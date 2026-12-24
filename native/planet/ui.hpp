// The user interface, the same in the standalone app and the plugin.
#pragma once

#include "planet/engine.hpp"
#include "planet/window.hpp"

#include <imgui.h>

#include <cmath>
#include <cstdint>
#include <vector>

namespace planet
{
  // A rotary knob. Drag up or down (Shift: fine), double-click for the default.
  // Returns true when v changed. ImGui::IsItemActivated() and
  // IsItemDeactivated() afterwards tell when a drag starts and ends.
  inline bool knob(char const *label, float &v, float low, float high, float initial, float radius = 22)
  {
    ImGui::PushID(label);
    ImVec2 const at = ImGui::GetCursorScreenPos(), text = ImGui::CalcTextSize(label);
    float const w = std::max(2 * radius, text.x);
    ImGui::InvisibleButton("knob", ImVec2(w, 2 * radius + 4 + text.y));
    float const before = v;
    ImGuiIO const &io = ImGui::GetIO();
    // One frame can hold the last movement and the release, or the movement
    // towards the knob and the press.
    if((ImGui::IsItemActive() && !ImGui::IsItemActivated()) || ImGui::IsItemDeactivated())
      v -= io.MouseDelta.y * (high - low) / (io.KeyShift ? 1500.0f : 150.0f);
    if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) v = initial;
    v = std::clamp(v, low, high);

    ImDrawList &d = *ImGui::GetWindowDrawList();
    ImVec2 const c(at.x + w / 2, at.y + radius);
    float const from = 2.356f, sweep = 4.712f, a = from + sweep * (v - low) / (high - low);
    bool const lit = ImGui::IsItemActive() || ImGui::IsItemHovered();
    ImU32 const ink = lit ? IM_COL32(255, 196, 140, 255) : IM_COL32(230, 140, 85, 255);
    d.PathArcTo(c, radius - 2, from, from + sweep);
    d.PathStroke(IM_COL32(70, 48, 40, 255), 3.0f);
    d.PathArcTo(c, radius - 2, from, a);
    d.PathStroke(ink, 3.0f);
    d.AddLine(c, ImVec2(c.x + std::cos(a) * (radius - 6), c.y + std::sin(a) * (radius - 6)), ink, 2);
    d.AddText(ImVec2(at.x + (w - text.x) / 2, at.y + 2 * radius + 4), ink, label);
    ImGui::PopID();
    return v != before;
  }

  // Placeholder until the terrain view: a Morph knob and a moving picture.
  inline void draw_ui(window &w, engine &synth)
  {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);
    constexpr int columns = 160, lines = 60;
    static thread_local std::vector<std::uint32_t> px(columns * lines);
    for(int y = 0; y < lines; ++y)
      for(int x = 0; x < columns; ++x)
      {
        float const h = std::sin(x * 0.09f + w.frames * 0.05f) + std::sin(y * 0.2f - w.frames * 0.03f);
        auto const v = std::uint32_t(60 + 45 * (h + 2));
        px[y * columns + x] = 0xFF000000u | (v / 4) << 16 | (v / 2) << 8 | v;
      }
    float const wide = ImGui::GetContentRegionAvail().x;
    w.image(px.data(), columns, lines, wide, wide * lines / columns);
    float v = synth.get(morph);
    if(knob("Morph", v, 0, 1, 0)) synth.set(morph, v);
    ImGui::End();
  }
}
