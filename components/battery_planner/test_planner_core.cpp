// Host unit test of the planner core.  build: g++ -O2 -std=c++17 -o t test_planner_core.cpp && ./t
#include "planner_core.h"
#include <cassert>
#include <chrono>
#include <cstdio>

using namespace esphome::battery_planner;

static float sum_pos(const std::vector<float> &v) { float s = 0; for (float x : v) s += x > 0 ? x : 0; return s; }
static float sum_neg(const std::vector<float> &v) { float s = 0; for (float x : v) s += x < 0 ? -x : 0; return s; }

int main() {
  PlannerParams p;  // 5 kWh, 2.4 kW, 15 min, 96 steps
  Planner pl;
  pl.configure(p);
  const int H = p.horizon;
  std::vector<float> load(H, 0.4f), pv(H, 0.0f), price(H, 0.2001f);

  // 1. flat price, no PV: never worth charging from the grid (losses + wear); discharging into the load is fine
  pl.plan(0.5f, load.data(), pv.data(), price.data());
  printf("flat price, no PV: charge %.1f kWh discharge %.1f kWh\n", sum_pos(pl.plan_kw()) * p.dt_h, sum_neg(pl.plan_kw()) * p.dt_h);
  assert(sum_pos(pl.plan_kw()) == 0.0f);

  // 2. cheap night (0.12) then red evening peak (0.70): charge before the peak, discharge in it
  for (int t = 0; t < H; t++) price[t] = t < 24 ? 0.12f : (t >= 60 && t < 80 ? 0.70f : 0.20f);
  pl.plan(0.2f, load.data(), pv.data(), price.data());
  float c_early = 0, d_peak = 0;
  for (int t = 0; t < 24; t++) c_early += std::max(0.f, pl.plan_kw()[t]);
  for (int t = 60; t < 80; t++) d_peak += std::max(0.f, -pl.plan_kw()[t]);
  printf("peak pricing: charge in cheap hours %.1f kWh, discharge in peak %.1f kWh\n", c_early * p.dt_h, d_peak * p.dt_h);
  assert(c_early > 0 && d_peak > 0);

  // 3. PV surplus at flat price: the surplus is stored (exports are worth 0)
  for (int t = 0; t < H; t++) {
    price[t] = 0.2001f;
    const float h = t * 0.25f;
    pv[t] = (h > 8 && h < 16) ? 3.0f : 0.0f;
  }
  pl.plan(0.2f, load.data(), pv.data(), price.data());
  float c_sun = 0;
  for (int t = 32; t < 64; t++) c_sun += std::max(0.f, pl.plan_kw()[t]);
  printf("PV surplus: stored %.1f kWh around noon\n", c_sun * p.dt_h);
  assert(c_sun > 0);

  // 4. the SoC trajectory stays inside the window
  for (float s : pl.soc_trajectory()) assert(s >= p.soc_min - 1e-4f && s <= p.soc_max + 1e-4f);

  // 4b. self-consumption: surplus charges, deficit discharges, never both, powers capped
  for (float load_kw : {0.0f, 0.3f, 1.0f, 5.0f})
    for (float pv_kw : {0.0f, 0.3f, 1.0f, 6.0f}) {
      float c, d;
      self_consumption_power(load_kw, pv_kw, 2.4f, 2.4f, c, d);
      assert(c >= 0 && d >= 0 && c * d == 0.0f && c <= 2.4f && d <= 2.4f);
      const float net = load_kw - pv_kw;
      if (net < 0) assert(std::fabs(c - std::min(-net, 2.4f)) < 1e-6f && d == 0);
      if (net > 0) assert(std::fabs(d - std::min(net, 2.4f)) < 1e-6f && c == 0);
      if (net == 0) assert(c == 0 && d == 0);
    }
  puts("self-consumption OK");

  // 5. timing (PC; the ESP32-S3 is slower, see the compute_time sensor)
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 20; i++) pl.plan(0.5f, load.data(), pv.data(), price.data());
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20;
  printf("plan() on this PC: %.2f ms (grid %d x %d)\n", ms, p.n_soc, 2 * p.n_levels - 1);
  puts("planner_core OK");
  return 0;
}
