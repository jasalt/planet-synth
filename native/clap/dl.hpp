// dlopen for the test hosts, also on Windows.
#pragma once
#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <string>
  #define RTLD_NOW 0
  #define RTLD_LOCAL 0
inline void *dlopen(char const *file, int) { return reinterpret_cast<void *>(LoadLibraryA(file)); }
inline void *dlsym(void *lib, char const *name)
{
  return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(lib), name));
}
inline char const *dlerror()
{
  static std::string text;
  text = "LoadLibrary error " + std::to_string(GetLastError());
  return text.c_str();
}
#else
  #include <dlfcn.h>
#endif
