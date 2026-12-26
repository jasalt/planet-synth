// See win.hpp.
#ifdef _WIN32
#include "planet/win.hpp"

#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>

extern "C" IMAGE_DOS_HEADER __ImageBase; // this DLL or program

namespace planet
{
  namespace
  {
    // A window without a picture, to get messages from the thread's loop.
    struct listener
    {
      HWND window{};
      void (*tick)(void *){};
      void *user{};
      std::function<void()> once;
    };
    constexpr wchar_t const *class_name = L"planet-synth messages";

    LRESULT CALLBACK on_message(HWND w, UINT message, WPARAM a, LPARAM b)
    {
      auto *const l = reinterpret_cast<listener *>(GetWindowLongPtrW(w, GWLP_USERDATA));
      if(l && message == WM_TIMER)
      {
        l->tick(l->user);
        return 0;
      }
      if(l && message == WM_APP)
      {
        auto const f = std::move(l->once);
        DestroyWindow(w);
        delete l;
        f();
        return 0;
      }
      return DefWindowProcW(w, message, a, b);
    }

    bool listen(listener *l)
    {
      auto const self = reinterpret_cast<HINSTANCE>(&__ImageBase);
      WNDCLASSW c{};
      c.lpfnWndProc = &on_message;
      c.hInstance = self;
      c.lpszClassName = class_name;
      RegisterClassW(&c); // fails if it is there already
      l->window = CreateWindowExW(0, class_name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, self, nullptr);
      if(l->window) SetWindowLongPtrW(l->window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(l));
      return l->window != nullptr;
    }
    // Windows keeps a DLL's classes when it unloads it, and the next copy must
    // not find this one's code. Fails while other windows use the class.
    void forget_class() { UnregisterClassW(class_name, reinterpret_cast<HINSTANCE>(&__ImageBase)); }
    struct at_unload
    {
      ~at_unload() { forget_class(); }
    } const cleanup;
  }

  void *start_timer(void (*f)(void *), void *user)
  {
    auto *const l = new listener{ nullptr, f, user, {} };
    if(listen(l) && SetTimer(l->window, 1, 16, nullptr)) return l;
    stop_timer(l);
    return nullptr;
  }
  void stop_timer(void *timer)
  {
    auto *const l = static_cast<listener *>(timer);
    if(l->window) DestroyWindow(l->window); // and its timer
    delete l;
  }
}

namespace planet::win
{
  void wait(std::atomic<int> &word, int value)
  {
    static_assert(sizeof word == sizeof value);
    WaitOnAddress(&word, &value, sizeof value, INFINITE);
  }
  void wake(std::atomic<int> &word) { WakeByAddressAll(&word); }

  std::wstring wide(std::string const &utf8)
  {
    int const n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring out(std::size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), out.data(), n);
    return out;
  }
  static std::string narrow(std::wstring const &text)
  {
    int const n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(std::size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
  }
  std::string env(wchar_t const *name)
  {
    std::wstring value(32768, L'\0'); // the longest possible
    value.resize(GetEnvironmentVariableW(name, value.data(), DWORD(value.size())));
    return narrow(value);
  }

  std::FILE *open(std::string const &path, wchar_t const *mode) { return _wfopen(wide(path).c_str(), mode); }
  void make_folder(std::string const &path) { CreateDirectoryW(wide(path).c_str(), nullptr); }
  void save(std::string const &path, std::vector<unsigned char> const &data)
  {
    static std::atomic<unsigned> count{ 0 };
    std::string const temp = path + "." + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(++count);
    std::FILE *const f = open(temp, L"wbx");
    if(!f) return;
    bool const wrote = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if(std::fclose(f) || !wrote || !MoveFileExW(wide(temp).c_str(), wide(path).c_str(), MOVEFILE_REPLACE_EXISTING))
      DeleteFileW(wide(temp).c_str());
  }

  bool later(std::function<void()> f)
  {
    auto *const l = new listener{ nullptr, nullptr, nullptr, std::move(f) };
    if(listen(l) && PostMessageW(l->window, WM_APP, 0, 0)) return true;
    stop_timer(l);
    return false;
  }

  // Later, as ShellExecute can run a message loop.
  bool open_url(std::string const &url)
  {
    return later([to = wide(url)] { ShellExecuteW(nullptr, L"open", to.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
  }

  double system_scale() { return GetDpiForSystem() / 96.0; }

  // ---- http ----
  // Asynchronous, so that closing the plugin needn't wait for a server.
  namespace
  {
    struct progress
    {
      HANDLE step{ CreateEventW(nullptr, FALSE, FALSE, nullptr) }, closed{ CreateEventW(nullptr, TRUE, FALSE, nullptr) };
      std::atomic<bool> failed{ false };
      std::atomic<DWORD> read{ 0 };
      ~progress()
      {
        CloseHandle(step);
        CloseHandle(closed);
      }
    };

    void CALLBACK on_progress(HINTERNET, DWORD_PTR context, DWORD what, void *, DWORD size)
    {
      auto *const p = reinterpret_cast<progress *>(context);
      if(!p) return;
      switch(what)
      {
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: p->failed = true; SetEvent(p->step); break;
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: p->read = size; SetEvent(p->step); break;
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: SetEvent(p->step); break;
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(p->closed); break; // the last call
        default: break;
      }
    }
  }

  http::http()
    : session(WinHttpOpen(L"planet-synth", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC))
  {
  }
  http::~http()
  {
    if(session) WinHttpCloseHandle(session);
  }

  std::vector<unsigned char> http::get(std::string const &url, std::size_t limit, std::function<bool()> const &go_on)
  {
    std::vector<unsigned char> data;
    std::wstring const all = wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = DWORD(-1);
    if(!session || !WinHttpCrackUrl(all.c_str(), 0, 0, &parts)) return data;
    std::wstring const server(parts.lpszHostName, parts.dwHostNameLength), path(parts.lpszUrlPath, parts.dwUrlPathLength);
    HINTERNET const connection = WinHttpConnect(session, server.c_str(), parts.nPort, 0);
    if(!connection) return data;
    HINTERNET const request = WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                 parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if(!request)
    {
      WinHttpCloseHandle(connection);
      return data;
    }

    progress p;
    auto context = reinterpret_cast<DWORD_PTR>(&p);
    std::vector<unsigned char> block(64 * 1024); // written until `closed`
    bool ok = false;
    bool const told = WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context) &&
                      WinHttpSetStatusCallback(request, &on_progress, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) !=
                        WINHTTP_INVALID_STATUS_CALLBACK;
    ULONGLONG const deadline = GetTickCount64() + 4000;
    auto done = [&](BOOL started) {
      while(started && go_on() && GetTickCount64() < deadline)
        if(WaitForSingleObject(p.step, 30) == WAIT_OBJECT_0) return !p.failed;
      return false;
    };
    DWORD status = 0, size = sizeof status;
    if(told && done(WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, context)) &&
       done(WinHttpReceiveResponse(request, nullptr)) &&
       WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                           WINHTTP_NO_HEADER_INDEX) &&
       status >= 200 && status < 300)
      while(done(WinHttpReadData(request, block.data(), DWORD(block.size()), nullptr)))
      {
        std::size_t const n = p.read;
        ok = n == 0; // the end
        if(ok || n > limit - data.size()) break;
        data.insert(data.end(), block.begin(), block.begin() + std::ptrdiff_t(n));
      }
    WinHttpCloseHandle(request);
    if(told) WaitForSingleObject(p.closed, INFINITE);
    WinHttpCloseHandle(connection);
    if(!ok) data.clear();
    return data;
  }
}
#endif
