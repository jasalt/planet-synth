#include "planet/earth.hpp"
#ifdef _WIN32
  #include "planet/win.hpp"
#elif defined(__EMSCRIPTEN__)
  #include "web/web.hpp"
#else
  #include <curl/curl.h>
  #include <dlfcn.h>
  #include <sys/stat.h>
#endif
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 256
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

extern "C" unsigned char const earth[], earth_end[], canyon[], canyon_end[], everest[], everest_end[], fjords[], fjords_end[];

namespace planet
{
  namespace
  {
    using tile = std::vector<std::int16_t>;
    using bytes = std::vector<unsigned char>;
    constexpr int limit = 512 * 1024;
    tile decode(unsigned char const *data, int n)
    {
      if(n < 33 || std::memcmp(data, "\211PNG\r\n\032\n", 8) || data[24] != 8 || data[25] != 2) return {};
      int w, h, channels;
      auto *rgb = stbi_load_from_memory(data, n, &w, &h, &channels, 3);
      tile result;
      if(rgb && w == 256 && h == 256)
      {
        result.resize(w * h);
        for(int i = 0; i < w * h; ++i)
          result[i] = std::min(32767, rgb[i*3] * 256 + rgb[i*3+1] - 32768 + (rgb[i*3+2] >= 128));
      }
      stbi_image_free(rgb);
      return result;
    }

    // Tiles for landmarks that are too small for the world map.
    struct embedded { int z, x, y; unsigned char const *data, *end; };
    embedded const embedded_tiles[] = {
      { 8, 48, 100, canyon, canyon_end },
      { 8, 189, 107, everest, everest_end },
      { 7, 66, 36, fjords, fjords_end },
    };
    // Decoded once. nullptr if the tile is not embedded.
    tile const *find_embedded(int z, int x, int y)
    {
      static auto const decoded = [] {
        std::vector<tile> all;
        for(auto const &t : embedded_tiles) all.push_back(decode(t.data, int(t.end - t.data)));
        return all;
      }();
      for(std::size_t i = 0; i < decoded.size(); ++i)
        if(auto const &t = embedded_tiles[i]; t.z == z && t.x == x && t.y == y) return &decoded[i];
      return nullptr;
    }

#ifdef _WIN32
    struct http : win::http
    {
      bytes get(std::string const &url, earth_tiles &owner)
      {
        return win::http::get(url, limit, [&owner] { return owner.online.load(); });
      }
    };

    std::string cache_dir()
    {
      std::string path = win::env(L"XDG_CACHE_HOME");
      if(path.empty()) path = win::env(L"LOCALAPPDATA");
      if(path.empty()) return {};
      path += "/planet-synth/";
      win::make_folder(path);
      return path;
    }
    std::FILE *open_tile(std::string const &file) { return win::open(file, L"rb"); }
    void save(std::string const &file, bytes const &data) { win::save(file, data); }
#elif defined(__EMSCRIPTEN__)
    struct http
    {
      bytes get(std::string const &url, earth_tiles &) { return web::get(url, limit); }
    };
    std::string cache_dir() { return {}; } // the browser has its own cache
    std::FILE *open_tile(std::string const &) { return nullptr; }
    void save(std::string const &, bytes const &) {}
#else
    // Resolve only on opt-in: hosts need not ship curl to open the plugin.
    struct http
    {
#ifdef __APPLE__
      void *lib = dlopen("/usr/lib/libcurl.4.dylib", RTLD_NOW | RTLD_LOCAL); // part of macOS
#else
      void *lib = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
#endif
#define CURL_FN(f) decltype(&f) f##_ptr = lib ? reinterpret_cast<decltype(&f)>(dlsym(lib, #f)) : nullptr
      CURL_FN(curl_easy_init);
      CURL_FN(curl_easy_setopt);
      CURL_FN(curl_easy_perform);
      CURL_FN(curl_easy_cleanup);
#undef CURL_FN
      CURL *handle = curl_easy_init_ptr && curl_easy_setopt_ptr && curl_easy_perform_ptr && curl_easy_cleanup_ptr ? curl_easy_init_ptr() : nullptr;
      ~http()
      {
        if(handle) curl_easy_cleanup_ptr(handle);
        if(lib) dlclose(lib);
      }
      static size_t receive(char *p, size_t a, size_t b, void *ctx)
      {
        auto &v = *static_cast<bytes *>(ctx);
        if(a*b > limit - v.size()) return 0;
        v.insert(v.end(), p, p + a*b);
        return a*b;
      }
      static int cancel(void *ctx, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
      {
        return !static_cast<earth_tiles *>(ctx)->online.load();
      }
      bytes get(std::string const &url, earth_tiles &owner)
      {
        bytes data;
        data.reserve(limit);
        if(!handle || !owner.online ||
           curl_easy_setopt_ptr(handle, CURLOPT_URL, url.c_str()) ||
           curl_easy_setopt_ptr(handle, CURLOPT_NOSIGNAL, 1L) ||
           curl_easy_setopt_ptr(handle, CURLOPT_TIMEOUT_MS, 4000L) ||
           curl_easy_setopt_ptr(handle, CURLOPT_FAILONERROR, 1L) ||
           curl_easy_setopt_ptr(handle, CURLOPT_WRITEFUNCTION, receive) ||
           curl_easy_setopt_ptr(handle, CURLOPT_WRITEDATA, &data) ||
           curl_easy_setopt_ptr(handle, CURLOPT_NOPROGRESS, 0L) ||
           curl_easy_setopt_ptr(handle, CURLOPT_XFERINFOFUNCTION, cancel) ||
           curl_easy_setopt_ptr(handle, CURLOPT_XFERINFODATA, &owner) ||
           curl_easy_perform_ptr(handle)) return {};
        return data;
      }
    };

    std::string cache_dir()
    {
      char const *xdg = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
      std::string path = xdg && *xdg ? xdg : home ? std::string(home) + "/.cache" : "";
      if(path.empty() || path.front() != '/') return {};
      mkdir(path.c_str(), 0700);
      path += "/planet-synth/";
      mkdir(path.c_str(), 0700);
      return path;
    }
    std::FILE *open_tile(std::string const &file) { return fopen(file.c_str(), "rb"); }
    void save(std::string const &file, bytes const &data)
    {
      std::string temp = file + ".XXXXXX";
      int fd = mkstemp(temp.data());
      if(fd < 0) return;
      bool ok = write(fd, data.data(), data.size()) == ssize_t(data.size());
      if(close(fd) || !ok || rename(temp.c_str(), file.c_str())) unlink(temp.c_str());
    }
#endif
    int col(destination d) { return std::min((1 << d.zoom)-1, int((d.lon + 180.0) / span(d.zoom))); }
    int row(destination d) { return int((180 - northing(d.lat)) / span(d.zoom)); }
  }

  map globe()
  {
    static auto const base = decode(earth, earth_end - earth);
    return { base.data(), 256, 256, 180, -180, 256.0 / 360, true };
  }

  struct earth_tiles::loader
  {
    earth_tiles &owner;
    std::mutex gate;
    std::shared_ptr<patch const> published;
    destination wanted;
    bool active = false, streaming = false;
    std::atomic<unsigned> generation{ 0 };
    std::atomic<bool> stop{ false };
    std::thread worker;
    std::unique_ptr<http> client;
    std::map<std::string, tile> memory;

    explicit loader(earth_tiles &owner) : owner(owner) {}
    ~loader()
    {
      stop = true;
      if(worker.joinable()) worker.join();
    }
    tile fetch(int z, int x, int y, bool network)
    {
      if(auto const *t = find_embedded(z, x, y)) return *t;
      auto const key = std::to_string(z) + "/" + std::to_string(x) + "/" + std::to_string(y) + ".png";
      if(memory.contains(key)) return memory.at(key);
      char const *custom = getenv("PLANET_TILES_URL");
      std::string const base = custom ? custom : "https://s3.amazonaws.com/elevation-tiles-prod/terrarium";
      if(!base.starts_with("https://") && !base.starts_with("http://127.0.0.1:")) return {};
      auto name = key;
      std::replace(name.begin(), name.end(), '/', '-');
      auto const dir = cache_dir(), file = dir + std::to_string(std::hash<std::string>{}(base)) + "-" + name;
      tile t;
      if(!dir.empty())
        if(auto *f = open_tile(file))
        {
          bytes data(limit);
          auto n = fread(data.data(), 1, limit, f);
          fclose(f);
          if(n < limit) t = decode(data.data(), n);
        }
      if(t.empty() && network && owner.online)
      {
        if(!client) client = std::make_unique<http>();
        auto data = client->get(base + "/" + key, owner);
        t = decode(data.data(), data.size());
        if(!t.empty() && !dir.empty()) save(file, data);
      }
      if(!t.empty()) memory[key] = t;
      return t;
    }
    void run()
    {
      unsigned seen = 0;
      while(!stop)
      {
        if(seen == generation) { usleep(30000); continue; }
        destination d;
        bool net;
        {
          std::lock_guard lock(gate);
          seen = generation;
          if(!active || (!streaming && published && published->z == wanted.zoom && published->x == col(wanted) && published->y == row(wanted))) continue;
          d = wanted;
          net = streaming;
        }
        if(memory.size() > 32) memory.clear();
        int const n = 1 << d.zoom;
        auto next = std::make_shared<patch>(patch{d.zoom, col(d), row(d), tile(768*768)});
        int count = 0;
        for(int k : {4,1,3,5,7,0,2,6,8})
        {
          if(stop || seen != generation) break;
          int const x = (next->x + k%3 - 1 + n) % n, y = std::clamp(next->y + k/3 - 1, 0, n-1);
          auto t = fetch(d.zoom, x, y, net);
          if(t.empty() || (d.zoom == 10 && std::all_of(t.begin(), t.end(), [](auto v) { return v == 0; }))) continue;
          for(int r = 0; r < 256; ++r)
            std::copy_n(t.data() + r*256, 256, next->pixels.data() + (k/3*256 + r)*768 + k%3*256);
          owner.loaded = ++count;
        }
        if(stop || seen != generation) continue;
        // Never splice a missing tile into a waveform. Publish a complete
        // neighbourhood in one go, retaining the previous one during travel.
        owner.failed = net && count < 9;
        if(count == 9)
        {
          std::lock_guard lock(gate);
          if(seen != generation) continue;
          published = next;
          ++owner.revision;
        }
      }
    }
  };

  earth_tiles::earth_tiles() : impl(new loader(*this)) {}
  earth_tiles::~earth_tiles() { online = false; impl.reset(); }
  void earth_tiles::shutdown() { online = false; impl.reset(); }
  void earth_tiles::restore(std::shared_ptr<patch const> p)
  {
    online = false;
    std::lock_guard lock(impl->gate);
    if(p)
    {
      double step = span(p->z);
      impl->wanted = {float(geographic(180 - (p->y+.5)*step)), float((p->x+.5)*step-180), p->z};
    }
    impl->published = std::move(p);
    impl->active = bool(impl->published);
    loaded = impl->active ? 9 : 0;
    failed = false;
    impl->streaming = false;
    ++impl->generation;
    ++revision;
  }
  void earth_tiles::request(destination d)
  {
    auto &l = *impl;
    std::lock_guard lock(l.gate);
    if(l.active && l.streaming == online && l.wanted.zoom == d.zoom && col(l.wanted) == col(d) && row(l.wanted) == row(d)) return;
    l.active = true;
    l.wanted = d;
    l.streaming = online;
    loaded = 0;
    failed = false;
    ++l.generation;
    if(!l.worker.joinable()) l.worker = std::thread([&l] { l.run(); });
  }
  std::shared_ptr<patch const> earth_tiles::current()
  {
    std::lock_guard lock(impl->gate);
    return impl->published;
  }
  map earth_tiles::select(destination d, std::shared_ptr<patch const> const &p)
  {
    if(p && p->z == d.zoom && std::abs((d.lon + 180.0) / span(d.zoom) - p->x - 0.5) < 0.95 &&
       std::abs((180 - northing(d.lat)) / span(d.zoom) - p->y - 0.5) < 0.95) return p->view();
    double const step = span(d.zoom);
    if(auto const *t = find_embedded(d.zoom, col(d), row(d)))
      return { t->data(), 256, 256, 180 - row(d) * step, col(d) * step - 180, 256 / step };
    return globe();
  }
}
