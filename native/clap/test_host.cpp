// Minimal CLAP host for offline tests. Adapted from jank-synth 91e4163.
//   clap-host plugin.clap script.txt out.f32 [sample-rate]
// Script lines; events apply at sample `time` of the next render:
//   on TIME KEY VELOCITY    (velocity 0..1)
//   off TIME KEY            (key -1: all)
//   midi TIME B0 B1 B2
//   param TIME ID VALUE     (the host's value)
//   text ID TEXT            (set through the text entry, at sample 0)
//   offline                 (render mode)
//   reload                  (save, create a new instance, load)
//   render FRAMES
// Writes the left channel as raw floats; fails if the channels differ. Prints
// the parameters at the start and end.
#include <clap/clap.h>

#include <dlfcn.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
  union event
  {
    clap_event_header_t header;
    clap_event_note_t note;
    clap_event_midi_t midi;
    clap_event_param_value_t param;
  };
  std::vector<event> pending;

  uint32_t in_size(clap_input_events_t const *) { return uint32_t(pending.size()); }
  clap_event_header_t const *in_get(clap_input_events_t const *, uint32_t i) { return &pending[i].header; }
  bool out_push(clap_output_events_t const *, clap_event_header_t const *) { return true; }
  void const *host_extension(clap_host_t const *, char const *) { return nullptr; }
  void host_nothing(clap_host_t const *) {}
  clap_host_t const host = { CLAP_VERSION_INIT, nullptr, "planet-synth test host", "", "", "1",
                             host_extension, host_nothing, host_nothing, host_nothing };

  template <typename T>
  T const *extension(clap_plugin_t const *p, char const *id)
  {
    return static_cast<T const *>(p->get_extension(p, id));
  }

  bool print_params(clap_plugin_t const *p, char const *when)
  {
    auto const *x = extension<clap_plugin_params_t>(p, CLAP_EXT_PARAMS);
    for(uint32_t i = 0; i < x->count(p); ++i)
    {
      clap_param_info_t info;
      double v = 0;
      char text[64];
      if(!x->get_info(p, i, &info) || !x->get_value(p, info.id, &v) || !x->value_to_text(p, info.id, v, text, sizeof text))
        return false;
      std::printf("%s %u %s/%s %g..%g = %.9g (%s)\n", when, info.id, info.module, info.name, info.min_value,
                  info.max_value, v, text);
    }
    return true;
  }

  int fail(char const *what)
  {
    std::fprintf(stderr, "clap-host: %s\n", what);
    return 1;
  }
}

int main(int argc, char **argv)
{
  if(argc < 4) return fail("usage: clap-host plugin.clap script out.f32 [sample-rate]");
  double const rate = argc > 4 ? std::atof(argv[4]) : 48000;
  std::string binary = argv[1];
#ifdef __APPLE__ // dlopen doesn't take bundles
  binary += "/Contents/MacOS/planet-synth";
#endif
  void *so = dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
  if(!so) return fail(dlerror());
  auto const *entry = static_cast<clap_plugin_entry_t const *>(dlsym(so, "clap_entry"));
  if(!entry || !entry->init(argv[1])) return fail("no clap_entry");
  auto const *factory = static_cast<clap_plugin_factory_t const *>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
  if(!factory || factory->get_plugin_count(factory) != 1) return fail("no plugin");
  auto const *desc = factory->get_plugin_descriptor(factory, 0);
  clap_plugin_t const *p = nullptr;
  auto create = [&] {
    p = factory->create_plugin(factory, &host, desc->id);
    return p && p->init(p);
  };
  auto activate = [&] { return p->activate(p, rate, 1, 8192) && p->start_processing(p); };
  auto destroy = [&] {
    p->stop_processing(p);
    p->deactivate(p);
    p->destroy(p);
  };
  if(!create()) return fail("create failed");
  std::printf("id %s\naudio-ports %d note-ports %d\n", desc->id,
              p->get_extension(p, CLAP_EXT_AUDIO_PORTS) != nullptr, p->get_extension(p, CLAP_EXT_NOTE_PORTS) != nullptr);
  if(!print_params(p, "start")) return fail("bad parameters");
  if(!activate()) return fail("activate failed");

  std::ifstream script(argv[2]);
  std::ofstream out(argv[3], std::ios::binary);
  if(!script || !out) return fail("can't open script or output");
  long long total = 0;
  for(std::string line, cmd; std::getline(script, line);)
  {
    std::istringstream in(line);
    if(!(in >> cmd)) continue;
    if(cmd == "offline")
    {
      if(!extension<clap_plugin_render_t>(p, CLAP_EXT_RENDER)->set(p, CLAP_RENDER_OFFLINE)) return fail("no offline mode");
      continue;
    }
    if(cmd == "reload")
    {
      std::string saved;
      clap_ostream_t const to = { &saved, [](clap_ostream_t const *s, void const *data, uint64_t n) {
                                   static_cast<std::string *>(s->ctx)->append(static_cast<char const *>(data), n);
                                   return int64_t(n);
                                 } };
      clap_istream_t const from = { &saved, [](clap_istream_t const *s, void *data, uint64_t n) {
                                     auto &rest = *static_cast<std::string *>(s->ctx);
                                     n = std::min<uint64_t>(n, rest.size());
                                     rest.copy(static_cast<char *>(data), n);
                                     rest.erase(0, n);
                                     return int64_t(n);
                                   } };
      if(!extension<clap_plugin_state_t>(p, CLAP_EXT_STATE)->save(p, &to)) return fail("save failed");
      destroy();
      if(!create() || !extension<clap_plugin_state_t>(p, CLAP_EXT_STATE)->load(p, &from) || !activate())
        return fail("load failed");
      continue;
    }
    uint32_t n = 0; // event time, or frames to render
    in >> n;
    if(cmd == "on" || cmd == "off")
    {
      int key = 0;
      double velocity = 0;
      in >> key >> velocity;
      event e{};
      e.note = { { sizeof e.note, n, CLAP_CORE_EVENT_SPACE_ID,
                   uint16_t(cmd == "on" ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 },
                 -1, 0, 0, int16_t(key), velocity };
      pending.push_back(e);
    }
    else if(cmd == "param" || cmd == "text")
    {
      clap_id id = n;
      double value = 0;
      if(cmd == "param") in >> id >> value;
      else
      {
        std::string text;
        std::getline(in >> std::ws, text);
        if(!extension<clap_plugin_params_t>(p, CLAP_EXT_PARAMS)->text_to_value(p, id, text.c_str(), &value))
          return fail(("not a value: " + text).c_str());
        n = 0;
      }
      event e{};
      e.param = { { sizeof e.param, n, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 },
                  id, nullptr, -1, -1, -1, -1, value };
      pending.push_back(e);
    }
    else if(cmd == "midi")
    {
      int a = 0, b = 0, c = 0;
      in >> a >> b >> c;
      event e{};
      e.midi = { { sizeof e.midi, n, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 },
                 0, { uint8_t(a), uint8_t(b), uint8_t(c) } };
      pending.push_back(e);
    }
    else if(cmd == "render")
    {
      // CLAP requires events in time order.
      std::stable_sort(pending.begin(), pending.end(),
                       [](event const &a, event const &b) { return a.header.time < b.header.time; });
      std::vector<float> l(n), r(n, 9.0f);
      float *channels[2] = { l.data(), r.data() };
      clap_audio_buffer_t buffer{};
      buffer.data32 = channels;
      buffer.channel_count = 2;
      clap_input_events_t const events = { nullptr, in_size, in_get };
      clap_output_events_t const sink = { nullptr, out_push };
      clap_process_t pr{};
      pr.steady_time = total;
      pr.frames_count = n;
      pr.audio_outputs = &buffer;
      pr.audio_outputs_count = 1;
      pr.in_events = &events;
      pr.out_events = &sink;
      if(p->process(p, &pr) == CLAP_PROCESS_ERROR) return fail("process failed");
      if(l != r) return fail("left and right differ");
      pending.clear();
      out.write(reinterpret_cast<char const *>(l.data()), std::streamsize(n * sizeof(float)));
      total += n;
    }
    else return fail(("unknown command " + cmd).c_str());
  }
  print_params(p, "end");
  destroy();
  entry->deinit();
  std::printf("rendered %lld\n", total);
  return 0;
}
