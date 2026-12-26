// The browser version: the page (web/index.html) calls the web_* functions here,
// all on the main thread. The sound is rendered in an AudioWorklet, and the
// flight's worker and the tile loader are pthreads (Web Workers).
#include "host/midi.hpp"
#include "planet/ui.hpp"
#include "web/packed_map.hpp"
#include "web/web.hpp"

#include <backends/imgui_impl_opengl3.h>
#include <emscripten/em_js.h>
#include <emscripten/emscripten.h>
#include <emscripten/webaudio.h>

#include <atomic>
#include <cmath>
#include <vector>

// Runs in the tile loader's worker, where a blocking request is allowed.
// Returns the size, or 0. The caller frees *out.
EM_JS(int, planet_get, (char const *url, int limit, unsigned char **out), {
  try {
    const x = new XMLHttpRequest();
    x.open('GET', UTF8ToString(url), false);
    x.responseType = 'arraybuffer';
    x.timeout = 10000;
    x.send();
    if (x.status !== 200 || !x.response.byteLength || x.response.byteLength > limit) return 0;
    const data = new Uint8Array(x.response), at = _malloc(data.length);
    if (!at) return 0;
    HEAPU8.set(data, at);
    HEAPU32[out >> 2] = at;
    return data.length;
  } catch (e) {
    return 0;
  }
});

EM_JS(void, planet_open, (char const *url), { window.open(UTF8ToString(url), '_blank', 'noopener'); });

EM_JS(void, planet_download, (char const *name, char const *data, int size), {
  const a = document.createElement('a');
  // slice copies out of the shared memory, which a Blob doesn't accept.
  a.href = URL.createObjectURL(new Blob([HEAPU8.slice(data, data + size)], { type: 'application/octet-stream' }));
  a.download = UTF8ToString(name);
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 60000);
});

namespace planet::web
{
  std::vector<unsigned char> get(std::string const &url, int limit)
  {
    unsigned char *data = nullptr;
    int const n = planet_get(url.c_str(), limit, &data);
    std::vector<unsigned char> out(data, data + n);
    std::free(data);
    return out;
  }
  bool open_url(std::string const &url)
  {
    planet_open(url.c_str());
    return true;
  }
  void download(std::string const &name, std::string const &bytes)
  {
    planet_download(name.c_str(), bytes.data(), int(bytes.size()));
  }
}

namespace
{
  using namespace planet;

  // Never destroyed, as the other threads use them until the page closes.
  engine &synth = *new engine;
  flight &flying = *new flight(synth);
  std::vector<std::int16_t> &samples = *new std::vector<std::int16_t>;
  map world;
  model &shown = *new model(flying, world);
  std::atomic<draw_fn> ui{ &draw_ui };
  window &view = *new window(shown, ui);

  EMSCRIPTEN_WEBAUDIO_T audio = 0;
  alignas(16) char audio_stack[256 * 1024];
  std::atomic<int> blocks{ 0 };
  std::atomic<float> peak{ 0 };

  // On the audio thread: no locks and no allocation.
  bool render(int, AudioSampleFrame const *, int, AudioSampleFrame *outputs, int, AudioParamFrame const *, void *)
  {
    for(midi::event e; midi::take(e);)
    {
      if(e.kind == midi::note_on) synth.note_on(e.a, float(e.b) / 127.0f);
      else if(e.kind == midi::note_off) synth.note_off(e.a);
      else if(e.kind == midi::pitch_bend) synth.pitch_bend(float(e.a) / 8192.0f);
      else if(e.kind == midi::cc && e.a == 123) synth.all_notes_off();
    }
    int const n = outputs[0].samplesPerChannel;
    float *const out = outputs[0].data; // one channel after the other
    flying.render(out, n);
    for(int c = 1; c < outputs[0].numberOfChannels; ++c) std::copy_n(out, n, out + c * n);
    float top = 0;
    for(int i = 0; i < n; ++i) top = std::max(top, std::fabs(out[i]));
    peak.store(top, std::memory_order_relaxed);
    blocks.fetch_add(1, std::memory_order_relaxed);
    return true;
  }

  void processor_ready(EMSCRIPTEN_WEBAUDIO_T context, bool ok, void *)
  {
    if(!ok) return;
    int channels[] = { 2 };
    EmscriptenAudioWorkletNodeCreateOptions options{};
    options.numberOfOutputs = 1;
    options.outputChannelCounts = channels;
    auto const node = emscripten_create_wasm_audio_worklet_node(context, "planet-synth", &options, &render, nullptr);
    emscripten_audio_node_connect(node, context, 0, 0);
  }
  void thread_ready(EMSCRIPTEN_WEBAUDIO_T context, bool ok, void *)
  {
    if(!ok) return;
    WebAudioWorkletProcessorCreateOptions options{};
    options.name = "planet-synth";
    emscripten_create_wasm_audio_worklet_processor_async(context, &options, &processor_ready, nullptr);
  }
}

extern "C"
{
  // Takes the unzipped map from pack_map.cpp. False if the page can't run.
  EMSCRIPTEN_KEEPALIVE bool web_open(unsigned char const *packed, int size)
  {
    if(!unpack(packed, size, mars_rows / 2, mars_cols / 2, samples)) return false;
    world = mars_half(samples.data());
    if(!view.open("Planet Synth", 0, 0)) return false;
    flying.start(world);
    return true;
  }

  // From a click, as browsers don't allow sound before one.
  EMSCRIPTEN_KEEPALIVE void web_play()
  {
    if(audio) return emscripten_resume_audio_context_sync(audio);
    EmscriptenWebAudioCreateAttributes options{};
    options.latencyHint = "interactive";
    audio = emscripten_create_audio_context(&options);
    synth.sample_rate = float(emscripten_audio_context_sample_rate(audio));
    emscripten_start_wasm_audio_worklet_thread_async(audio, audio_stack, sizeof audio_stack, &thread_ready, nullptr);
    emscripten_resume_audio_context_sync(audio);
  }

  EMSCRIPTEN_KEEPALIVE void web_midi(int kind, int a, int b) { midi::send(kind, 0, a, b); }

  // Sizes in pixels of the canvas, `scale` of them per unit of the UI.
  EMSCRIPTEN_KEEPALIVE void web_frame(int width, int height, double scale)
  {
    view.width = width;
    view.height = height;
    view.scale = scale;
    view.update(0);
  }

  // Positions in units of the UI.
  EMSCRIPTEN_KEEPALIVE void web_pointer(float x, float y, bool shift, bool ctrl)
  {
    ImGuiIO &io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Shift, shift);
    io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
    io.AddMousePosEvent(x, y);
  }
  EMSCRIPTEN_KEEPALIVE void web_pointer_out() { ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX); }
  EMSCRIPTEN_KEEPALIVE void web_button(int button, bool down) { ImGui::GetIO().AddMouseButtonEvent(button, down); }
  EMSCRIPTEN_KEEPALIVE void web_wheel(float x, float y) { ImGui::GetIO().AddMouseWheelEvent(x, y); }

  // For tests.
  EMSCRIPTEN_KEEPALIVE int web_blocks() { return blocks; }
  EMSCRIPTEN_KEEPALIVE float web_peak() { return peak; }
  EMSCRIPTEN_KEEPALIVE int web_builds() { return int(flying.builds); }
  EMSCRIPTEN_KEEPALIVE int web_late() { return int(flying.late); }
  EMSCRIPTEN_KEEPALIVE float web_max_build_ms() { return flying.max_build_ms; }
  EMSCRIPTEN_KEEPALIVE float web_get(int i) { return synth.get(i); }
  EMSCRIPTEN_KEEPALIVE void web_set(int i, float x) { synth.set(i, x); }
  EMSCRIPTEN_KEEPALIVE int web_control_x(int i) { return shown.control_x[i]; }
  EMSCRIPTEN_KEEPALIVE int web_control_y(int i) { return shown.control_y[i]; }
  EMSCRIPTEN_KEEPALIVE int web_tiles() { return flying.tiles.loaded; }
  EMSCRIPTEN_KEEPALIVE bool web_earth() { return flying.earth_mode; }
  EMSCRIPTEN_KEEPALIVE void web_test_stream()
  {
    flying.tiles.online = true;
    flying.tiles.request(flying.place());
  }
}
