// build: g++ -std=c++17 -o t test_forecast_math.cpp && ./t
#include "forecast_math.h"
#include <cassert>
#include <cstdio>
using namespace esphome::solar_forecast::forecast_math;
int main() {
  std::vector<std::vector<float>> raw = {{100, 200, 300}, {50, 50, 50}};
  std::vector<int> off = {0, 1};
  auto o = combine(raw, off, {1.0f, 2.0f}, {250.0f, 0}, 5, 0);
  assert(o[0] == 100 && o[1] == 300 && o[2] == 350 && o[3] == 100 && o[4] == 0);  // plane 0 capped at 250
  auto o2 = combine(raw, off, {1, 2}, {0, 0}, 5, 300);
  assert(o2[2] == 300);  // hub cap
  float k = 1;
  for (int i = 0; i < 200; i++) k = calibrate_step(k, 800, 1000);
  assert(k > 0.79f && k < 0.81f);
  assert(calibrate_step(1.0f, 10, 50) == 1.0f);   // too little sun
  float hi = 1;
  for (int i = 0; i < 500; i++) hi = calibrate_step(hi, 5000, 1000);
  assert(hi == 1.5f);                              // clamped
  puts("forecast_math OK");
}
