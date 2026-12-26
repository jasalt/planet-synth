// Web maps of the current place: OpenStreetMap for Earth, NASA's Mars Trek for
// Mars.
#pragma once

#include "planet/flight.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#ifdef _WIN32
  #include "planet/win.hpp"
#elif defined(__EMSCRIPTEN__)
  #include "web/web.hpp"
#else
  #include <spawn.h>
  #include <sys/wait.h>
  #include <unistd.h>
#endif
#ifdef __APPLE__
  #include <crt_externs.h>
#endif

namespace planet
{
  // Degrees with five decimals (about a metre). Not printf's %f, as a plugin
  // host may have set a locale with decimal commas.
  inline std::string degrees(double x)
  {
    long const n = std::lround(std::fabs(x) * 1e5);
    char text[32];
    std::snprintf(text, sizeof text, "%s%ld.%05ld", x < 0 && n ? "-" : "", n / 100000, n % 100000);
    return text;
  }

  // The zoom level at which `across` degrees take about 512 pixels, on a map
  // whose level 0 shows the whole planet `pixels` wide.
  inline int web_zoom(double across, double pixels)
  {
    return int(std::lround(std::log2(512 / pixels * 360 / across)));
  }

  // Marks the place, as the strip is centred on it.
  inline std::string earth_url(destination d, strip const &s)
  {
    strip const on_map = project(d, s);
    std::string const lat = degrees(d.lat), lon = degrees(d.lon);
    int const z = std::clamp(web_zoom(std::max(on_map.width, on_map.length), 256), 2, 19);
    return "https://www.openstreetmap.org/?mlat=" + lat + "&mlon=" + lon + "#map=" + std::to_string(z) + "/" + lat + "/" + lon;
  }

  // Mars Trek counts longitude from -180 to 180. All five values are required.
  inline std::string mars_url(strip const &s)
  {
    double const lon = s.longitude - 360 * std::floor((s.longitude + 180) / 360);
    int const z = std::clamp(web_zoom(std::max(s.width, s.length), 512), 1, 7);
    return "https://trek.nasa.gov/mars/#v=0.1&x=" + degrees(lon) + "&y=" + degrees(s.latitude) + "&z=" + std::to_string(z) +
           "&p=urn%3Aogc%3Adef%3Acrs%3AEPSG%3A%3A104905";
  }

  // Open url in the user's browser, without waiting for it. The shell puts
  // xdg-open (open on macOS) in the background and exits, so no child is left behind. Library
  // paths set for this app or the plugin's host could break the browser.
#ifdef _WIN32
  inline bool open_url(std::string const &url) { return win::open_url(url); }
#elif defined(__EMSCRIPTEN__)
  inline bool open_url(std::string const &url) { return web::open_url(url); }
#else
  inline bool open_url(std::string const &url)
  {
#ifdef __APPLE__
    char **const environ = *_NSGetEnviron(); // libraries can't link to environ
    char const *const args[] = { "sh", "-c",
                                 "command -v open >/dev/null || exit 1\n"
                                 "unset DYLD_LIBRARY_PATH\n"
                                 "open \"$1\" >/dev/null 2>&1 </dev/null &",
                                 "sh", url.c_str(), nullptr };
#else
    char const *const args[] = { "sh", "-c",
                                 "command -v xdg-open >/dev/null || exit 1\n"
                                 "unset LD_LIBRARY_PATH LIBGL_DRIVERS_PATH\n"
                                 "xdg-open \"$1\" >/dev/null 2>&1 </dev/null &",
                                 "sh", url.c_str(), nullptr };
#endif
    pid_t child;
    if(posix_spawn(&child, "/bin/sh", nullptr, nullptr, const_cast<char *const *>(args), environ)) return false;
    int status = 0;
    // A host that ignores SIGCHLD reaps the shell itself; the result is then unknown.
    return waitpid(child, &status, 0) != child || status == 0;
  }
#endif
}
