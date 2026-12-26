// The Mars map for download. Each sample is stored as its difference from a
// guess (left + above - above left), all high bytes before all low bytes. That
// is no smaller by itself, but gzips to 7 MB instead of 12.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace planet
{
  namespace packing
  {
    // Wraps around, so that every difference fits in 16 bits.
    inline std::uint16_t guess(std::int16_t const *at, int r, int c, int cols)
    {
      std::uint16_t const left = c ? at[-1] : 0, above = r ? at[-cols] : 0, corner = r && c ? at[-cols - 1] : 0;
      return std::uint16_t(left + above - corner);
    }
  }

  inline std::vector<unsigned char> pack(std::int16_t const *data, int rows, int cols)
  {
    std::size_t const n = std::size_t(rows) * cols;
    std::vector<unsigned char> out(2 * n);
    for(std::size_t i = 0; i < n; ++i)
    {
      auto const d = std::uint16_t(data[i] - packing::guess(data + i, int(i / cols), int(i % cols), cols));
      out[i] = d >> 8;
      out[n + i] = d & 255;
    }
    return out;
  }

  // False if the size is wrong.
  inline bool unpack(unsigned char const *in, std::size_t size, int rows, int cols, std::vector<std::int16_t> &out)
  {
    std::size_t const n = std::size_t(rows) * cols;
    if(size != 2 * n) return false;
    out.resize(n);
    std::size_t i = 0;
    for(int r = 0; r < rows; ++r)
      for(int c = 0; c < cols; ++c, ++i)
        out[i] = std::int16_t(std::uint16_t((in[i] << 8 | in[n + i]) + packing::guess(out.data() + i, r, c, cols)));
    return true;
  }
}
