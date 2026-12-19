// build: g++ -std=c++17 -o t test_pv_model.cpp && ./t
#include "pv_model.h"
#include <cassert>
#include <cstdio>
using namespace esphome::open_weather::pv_model;
int main() {
  assert(azimuth_to_open_weather(180) == 0);
  assert(azimuth_to_open_weather(90) == -90);
  assert(azimuth_to_open_weather(270) == 90);
  assert(std::fabs(azimuth_to_open_weather(0)) == 180);
  assert(raw_power_w(1, 0, 20, 1) == 0);
  const float p = raw_power_w(1.0f, 1000, 25, 1);
  printf("1 kWp, 1000 W/m2, 25 C, 1 m/s: Tcell=%.1f P=%.0f W\n", cell_temperature(25, 1000, 1), p);
  assert(p > 850 && p < 900);
  puts("pv_model OK");
}
