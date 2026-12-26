// Drags a file out of a window into another program: X11 (XDND, version 5),
// AppKit on macOS, or OLE on Windows.
// Pugl can only receive drags.
//
// On X11 it uses its own connection, and polls the pointer instead of grabbing it: the
// window where the button went down has the grab already. All calls belong to
// the window's thread and return at once.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace planet
{
  class file_drag
  {
  public:
    enum class state { none, dragging, dropped, cancelled, failed };

    file_drag();
    ~file_drag(); // cancels
    // Call while the left button is down. `from` is the window it went down in.
    bool begin(std::string const &path, std::uintptr_t from);
    void poll(); // once per frame
    void cancel();
    state now() const;

  private:
    struct session;
    std::unique_ptr<session> live;
    state result{ state::none };
  };
}
