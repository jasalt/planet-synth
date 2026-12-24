// CLAP wrapper around the shared engine. No ClojureNative at runtime.
// Adapted from jank-synth 91e4163. It has no map or parameters yet and plays
// the engine's test tone.
#include "planet/engine.hpp"
#include "planet/ui.hpp"
#include "planet/window.hpp"

#include <clap/clap.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace
{
  std::atomic<planet::draw_fn> const ui_code{ &planet::draw_ui };

  struct plugin
  {
    clap_plugin_t clap{};
    clap_host_t const *host{};
    planet::engine synth;
    // Main thread only.
    planet::window window{ synth, ui_code };
    uint32_t width{ 960 }, height{ 600 };
    clap_host_timer_support_t const *timers{};
    clap_id timer{ CLAP_INVALID_ID };
    clap_host_state_t const *host_state{};
    std::array<float, planet::param_count> known{}; // as last seen by the host

    plugin() { synth.voice_code = &planet::test_tone; }

    void close_window()
    {
      if(timer != CLAP_INVALID_ID) timers->unregister_timer(host, timer);
      timer = CLAP_INVALID_ID;
      window.close();
    }

    void note_off(int key)
    {
      if(key < 0) synth.all_notes_off(); // CLAP wildcard
      else synth.note_off(key);
    }

    void midi(uint8_t const *d)
    {
      switch(d[0] & 0xF0)
      {
        case 0x90: synth.note_on(d[1], d[2] / 127.0f); break; // velocity 0 is note-off
        case 0x80: synth.note_off(d[1]); break;
        case 0xB0:
          if(d[1] == 123) synth.all_notes_off();
          break;
        case 0xE0: synth.pitch_bend(float((d[2] << 7 | d[1]) - 8192) / 8192.0f); break;
        default: break;
      }
    }

    void event(clap_event_header_t const *h)
    {
      if(h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
      switch(h->type)
      {
        case CLAP_EVENT_NOTE_ON:
        {
          auto const *e = reinterpret_cast<clap_event_note_t const *>(h);
          if(e->key >= 0) synth.note_on(e->key, float(e->velocity));
          break;
        }
        case CLAP_EVENT_NOTE_OFF:
        case CLAP_EVENT_NOTE_CHOKE: note_off(reinterpret_cast<clap_event_note_t const *>(h)->key); break;
        case CLAP_EVENT_MIDI: midi(reinterpret_cast<clap_event_midi_t const *>(h)->data); break;
        default: break;
      }
    }

    // Renders between events, so they take effect on their exact sample.
    clap_process_status process(clap_process_t const *p)
    {
      if(p->audio_outputs_count < 1 || !p->audio_outputs[0].data32) return CLAP_PROCESS_ERROR;
      auto const &out = p->audio_outputs[0];
      uint32_t const n = p->frames_count, count = p->in_events ? p->in_events->size(p->in_events) : 0;
      uint32_t at = 0;
      auto render_to = [&](uint32_t end) {
        if(end > at) synth.render(out.data32[0] + at, int(end - at));
        at = std::max(at, end);
      };
      for(uint32_t i = 0; i < count; ++i)
      {
        auto const *h = p->in_events->get(p->in_events, i);
        render_to(std::min(h->time, n));
        event(h);
      }
      render_to(n);
      for(uint32_t c = 1; c < out.channel_count; ++c) std::copy_n(out.data32[0], n, out.data32[c]);
      return CLAP_PROCESS_CONTINUE;
    }
  };

  plugin &self(clap_plugin_t const *c) { return *static_cast<plugin *>(c->plugin_data); }

  char const *const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                   CLAP_PLUGIN_FEATURE_STEREO, nullptr };
  clap_plugin_descriptor_t const descriptor = {
    CLAP_VERSION_INIT, "fi.saltiolacode.planet-synth", "Planet Synth", "planet-synth", "", "", "", "0.1.0",
    "Terrain as wavetable", features,
  };

  // ---- extensions ----
  uint32_t audio_count(clap_plugin_t const *, bool input) { return input ? 0 : 1; }
  bool audio_get(clap_plugin_t const *, uint32_t index, bool input, clap_audio_port_info_t *i)
  {
    if(input || index != 0) return false;
    *i = {};
    std::snprintf(i->name, sizeof i->name, "out");
    i->flags = CLAP_AUDIO_PORT_IS_MAIN;
    i->channel_count = 2;
    i->port_type = CLAP_PORT_STEREO;
    i->in_place_pair = CLAP_INVALID_ID;
    return true;
  }
  clap_plugin_audio_ports_t const audio_ports = { audio_count, audio_get };

  uint32_t notes_count(clap_plugin_t const *, bool input) { return input ? 1 : 0; }
  bool notes_get(clap_plugin_t const *, uint32_t index, bool input, clap_note_port_info_t *i)
  {
    if(!input || index != 0) return false;
    *i = {};
    i->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    i->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf(i->name, sizeof i->name, "notes");
    return true;
  }
  clap_plugin_note_ports_t const note_ports = { notes_count, notes_get };

  // The window: X11, embedded in the host's. The host's timer drives it, so all
  // of it runs on the main thread.
  bool g_supported(clap_plugin_t const *c, char const *api, bool floating)
  {
    return self(c).timers && !floating && !std::strcmp(api, CLAP_WINDOW_API_X11);
  }
  bool g_preferred(clap_plugin_t const *, char const **api, bool *floating)
  {
    *api = CLAP_WINDOW_API_X11;
    *floating = false;
    return true;
  }
  bool g_create(clap_plugin_t const *c, char const *api, bool floating) { return g_supported(c, api, floating); }
  void g_destroy(clap_plugin_t const *c) { self(c).close_window(); }
  bool g_scale(clap_plugin_t const *, double) { return false; }
  bool g_size(clap_plugin_t const *c, uint32_t *w, uint32_t *h)
  {
    *w = self(c).width;
    *h = self(c).height;
    return true;
  }
  bool g_can_resize(clap_plugin_t const *) { return true; }
  bool g_hints(clap_plugin_t const *, clap_gui_resize_hints_t *h)
  {
    *h = { true, true, false, 0, 0 };
    return true;
  }
  bool g_adjust(clap_plugin_t const *, uint32_t *w, uint32_t *h)
  {
    *w = std::clamp(*w, 320u, 4096u);
    *h = std::clamp(*h, 200u, 4096u);
    return true;
  }
  bool g_set_size(clap_plugin_t const *c, uint32_t w, uint32_t h)
  {
    g_adjust(c, &w, &h);
    self(c).width = w;
    self(c).height = h;
    self(c).window.resize(int(w), int(h));
    return true;
  }
  bool g_parent(clap_plugin_t const *c, clap_window_t const *parent)
  {
    auto &p = self(c);
    p.close_window();
    if(!p.window.open("Planet Synth", int(p.width), int(p.height), parent->x11))
    {
      std::fprintf(stderr, "planet-synth: no window: %s\n", p.window.error());
      return false;
    }
    return p.timers->register_timer(p.host, 16, &p.timer);
  }
  bool g_transient(clap_plugin_t const *, clap_window_t const *) { return false; }
  void g_title(clap_plugin_t const *, char const *) {}
  bool g_show(clap_plugin_t const *c)
  {
    self(c).window.show();
    return self(c).window.is_open();
  }
  bool g_hide(clap_plugin_t const *c)
  {
    self(c).window.hide();
    return true;
  }
  clap_plugin_gui_t const gui = { g_supported, g_preferred, g_create, g_destroy, g_scale,
                                  g_size, g_can_resize, g_hints, g_adjust, g_set_size,
                                  g_parent, g_transient, g_title, g_show, g_hide };

  // Saved state, little-endian: "PLNT", format version, entry count, then an ID
  // and a float per parameter. IDs are permanent: never reuse or renumber one.
  struct saved_param
  {
    uint32_t id;
    planet::param index;
    float low, high;
  };
  constexpr saved_param saved_params[] = {
    { 1, planet::latitude, -16, 0 },    { 2, planet::longitude, 278, 322 }, { 3, planet::heading, 0, 360 },
    { 4, planet::width, 1, 12 },        { 5, planet::length, 0.5f, 10 },    { 6, planet::morph, 0, 1 },
    { 7, planet::tilt, -1, 1 },         { 8, planet::align, 0, 1 },         { 9, planet::attack, 0.001f, 5 },
    { 10, planet::release, 0.005f, 10 }, { 11, planet::level, 0, 1 },
  };
  static_assert(std::size(saved_params) == planet::param_count);
  struct state_header
  {
    char magic[4];
    uint32_t version, count;
  };
  struct state_entry
  {
    uint32_t id;
    float value;
  };

  std::array<float, planet::param_count> values(plugin const &p)
  {
    std::array<float, planet::param_count> v;
    for(int i = 0; i < planet::param_count; ++i) v[std::size_t(i)] = p.synth.get(i);
    return v;
  }

  // Streams may transfer less than asked for.
  bool write_all(clap_ostream_t const *s, void const *data, uint64_t size)
  {
    auto const *at = static_cast<char const *>(data);
    while(size)
    {
      int64_t const n = s->write(s, at, size);
      if(n <= 0) return false;
      at += n;
      size -= uint64_t(n);
    }
    return true;
  }
  bool read_all(clap_istream_t const *s, void *data, uint64_t size)
  {
    auto *at = static_cast<char *>(data);
    while(size)
    {
      int64_t const n = s->read(s, at, size);
      if(n <= 0) return false;
      at += n;
      size -= uint64_t(n);
    }
    return true;
  }

  bool s_save(clap_plugin_t const *c, clap_ostream_t const *s)
  {
    auto &p = self(c);
    auto const v = values(p);
    state_header const h{ { 'P', 'L', 'N', 'T' }, 1, planet::param_count };
    if(!write_all(s, &h, sizeof h)) return false;
    for(auto const &q : saved_params)
    {
      state_entry const e{ q.id, v[std::size_t(q.index)] };
      if(!write_all(s, &e, sizeof e)) return false;
    }
    p.known = v;
    return true;
  }
  // Changes nothing unless all of the state is readable. Skips unknown IDs.
  bool s_load(clap_plugin_t const *c, clap_istream_t const *s)
  {
    auto &p = self(c);
    state_header h{};
    if(!read_all(s, &h, sizeof h) || std::memcmp(h.magic, "PLNT", 4) || h.version != 1 || h.count > 1000) return false;
    auto v = values(p);
    for(uint32_t i = 0; i < h.count; ++i)
    {
      state_entry e{};
      if(!read_all(s, &e, sizeof e) || !std::isfinite(e.value)) return false;
      for(auto const &q : saved_params)
        if(q.id == e.id) v[std::size_t(q.index)] = std::clamp(e.value, q.low, q.high);
    }
    for(int i = 0; i < planet::param_count; ++i) p.synth.set(i, v[std::size_t(i)]);
    p.known = v;
    return true;
  }
  clap_plugin_state_t const state = { s_save, s_load };

  void t_tick(clap_plugin_t const *c, clap_id id)
  {
    auto &p = self(c);
    if(id != p.timer) return;
    p.window.update(0);
    // Tell the host that the project has unsaved changes.
    if(auto const v = values(p); v != p.known)
    {
      p.known = v;
      if(p.host_state) p.host_state->mark_dirty(p.host);
    }
  }
  clap_plugin_timer_support_t const timer_support = { t_tick };

  // ---- plugin ----
  bool p_init(clap_plugin_t const *c)
  {
    auto &p = self(c);
    p.timers = static_cast<clap_host_timer_support_t const *>(p.host->get_extension(p.host, CLAP_EXT_TIMER_SUPPORT));
    p.host_state = static_cast<clap_host_state_t const *>(p.host->get_extension(p.host, CLAP_EXT_STATE));
    p.known = values(p);
    return true;
  }
  void p_destroy(clap_plugin_t const *c)
  {
    self(c).close_window();
    delete &self(c);
  }
  bool p_activate(clap_plugin_t const *c, double rate, uint32_t, uint32_t)
  {
    self(c).synth.sample_rate = float(rate);
    self(c).synth.reset();
    return true;
  }
  void p_deactivate(clap_plugin_t const *) {}
  bool p_start(clap_plugin_t const *) { return true; }
  void p_stop(clap_plugin_t const *) {}
  void p_reset(clap_plugin_t const *c) { self(c).synth.reset(); }
  clap_process_status p_process(clap_plugin_t const *c, clap_process_t const *p) { return self(c).process(p); }
  void const *p_extension(clap_plugin_t const *, char const *id)
  {
    if(!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &audio_ports;
    if(!std::strcmp(id, CLAP_EXT_NOTE_PORTS)) return &note_ports;
    if(!std::strcmp(id, CLAP_EXT_GUI)) return &gui;
    if(!std::strcmp(id, CLAP_EXT_TIMER_SUPPORT)) return &timer_support;
    if(!std::strcmp(id, CLAP_EXT_STATE)) return &state;
    return nullptr;
  }
  void p_main_thread(clap_plugin_t const *) {}

  // ---- factory and entry ----
  uint32_t f_count(clap_plugin_factory_t const *) { return 1; }
  clap_plugin_descriptor_t const *f_descriptor(clap_plugin_factory_t const *, uint32_t i)
  {
    return i == 0 ? &descriptor : nullptr;
  }
  clap_plugin_t const *f_create(clap_plugin_factory_t const *, clap_host_t const *host, char const *id)
  {
    if(std::strcmp(id, descriptor.id)) return nullptr;
    auto *p = new plugin;
    p->host = host;
    p->clap = { &descriptor, p, p_init, p_destroy, p_activate, p_deactivate, p_start,
                p_stop, p_reset, p_process, p_extension, p_main_thread };
    return &p->clap;
  }
  clap_plugin_factory_t const factory = { f_count, f_descriptor, f_create };

  bool e_init(char const *) { return true; }
  void e_deinit() {}
  void const *e_factory(char const *id)
  {
    return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &factory;
  }
}

extern "C" CLAP_EXPORT clap_plugin_entry_t const clap_entry = { CLAP_VERSION_INIT, e_init, e_deinit, e_factory };
