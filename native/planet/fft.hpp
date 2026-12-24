// Radix-2 complex FFT for power-of-two sizes. Tables are built once in the
// constructor; transforms do not allocate.
#pragma once

#include <cmath>
#include <complex>
#include <utility>
#include <vector>

namespace planet
{
  struct fft
  {
    using cplx = std::complex<float>;
    int n;
    std::vector<cplx> twiddle;
    std::vector<int> reversed;

    explicit fft(int size) : n(size), twiddle(size / 2), reversed(size)
    {
      for(int i = 0; i < n / 2; ++i) twiddle[i] = cplx(std::polar(1.0, -2.0 * M_PI * i / n));
      for(int i = 1, j = 0; i < n; ++i)
      {
        int bit = n >> 1;
        for(; j & bit; bit >>= 1) j ^= bit;
        reversed[i] = j ^= bit;
      }
    }

    // In place, unscaled. inverse(forward(x)) is n * x.
    void forward(cplx *x) const { run(x, 1); }
    void inverse(cplx *x) const { run(x, -1); }

  private:
    void run(cplx *x, float sign) const
    {
      for(int i = 0; i < n; ++i)
        if(i < reversed[i]) std::swap(x[i], x[reversed[i]]);
      for(int half = 1; half < n; half *= 2)
      {
        int const stride = n / (2 * half);
        for(int i = 0; i < n; i += 2 * half)
          for(int k = 0; k < half; ++k)
          {
            // Written out: std::complex multiplication checks for NaN.
            float const wr = twiddle[k * stride].real(), wi = sign * twiddle[k * stride].imag();
            cplx const a = x[i + k], b = x[i + k + half];
            cplx const t(b.real() * wr - b.imag() * wi, b.real() * wi + b.imag() * wr);
            x[i + k] = a + t;
            x[i + k + half] = a - t;
          }
      }
    }
  };
}
