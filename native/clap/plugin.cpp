// CLAP wrapper around the shared engine. No ClojureNative at runtime.
// Adapted from jank-synth 91e4163.
#define PLANET_PLUGIN // for planet/about.hpp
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

extern "C" std::int16_t const planet_map_data[]; // map_data.S

#ifdef _WIN32
  #include "planet/win.hpp"
#elif defined(__APPLE__)
namespace planet // window_mac.mm
{
  void *start_timer(void (*f)(void *), void *user);
  void stop_timer(void *timer);
}
#endif

namespace
{
  std::atomic<planet::draw_fn> const ui_code{ &planet::draw_ui };

  // Edits on their way from the window (main thread) to the host, which takes
  // them in process() or flush().
  class edit_queue
  {
  public:
    void push(planet::edit e)
    {
      unsigned const w = written.load(std::memory_order_relaxed), used = w - taken.load(std::memory_order_acquire);
      // Values may be skipped if the host never asks; begin and end have a reserve.
      if(used >= (e.what == planet::edit::value ? size - 64 : size)) return;
      ring[w % size] = e;
      written.store(w + 1, std::memory_order_release);
    }
    planet::edit const *front() const
    {
      unsigned const t = taken.load(std::memory_order_relaxed);
      return t == written.load(std::memory_order_acquire) ? nullptr : &ring[t % size];
    }
    void pop() { taken.fetch_add(1, std::memory_order_release); }

  private:
    static constexpr unsigned size = 1024;
    planet::edit ring[size]{};
    std::atomic<unsigned> written{ 0 }, taken{ 0 };
  };

  struct plugin
  {
    clap_plugin_t clap{};
    clap_host_t const *host{};
    planet::engine synth;
    planet::flight flying{ synth }; // runs while the plugin is active
    // Main thread only.
    planet::map const world{ planet::mars_half(planet_map_data) };
    planet::model shown{ flying, world };
    planet::window window{ shown, ui_code };
    uint32_t width{ 960 }, height{ 600 };
    clap_host_timer_support_t const *timers{};
    clap_id timer{ CLAP_INVALID_ID };
    void *own_timer{}; // macOS and Windows, for hosts without timer support
    bool scaled{ false }; // Windows: the host has set the scale
    clap_host_params_t const *host_params{};
    edit_queue edits;
    clap_host_state_t const *host_state{};
    unsigned seen_revision{};
    void dirty() { if(host_state) host_state->mark_dirty(host); }

    plugin()
    {
      shown.user = this;
      shown.dirty = [](void *user) { static_cast<plugin *>(user)->dirty(); };
      shown.report = [](void *user, planet::edit e) {
        auto &p = *static_cast<plugin *>(user);
        p.edits.push(e);
        if(p.host_params) p.host_params->request_flush(p.host);
      };
    }

    void send_edits(clap_output_events_t const *out)
    {
      if(!out) return;
      while(planet::edit const *e = edits.front())
      {
        clap_id const id = planet::param_table[e->param].id;
        bool sent;
        if(e->what == planet::edit::value)
        {
          clap_event_param_value_t const v{ { sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 },
                                            id, nullptr, -1, -1, -1, -1, to_host(e->param, e->x) };
          sent = out->try_push(out, &v.header);
        }
        else
        {
          uint16_t const type = e->what == planet::edit::begin ? CLAP_EVENT_PARAM_GESTURE_BEGIN : CLAP_EVENT_PARAM_GESTURE_END;
          clap_event_param_gesture_t const g{ { sizeof g, 0, CLAP_CORE_EVENT_SPACE_ID, type, 0 }, id };
          sent = out->try_push(out, &g.header);
        }
        if(!sent) return; // try again next time
        edits.pop();
      }
    }

    // Hosts know parameters by their permanent IDs. -1 if there is none.
    static int index_of(clap_id id)
    {
      for(int i = 0; i < planet::param_count; ++i)
        if(planet::param_table[i].id == id) return i;
      return -1;
    }
    // The host's value of a parameter is its real value, or the knob position
    // for logarithmic ones, so that short times and small widths are easy to
    // set and automate.
    static double to_host(int i, double v)
    {
      auto const &p = planet::param_table[i];
      return p.shape == planet::scale::log ? planet::knob_position(p, v) : v;
    }
    static double from_host(int i, double x)
    {
      auto const &p = planet::param_table[i];
      return p.shape == planet::scale::log ? planet::knob_value(p, x) : x;
    }
    void set(int i, double x)
    {
      if(i >= 0 && std::isfinite(x)) synth.set(i, float(from_host(i, x)));
    }

    void close_window()
    {
      if(timer != CLAP_INVALID_ID) timers->unregister_timer(host, timer);
      timer = CLAP_INVALID_ID;
#ifndef __linux__
      if(own_timer) planet::stop_timer(own_timer);
      own_timer = nullptr;
#endif
      window.close();
      shown.end_all();
    }

    // Windows only; sizes are in pixels there.
    void rescale(double to)
    {
      width = uint32_t(std::lround(width * to / window.scale));
      height = uint32_t(std::lround(height * to / window.scale));
      window.scale = to;
    }

    void tick()
    {
      window.update(0);
      if(flying.earth_mode && seen_revision != flying.tiles.revision)
      {
        seen_revision = flying.tiles.revision;
        dirty();
      }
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
        case CLAP_EVENT_PARAM_VALUE:
        {
          auto const *e = reinterpret_cast<clap_event_param_value_t const *>(h);
          set(index_of(e->param_id), e->value);
          break;
        }
        case CLAP_EVENT_MIDI: midi(reinterpret_cast<clap_event_midi_t const *>(h)->data); break;
        default: break;
      }
    }

    // Renders between events, so they take effect on their exact sample.
    clap_process_status process(clap_process_t const *p)
    {
      if(p->audio_outputs_count < 1 || !p->audio_outputs[0].data32) return CLAP_PROCESS_ERROR;
      send_edits(p->out_events);
      auto const &out = p->audio_outputs[0];
      uint32_t const n = p->frames_count, count = p->in_events ? p->in_events->size(p->in_events) : 0;
      uint32_t at = 0;
      auto render_to = [&](uint32_t end) {
        if(end > at) flying.render(out.data32[0] + at, int(end - at));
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
    CLAP_VERSION_INIT, "fi.saltiolacode.planet-synth", "Planet Synth", "planet-synth", "", "", "", planet::version,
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

#ifdef __APPLE__
  constexpr char const *window_api = CLAP_WINDOW_API_COCOA;
  std::uintptr_t handle_of(clap_window_t const *w) { return reinterpret_cast<std::uintptr_t>(w->cocoa); }
#elif defined(_WIN32)
  constexpr char const *window_api = CLAP_WINDOW_API_WIN32;
  std::uintptr_t handle_of(clap_window_t const *w) { return reinterpret_cast<std::uintptr_t>(w->win32); }
#else
  constexpr char const *window_api = CLAP_WINDOW_API_X11;
  std::uintptr_t handle_of(clap_window_t const *w) { return w->x11; }
#endif

  // The window: X11, Cocoa or Win32, embedded in the host's. The host's timer drives it, so all
  // of it runs on the main thread.
  bool g_supported([[maybe_unused]] clap_plugin_t const *c, char const *api, bool floating)
  {
#ifdef __linux__
    if(!self(c).timers) return false;
#endif
    return !floating && !std::strcmp(api, window_api);
  }
  bool g_preferred(clap_plugin_t const *, char const **api, bool *floating)
  {
    *api = window_api;
    *floating = false;
    return true;
  }
  bool g_create(clap_plugin_t const *c, char const *api, bool floating)
  {
#ifdef _WIN32
    if(!self(c).scaled) self(c).rescale(planet::win::system_scale());
#endif
    return g_supported(c, api, floating);
  }
  void g_destroy(clap_plugin_t const *c) { self(c).close_window(); }
#ifdef _WIN32
  bool g_scale(clap_plugin_t const *c, double scale)
  {
    if(!(scale >= 0.5 && scale <= 8)) return false;
    self(c).rescale(scale);
    self(c).scaled = true;
    return true;
  }
#else
  bool g_scale(clap_plugin_t const *, double) { return false; }
#endif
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
  bool g_adjust([[maybe_unused]] clap_plugin_t const *c, uint32_t *w, uint32_t *h)
  {
#ifdef _WIN32
    double const scale = self(c).window.scale;
#else
    double const scale = 1;
#endif
    *w = std::clamp(*w, uint32_t(800 * scale), uint32_t(4096 * scale));
    *h = std::clamp(*h, uint32_t(480 * scale), uint32_t(4096 * scale));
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
    if(!p.window.open("Planet Synth", int(p.width), int(p.height), handle_of(parent)))
    {
      std::fprintf(stderr, "planet-synth: no window: %s\n", p.window.error());
      return false;
    }
#ifndef __linux__
    if(!p.timers || !p.timers->register_timer(p.host, 16, &p.timer))
    {
      p.timer = CLAP_INVALID_ID;
      p.own_timer = planet::start_timer([](void *x) { static_cast<plugin *>(x)->tick(); }, &p);
    }
    return p.timer != CLAP_INVALID_ID || p.own_timer;
#else
    return p.timers->register_timer(p.host, 16, &p.timer);
#endif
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

  // ---- parameters ----
  uint32_t v_count(clap_plugin_t const *) { return planet::param_count; }
  bool v_info(clap_plugin_t const *, uint32_t index, clap_param_info_t *out)
  {
    if(index >= planet::param_count) return false;
    auto const &p = planet::param_table[index];
    *out = {};
    out->id = p.id;
    out->flags = CLAP_PARAM_IS_AUTOMATABLE;
    if(p.shape == planet::scale::wrap) out->flags |= CLAP_PARAM_IS_PERIODIC;
    if(p.shape == planet::scale::steps) out->flags |= CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;
    std::snprintf(out->name, sizeof out->name, "%s", p.name);
    std::snprintf(out->module, sizeof out->module, "%s", p.group);
    out->min_value = plugin::to_host(int(index), p.low);
    out->max_value = plugin::to_host(int(index), p.high);
    out->default_value = plugin::to_host(int(index), p.initial);
    return true;
  }
  bool v_value(clap_plugin_t const *c, clap_id id, double *out)
  {
    int const i = plugin::index_of(id);
    if(i < 0) return false;
    *out = plugin::to_host(i, self(c).synth.get(i));
    return true;
  }
  bool v_to_text(clap_plugin_t const *, clap_id id, double x, char *out, uint32_t size)
  {
    int const i = plugin::index_of(id);
    if(i < 0 || !std::isfinite(x) || !size) return false;
    planet::value_text(planet::param_table[i], plugin::from_host(i, x), out, size);
    return true;
  }
  bool v_from_text(clap_plugin_t const *, clap_id id, char const *text, double *out)
  {
    int const i = plugin::index_of(id);
    double v = 0;
    if(i < 0 || !planet::text_value(planet::param_table[i], text, v)) return false;
    *out = plugin::to_host(i, planet::allowed(i, float(v)));
    return true;
  }
  void v_flush(clap_plugin_t const *c, clap_input_events_t const *in, clap_output_events_t const *out)
  {
    self(c).send_edits(out);
    for(uint32_t i = 0, n = in ? in->size(in) : 0; i < n; ++i) self(c).event(in->get(in, i));
  }
  clap_plugin_params_t const params = { v_count, v_info, v_value, v_to_text, v_from_text, v_flush };

  // An offline render waits for every wavetable, so it is repeatable.
  bool r_hard(clap_plugin_t const *) { return false; }
  bool r_set(clap_plugin_t const *c, clap_plugin_render_mode mode)
  {
    self(c).flying.offline = mode == CLAP_RENDER_OFFLINE;
    return true;
  }
  clap_plugin_render_t const rendering = { r_hard, r_set };

  // Saved state, little-endian: "PLNT", format version, entry count; map ID and
  // scanner version (not in format 1); then an ID and a float per parameter.
  struct state_header
  {
    char magic[4];
    uint32_t version, count;
  };
  struct state_source
  {
    uint32_t map, scanner;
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
    bool const earth = p.flying.earth_mode;
    state_header const h{ { 'P', 'L', 'N', 'T' }, earth ? 3u : 2u, planet::param_count };
    state_source const from{ earth ? planet::earth_id : planet::mars_id, planet::scanner_version };
    if(!write_all(s, &h, sizeof h) || !write_all(s, &from, sizeof from)) return false;
    for(int k = 0; k < planet::param_count; ++k)
    {
      state_entry const e{ planet::param_table[k].id, v[std::size_t(k)] };
      if(!write_all(s, &e, sizeof e)) return false;
    }
    if(earth)
    {
      auto d = p.flying.place();
      auto patch = p.flying.tiles.current();
      bool const use = patch && planet::earth_tiles::select(d, patch).data == patch->pixels.data();
      int const xy[] = { use ? patch->x : -1, use ? patch->y : -1 };
      if(!write_all(s, &d, sizeof d) || !write_all(s, xy, sizeof xy)) return false;
      if(use && !write_all(s, patch->pixels.data(), patch->pixels.size()*2)) return false;
    }
    return true;
  }
  // Changes nothing unless all of the state is readable. Skips unknown IDs and
  // refuses other maps, where the coordinates mean other places. There is only
  // one scanner version so far.
  bool s_load(clap_plugin_t const *c, clap_istream_t const *s)
  {
    auto &p = self(c);
    state_header h{};
    if(!read_all(s, &h, sizeof h) || std::memcmp(h.magic, "PLNT", 4) || h.version < 1 || h.version > 3 || h.count > 1000) return false;
    state_source from{ planet::mars_id, 1 };
    if(h.version >= 2 && !read_all(s, &from, sizeof from)) return false;
    bool const earth = h.version == 3;
    if(from.map != (earth ? planet::earth_id : planet::mars_id)) return false;
    auto v = values(p);
    for(uint32_t i = 0; i < h.count; ++i)
    {
      state_entry e{};
      if(!read_all(s, &e, sizeof e) || !std::isfinite(e.value)) return false;
      for(int k = 0; k < planet::param_count; ++k)
        if(planet::param_table[k].id == e.id) v[std::size_t(k)] = planet::allowed(k, e.value);
    }
    if(earth)
    {
      planet::destination d;
      int xy[2];
      if(!read_all(s, &d, sizeof d) || !read_all(s, xy, sizeof xy) || !(std::abs(d.lat) <= planet::max_latitude) ||
         !(std::abs(d.lon) <= planet::max_longitude) || d.zoom < planet::min_zoom || d.zoom > planet::max_zoom) return false;
      std::shared_ptr<planet::patch> patch;
      if(xy[0] != -1 || xy[1] != -1)
      {
        for(int i : xy) if(i < 0 || i >= (1 << d.zoom)) return false;
        patch = std::make_shared<planet::patch>(planet::patch{d.zoom, xy[0], xy[1], {}});
        patch->pixels.resize(768*768);
        if(!read_all(s, patch->pixels.data(), patch->pixels.size()*2)) return false;
      }
      p.flying.visit(d);
      p.flying.tiles.restore(patch);
      p.seen_revision = p.flying.tiles.revision;
    }
    p.flying.tiles.online = false;
    p.flying.earth_mode = earth;
    for(int i = 0; i < planet::param_count; ++i) p.synth.set(i, v[std::size_t(i)]);
    if(p.host_params) p.host_params->rescan(p.host, CLAP_PARAM_RESCAN_VALUES);
    return true;
  }
  clap_plugin_state_t const state = { s_save, s_load };

  void t_tick(clap_plugin_t const *c, clap_id id)
  {
    auto &p = self(c);
    if(id == p.timer) p.tick();
  }
  clap_plugin_timer_support_t const timer_support = { t_tick };

  // ---- plugin ----
  bool p_init(clap_plugin_t const *c)
  {
    auto &p = self(c);
    p.host_state = static_cast<clap_host_state_t const *>(p.host->get_extension(p.host, CLAP_EXT_STATE));
    p.timers = static_cast<clap_host_timer_support_t const *>(p.host->get_extension(p.host, CLAP_EXT_TIMER_SUPPORT));
    p.host_params = static_cast<clap_host_params_t const *>(p.host->get_extension(p.host, CLAP_EXT_PARAMS));
    return true;
  }
  void p_destroy(clap_plugin_t const *c)
  {
    self(c).close_window();
    delete &self(c);
  }
  bool p_activate(clap_plugin_t const *c, double rate, uint32_t, uint32_t)
  {
    auto &p = self(c);
    p.synth.sample_rate = float(rate);
    p.synth.reset();
    p.flying.start(p.world);
    return true;
  }
  void p_deactivate(clap_plugin_t const *c) { self(c).flying.stop(); }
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
    if(!std::strcmp(id, CLAP_EXT_PARAMS)) return &params;
    if(!std::strcmp(id, CLAP_EXT_RENDER)) return &rendering;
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
