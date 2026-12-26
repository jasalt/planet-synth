// Linked into the plugin so it loads with an older glibc than the
// build machine's (Flatpak hosts, other distros).
//
// With glibc >= 2.38 headers and _GNU_SOURCE (always on in g++/clang++),
// sscanf, strtol and friends are redirected to new __isoc23_* symbols
// (C23 0b prefixes), which older glibc lacks: the plugin then fails to
// dlopen. The VST3 SDK calls sscanf. Defining the __isoc23_* names here,
// hidden, resolves those references inside the plugin, on top of the old
// functions; binary-prefix parsing is the only difference, and nothing
// here needs it.
#undef _GNU_SOURCE
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#define PLANET_HIDDEN extern "C" __attribute__((visibility("hidden")))

PLANET_HIDDEN int __isoc23_vsscanf(char const *s, char const *fmt, va_list ap)
{
  return std::vsscanf(s, fmt, ap);
}

PLANET_HIDDEN int __isoc23_sscanf(char const *s, char const *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int const r = std::vsscanf(s, fmt, ap);
  va_end(ap);
  return r;
}

PLANET_HIDDEN long __isoc23_strtol(char const *s, char **e, int b) { return std::strtol(s, e, b); }
PLANET_HIDDEN unsigned long __isoc23_strtoul(char const *s, char **e, int b) { return std::strtoul(s, e, b); }
PLANET_HIDDEN long long __isoc23_strtoll(char const *s, char **e, int b) { return std::strtoll(s, e, b); }
PLANET_HIDDEN unsigned long long __isoc23_strtoull(char const *s, char **e, int b)
{
  return std::strtoull(s, e, b);
}

// ImGui, its OpenGL loader and Pugl use functions that newer glibc gave new
// symbol versions: sqrtf, acosf and atan2f (2.43), fmodf and fmod (2.38) and dl* (2.34, moved from
// libdl). Hidden definitions here forward to the original x86-64 versions.
#include <immintrin.h>

PLANET_HIDDEN float sqrtf(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); }

extern "C"
{
  float planet_old_fmodf(float, float);
  double planet_old_fmod(double, double);
  double planet_old_sinh(double);
  float planet_old_atan2f(float, float);
  float planet_old_acosf(float);
  void *planet_old_dlopen(char const *, int);
  void *planet_old_dlsym(void *, char const *);
  int planet_old_dlclose(void *);
  char *planet_old_dlerror();
}
__asm__(".symver planet_old_fmodf, fmodf@GLIBC_2.2.5");
__asm__(".symver planet_old_sinh, sinh@GLIBC_2.2.5");
__asm__(".symver planet_old_fmod, fmod@GLIBC_2.2.5");
__asm__(".symver planet_old_atan2f, atan2f@GLIBC_2.2.5");
__asm__(".symver planet_old_acosf, acosf@GLIBC_2.2.5");
__asm__(".symver planet_old_dlopen, dlopen@GLIBC_2.2.5");
__asm__(".symver planet_old_dlsym, dlsym@GLIBC_2.2.5");
__asm__(".symver planet_old_dlclose, dlclose@GLIBC_2.2.5");
__asm__(".symver planet_old_dlerror, dlerror@GLIBC_2.2.5");

PLANET_HIDDEN float fmodf(float x, float y) { return planet_old_fmodf(x, y); }
PLANET_HIDDEN double sinh(double x) { return planet_old_sinh(x); }
PLANET_HIDDEN double fmod(double x, double y) { return planet_old_fmod(x, y); }
PLANET_HIDDEN float atan2f(float y, float x) { return planet_old_atan2f(y, x); }
PLANET_HIDDEN float acosf(float x) { return planet_old_acosf(x); }
PLANET_HIDDEN void *dlopen(char const *file, int mode) { return planet_old_dlopen(file, mode); }
PLANET_HIDDEN void *dlsym(void *lib, char const *name) { return planet_old_dlsym(lib, name); }
PLANET_HIDDEN int dlclose(void *lib) { return planet_old_dlclose(lib); }
PLANET_HIDDEN char *dlerror() { return planet_old_dlerror(); }

// The same for clap-wrapper and the VST3 SDK (2.34, moved from libpthread and
// libdl). Without their headers, which declare dlopen and others differently.
extern "C"
{
  int planet_old_attr_init(void *);
  int planet_old_attr_settype(void *, int);
  int planet_old_attr_destroy(void *);
  int planet_old_trylock(void *);
  int planet_old_clockwait(void *, void *, int, void const *);
  int planet_old_dladdr(void const *, void *);
}
__asm__(".symver planet_old_attr_init, pthread_mutexattr_init@GLIBC_2.2.5");
__asm__(".symver planet_old_attr_settype, pthread_mutexattr_settype@GLIBC_2.2.5");
__asm__(".symver planet_old_attr_destroy, pthread_mutexattr_destroy@GLIBC_2.2.5");
__asm__(".symver planet_old_trylock, pthread_mutex_trylock@GLIBC_2.2.5");
__asm__(".symver planet_old_clockwait, pthread_cond_clockwait@GLIBC_2.30");
__asm__(".symver planet_old_dladdr, dladdr@GLIBC_2.2.5");

#define PLANET_OLD(name, old, params, args) \
  extern "C" __attribute__((visibility("hidden"))) int planet_##old params __asm__(name); \
  int planet_##old params { return planet_old_##old args; }
PLANET_OLD("pthread_mutexattr_init", attr_init, (void *a), (a))
PLANET_OLD("pthread_mutexattr_settype", attr_settype, (void *a, int t), (a, t))
PLANET_OLD("pthread_mutexattr_destroy", attr_destroy, (void *a), (a))
PLANET_OLD("pthread_mutex_trylock", trylock, (void *m), (m))
PLANET_OLD("pthread_cond_clockwait", clockwait, (void *c, void *m, int k, void const *t), (c, m, k, t))
PLANET_OLD("dladdr", dladdr, (void const *p, void *i), (p, i))
