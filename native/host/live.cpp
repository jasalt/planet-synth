// See live.hpp.
#include "host/live.hpp"

#include "host/audio.hpp"
#include "host/midi.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace planet::live
{
  namespace
  {
    engine the_engine;
    std::vector<std::int16_t> samples;
    map the_map;
    std::string last_error;

    void source(float *out, int n)
    {
      the_engine.sample_rate = float(audio::sample_rate());
      for(midi::event e; midi::take(e);)
      {
        if(e.kind == midi::note_on) the_engine.note_on(e.a, float(e.b) / 127.0f);
        else if(e.kind == midi::note_off) the_engine.note_off(e.a);
        else if(e.kind == midi::pitch_bend) the_engine.pitch_bend(float(e.a) / 8192.0f);
        else if(e.kind == midi::cc && e.a == 123) the_engine.all_notes_off();
      }
      the_engine.render(out, n);
    }
  }

  engine &synth() { return the_engine; }
  map const &world() { return the_map; }
  char const *error() { return last_error.c_str(); }
  void attach() { audio::set_source(&source); }

  bool load_map(char const *path)
  {
    if(the_map) return true;
    std::FILE *f = std::fopen(path, "rb");
    if(!f)
    {
      last_error = std::string("can't open ") + path + "; run scripts/fetch-map";
      return false;
    }
    samples.resize(std::size_t(mars_rows) * mars_cols);
    std::size_t const got = std::fread(samples.data(), 2, samples.size(), f);
    bool const more = std::fgetc(f) != EOF;
    std::fclose(f);
    if(got != samples.size() || more)
    {
      last_error = std::string(path) + " has the wrong size; run scripts/fetch-map --force";
      return false;
    }
    the_map = mars(samples.data());
    return true;
  }
}
