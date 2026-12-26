// Build tool, run in Node: halves the downloaded map like the plugin's
// (clap/halve_map.cpp) and packs it.
//   node pack-map.js maps/mars-vm-128.i16 out
#include "planet/map.hpp"
#include "web/packed_map.hpp"

#include <cstdio>

int main(int argc, char **argv)
{
  std::vector<std::int16_t> full(std::size_t(planet::mars_rows) * planet::mars_cols), half, check;
  std::FILE *in = argc == 3 ? std::fopen(argv[1], "rb") : nullptr;
  if(!in || std::fread(full.data(), 2, full.size(), in) != full.size())
  {
    std::fprintf(stderr, "pack-map: can't read the map; run scripts/fetch-map\n");
    return 1;
  }
  std::fclose(in);
  auto const m = planet::halve(planet::mars(full.data()), half);
  auto const packed = planet::pack(half.data(), m.rows, m.cols);
  if(!planet::unpack(packed.data(), packed.size(), m.rows, m.cols, check) || check != half)
  {
    std::fprintf(stderr, "pack-map: the packed map differs\n");
    return 1;
  }
  std::FILE *out = std::fopen(argv[2], "wb");
  if(!out || std::fwrite(packed.data(), 1, packed.size(), out) != packed.size() || std::fclose(out))
  {
    std::fprintf(stderr, "pack-map: can't write %s\n", argv[2]);
    return 1;
  }
  return 0;
}
