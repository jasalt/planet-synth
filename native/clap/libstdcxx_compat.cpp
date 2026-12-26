// Linked into the VST3 on Linux, like glibc_compat.cpp: clap-wrapper uses three
// symbols that only newer versions of libstdc++ have (GCC 11 to 13).
#include <ios>
#include <new>

extern "C" void planet_old_wait(void *, void *);
__asm__(".symver planet_old_wait, _ZNSt18condition_variable4waitERSt11unique_lockISt5mutexE@GLIBCXX_3.4.11");
extern "C" __attribute__((visibility("hidden"))) void planet_wait(void *, void *)
  __asm__("_ZNSt18condition_variable4waitERSt11unique_lockISt5mutexE");
void planet_wait(void *c, void *lock) { planet_old_wait(c, lock); }
extern "C" __attribute__((visibility("hidden"), noreturn)) void planet_bad_length() __asm__("_ZSt28__throw_bad_array_new_lengthv");
void planet_bad_length() { throw std::bad_array_new_length(); }
// Prepares std::cout, as every file with <iostream> did before GCC 13.
extern "C" __attribute__((visibility("hidden"))) void planet_ios_init() __asm__("_ZSt21ios_base_library_initv");
void planet_ios_init() { static std::ios_base::Init const init; }
__attribute__((constructor(101))) static void planet_ios_start() { planet_ios_init(); }
