#include "planet/links.hpp"
#include <cassert>
#include <cstdio>
using namespace planet;

int main(int argc, char **argv)
{
  assert(argc == 2);
  std::string mode = argv[1];
  destination d{11.35f, 142.2f, 10};
  bool const live = mode == "live";
  if(!live) d.lon = 179.99f;
  auto here = [](map m, destination d) { return m.at(northing(d.lat), d.lon); };
  float canyon = here(earth_tiles::select({}, nullptr), {});
  assert(canyon > 600 && canyon < 1200);
  assert(earth_url({27.988f, -86.925f, 8}, strip{}) ==
         "https://www.openstreetmap.org/?mlat=27.98800&mlon=-86.92500#map=10/27.98800/-86.92500");
  assert(mars_url(strip{}) ==
         "https://trek.nasa.gov/mars/#v=0.1&x=-71.00000&y=-9.50000&z=5&p=urn%3Aogc%3Adef%3Acrs%3AEPSG%3A%3A104905");
  assert(degrees(-0.000001) == "0.00000" && degrees(-0.5) == "-0.50000");
  // Every landmark plays at full level without streaming.
  auto work = std::make_unique<scanner>();
  auto b = std::make_unique<bank>();
  for(landmark const &l : landmarks)
  {
    map const land = earth_tiles::select(l.place, nullptr);
    work->scan(land, project(l.place, strip{}), *b);
    double sum = 0;
    for(int i = 0; i < rows * points; ++i) sum += double(b->data[i]) * b->data[i];
    double const rms = std::sqrt(sum / (rows * points));
    std::printf("%s offline: %.3f RMS%s\n", l.name, rms, land.periodic ? ", world map" : "");
    assert(rms > 0.2);
  }
  assert(earth_tiles::select({27.988f, 86.925f, 10}, nullptr).periodic);
  assert(std::fabs(geographic(northing(85)) - 85) < 1e-6);
  engine e;
  flight f(e);
  f.earth_mode = true;
  f.visit(d);
  f.tiles.online = mode != "cache";
  f.start(globe());
  float out[1600];
  for(int i = 0; i < 2000 && !f.tiles.revision && !f.tiles.failed; ++i)
  {
    f.render(out, 1600);
    usleep(10000);
  }
  auto p = f.tiles.current();
  if(mode == "bad" || mode == "dead" || mode == "zero")
  {
    assert(!p && f.tiles.failed);
    return 0;
  }
  assert(p);
  auto m = earth_tiles::select(d, p);
  float h = here(m,d);
  std::printf("%s: %f m\n", mode.c_str(), h);
  if(live) assert(h < -10000);
  else assert(h == -123 && m.at(northing(d.lat), 180.1) == -123);
  f.offline = true;
  auto render = [&] {
    f.stop();
    e.reset();
    f.start(globe());
    e.note_on(50, 1);
    std::vector<float> x(16000);
    f.render(x.data(), x.size());
    return x;
  };
  auto first = render();
  assert(render() == first);
}
