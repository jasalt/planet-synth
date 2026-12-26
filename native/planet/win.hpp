// What the engine and window need from Windows, without including windows.h,
// whose macros would reach everything else. Paths and URLs are UTF-8.
#pragma once
#ifdef _WIN32

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace planet::win
{
  // Like a futex: neither allocates, and waking without waiters is cheap.
  void wait(std::atomic<int> &word, int value);
  void wake(std::atomic<int> &word);

  std::wstring wide(std::string const &utf8);
  std::string env(wchar_t const *name); // empty if not set

  std::FILE *open(std::string const &path, wchar_t const *mode);
  void make_folder(std::string const &path);
  // Replaces the file in one step, as other instances may be reading it.
  void save(std::string const &path, std::vector<unsigned char> const &data);

  bool open_url(std::string const &url);

  // Runs f from this thread's message loop, with nothing of ours on the stack.
  bool later(std::function<void()> f);

  // Pixels per unit of the UI on the main screen. 1 in programs that leave
  // scaling to Windows.
  double system_scale();

  // One at a time per object.
  class http
  {
  public:
    http();
    ~http();
    http(http const &) = delete;
    // The body of a successful GET. Empty on errors, after 4 seconds, when it
    // is larger than `limit`, or soon after go_on() returns false.
    std::vector<unsigned char> get(std::string const &url, std::size_t limit, std::function<bool()> const &go_on);

  private:
    void *session;
  };
}

namespace planet
{
  // Calls f(user) about 60 times per second from this thread's message loop.
  // Returns the timer, for stop_timer on the same thread, or nullptr.
  void *start_timer(void (*f)(void *), void *user);
  void stop_timer(void *timer);
}

#endif
