// The Windows version of drop_target.cpp: drags from a point in a window to a
// window of its own with the real pointer, and prints the path that arrives.
//   drop-target window x y take|refuse|escape
// Needs an interactive session, as SendInput does nothing over SSH.
#ifndef NOMINMAX
  #define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
  bool over = false;
  std::string how;

  void pump(int ms)
  {
    for(ULONGLONG const end = GetTickCount64() + ULONGLONG(ms); GetTickCount64() < end; Sleep(5))
      for(MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
  }
  void mouse(DWORD flags)
  {
    INPUT i{};
    i.type = INPUT_MOUSE;
    i.mi.dwFlags = flags;
    SendInput(1, &i, sizeof i);
  }
  void escape()
  {
    INPUT i[2]{};
    i[0].type = i[1].type = INPUT_KEYBOARD;
    i[0].ki.wVk = i[1].ki.wVk = VK_ESCAPE;
    i[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, i, sizeof *i);
  }

  struct target final : IDropTarget
  {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override
    {
      bool const ours = id == IID_IUnknown || id == IID_IDropTarget;
      *out = ours ? this : nullptr;
      return ours ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *, DWORD, POINTL, DWORD *effect) override { return answer(effect); }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD *effect) override { return answer(effect); }
    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
      std::puts(how == "refuse" ? "refused" : "left");
      over = true;
      return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *data, DWORD, POINTL, DWORD *effect) override
    {
      FORMATETC const f{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
      STGMEDIUM m{};
      if(SUCCEEDED(data->GetData(const_cast<FORMATETC *>(&f), &m)))
      {
        char path[1024]{};
        DragQueryFileA(static_cast<HDROP>(m.hGlobal), 0, path, sizeof path);
        std::printf("%s\r\n", path);
        ReleaseStgMedium(&m);
      }
      else std::puts("no file");
      over = true;
      return answer(effect);
    }
    static HRESULT answer(DWORD *effect)
    {
      *effect = how == "refuse" ? DROPEFFECT_NONE : DROPEFFECT_COPY;
      return S_OK;
    }
  };
}

int main(int argc, char **argv)
{
  if(argc != 5) return 2;
  how = argv[4];
  OleInitialize(nullptr);
  HWND const from = reinterpret_cast<HWND>(std::uintptr_t(std::strtoull(argv[1], nullptr, 10)));
  // Below the plugin's window, on a small screen.
  HWND const self = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE, 100, 620, 300, 120,
                                    nullptr, nullptr, nullptr, nullptr);
  target t;
  if(FAILED(RegisterDragDrop(self, &t))) return 1;
  POINT p{ std::atoi(argv[2]), std::atoi(argv[3]) };
  ClientToScreen(from, &p);
  SetCursorPos(p.x, p.y);
  pump(200);
  mouse(MOUSEEVENTF_LEFTDOWN);
  pump(200);
  for(int i = 1; i <= 10; ++i)
  {
    SetCursorPos(p.x + (250 - p.x) * i / 10, p.y + (680 - p.y) * i / 10);
    mouse(MOUSEEVENTF_MOVE);
    pump(100);
  }
  if(how == "escape") escape();
  else mouse(MOUSEEVENTF_LEFTUP);
  for(int waited = 0; !over && waited < 40; ++waited) pump(100);
  if(!over) std::puts("nothing arrived");
  if(how == "escape") mouse(MOUSEEVENTF_LEFTUP);
  RevokeDragDrop(self);
  OleUninitialize();
  std::puts("done");
  return !over;
}
