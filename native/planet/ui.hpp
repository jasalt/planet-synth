// The user interface, the same in the standalone app and the plugin.
#pragma once

#include "planet/model.hpp"
#include "planet/window.hpp"

#include <imgui.h>
#include "planet/about.hpp"
#include "planet/earth_ui.hpp"
#include "planet/export.hpp"
#include "planet/links.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace planet
{
  // Whether the last item is being dragged; MouseDelta is then the movement.
  // One frame can hold the last movement and the release, or the movement
  // towards the item and the press.
  inline bool dragged()
  {
    return (ImGui::IsItemActive() && !ImGui::IsItemActivated()) || ImGui::IsItemDeactivated();
  }

  // Around changes made with the last item, so that hosts record a drag as one
  // gesture.
  inline void begin_edit(model &m, int i)
  {
    if(ImGui::IsItemActivated()) m.begin(i);
  }
  inline void end_edit(model &m, int i)
  {
    if(ImGui::IsItemDeactivated()) m.end(i);
  }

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
    if(dragged())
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
    if(m.flying.earth_mode && (i == latitude || i == longitude))
    {
      auto d = m.flying.place();
      float &v = i == latitude ? d.lat : d.lon;
      char text[32];
      std::snprintf(text, sizeof text, "%.3f°", v);
      float const limit = i == latitude ? max_latitude : max_longitude;
      if(knob(p.name, v, -limit, limit, i == latitude ? destination{}.lat : destination{}.lon, knob_radius, text, i == longitude)) m.travel(d);
      return;
    }
    float v = m.synth.get(i);
    if(p.shape == scale::steps)
    {
      if(step_switch(p.name, v, p.steps, int(p.high) + 1, knob_radius))
      {
        m.begin(i);
        m.change(i, v);
        m.end(i);
      }
      return;
    }
    char text[32];
    value_text(p, v, text, sizeof text);
    if(m.flying.earth_mode && (i == width || i == length))
      std::snprintf(text, sizeof text, "%.1fkm", v * span(m.flying.zoom) / 16 * 111.32 * std::cos(m.flying.lat * M_PI / 180));
    float x = float(knob_position(p, v));
    float const initial = float(knob_position(p, p.initial));
    bool const turned = knob(p.name, x, 0, 1, initial, knob_radius, text, p.shape == scale::wrap);
    begin_edit(m, i);
    if(turned) m.change(i, x == initial ? p.initial : float(knob_value(p, x)));
    end_edit(m, i);
  }

  // Drag the land: down flies forward, right flies left.
  inline void drag_terrain(model &m, ImVec2 size)
  {
    ImGui::InvisibleButton("terrain", size);
    ImVec2 const by = ImGui::GetIO().MouseDelta;
    if(m.flying.earth_mode)
    {
      if(dragged() && (by.x || by.y))
      {
        auto d = m.flying.place();
        double y, x;
        locate(project(d, strip_of(m.synth)), 0.5 - 1.1 * by.x / size.x, 0.5 + by.y / (size.y * (ridge_base(0) - ridge_base(1))), y, x);
        m.travel({float(geographic(y)), float(x), d.zoom});
      }
      return;
    }
    for(int i : { latitude, longitude }) begin_edit(m, i);
    if(dragged() && (by.x != 0 || by.y != 0))
    {
      // The land follows the pointer sideways at the nearest row, and from the
      // front row to the rear one over their distance on the screen.
      double lat, lon;
      locate(strip_of(m.synth), 0.5 - 1.1 * by.x / size.x, 0.5 + by.y / (size.y * (ridge_base(0) - ridge_base(1))), lat, lon);
      m.change(latitude, float(lat));
      m.change(longitude, float(lon));
    }
    for(int i : { latitude, longitude }) end_edit(m, i);
  }

  // The whole map with the flight area and the scanned strip. Click or drag to
  // go there.
  inline void overview(window &w, model &m, palette const &c, ImVec2 size)
  {
    if(m.flying.earth_mode) return earth_overview(w, m, c, size);
    picture &p = m.overview;
    if(m.overview_colours != &c)
    {
      draw_overview(p, m.world, c);
      m.overview_colours = &c;
    }
    ImVec2 const at = ImGui::GetCursorScreenPos();
    w.image(1, p.pixels.data(), p.columns, p.lines, size.x, size.y);
    ImGui::SetCursorScreenPos(at);
    ImGui::InvisibleButton("overview", size);
    float const scale = float(size.x * m.world.per_degree / m.world.cols); // pixels per degree
    for(int i : { latitude, longitude }) begin_edit(m, i);
    if(ImGui::IsItemActive() || ImGui::IsItemDeactivated())
    {
      ImVec2 const to = ImGui::GetIO().MousePos;
      m.change(latitude, float(m.world.north - (to.y - at.y) / scale));
      m.change(longitude, float(m.world.west + (to.x - at.x) / scale));
    }
    for(int i : { latitude, longitude }) end_edit(m, i);
    ImDrawList &d = *ImGui::GetWindowDrawList();
    auto place = [&](double lat, double lon) {
      return ImVec2(at.x + float(lon - m.world.west) * scale, at.y + float(m.world.north - lat) * scale);
    };
    strip const s = strip_of(m.synth);
    auto corner = [&](double x, double y) {
      double lat, lon;
      locate(s, x, y, lat, lon);
      return place(lat, lon);
    };
    param_info const &lat = param_table[latitude], &lon = param_table[longitude];
    d.PushClipRect(at, ImVec2(at.x + size.x, at.y + size.y), true);
    d.AddRect(place(lat.high, lon.low), place(lat.low, lon.high), c.ink);
    d.AddQuad(corner(0, 0), corner(1, 0), corner(1, 1), corner(0, 1), c.accent, 1.5f);
    // The row that Morph plays.
    float const y = m.synth.get(morph);
    d.AddLine(corner(0, y), corner(1, y), c.accent, 1.5f);
    // An arrow ahead of the front edge.
    ImVec2 const front = corner(0.5, 1);
    float const h = float(s.heading * M_PI / 180), ax = std::sin(h), ay = -std::cos(h);
    d.AddTriangleFilled(ImVec2(front.x + 7 * ax, front.y + 7 * ay), ImVec2(front.x - 4 * ay, front.y + 4 * ax),
                        ImVec2(front.x + 4 * ay, front.y - 4 * ax), c.accent);
    d.PopClipRect();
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

  // Say so when Earth plays the world map, which is almost flat when zoomed in.
  inline void coarse_notice(earth_tiles const &tiles, palette const &c, ImVec2 at)
  {
    char const *text = !tiles.online ? "Coarse map: click Stream S3 for detail"
                       : tiles.failed ? "Coarse map: detail failed to load"
                                      : "Coarse map: loading detail";
    ImVec2 const size = ImGui::CalcTextSize(text);
    ImDrawList &d = *ImGui::GetWindowDrawList();
    d.AddRectFilled(at, ImVec2(at.x + size.x + 12, at.y + size.y + 8), c.dim);
    d.AddText(ImVec2(at.x + 6, at.y + 4), c.accent, text);
  }

  // A button over the terrain, with its top right corner at `corner`.
  inline bool terrain_button(char const *text, palette const &c, ImVec2 corner)
  {
    ImVec2 const size = ImGui::CalcTextSize(text), at(corner.x - size.x - 12, corner.y);
    ImGui::SetCursorScreenPos(at);
    bool const clicked = ImGui::InvisibleButton(text, ImVec2(size.x + 12, size.y + 8));
    ImDrawList &d = *ImGui::GetWindowDrawList();
    d.AddRectFilled(at, ImVec2(corner.x, at.y + size.y + 8), c.dim);
    d.AddText(ImVec2(at.x + 6, at.y + 4), ImGui::IsItemHovered() || ImGui::IsItemActive() ? c.accent : c.ink, text);
    return clicked;
  }

  // Save the wavetable, or drag it to another program, such as Bitwig.
  inline void export_buttons(window &w, model &m, palette const &c, ImVec2 corner)
  {
    auto say = [&](std::string const &text) {
      m.notice = text;
      m.notice_until = ImGui::GetTime() + 12;
    };
    // A tooltip would cover the notice.
    auto hint = [&] { return ImGui::IsItemHovered() && (m.notice.empty() || ImGui::GetTime() > m.notice_until); };
    float const line = ImGui::GetTextLineHeight() + 12;
    if(terrain_button("Export Wavetable", c, corner))
    {
      exported const e = export_wavetable(m);
      say(e.error.empty() ? "Saved " + e.path : "Not saved: " + e.error);
    }
    if(hint()) ImGui::SetTooltip("Saves a .wt file for Bitwig or Surge XT in\n%s", text_of(export_folder()).c_str());

#ifndef __EMSCRIPTEN__ // a web page can't drag files to other programs
    terrain_button("Drag Wavetable", c, ImVec2(corner.x, corner.y + line));
    bool const held = ImGui::IsItemActive();
    if(hint() && !held) ImGui::SetTooltip("Drag from here onto a wavetable synth.\nAlso saves the .wt file.");
    // Once per press, as Escape ends the drag before the button is released.
    if(held && !m.dragging_out && ImGui::IsMouseDragging(0, 4))
    {
      m.dragging_out = true;
      exported const e = export_wavetable(m);
      if(!e.error.empty()) say("Not saved: " + e.error);
      else if(w.drag_file(e.path)) say("Drop it on a wavetable synth");
      else say("Can't drag from here. Saved " + e.path);
    }
    if(m.dragging_out && !held && w.drag_state() != file_drag::state::dragging)
    {
      m.dragging_out = false;
      if(w.drag_state() == file_drag::state::dropped) say("Dropped the wavetable");
      if(w.drag_state() == file_drag::state::cancelled) say("Not dropped. The file is in " + text_of(export_folder()));
      if(w.drag_state() == file_drag::state::failed) say("The drop failed. The file is in " + text_of(export_folder()));
    }
#endif
    if(m.notice.empty() || ImGui::GetTime() > m.notice_until) return;
    // Wrapped, as paths can be long.
    float const most = ImGui::GetIO().DisplaySize.x / 2;
    ImVec2 const size = ImGui::CalcTextSize(m.notice.c_str(), nullptr, false, most), at(corner.x - size.x - 12, corner.y + 2 * line);
    ImDrawList &d = *ImGui::GetWindowDrawList();
    d.AddRectFilled(at, ImVec2(corner.x, at.y + size.y + 8), c.dim);
    d.AddText(nullptr, 0, ImVec2(at.x + 6, at.y + 4), c.accent, m.notice.c_str(), nullptr, most);
  }

  // A link to the place on a web map, with its top right corner at `corner`.
  inline void map_link(model &m, palette const &c, ImVec2 corner)
  {
    bool const earth = m.flying.earth_mode;
    char const *text = earth ? "Open in OpenStreetMap" : "Open in Mars Trek";
    ImVec2 const size = ImGui::CalcTextSize(text), at(corner.x - size.x - 12, corner.y);
    ImGui::GetWindowDrawList()->AddRectFilled(at, ImVec2(corner.x, at.y + size.y + 8), c.dim);
    ImGui::SetCursorScreenPos(ImVec2(at.x + 6, at.y + 4));
    ImGui::PushStyleColor(ImGuiCol_TextLink, c.ink);
    if(ImGui::TextLink(text))
      open_url(earth ? earth_url(m.flying.place(), strip_of(m.synth)) : mars_url(strip_of(m.synth)));
    ImGui::PopStyleColor();
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Opens this place in your web browser.\nThe website sees the coordinates.");
  }

  // Terrain on top; overview, waveform and knobs below. The window is at least 800 x 480.
  inline void draw_ui(window &w, model &m)
  {
    constexpr float gap = 8, row = 2 * knob_radius + 36, controls = 460;
    palette const &c = *(m.flying.earth_mode ? m.earth_look : m.mars_look).load(std::memory_order_acquire);
    ImVec2 const all = ImGui::GetIO().DisplaySize;
    ImGui::PushStyleColor(ImGuiCol_Text, c.ink);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, c.dim);
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(all);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);

    ImGui::SetCursorScreenPos({gap, gap});
    world_bar(m);
    about(c, ImVec2(all.x - gap, gap));
    float const top = 36, wide = all.x - 2 * gap, bottom = all.y - gap - 2 * row, high = std::max(1.0f, bottom - top - gap);
    if(m.world)
    {
      picture &p = m.terrain;
      p.lines = std::clamp(int(p.columns * high / wide), 40, 640);
      bool coarse = false;
      auto view = m.view_code.load(std::memory_order_acquire);
      if(m.flying.earth_mode)
      {
        auto d = m.flying.place();
        auto patch = m.flying.tiles.current();
        map const land = earth_tiles::select(d, patch);
        coarse = land.periodic;
        view(p, land, project(d, strip_of(m.synth)), m.synth.get(morph), c);
      }
      else view(p, m.world, strip_of(m.synth), m.synth.get(morph), c);
      ImGui::SetCursorScreenPos(ImVec2(gap, top));
      w.image(0, p.pixels.data(), p.columns, p.lines, wide, high);
      // Before the terrain, so that these get the clicks on them.
      map_link(m, c, ImVec2(gap + wide - 8, top + 8));
      export_buttons(w, m, c, ImVec2(gap + wide - 8, top + 20 + ImGui::GetTextLineHeight()));
      ImGui::SetCursorScreenPos(ImVec2(gap, top));
      drag_terrain(m, ImVec2(wide, high));
      if(coarse) coarse_notice(m.flying.tiles, c, ImVec2(gap + 8, top + 8));
    }

    // The overview keeps the map's shape. In a narrow window it takes at most
    // two thirds of the space.
    float const left = all.x - gap - controls, room = left - 3 * gap;
    float const across = std::min(2 * row * m.overview.columns / m.overview.lines, room * 2 / 3);
    if(m.world)
    {
      ImGui::SetCursorScreenPos(ImVec2(gap, bottom));
      overview(w, m, c, ImVec2(across, across * m.overview.lines / m.overview.columns));
    }
    ImGui::SetCursorScreenPos(ImVec2(2 * gap + across, bottom));
    draw_waveform(m, c, ImVec2(room - across, 2 * row));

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
