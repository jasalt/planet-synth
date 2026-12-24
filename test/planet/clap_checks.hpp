#pragma once
#include "host/live.hpp"
#include "planet/engine_checks.hpp"
#include "planet/flight.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>

namespace planet::test
{
  // Plays the notes of clap_test.jank's script straight on the engine and
  // compares with the plugin's output in `path`.
  inline std::vector<char> contents(char const *path)
  {
    std::ifstream f(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(f), {} };
  }

  // The plugin file holds the standalone's map at half its resolution.
  inline int clap_map_checks(char const *plugin)
  {
    result check;
    std::vector<std::int16_t> half;
    map const m = halve(live::world(), half), same = mars_half(half.data());
    check(m.rows == same.rows && m.cols == same.cols && m.north == same.north && m.west == same.west
            && m.per_degree == same.per_degree, "map geometry");
    auto const file = contents(plugin);
    auto const *data = reinterpret_cast<char const *>(half.data());
    std::string_view const all(file.data(), file.size()), wanted(data, half.size() * 2);
    // Find a varied part first, as a search for all of it could be slow.
    std::size_t const part = wanted.size() / 2;
    std::size_t const at = all.find(wanted.substr(part, 256));
    check(at != all.npos && at >= part && all.substr(at - part, wanted.size()) == wanted, "same elevations");
    return check.failed;
  }

  // Plays a clap-host script straight on the shared engine and flight, as the
  // standalone does, with the plugin's map. Every render waits for its tables.
  inline std::vector<float> play_script(char const *path, float rate)
  {
    std::vector<std::int16_t> half;
    map const m = halve(live::world(), half);
    std::unique_ptr<engine> e;
    std::unique_ptr<flight> f;
    auto create = [&](float const *values) {
      f.reset();
      e = std::make_unique<engine>();
      e->sample_rate = rate;
      if(values) for(int i = 0; i < param_count; ++i) e->set(i, values[i]);
      e->reset();
      f = std::make_unique<flight>(*e);
      f->offline = true;
      f->start(m);
    };
    create(nullptr);
    struct action { int time; std::function<void()> run; };
    std::vector<action> pending;
    std::vector<float> out;
    std::ifstream script(path);
    for(std::string line, cmd; std::getline(script, line);)
    {
      std::istringstream in(line);
      int n = 0;
      in >> cmd >> n;
      if(cmd == "on") { int key; float v; in >> key >> v; pending.push_back({ n, [&, key, v] { e->note_on(key, v); } }); }
      if(cmd == "off") { int key; in >> key; pending.push_back({ n, [&, key] { key < 0 ? e->all_notes_off() : e->note_off(key); } }); }
      if(cmd == "midi")
      {
        int a, b, c;
        in >> a >> b >> c;
        if(a == 144) pending.push_back({ n, [&, b, c] { e->note_on(b, float(c) / 127.0f); } });
        if(a == 224) pending.push_back({ n, [&, b, c] { e->pitch_bend(float((c << 7 | b) - 8192) / 8192.0f); } });
      }
      if(cmd == "param")
      {
        unsigned id;
        double x;
        in >> id >> x;
        for(int i = 0; i < param_count; ++i)
          if(param_table[i].id == id)
          {
            float const v = float(param_table[i].shape == scale::log ? knob_value(param_table[i], x) : x);
            pending.push_back({ n, [&, i, v] { e->set(i, v); } });
          }
      }
      if(cmd == "reload")
      {
        float now[param_count];
        for(int i = 0; i < param_count; ++i) now[i] = e->get(i);
        create(now);
      }
      if(cmd == "render")
      {
        std::size_t const from = out.size();
        out.resize(from + n);
        int at = 0;
        std::stable_sort(pending.begin(), pending.end(), [](action const &a, action const &b) { return a.time < b.time; });
        for(auto const &p : pending)
        {
          f->render(out.data() + from + at, p.time - at);
          at = p.time;
          p.run();
        }
        f->render(out.data() + from + at, n - at);
        pending.clear();
      }
    }
    return out;
  }

  // The plugin's output in `path` is what the engine plays for `script`.
  inline int clap_checks(char const *script, char const *path, double rate)
  {
    result check;
    auto const bytes = contents(path);
    std::vector<float> got(bytes.size() / 4), want = play_script(script, float(rate));
    std::memcpy(got.data(), bytes.data(), got.size() * 4);
    check(got.size() == want.size() && got.size() > 100, "plugin rendered every sample", double(got.size()));
    if(check.failed) return check.failed;
    float d = 0;
    for(std::size_t i = 0; i < want.size(); ++i) d = std::max(d, std::fabs(got[i] - want[i]));
    check(d < 1e-5f, "plugin matches the engine", d);
    check(peak(got) > 0.03f, "plugin is audible", peak(got));
    check(peak({ got.begin(), got.begin() + 100 }) == 0, "note starts on its sample");
    return check.failed;
  }

  inline bool same_output(char const *a, char const *b) { return contents(a) == contents(b); }
}
