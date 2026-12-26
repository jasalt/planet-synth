// File dragging on Windows (OLE); see file_drag.hpp.
#ifdef _WIN32
#include "planet/file_drag.hpp"
#include "planet/win.hpp"

#include <windows.h>
#include <ole2.h>
#include <shlobj.h>

namespace planet
{
  // DoDragDrop runs its own message loop until the drop, so the window goes on
  // drawing, and may even be closed, meanwhile.
  struct file_drag::session
  {
    std::shared_ptr<state> now = std::make_shared<state>(state::dragging);
  };

  namespace
  {
    using state = file_drag::state;

    // Lives on the stack of drag(), so it isn't counted.
    struct source final : IDropSource
    {
      state const &now;
      explicit source(state const &now) : now(now) {}
      HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override
      {
        bool const ours = id == IID_IUnknown || id == IID_IDropSource;
        *out = ours ? this : nullptr;
        return ours ? S_OK : E_NOINTERFACE;
      }
      ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
      ULONG STDMETHODCALLTYPE Release() override { return 1; }
      HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override
      {
        if(escape || now != state::dragging) return DRAGDROP_S_CANCEL;
        return keys & MK_LBUTTON ? S_OK : DRAGDROP_S_DROP;
      }
      HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
    };

    state drag(std::wstring const &path, state const &now)
    {
      if(FAILED(OleInitialize(nullptr))) return state::failed;
      state result = state::failed;
      IShellItem *item = nullptr;
      IDataObject *data = nullptr;
      if(SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_IShellItem, reinterpret_cast<void **>(&item))) &&
         SUCCEEDED(item->BindToHandler(nullptr, BHID_DataObject, IID_IDataObject, reinterpret_cast<void **>(&data))))
      {
        source from(now);
        DWORD effect = DROPEFFECT_NONE;
        HRESULT const h = DoDragDrop(data, &from, DROPEFFECT_COPY, &effect);
        if(h == DRAGDROP_S_CANCEL || (h == DRAGDROP_S_DROP && effect == DROPEFFECT_NONE)) result = state::cancelled;
        else if(h == DRAGDROP_S_DROP) result = state::dropped;
      }
      if(data) data->Release();
      if(item) item->Release();
      OleUninitialize();
      return result;
    }
  }

  file_drag::file_drag() = default;
  file_drag::~file_drag() { cancel(); }
  file_drag::state file_drag::now() const { return result; }

  // The drag starts from the message loop, as this is called while drawing.
  bool file_drag::begin(std::string const &path, std::uintptr_t)
  {
    cancel();
    live = std::make_unique<session>();
    bool const ok = win::later([now = live->now, file = win::wide(path)] {
      if(*now != state::dragging) return;
      state const end = drag(file, *now);
      if(*now == state::dragging) *now = end;
    });
    if(!ok) live.reset();
    result = ok ? state::dragging : state::failed;
    return ok;
  }

  void file_drag::cancel()
  {
    if(!live) return;
    result = *live->now = state::cancelled;
    live.reset();
  }

  void file_drag::poll()
  {
    if(!live) return;
    result = *live->now;
    if(result != state::dragging) live.reset();
  }
}
#endif
