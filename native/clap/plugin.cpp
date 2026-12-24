// CLAP wrapper around the shared engine. No ClojureNative at runtime.
// Adapted from jank-synth 91e4163. It has no map, parameters or window yet and
// plays the engine's test tone.
#include "planet/engine.hpp"

#include <clap/clap.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace
{
  struct plugin
  {
    clap_plugin_t clap{};
    clap_host_t const *host{};
    planet::engine synth;

    plugin() { synth.voice_code = &planet::test_tone; }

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

  // ---- plugin ----
  bool p_init(clap_plugin_t const *) { return true; }
  void p_destroy(clap_plugin_t const *c) { delete &self(c); }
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
