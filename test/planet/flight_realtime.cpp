// Built by flight_test.jank as a plain program, twice: to count allocations
// and locks on the audio thread, and with ThreadSanitizer to find data races.
#include "planet/scan_checks.hpp"
#include "planet/flight.hpp"

#include <dlfcn.h>
#include <pthread.h>

#include <cstdlib>

#if defined(COUNT_CALLS) && defined(__APPLE__)
extern std::atomic<pthread_t> watched_thread; // count_calls_mac.cpp
extern std::atomic<int> faults;
namespace
{
  void watch(bool on) { watched_thread = on ? pthread_self() : nullptr; }
}
#else
namespace
{
  thread_local bool watched = false;
  std::atomic<int> faults{ 0 };
  void watch(bool on) { watched = on; }
}
#endif

#if defined(COUNT_CALLS) && !defined(__APPLE__)
extern "C"
{
  void *__libc_malloc(std::size_t);
  void __libc_free(void *);
  void *malloc(std::size_t n)
  {
    if(watched) ++faults;
    return __libc_malloc(n);
  }
  void free(void *p)
  {
    if(watched) ++faults;
    __libc_free(p);
  }
  int pthread_mutex_lock(pthread_mutex_t *m)
  {
    static auto const real = reinterpret_cast<int (*)(pthread_mutex_t *)>(dlsym(RTLD_NEXT, "pthread_mutex_lock"));
    if(watched) ++faults;
    return real(m);
  }
}
#endif

int main()
{
  using namespace planet;
  test::made_map const land([](double lat, double lon) { return 900 * std::sin(lon * 3) * std::cos(lat * 5); });
#ifdef COUNT_CALLS
  watch(true);
  void *volatile p = std::malloc(8);
  std::free(p);
  watch(false);
  if(faults != 2) return std::printf("FAILED: allocations are not counted\n"), 1;
  faults = 0;
#endif
  auto const e = std::make_unique<engine>();
  auto const f = std::make_unique<flight>(*e);
  f->start(land.m);
  std::atomic<bool> done{ false };
  std::thread audio([&] {
    float out[128];
    e->note_on(45, 1);
    e->note_on(57, 1);
    watch(true);
    // 4 s of sound in about 2 s; longer if ThreadSanitizer makes builds slow.
    for(int i = 0; i < 1500 || (i < 15000 && f->builds < 10); ++i)
    {
      f->render(out, 128);
      usleep(1000);
    }
    watch(false);
    done = true;
  });
  // Parameters and scan code change from another thread.
  for(int i = 0; !done; ++i)
  {
    e->set(longitude, 285 + float(i % 200) * 0.1f);
    e->set(morph, float(i % 100) / 100);
    f->code = i % 50 < 25 ? &scan_strip : +[](scanner &s, map const &m, strip const &at, bank &b) { s.scan(m, at, b); };
    usleep(3000);
  }
  audio.join();
  f->stop();
  std::printf("%ld builds, %ld late ticks, %d allocations or locks\n", f->builds.load(), f->late.load(), faults.load());
  return f->builds < 10 || faults != 0;
}
