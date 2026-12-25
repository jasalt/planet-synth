#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>

namespace planet {
  // Whether the command in PLANET_CHECK_CPP (scripts/check-cpp) accepts this
  // code. True without one. popen doesn't copy this process, as fork would:
  // that stalls the audio thread.
  inline bool syntax_ok(std::string const &code) {
    char const *command = std::getenv("PLANET_CHECK_CPP");
    if(!command) return true;
    FILE *p = popen(command, "w");
    if(!p) return false;
    std::fwrite(code.data(), 1, code.size(), p);
    return pclose(p) == 0;
  }
}
