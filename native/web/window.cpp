// planet/window.hpp on a page's canvas, with WebGL 2. The page sets the size,
// passes the input on and calls update() for every frame.
#include "planet/window.hpp"

#include <GLES3/gl3.h>
#include <backends/imgui_impl_opengl3.h>
#include <emscripten/html5.h>
#include <imgui.h>

#include <algorithm>

namespace planet
{
  // A page can't drag files to other programs.
  struct file_drag::session
  {
  };
  file_drag::file_drag() = default;
  file_drag::~file_drag() = default;
  bool file_drag::begin(std::string const &, std::uintptr_t) { return false; }
  void file_drag::poll() {}
  void file_drag::cancel() {}
  file_drag::state file_drag::now() const { return result; }

  bool window::open(char const *, int w, int h, std::uintptr_t)
  {
    if(gui) return true;
    EmscriptenWebGLContextAttributes a;
    emscripten_webgl_init_context_attributes(&a);
    a.majorVersion = 2;
    a.alpha = a.depth = a.antialias = false;
    auto const context = emscripten_webgl_create_context("#canvas", &a);
    if(context <= 0 || emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS)
    {
      message = "needs WebGL 2";
      return false;
    }
    width = w;
    height = h;
    gui = ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().LogFilename = nullptr;
    return ImGui_ImplOpenGL3_Init();
  }
  void window::close() {} // the page does
  void window::update(double)
  {
    if(gui && width > 0 && height > 0) draw();
  }
  std::uintptr_t window::native() const { return 0; }

  void window::draw()
  {
    ImGuiIO &io = ImGui::GetIO();
    double const now = emscripten_get_now() / 1000;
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
    ++frames;
  }

  void window::image(int slot, std::uint32_t const *pixels, int columns, int rows, float w, float h)
  {
    texture &t = textures[slot];
    if(!t.id) glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    if(columns != t.columns || rows != t.rows)
    {
      for(auto filter : { GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER }) glTexParameteri(GL_TEXTURE_2D, filter, GL_NEAREST);
      for(auto wrap : { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T }) glTexParameteri(GL_TEXTURE_2D, wrap, GL_CLAMP_TO_EDGE);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, columns, rows, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
      t.columns = columns;
      t.rows = rows;
    }
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, columns, rows, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    ImGui::Image(ImTextureRef(ImTextureID(t.id)), ImVec2(w, h));
  }
}
