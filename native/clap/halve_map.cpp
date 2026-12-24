// Build tool: writes the plugin's map, half the resolution of the downloaded one.
//   halve-map maps/mars-vm-128.i16 out.i16
#include "planet/map.hpp"

#include <cstdio>

int main(int argc, char **argv)
{
  std::vector<std::int16_t> full(std::size_t(planet::mars_rows) * planet::mars_cols), half;
  std::FILE *in = argc == 3 ? std::fopen(argv[1], "rb") : nullptr;
  if(!in || std::fread(full.data(), 2, full.size(), in) != full.size())
  {
    std::fprintf(stderr, "halve-map: can't read the map; run scripts/fetch-map\n");
    return 1;
  }
  std::fclose(in);
  planet::halve(planet::mars(full.data()), half);
  std::FILE *out = std::fopen(argv[2], "wb");
  if(!out || std::fwrite(half.data(), 2, half.size(), out) != half.size() || std::fclose(out))
  {
    std::fprintf(stderr, "halve-map: can't write %s\n", argv[2]);
    return 1;
  }
  return 0;
}
