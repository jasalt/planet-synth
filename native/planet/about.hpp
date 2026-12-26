// The About button and its popup.
#pragma once

#include "planet/links.hpp"
#include "planet/palette.hpp"

#include <imgui.h>

namespace planet
{
  constexpr char const *version = "0.2.0-dev";

  // With the button's top right corner at `corner`.
  inline void about(palette const &c, ImVec2 corner)
  {
    float const w = ImGui::CalcTextSize("About").x + 2 * ImGui::GetStyle().FramePadding.x;
    ImGui::SetCursorScreenPos(ImVec2(corner.x - w, corner.y));
    if(ImGui::Button("About")) ImGui::OpenPopup("about");
    ImVec2 const all = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(all.x / 2, all.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    if(ImGui::BeginPopup("about"))
    {
      ImGui::Text("Planet Synth %s", version);
      ImGui::TextUnformatted("by Jarkko Saltiola");
      ImGui::PushStyleColor(ImGuiCol_TextLink, c.accent);
      if(ImGui::TextLink("github.com/jasalt/planet-synth")) open_url("https://github.com/jasalt/planet-synth");
      ImGui::PopStyleColor();
      ImGui::TextUnformatted("License: GPL-2.0-or-later, without any warranty");
      ImGui::Separator();
      ImGui::TextUnformatted("Made with");
      constexpr char const *parts[][2] = { { "Dear ImGui", "MIT" },
                                           { "Pugl", "ISC" },
                                           { "stb_image", "MIT" },
#ifdef PLANET_PLUGIN
                                           { "CLAP", "MIT" },
#else // the live app
                                           { "ClojureNative", "MPL-2.0" },
                                           { "PortAudio", "MIT" },
#endif
#ifndef _WIN32 // which has its own HTTP client
                                           { "libcurl", "curl license" },
#endif
#ifdef PLANET_VST3
                                           { "clap-wrapper", "MIT" },
                                           { "VST3 SDK", "MIT" },
#endif
                                         };
      for(auto const &[name, license] : parts)
      {
        ImGui::TextUnformatted(name);
        ImGui::SameLine(120);
        ImGui::TextUnformatted(license);
      }
      ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
  }
}
