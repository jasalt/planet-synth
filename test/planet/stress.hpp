// Listens to the live synth for clicks and sends silence to the audio device.
#pragma once
#include "host/audio.hpp"
#include "host/live.hpp"
#include <cmath>

namespace planet::stress
{
  // Jumps stand out in the fourth difference, which nearly removes the smooth
  // part of the sound. A click is a short window whose largest value is far
  // above that of the windows around it.
  constexpr int window = 128, span = 17;
  constexpr float limit = 3;
  inline float d[4]{}, peaks[span]{}, now{ 0 }, jump{ 0 };
  inline int filled{ 0 };
  inline std::atomic<float> worst{ 0 }, loudest{ 0 }, inject{ 0 };
  inline std::atomic<long> clicks{ 0 }, windows{ 0 }, bad{ 0 }, silent{ 0 };

  inline void source(float *out, int n)
  {
    live::source(out, n);
    // To test the test: a jump that fades out over about 5 ms.
    if(float const x = inject.exchange(0); x != 0) jump = x;
    for(int i = 0; i < n; ++i)
    {
      float v = out[i] + jump;
      jump *= 0.995f;
      out[i] = 0;
      if(!std::isfinite(v)) { ++bad; v = 0; }
      loudest = std::max(loudest.load(), std::fabs(v));
      for(float &last : d)
      {
        float const x = v - last;
        last = v;
        v = x;
      }
      now = std::max(now, std::fabs(v));
      if(++filled < window) continue;
      for(int k = 0; k + 1 < span; ++k) peaks[k] = peaks[k + 1];
      peaks[span - 1] = now;
      now = 0;
      filled = 0;
      if(++windows < 400) continue; // the attacks
      constexpr int mid = span / 2;
      float around = 0;
      for(int k = 0; k < span; ++k)
        if(std::abs(k - mid) > 1) around = std::max(around, peaks[k]); // a click can touch two windows
      if(around < 1e-6f) { ++silent; continue; }
      float const r = peaks[mid] / around;
      worst = std::max(worst.load(), r);
      if(r > limit && peaks[mid] >= peaks[mid - 1] && peaks[mid] > peaks[mid + 1]) ++clicks;
    }
  }
  inline void attach() { audio::set_source(&source); }
}
