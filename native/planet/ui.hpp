// The user interface, the same in the standalone app and the plugin.
#pragma once

#include "planet/model.hpp"
#include "planet/window.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace planet
{
  // A rotary knob. Drag up or down (Shift: fine), double-click for the default.
  // With `wraps`, dragging past one end continues from the other. `text` is
  // shown under the label. Colours: ImGui's Text and FrameBg.
  // Returns true when v changed. ImGui::IsItemActivated() and
  // IsItemDeactivated() afterwards tell when a drag starts and ends.
  inline bool knob(char const *label, float &v, float low, float high, float initial, float radius = 22,
                   char const *text = "", bool wraps = false)
  {
    ImGui::PushID(label);
    ImVec2 const at = ImGui::GetCursorScreenPos(), name = ImGui::CalcTextSize(label), value = ImGui::CalcTextSize(text);
    float const w = std::max(2 * radius, name.x), line = ImGui::GetTextLineHeight();
    ImGui::InvisibleButton("knob", ImVec2(w, 2 * radius + 4 + line * (*text ? 2 : 1)));
    float const before = v;
    ImGuiIO const &io = ImGui::GetIO();
    // One frame can hold the last movement and the release, or the movement
    // towards the knob and the press.
    if((ImGui::IsItemActive() && !ImGui::IsItemActivated()) || ImGui::IsItemDeactivated())
      v -= io.MouseDelta.y * (high - low) / (io.KeyShift ? 1500.0f : 150.0f);
    if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) v = initial;
    if(wraps && (v < low || v > high)) v -= (high - low) * std::floor((v - low) / (high - low));
    v = std::clamp(v, low, high);

    ImDrawList &d = *ImGui::GetWindowDrawList();
    ImVec2 const c(at.x + w / 2, at.y + radius);
    float const from = 2.356f, sweep = 4.712f, a = from + sweep * (v - low) / (high - low);
    bool const lit = ImGui::IsItemActive() || ImGui::IsItemHovered();
    ImU32 const ink = ImGui::GetColorU32(ImGuiCol_Text, lit ? 1.0f : 0.8f), rail = ImGui::GetColorU32(ImGuiCol_FrameBg);
    d.PathArcTo(c, radius - 2, from, from + sweep);
    d.PathStroke(rail, 3.0f);
    d.PathArcTo(c, radius - 2, from, a);
    d.PathStroke(ink, 3.0f);
    d.AddLine(c, ImVec2(c.x + std::cos(a) * (radius - 6), c.y + std::sin(a) * (radius - 6)), ink, 2);
    d.AddText(ImVec2(at.x + (w - name.x) / 2, at.y + 2 * radius + 4), ink, label);
    d.AddText(ImVec2(at.x + (w - value.x) / 2, at.y + 2 * radius + 4 + line), ink, text);
    ImGui::PopID();
    return v != before;
  }

  // Named steps, as tall as a knob. A click selects the next one.
  inline bool step_switch(char const *label, float &v, char const *const *names, int count, float radius = 22)
  {
    ImVec2 const at = ImGui::GetCursorScreenPos(), name = ImGui::CalcTextSize(label);
    float const w = std::max(2 * radius, name.x), line = ImGui::GetTextLineHeight();
    bool const clicked = ImGui::InvisibleButton(label, ImVec2(w, 2 * radius + 4 + line));
    int const now = std::clamp(int(std::lround(v)), 0, count - 1);
    ImDrawList &d = *ImGui::GetWindowDrawList();
    ImU32 const ink = ImGui::GetColorU32(ImGuiCol_Text, ImGui::IsItemHovered() ? 1.0f : 0.8f);
    float y = at.y + radius - count * (line + 2) / 2;
    for(int i = 0; i < count; ++i, y += line + 2)
    {
      float const x = at.x + (w - ImGui::CalcTextSize(names[i]).x) / 2;
      if(i == now) d.AddRectFilled(ImVec2(at.x + w / 2 - 20, y), ImVec2(at.x + w / 2 + 20, y + line + 1), ImGui::GetColorU32(ImGuiCol_FrameBg));
      d.AddText(ImVec2(x, y), i == now ? ink : ImGui::GetColorU32(ImGuiCol_Text, 0.4f), names[i]);
    }
    d.AddText(ImVec2(at.x + (w - name.x) / 2, at.y + 2 * radius + 4), ink, label);
    if(clicked) v = float((now + 1) % count);
    return clicked;
  }

  // Knob position 0..1 of a value, and back.
  inline float knob_position(param_info const &p, float v)
  {
    return p.shape == scale::log ? std::log(v / p.low) / std::log(p.high / p.low) : (v - p.low) / (p.high - p.low);
  }
  inline float knob_value(param_info const &p, float x)
  {
    return p.shape == scale::log ? p.low * std::pow(p.high / p.low, x) : p.low + (p.high - p.low) * x;
  }

  // The control of parameter i, centred in a cell of width `cell`.
  constexpr float knob_radius = 20;
  inline float cell_width(int i) { return std::max(68.0f, ImGui::CalcTextSize(param_table[i].name).x + 12); }
  inline void param_control(model &m, int i)
  {
    param_info const &p = param_table[i];
    float const w = std::max(2 * knob_radius, ImGui::CalcTextSize(p.name).x);
    ImVec2 const at = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(at.x + (cell_width(i) - w) / 2, at.y));
    m.control_x[i] = int(at.x + cell_width(i) / 2);
    m.control_y[i] = int(at.y + knob_radius);
    float v = m.synth.get(i);
    if(p.shape == scale::steps)
    {
      if(step_switch(p.name, v, p.steps, int(p.high) + 1, knob_radius)) m.synth.set(i, v);
      return;
    }
    char text[32];
    bool const ms = p.unit[0] == 's' && v < 1;
    std::snprintf(text, sizeof text, "%.*f%s%s", ms ? 0 : *p.unit ? 1 : 2, ms ? v * 1000 : v, *p.unit == 's' ? " " : "",
                  ms ? "ms" : p.unit);
    float x = knob_position(p, v);
    float const initial = knob_position(p, p.initial);
    if(knob(p.name, x, 0, 1, initial, knob_radius, text, p.shape == scale::wrap))
      m.synth.set(i, x == initial ? p.initial : knob_value(p, x));
  }

  // The cycle that Morph selects.
  inline void draw_waveform(model &m, palette const &c, ImVec2 size)
  {
    ImVec2 const at = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList &d = *ImGui::GetWindowDrawList();
    float const middle = at.y + size.y / 2;
    d.AddRect(at, ImVec2(at.x + size.x, at.y + size.y), c.dim);
    d.AddLine(ImVec2(at.x, middle), ImVec2(at.x + size.x, middle), c.dim);
    float y[flight::shape_points];
    if(!m.flying.waveform(m.synth.get(morph), y)) return;
    ImVec2 line[flight::shape_points];
    for(int i = 0; i < flight::shape_points; ++i)
      line[i] = ImVec2(at.x + size.x * i / (flight::shape_points - 1), middle - std::clamp(y[i], -1.0f, 1.0f) * (size.y / 2 - 2));
    d.AddPolyline(line, flight::shape_points, c.accent, 1.5f);
  }

  // Terrain on top, waveform and knobs below. The window is at least 800 x 480.
  inline void draw_ui(window &w, model &m)
  {
    constexpr float gap = 8, row = 2 * knob_radius + 36, controls = 460;
    palette const &c = *m.colours.load(std::memory_order_acquire);
    ImVec2 const all = ImGui::GetIO().DisplaySize;
    ImGui::PushStyleColor(ImGuiCol_Text, c.ink);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, c.dim);
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(all);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);

    float const wide = all.x - 2 * gap, bottom = all.y - gap - 2 * row, high = std::max(1.0f, bottom - 2 * gap);
    if(m.world)
    {
      picture &p = m.terrain;
      p.lines = std::clamp(int(p.columns * high / wide), 40, 640);
      m.view_code.load(std::memory_order_acquire)(p, m.world, strip_of(m.synth), m.synth.get(morph), c);
      ImGui::SetCursorScreenPos(ImVec2(gap, gap));
      w.image(p.pixels.data(), p.columns, p.lines, wide, high);
    }

    float const left = all.x - gap - controls;
    ImGui::SetCursorScreenPos(ImVec2(gap, bottom));
    draw_waveform(m, c, ImVec2(left - 2 * gap, 2 * row));

    // The table's groups, wrapped to a new line after five or more controls.
    float x = left, y = bottom;
    int placed = 0;
    for(int i = 0; i < param_count; ++i)
    {
      if(i && std::strcmp(param_table[i].group, param_table[i - 1].group) && placed >= 5)
      {
        x = left;
        y += row;
        placed = 0;
      }
      ImGui::SetCursorScreenPos(ImVec2(x, y));
      param_control(m, i);
      x += cell_width(i);
      ++placed;
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
  }
}
