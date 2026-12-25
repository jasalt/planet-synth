// Turns a strip of terrain into a bank of band-limited wavetables.
//
// The strip is centred on latitude/longitude. Heading is clockwise from north.
// Each row runs left to right across the heading and is one waveform cycle;
// rows go from the rear edge (Morph 0) to the front (Morph 1). Distances are
// plain map degrees.
#pragma once

#include "planet/fft.hpp"
#include "planet/map.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace planet
{
  // Saved with projects. Raise it when the same settings start to sound
  // different.
  constexpr std::uint32_t scanner_version = 1;

  constexpr int rows = 64;
  constexpr int points = 2048;
  // Octave o keeps harmonics up to top_harmonic >> o.
  constexpr int octaves = 10;
  constexpr int top_harmonic = points / 4; // leaves room for interpolation

  enum class alignment { off, fundamental, best_match };
  enum class gain_mode { per_row, per_bank };

  struct strip
  {
    double latitude{ -9.5 }, longitude{ 289 }, heading{ 90 }, width{ 8 }, length{ 4 };
    float tilt{ 0 }; // -1 dark .. 1 bright, up to 6 dB per octave
    alignment align{ alignment::off };
    gain_mode gain{ gain_mode::per_row };
    bool operator==(strip const &) const = default;
  };

  struct bank
  {
    std::vector<float> data; // octaves x rows x points
    strip from;
    std::vector<float> heights; // rows x points, metres, as scanned
    bank() : data(std::size_t(octaves) * rows * points), heights(std::size_t(rows) * points) {}
    float *cycle(int octave, int row) { return data.data() + (std::size_t(octave) * rows + row) * points; }
    float const *cycle(int octave, int row) const { return const_cast<bank *>(this)->cycle(octave, row); }
  };

  // Where point x (0..1, left to right) of position y (0..1, rear to front) is.
  inline void locate(strip const &s, double x, double y, double &lat, double &lon)
  {
    double const h = s.heading * M_PI / 180, right = (x - 0.5) * s.width, ahead = (y - 0.5) * s.length;
    lat = s.latitude + ahead * std::cos(h) - right * std::sin(h);
    lon = s.longitude + ahead * std::sin(h) + right * std::cos(h);
  }

  // Owns the working memory, so one scanner per thread. Nothing here allocates
  // after construction. Live code can call the stages of scan() in another
  // order; read comes first and write last.
  class scanner
  {
  public:
    using cplx = std::complex<float>;

    void scan(map const &m, strip const &s, bank &out)
    {
      read(m, s, out);
      align(s.align);
      tilt(s.tilt);
      level(s.gain, out);
      write(out);
    }

    static constexpr int harmonics = top_harmonic + 1; // index 0 is unused (DC)

    // The spectrum of row r, for harmonics 1 to harmonics - 1.
    cplx *row(int r) { return spectra.data() + std::size_t(r) * harmonics; }

    void read(map const &m, strip const &s, bank &out)
    {
      out.from = s;
      for(int r = 0; r < rows; ++r) read_row(m, s, r, out);
    }
    void align(alignment a)
    {
      if(a == alignment::fundamental) align_fundamental();
      if(a == alignment::best_match) align_best_match();
    }
    void tilt(float amount)
    {
      if(amount == 0) return;
      for(int k = 1; k < harmonics; ++k)
      {
        float const g = std::pow(float(k), std::clamp(amount, -1.0f, 1.0f));
        for(int r = 0; r < rows; ++r) row(r)[k] *= g;
      }
    }
    void level(gain_mode mode, bank &out)
    {
      for(int r = 0; r < rows; r += 2) synthesise(out, 0, r); // to measure peaks
      normalise(mode, out);
    }
    void write(bank &out)
    {
      for(int o = 0; o < octaves; ++o)
        for(int r = 0; r < rows; r += 2) synthesise(out, o, r);
    }

  private:

    fft big{ points };
    std::vector<cplx> spectra = std::vector<cplx>(std::size_t(rows) * harmonics);
    std::vector<cplx> work = std::vector<cplx>(points);

    // Heights, minus the slope between the two ends and the mean, to spectrum.
    void read_row(map const &m, strip const &s, int r, bank &out)
    {
      float *h = out.heights.data() + std::size_t(r) * points;
      double const y = r / double(rows - 1);
      double lat0, lon0, lat1, lon1;
      locate(s, 0, y, lat0, lon0);
      locate(s, 1, y, lat1, lon1);
      double const dlat = (lat1 - lat0) / points, dlon = (lon1 - lon0) / points;
      double sum = 0;
      for(int i = 0; i < points; ++i) h[i] = m.at(lat0 + dlat * i, lon0 + dlon * i);
      float const slope = (m.at(lat1, lon1) - h[0]) / points;
      for(int i = 0; i < points; ++i) sum += h[i] - slope * i;
      float const mean = float(sum / points);
      for(int i = 0; i < points; ++i) work[i] = h[i] - slope * i - mean;
      big.forward(work.data());
      for(int k = 0; k < harmonics; ++k) row(r)[k] = work[k] * (2.0f / points);
      row(r)[0] = 0;
    }

    // Move a row later by `turns` of a cycle.
    void shift(int r, double turns)
    {
      for(int k = 1; k < harmonics; ++k) row(r)[k] *= cplx(std::polar(1.0, -2 * M_PI * std::fmod(turns * k, 1.0)));
    }

    void align_fundamental()
    {
      for(int r = 0; r < rows; ++r)
        if(std::abs(row(r)[1]) > 0) shift(r, std::arg(row(r)[1]) / (2 * M_PI) + 0.25); // start as a sine
    }

    // Shift each row to correlate best with the one before it.
    void align_best_match()
    {
      for(int r = 1; r < rows; ++r)
      {
        std::fill(work.begin(), work.end(), cplx{});
        cplx const *a = row(r - 1), *b = row(r);
        for(int k = 1; k < harmonics; ++k) work[k] = a[k] * std::conj(b[k]);
        big.inverse(work.data());
        auto const best = std::max_element(work.begin(), work.end(),
                                           [](cplx x, cplx y) { return x.real() < y.real(); });
        // Refine to a fraction of a sample: rounding would add up over the rows.
        int const i = int(best - work.begin());
        double const l = work[(i + points - 1) % points].real(), m = best->real();
        double const n = work[(i + 1) % points].real(), curve = l - 2 * m + n;
        shift(r, (i + (curve < 0 ? 0.5 * (l - n) / curve : 0.0)) / points);
      }
    }

    // Bring RMS to target, but keep peaks below 1 and amplify metres by at most
    // max_gain, so flat plains stay quieter than relief.
    void normalise(gain_mode mode, bank const &out)
    {
      constexpr float target = 0.25f, max_peak = 0.9f;
      constexpr float max_gain = target / 60.0f; // full level from 60 m RMS
      float g[rows], lowest = max_gain;
      for(int r = 0; r < rows; ++r)
      {
        float const *x = out.cycle(0, r);
        double e = 0;
        float peak = 0;
        for(int i = 0; i < points; ++i)
        {
          e += double(x[i]) * x[i];
          peak = std::max(peak, std::fabs(x[i]));
        }
        float const rms = float(std::sqrt(e / points));
        g[r] = rms > 0 ? std::min({ max_gain, target / rms, max_peak / peak }) : max_gain;
        lowest = std::min(lowest, g[r]);
      }
      for(int r = 0; r < rows; ++r)
        for(int k = 1; k < harmonics; ++k) row(r)[k] *= mode == gain_mode::per_row ? g[r] : lowest;
    }

    // Two real rows per inverse transform, as real and imaginary parts.
    void synthesise(bank &out, int octave, int r)
    {
      int const top = std::max(1, top_harmonic >> octave);
      std::fill(work.begin(), work.end(), cplx{});
      cplx const *a = row(r), *b = row(r + 1), i{ 0, 1 };
      for(int k = 1; k <= top; ++k)
      {
        work[k] = (a[k] + i * b[k]) * 0.5f;
        work[points - k] = (std::conj(a[k]) + i * std::conj(b[k])) * 0.5f;
      }
      big.inverse(work.data());
      float *x = out.cycle(octave, r), *y = out.cycle(octave, r + 1);
      for(int j = 0; j < points; ++j) { x[j] = work[j].real(); y[j] = work[j].imag(); }
    }
  };
}
