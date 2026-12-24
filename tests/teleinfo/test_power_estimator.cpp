// Host-side test of PowerEstimator against a synthetic Linky.
// Build & run:  g++ -std=c++17 -O2 -I../../components/teleinfo test_power_estimator.cpp -o test && ./test
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <functional>
#include "power_estimator.h"

using esphome::teleinfo::PowerEstimator;

struct Load { double p, cos; };  // active power W, power factor
struct Stats { double sae{0}, sse{0}; int n{0}; void add(double e) { sae += std::fabs(e); sse += e * e; n++; }
  double mae() const { return n ? sae / n : 0; } double rmse() const { return n ? std::sqrt(sse / n) : 0; } };

static uint32_t rng_state = 12345;
static double rnd() { rng_state = rng_state * 1664525u + 1013904223u; return (rng_state >> 8) / 16777216.0; }

static int g_frame_s = 1;       // one frame every g_frame_s seconds (the real Linky sends one every ~2 s)
static double g_max_edge = -1;  // when >= 0 also check the edge MAE

// Returns number of failed checks
static int run(const char *name, int seconds, std::function<Load(int)> profile, uint32_t subscribed, double settle_s,
               double max_mae_cos, bool check, double p_keep = 1.0) {
  PowerEstimator est;
  est.configure(0.85f, 12);
  est.set_subscribed_power(subscribed);
  double energy_wh = 123456.0;  // true, fractional
  uint32_t now = 100000;
  Stats s_cos, s_edge, s_s, s_fix;
  double cos_final = 0;
  for (int t = 0; t < seconds; t++) {
    uint32_t period = 1000 + (uint32_t)(rnd() * 24) - 12;  // +-12 ms jitter
    now += period;
    Load l = profile(t);
    energy_wh += l.p * period / 3.6e6;
    double S = l.p / l.cos;
    if (t % g_frame_s) continue;
    if (p_keep < 1.0 && rnd() > p_keep) continue;  // frame lost on the UART
    // Linky: apparent power is an integer, active energy index is an integer (floor)
    auto o = est.on_frame(now, (uint32_t)std::lround(S), (uint64_t)std::floor(energy_wh));
    if (t < settle_s) continue;
    s_s.add(S - l.p);
    s_fix.add(S * 0.85 - l.p);
    if (o.p_cosphi_valid) s_cos.add(o.p_cosphi - l.p);
    if (o.p_edge_valid) s_edge.add(o.p_edge - l.p);
    cos_final = o.cosphi;
  }
  printf("%-34s  MAE[W]  S-as-P:%7.1f  fixed0.85:%7.1f  cosphi-est:%7.1f  edge:%7.1f   (final cos=%.3f)\n", name, s_s.mae(),
         s_fix.mae(), s_cos.mae(), s_edge.mae(), cos_final);
  if (g_max_edge >= 0 && s_edge.mae() > g_max_edge) { printf("  FAIL: edge MAE %.1f > %.1f\n", s_edge.mae(), g_max_edge); return 1; }
  if (check && s_cos.mae() > max_mae_cos) { printf("  FAIL: cosphi-est MAE %.1f > %.1f\n", s_cos.mae(), max_mae_cos); return 1; }
  return 0;
}


// Signed scenario (zero-injection): a load plus an inverter that follows it with a slow random
// offset. The consumer meter reports 0 VA and freezes its index while the net power is negative.
static int run_signed(const char *name, double sigma, double hob_w, bool check) {
  PowerEstimator est;
  est.configure(0.85f, 12);
  est.set_subscribed_power(6000);
  double energy = 5000.0, lp = 300.0, pinv = 300.0, noise = 0.0, off = 0.0;
  int next_off = 0;
  uint32_t now = 100000;
  Stats s_f, s_c, s_e;
  int sign_ok = 0, sign_n = 0;
  for (int t = 0; t < 7200; t++) {
    now += 1000;
    noise = 0.9 * noise + sigma * (rnd() - 0.5) * 2.0 * 0.436;
    double hob = (hob_w > 0 && ((t / 5) % 2 == 0)) ? hob_w : 0.0;
    double pl = std::max(20.0, 300.0 + noise) + hob;
    double q = 60.0 + 0.3 * pl;
    if (t >= next_off) { off = (rnd() - 0.5) * 2.0 * 200.0; next_off = t + 30 + (int)(rnd() * 120); }
    lp += (pl - lp) * (1.0 - std::exp(-1.0 / 10.0));
    double u = std::min(1000.0, std::max(0.0, lp + off));
    pinv += (u - pinv) * (1.0 - std::exp(-1.0 / 3.0));
    double net = pl - pinv;
    double S = 0.0;
    if (net > 0) { energy += net / 3600.0; S = std::hypot(net, q); }
    auto o = est.on_frame(now, (uint32_t)std::lround(S), (uint64_t)std::floor(energy));
    if (t < 900) continue;
    if (o.p_fusion_valid) {
      s_f.add(o.p_fusion - net);
      sign_n++;
      if ((o.p_fusion < 0) == (net < 0)) sign_ok++;
    }
    if (o.p_cosphi_valid) s_c.add(o.p_cosphi - net);
    if (o.p_edge_valid) s_e.add(o.p_edge - net);
  }
  double sign_pct = sign_n ? 100.0 * sign_ok / sign_n : 0;
  printf("%-34s  MAE[W]  cosphi-est:%7.1f  edge:%7.1f  fusion:%7.1f   fusion sign ok: %.1f %%\n", name, s_c.mae(), s_e.mae(),
         s_f.mae(), sign_pct);
  if (check && sign_pct < 90.0) { printf("  FAIL: fusion sign accuracy %.1f %% < 90 %%\n", sign_pct); return 1; }
  return 0;
}

int main() {
  int fails = 0;
  // 1. Constant 1500 W, cos 0.90
  fails += run("constant 1500W cos0.90", 1800, [](int) { return Load{1500, 0.90}; }, 6000, 300, 20, true);
  // 2. Constant 300 W, cos 0.70 (the fixed 0.85 guess is wrong here)
  fails += run("constant 300W cos0.70", 3600, [](int) { return Load{300, 0.70}; }, 6000, 900, 15, true);
  // 3. Resistive heater cycling 2000 W cos 1.0 on top of 250 W cos 0.6 background
  fails += run("heater cycling over background", 7200, [](int t) {
    double pb = 250, cb = 0.6; double ph = ((t / 600) % 2) ? 2000 : 0;
    double p = pb + ph; double q = pb * std::tan(std::acos(cb)); double S = std::sqrt(p * p + q * q);
    return Load{p, p / S}; }, 6000, 900, 60, true);
  // 4. Mixed: fridge compressor 120 W cos0.6 cycling, induction hob 1800 W cos0.98 for 10 min, light 100 W cos1
  fails += run("mixed household", 7200, [](int t) {
    double p = 100, q = 0;
    if ((t / 900) % 2 == 0) { p += 120; q += 120 * std::tan(std::acos(0.6)); }
    if (t > 3000 && t < 3600) { p += 1800; q += 1800 * std::tan(std::acos(0.98)); }
    double S = std::sqrt(p * p + q * q); return Load{p, p / S}; }, 6000, 900, 80, true);
  // 5. Near zero: 30 W standby cos 0.5
  fails += run("standby 30W cos0.50", 7200, [](int) { return Load{30, 0.50}; }, 6000, 1800, 40, false);
  // 5b. Lossy link: only a fraction of the frames reach the estimator (UART overruns, CRC errors)
  fails += run("mixed household, 30% frames kept", 7200, [](int t) {
    double p = 100, q = 0;
    if ((t / 900) % 2 == 0) { p += 120; q += 120 * std::tan(std::acos(0.6)); }
    if (t > 3000 && t < 3600) { p += 1800; q += 1800 * std::tan(std::acos(0.98)); }
    double S = std::sqrt(p * p + q * q); return Load{p, p / S}; }, 6000, 900, 90, true, 0.30);
  fails += run("1500W cos0.90, 15% frames kept", 3600, [](int) { return Load{1500, 0.90}; }, 6000, 600, 35, true, 0.15);
  // 5c. Real Linky rhythm: one frame every 2 s. At high power the index jumps by 2-3 Wh per frame
  g_frame_s = 2;
  g_max_edge = 250;
  fails += run("2 s frames, 4000W cos0.99", 1800, [](int) { return Load{4000, 0.99}; }, 6000, 300, 60, true);
  fails += run("2 s frames, 5200W cos0.95", 1800, [](int) { return Load{5200, 0.95}; }, 9000, 300, 80, true);
  g_max_edge = 40;
  fails += run("2 s frames, 600W cos0.80", 3600, [](int) { return Load{600, 0.80}; }, 6000, 600, 40, true);
  g_max_edge = -1; g_frame_s = 1;
  // 6. Lost frames recovery (gap) -> must not crash / produce NaN
  {
    PowerEstimator est; est.configure(0.85f, 12); uint32_t now = 0; double e = 1000;
    bool bad = false;
    for (int t = 0; t < 600; t++) {
      now += (t == 300) ? 30000 : 1000; e += 1000.0 * 1000 / 3.6e6;
      auto o = est.on_frame(now, 1000, (uint64_t)e);
      if (o.cosphi_valid && !(o.cosphi >= 0 && o.cosphi <= 1.0001)) bad = true;
      if (o.p_edge_valid && !(o.p_edge >= 0 && std::isfinite(o.p_edge))) bad = true;
    }
    printf("%-34s  %s\n", "frame gap / counter glitch", bad ? "FAIL" : "ok"); fails += bad;
    // Energy index going backwards (meter reset) must be tolerated
    auto o = est.on_frame(now + 1000, 1000, 5);
    printf("%-34s  %s\n", "index going backwards", (!o.p_cosphi_valid && !o.p_edge_valid) ? "ok" : "FAIL");
    if (o.p_cosphi_valid) fails++;
  }
  // 7. Signed scenarios (active power can be negative, the consumer meter reports 0 VA when injecting)
  fails += run_signed("signed, sigma 5 W", 5, 0, true);
  fails += run_signed("signed, sigma 40 W", 40, 0, true);
  fails += run_signed("signed, sigma 40 W + 1 kW hob", 40, 1000, true);
  printf("%s\n", fails ? "SOME TESTS FAILED" : "ALL TESTS PASSED");
  return fails ? 1 : 0;
}
