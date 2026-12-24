#pragma once
#include "host/live.hpp"
#include "planet/engine_checks.hpp"
#include "planet/flight.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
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

  inline int clap_checks(char const *path)
  {
    result check;
    auto const bytes = contents(path);
    std::vector<float> got(bytes.size() / 4), want;
    std::memcpy(got.data(), bytes.data(), got.size() * 4);
    auto const e = std::make_unique<engine>();
    e->reset();
    std::vector<std::int16_t> half;
    map const m = halve(live::world(), half);
    auto const f = std::make_unique<flight>(*e);
    f->start(m);
    auto play = [&](int n) { std::vector<float> x(n); f->render(x.data(), n); want.insert(want.end(), x.begin(), x.end()); };
    play(100); e->note_on(57, 0.8f);
    play(900); e->note_on(64, 100 / 127.0f);
    play(3096); e->pitch_bend(0.5f);
    play(4096); e->note_off(57);
    play(1000); e->all_notes_off();
    play(7192);
    check(got.size() == want.size(), "plugin rendered every sample", double(got.size()));
    if(got.size() != want.size()) return check.failed;
    float d = 0;
    for(std::size_t i = 0; i < want.size(); ++i) d = std::max(d, std::fabs(got[i] - want[i]));
    check(d < 1e-6f, "plugin matches the engine", d);
    check(peak(got) > 0.03f, "plugin is audible", peak(got));
    check(peak({ got.begin(), got.begin() + 100 }) == 0, "note starts on its sample");
    return check.failed;
  }
}
