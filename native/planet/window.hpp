// A window with its own OpenGL and Dear ImGui context: top-level in the
// standalone app, or embedded in a plugin host's window. All calls belong to
// one thread per window.
#pragma once

#include "planet/file_drag.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

struct ImGuiContext;
struct PuglWorldImpl;
struct PuglViewImpl;

namespace planet
{
  struct model;
  struct window;

  // Draws one frame with ImGui calls. The current ImGui context, display size
  // and OpenGL context are set up already.
  using draw_fn = void (*)(window &w, model &m);

  struct window
  {
    window(model &shown, std::atomic<draw_fn> const &code) : shown(shown), code(code) {}
    ~window() { close(); }
    window(window const &) = delete;

    // parent: X11 window, NSView or HWND to embed in, or 0 for a top-level window.
    // On macOS all calls must come from the main thread.
    bool open(char const *title, int width, int height, std::uintptr_t parent = 0);
    void show();
    void hide();
    void close();
    void resize(int width, int height);
    // Handles events for up to `timeout` seconds, then draws a frame if visible.
    void update(double timeout);

    bool is_open() const { return view != nullptr; }
    bool wants_close() const { return closing; }
    std::uintptr_t native() const;
    char const *error() const { return message; }

    // Inside draw_fn: shows RGBA pixels (0xAABBGGRR), unfiltered, scaled to
    // width x height. Each picture in a frame needs its own slot.
    static constexpr int slots = 2;
    void image(int slot, std::uint32_t const *pixels, int columns, int rows, float width, float height);

    // Inside draw_fn, while the left button is down: drags a file to another
    // program.
    bool drag_file(std::string const &path) { return dragging.begin(path, native()); }
    file_drag::state drag_state() const { return dragging.now(); }

    int width{ 0 }, height{ 0 }; // pixels
    // Pixels per unit of the UI. 1 on Linux. On macOS it follows the screen,
    // and open and resize take units. On Windows the owner sets it, and sizes
    // are always pixels.
    double scale{ 1 };
    long frames{ 0 };
    // When set, the next frame is copied to `captured` (RGB, bottom row first).
    bool capture{ false };
    std::vector<std::uint8_t> captured;
    char renderer[128]{};

    void handle(void const *pugl_event); // from Pugl

  private:
    void draw();

    model &shown;
    std::atomic<draw_fn> const &code;
    PuglWorldImpl *world{ nullptr };
    PuglViewImpl *view{ nullptr };
    ImGuiContext *gui{ nullptr };
    struct texture
    {
      unsigned id{ 0 };
      int columns{ 0 }, rows{ 0 };
    };
    texture textures[slots];
    double last{ 0 };
    file_drag dragging;
    bool closing{ false };
    char const *message{ "" };
  };
}
