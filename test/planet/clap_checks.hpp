#pragma once
#include "planet/engine_checks.hpp"
#include <cstring>
#include <fstream>
#include <iterator>

namespace planet::test
{
  // Plays the notes of clap_test.jank's script straight on the engine and
  // compares with the plugin's output in `path`.
  inline int clap_checks(char const *path)
  {
    result check;
    std::ifstream f(path, std::ios::binary);
    std::vector<char> const bytes((std::istreambuf_iterator<char>(f)), {});
    std::vector<float> got(bytes.size() / 4), want;
    std::memcpy(got.data(), bytes.data(), got.size() * 4);
    auto const e = std::make_unique<engine>();
    e->voice_code = &test_tone;
    e->reset();
    auto play = [&](int n) { auto const x = run(*e, n); want.insert(want.end(), x.begin(), x.end()); };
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
    check(peak(got) > 0.1f, "plugin is audible", peak(got));
    check(peak({ got.begin(), got.begin() + 100 }) == 0, "note starts on its sample");
    return check.failed;
  }
}
