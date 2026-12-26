// See window.hpp.
#ifndef PUGL_STATIC
  #define PUGL_STATIC
#endif
#include "planet/window.hpp"

#include <backends/imgui_impl_opengl3.h>
#include <imgui.h>
#include <pugl/gl.h>
#include <pugl/pugl.h>

#include <algorithm>
#include <cstdio>

namespace planet
{
#ifdef __APPLE__
  void set_view_hidden(std::uintptr_t view, bool hidden); // window_mac.mm
#endif

  namespace
  {
#ifdef __APPLE__
    double scale_of(PuglView const *view) { return puglGetScaleFactor(view); }
#endif

    // ImGui's loader checks this only the first time, and later calls functions
    // it didn't find.
    bool has_opengl_3_3()
    {
      auto const *const text = reinterpret_cast<char const *>(glGetString(GL_VERSION));
      int major = 0, minor = 0;
      return text && std::sscanf(text, "%d.%d", &major, &minor) == 2 && (major > 3 || (major == 3 && minor >= 3));
    }

    PuglStatus on_event(PuglView *view, PuglEvent const *event)
    {
      static_cast<window *>(puglGetHandle(view))->handle(event);
      return PUGL_SUCCESS;
    }
  }

  bool window::open(char const *title, int w, int h, std::uintptr_t parent)
  {
    if(view) return true;
    closing = false;
    world = puglNewWorld(parent ? PUGL_MODULE : PUGL_PROGRAM, 0);
    if(!world)
    {
      message = "can't connect to the display";
      return false;
    }
    puglSetWorldString(world, PUGL_CLASS_NAME, "planet-synth");
    view = puglNewView(world);
    puglSetHandle(view, this);
    puglSetBackend(view, puglGlBackend());
    puglSetEventFunc(view, &on_event);
    puglSetViewString(view, PUGL_WINDOW_TITLE, title);
#ifdef __APPLE__
    scale = scale_of(view);
    w = int(w * scale);
    h = int(h * scale);
#endif
    puglSetSizeHint(view, PUGL_DEFAULT_SIZE, PuglSpan(w), PuglSpan(h));
#ifndef __APPLE__ // there Pugl would take these pixels for points; see below
    puglSetSizeHint(view, PUGL_MIN_SIZE, 800, 480);
#endif
    puglSetViewHint(view, PUGL_RESIZABLE, 1);
    puglSetViewHint(view, PUGL_CONTEXT_VERSION_MAJOR, 3);
    puglSetViewHint(view, PUGL_CONTEXT_VERSION_MINOR, 3);
    puglSetViewHint(view, PUGL_CONTEXT_PROFILE, PUGL_OPENGL_CORE_PROFILE);
    puglSetViewHint(view, PUGL_DOUBLE_BUFFER, 1);
    // Waiting for vsync would block a plugin host's main thread, and stalls
    // hidden windows under XWayland. The caller paces frames instead.
    puglSetViewHint(view, PUGL_SWAP_INTERVAL, 0);
    puglSetViewHint(view, PUGL_IGNORE_KEY_REPEAT, 1);
    if(parent)
    {
      puglSetParentWindow(view, parent);
      // Otherwise Pugl adds the parent's own position to the view's.
      puglSetPosition(view, 0, 0);
    }
    width = w;
    height = h;
    if(PuglStatus const s = puglRealize(view); s != PUGL_SUCCESS || !gui)
    {
      message = s != PUGL_SUCCESS ? puglStrerror(s) : "needs OpenGL 3.3";
      close();
      return false;
    }
#ifdef __APPLE__
    if(!parent) puglSetSizeHint(view, PUGL_MIN_SIZE, PuglSpan(800 * scale), PuglSpan(480 * scale));
#endif
    message = "";
    return true;
  }

  void window::show()
  {
#ifdef __APPLE__
    if(view && puglGetParentWindow(view)) set_view_hidden(native(), false);
#endif
    if(view) puglShow(view, puglGetParentWindow(view) ? PUGL_SHOW_PASSIVE : PUGL_SHOW_RAISE);
  }
  void window::hide()
  {
#ifdef __APPLE__
    if(view && puglGetParentWindow(view)) set_view_hidden(native(), true);
#endif
    if(view) puglHide(view);
  }
  void window::resize(int w, int h)
  {
#ifdef __APPLE__
    w = int(w * scale);
    h = int(h * scale);
#endif
    if(view) puglSetSize(view, unsigned(w), unsigned(h));
  }
  void window::close()
  {
    dragging.cancel();
    if(view) puglFreeView(view); // sends PUGL_UNREALIZE
    if(world) puglFreeWorld(world);
    view = nullptr;
    world = nullptr;
  }
  void window::update(double timeout)
  {
#if defined(__APPLE__) || defined(_WIN32)
    // The system takes the button release that ends a drag.
    bool const was = dragging.now() == file_drag::state::dragging;
    dragging.poll();
    if(was && dragging.now() != file_drag::state::dragging && gui)
    {
      ImGui::SetCurrentContext(gui);
      ImGui::GetIO().AddMouseButtonEvent(0, false);
    }
#else
    dragging.poll();
#endif
    if(world) puglUpdate(world, timeout);
  }
  std::uintptr_t window::native() const { return view ? puglGetNativeView(view) : 0; }

  void window::handle(void const *pugl_event)
  {
    auto const &e = *static_cast<PuglEvent const *>(pugl_event);
    if(e.type == PUGL_REALIZE)
    {
      if(!has_opengl_3_3()) return; // open() then fails
      gui = ImGui::CreateContext();
      ImGui::SetCurrentContext(gui);
      ImGui::GetIO().IniFilename = nullptr;
      ImGui::GetIO().LogFilename = nullptr;
      if(!ImGui_ImplOpenGL3_Init())
      {
        ImGui::DestroyContext(gui);
        gui = nullptr;
        return;
      }
      std::snprintf(renderer, sizeof renderer, "%s, OpenGL %s",
                    reinterpret_cast<char const *>(glGetString(GL_RENDERER)),
                    reinterpret_cast<char const *>(glGetString(GL_VERSION)));
      return;
    }
    if(!gui) return;
    // Several windows can share this thread, each with its own context.
    ImGui::SetCurrentContext(gui);
    ImGuiIO &io = ImGui::GetIO();
    auto pointer = [&](double x, double y) { io.AddMousePosEvent(float(x / scale), float(y / scale)); };
    switch(e.type)
    {
      case PUGL_UNREALIZE:
        for(texture &t : textures)
        {
          if(t.id) glDeleteTextures(1, &t.id);
          t = {};
        }
        ImGui_ImplOpenGL3_Shutdown();
        ImGui::DestroyContext(gui);
        gui = nullptr;
        break;
      case PUGL_CONFIGURE:
        width = e.configure.width;
        height = e.configure.height;
#ifdef __APPLE__
        scale = scale_of(view); // another screen may differ
#endif
        break;
      case PUGL_UPDATE: puglPostRedisplay(view); break;
      case PUGL_EXPOSE: draw(); break;
      case PUGL_CLOSE: closing = true; break;
      case PUGL_FOCUS_IN: io.AddFocusEvent(true); break;
      case PUGL_FOCUS_OUT: io.AddFocusEvent(false); break;
      case PUGL_MOTION: pointer(e.motion.x, e.motion.y); break;
      case PUGL_POINTER_OUT:
        // A drag keeps going outside the window.
        if(!io.MouseDown[0]) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        break;
      case PUGL_BUTTON_PRESS:
      case PUGL_BUTTON_RELEASE:
        pointer(e.button.x, e.button.y);
        // Pugl and ImGui both number buttons left, right, middle.
        if(e.button.button < 3) io.AddMouseButtonEvent(int(e.button.button), e.type == PUGL_BUTTON_PRESS);
        break;
      case PUGL_SCROLL:
        pointer(e.scroll.x, e.scroll.y);
        io.AddMouseWheelEvent(float(e.scroll.dx), float(e.scroll.dy));
        break;
      default: break;
    }
    switch(e.type)
    {
      case PUGL_MOTION:
      case PUGL_BUTTON_PRESS:
      case PUGL_BUTTON_RELEASE:
      case PUGL_SCROLL:
      {
        PuglMods const m = e.type == PUGL_MOTION ? e.motion.state : e.type == PUGL_SCROLL ? e.scroll.state : e.button.state;
        io.AddKeyEvent(ImGuiMod_Shift, m & PUGL_MOD_SHIFT);
        io.AddKeyEvent(ImGuiMod_Ctrl, m & PUGL_MOD_CTRL);
        break;
      }
      default: break;
    }
  }

  void window::draw()
  {
    ImGuiIO &io = ImGui::GetIO();
    double const now = puglGetTime(world);
    io.DisplaySize = ImVec2(float(width / scale), float(height / scale));
    io.DisplayFramebufferScale = ImVec2(float(scale), float(scale));
    io.DeltaTime = float(std::clamp(now - last, 0.0001, 0.25));
    last = now;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    if(draw_fn const f = code.load(std::memory_order_acquire)) f(*this, shown);
    ImGui::Render();
    glViewport(0, 0, width, height);
    glClearColor(0.04f, 0.03f, 0.03f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if(capture)
    {
      captured.resize(std::size_t(width) * height * 3);
      glPixelStorei(GL_PACK_ALIGNMENT, 1);
      glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, captured.data());
      capture = false;
    }
    ++frames;
  }

  void window::image(int slot, std::uint32_t const *pixels, int columns, int rows, float w, float h)
  {
    texture &t = textures[slot];
    if(!t.id) glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    if(columns != t.columns || rows != t.rows)
    {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); // CLAMP_TO_EDGE
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, columns, rows, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
      t.columns = columns;
      t.rows = rows;
    }
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, columns, rows, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    ImGui::Image(ImTextureRef(ImTextureID(t.id)), ImVec2(w, h));
  }
}
