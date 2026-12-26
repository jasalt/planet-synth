// Saves the wavetable as a .wt file, the format of Surge XT that Bitwig reads
// too: "vawt", samples per wave (u32), waves (u16), flags (u16), then the
// samples; all little-endian. Flags 0 means a wavetable of 32-bit floats.
#pragma once

#include "planet/links.hpp"
#include "planet/model.hpp"

#include <algorithm>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

namespace planet
{
  // One wave per row, rear to front, so the synth's position control works like
  // Morph. Levels are kept, unless live scanner code went above full scale.
  inline std::string wt_bytes(bank const &b)
  {
    static_assert(std::endian::native == std::endian::little);
    std::size_t const n = std::size_t(rows) * points;
    float peak = 1;
    for(std::size_t i = 0; i < n; ++i)
      if(std::isfinite(b.data[i])) peak = std::max(peak, std::fabs(b.data[i]));
    std::uint32_t const size = points;
    std::uint16_t const count = rows, flags = 0;
    std::string out(12 + n * 4, '\0');
    std::memcpy(out.data(), "vawt", 4);
    std::memcpy(out.data() + 4, &size, 4);
    std::memcpy(out.data() + 8, &count, 2);
    std::memcpy(out.data() + 10, &flags, 2);
    for(std::size_t i = 0; i < n; ++i)
    {
      float const x = std::isfinite(b.data[i]) ? b.data[i] / peak : 0;
      std::memcpy(out.data() + 12 + i * 4, &x, 4);
    }
    return out;
  }

  // Paths as UTF-8 text. Windows would otherwise use its old code page.
  inline std::string text_of(std::filesystem::path const &p)
  {
    auto const s = p.u8string();
    return { s.begin(), s.end() };
  }
  inline std::FILE *open_file(std::string const &path, bool create)
  {
#ifdef _WIN32
    return win::open(path, create ? L"wbx" : L"rb");
#else
    return std::fopen(path.c_str(), create ? "wbx" : "rb");
#endif
  }

  // In the home directory, as Flatpak apps have a /tmp of their own.
  inline std::filesystem::path export_folder()
  {
#ifdef __EMSCRIPTEN__
    return "your browser's downloads";
#elif defined(_WIN32)
    if(auto const own = win::env(L"PLANET_EXPORT_DIR"); !own.empty()) return win::wide(own);
    auto const home = win::env(L"USERPROFILE");
    return home.empty() ? std::filesystem::path() : std::filesystem::path(win::wide(home)) / "planet-synth" / "wavetables";
#else
    if(char const *const own = std::getenv("PLANET_EXPORT_DIR"); own && *own) return own;
    char const *const home = std::getenv("HOME");
    return home && *home == '/' ? std::filesystem::path(home) / "planet-synth" / "wavetables" : std::filesystem::path();
#endif
  }

  struct exported
  {
    std::string path, error; // one of them is empty
  };

  // Never overwrites: other contents get a number, equal contents the file that
  // is there already.
  inline exported save_new(std::filesystem::path const &folder, std::string const &name, std::string const &bytes)
  {
#ifdef __EMSCRIPTEN__
    web::download(name + ".wt", bytes);
    return { name + ".wt", "" };
#endif
    if(folder.empty()) return { "", "no home directory" };
    std::error_code bad;
    std::filesystem::create_directories(folder, bad);
    if(bad) return { "", "can't create " + text_of(folder) + ": " + bad.message() };
    for(int k = 1; k < 1000; ++k)
    {
      std::string const path = text_of(std::filesystem::absolute(folder / (name + (k > 1 ? " " + std::to_string(k) : "") + ".wt"), bad));
      if(std::FILE *f = open_file(path, true))
      {
        bool const wrote = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        if(std::fclose(f) == 0 && wrote) return { path, "" };
        std::error_code ignored;
        std::filesystem::remove(std::filesystem::path(std::u8string(path.begin(), path.end())), ignored);
        return { "", "can't write " + path };
      }
      int const why = errno;
      if(why != EEXIST) return { "", "can't write " + path + ": " + std::strerror(why) };
      if(std::FILE *f = open_file(path, false))
      {
        std::string old(bytes.size() + 1, '\0');
        old.resize(std::fread(old.data(), 1, old.size(), f));
        std::fclose(f);
        if(old == bytes) return { path, "" };
      }
    }
    return { "", "too many files named " + name };
  }

  // Scans the current place again, so this works while audio is stopped and
  // leaves the flight's banks alone. Any thread but the audio thread.
  inline exported export_wavetable(model &m)
  {
    flight &f = m.flying;
    auto const work = std::make_unique<scanner>();
    auto const out = std::make_unique<bank>();
    strip const s = strip_of(m.synth);
    scan_fn const scan = f.code.load(std::memory_order_acquire);
    std::string name;
    if(f.earth_mode)
    {
      destination const d = f.place();
      auto const patch = f.tiles.current(); // keeps the samples alive
      scan(*work, earth_tiles::select(d, patch), project(d, s), *out);
      name = "Earth " + degrees(d.lat) + " " + degrees(d.lon) + " z" + std::to_string(d.zoom);
    }
    else
    {
      if(!m.world) return { "", "no map" };
      scan(*work, m.world, s, *out);
      name = "Mars " + degrees(s.latitude) + " " + degrees(s.longitude);
    }
    return save_new(export_folder(), name, wt_bytes(*out));
  }
}
