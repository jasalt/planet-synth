// For flight_realtime.cpp on macOS, where a program can't replace malloc for
// the libraries it uses, but a library can (dyld interposing).
#include <pthread.h>

#include <atomic>
#include <cstdlib>

// Not thread_local, as that allocates by itself.
std::atomic<pthread_t> watched_thread{ nullptr };
std::atomic<int> faults{ 0 };

namespace
{
  void count()
  {
    if(auto const t = watched_thread.load(); t && t == pthread_self()) ++faults;
  }
  // dyld leaves this library's own calls alone.
  void *counted_malloc(std::size_t n) { count(); return std::malloc(n); }
  void counted_free(void *p) { count(); std::free(p); }
  int counted_lock(pthread_mutex_t *m) { count(); return pthread_mutex_lock(m); }

  struct replacement { void const *by, *what; };
  __attribute__((used, section("__DATA,__interpose"))) replacement const all[] = {
    { reinterpret_cast<void const *>(&counted_malloc), reinterpret_cast<void const *>(&malloc) },
    { reinterpret_cast<void const *>(&counted_free), reinterpret_cast<void const *>(&free) },
    { reinterpret_cast<void const *>(&counted_lock), reinterpret_cast<void const *>(&pthread_mutex_lock) },
  };
}
