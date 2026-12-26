// What the shared code needs from a browser. See web.cpp.
#pragma once

#include <string>
#include <vector>

namespace planet::web
{
  // Waits for the reply, so not on the main thread. Empty if it failed or is
  // larger than `limit`.
  std::vector<unsigned char> get(std::string const &url, int limit);
  // In a new tab. Main thread only, like download.
  bool open_url(std::string const &url);
  void download(std::string const &name, std::string const &bytes);
}
