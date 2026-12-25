#pragma once
#include "planet/model.hpp"
#include "planet/window.hpp"
#include <imgui.h>

namespace planet
{
  inline constexpr palette earth_colours{ 0xff20130b, 0xff64432a,
    {0xff63341a, 0xffbd8650, 0xff659657, 0xff94b7cc, 0xfffffaf5}, 0xff62eaff, 0xffd5ecac, 0xff604d2d };

  inline void world_bar(model &m)
  {
    auto &f = m.flying;
    if(ImGui::Button(f.earth_mode ? "Mars" : "Earth", {66, 22}))
    {
      f.enter(!f.earth_mode);
      m.changed();
    }
    ImGui::SameLine();
    if(!f.earth_mode) { ImGui::TextUnformatted("Mars  /  Valles Marineris"); return; }
    ImGui::TextUnformatted("Earth");
    struct landmark { char const *name; destination d; };
    for(auto const &p : { landmark{"Grand Canyon", {}}, landmark{"Everest", {27.988f, 86.925f, 10}},
                          landmark{"Mariana", {11.35f, 142.2f, 10}}, landmark{"Fjords", {61, 6.7f, 9}} })
    {
      ImGui::SameLine();
      if(ImGui::Button(p.name)) m.travel(p.d);
    }
    auto d = f.place();
    ImGui::SameLine();
    if(ImGui::Button("-")) { --d.zoom; m.travel(d); }
    ImGui::SameLine(); ImGui::Text("Z%d", f.zoom.load()); ImGui::SameLine();
    if(ImGui::Button("+")) { ++d.zoom; m.travel(d); }
    ImGui::SameLine();
    if(ImGui::Button(f.tiles.online ? "Go offline" : "Stream S3"))
    {
      f.tiles.online = !f.tiles.online;
      f.tiles.request(f.place());
    }
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Online requests reveal visited tile coordinates to the tile server.\nPermission lasts until switched off, Mars or project reload.");
    ImGui::SameLine();
    if(ImGui::Button("Credits")) ImGui::OpenPopup("Sources");
    if(ImGui::BeginPopup("Sources"))
    {
      ImGui::TextUnformatted("Mapzen Terrain Tiles / AWS Open Data - Terrarium\n"
        "ArcticDEM: DigitalGlobe imagery, NSF awards 1043681, 1559691, 1542736\n"
        "Australia: © Commonwealth of Australia (Geoscience Australia) 2017\n"
        "Austria: © offene Daten Österreichs - Digitales Geländemodell (DGM) Österreich\n"
        "Canada: contains information licensed under the Open Government Licence - Canada\n"
        "Europe: produced using Copernicus data and information funded by the EU - EU-DEM\n"
        "Global ETOPO1: U.S. National Oceanic and Atmospheric Administration\n"
        "Mexico: INEGI, Continental relief, 2016\n"
        "New Zealand: Copyright 2011 Crown copyright (c) Land Information New Zealand\n"
        "and the New Zealand Government (All rights reserved)\n"
        "Norway: © Kartverket\nUK: © Environment Agency copyright and/or database right 2015. All rights reserved\n"
        "3DEP, GMTED2010 and SRTM courtesy of the U.S. Geological Survey");
      ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::Text("%s %d/9", f.tiles.failed ? "Error" : f.tiles.online ? "S3" : "Cache", f.tiles.loaded.load());
  }

  inline void earth_overview(window &w, model &m, ImVec2 size)
  {
    auto &p = m.overview;
    if(m.overview_colours != &earth_colours)
    {
      p.pixels.resize(p.columns * p.lines);
      auto const base = globe();
      for(int y = 0; y < p.lines; ++y)
        for(int x = 0; x < p.columns; ++x)
        {
          auto h = base.at(northing(max_latitude * (1 - 2*(y+.5)/p.lines)), 360.0*(x+.5)/p.columns - 180);
          p.pixels[y*p.columns+x] = land_colour(earth_colours, h, 0.9f);
        }
      m.overview_colours = &earth_colours;
    }
    auto at = ImGui::GetCursorScreenPos();
    w.image(1, p.pixels.data(), p.columns, p.lines, size.x, size.y);
    ImGui::SetCursorScreenPos(at);
    ImGui::InvisibleButton("world", size);
    auto d = m.flying.place();
    if(ImGui::IsItemActive() || ImGui::IsItemDeactivated())
    {
      auto to = ImGui::GetIO().MousePos;
      d.lat = max_latitude * (1 - 2*(to.y-at.y)/size.y);
      d.lon = 360*(to.x-at.x)/size.x - 180;
      m.travel(d);
    }
    ImGui::GetWindowDrawList()->AddCircle({at.x + (d.lon+180)*size.x/360, at.y + (max_latitude-d.lat)*size.y/(2*max_latitude)}, 5, earth_colours.accent, 12, 2);
  }
}
