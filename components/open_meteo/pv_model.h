#pragma once
// Pure C++ PV model helpers: no ESPHome dependency, so they can be unit-tested on a PC.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace esphome {
namespace open_meteo {
namespace pv_model {

constexpr float GAMMA_PMAX = -0.004f;  // power temperature coefficient (1/K), crystalline silicon
constexpr float FAIMAN_U0 = 25.0f;     // W/(m2 K)
constexpr float FAIMAN_U1 = 6.84f;     // W s/(m3 K)

/// Compass azimuth (0 = N, 90 = E, 180 = S, 270 = W) -> Open-Meteo azimuth (0 = S, -90 = E, 90 = W, +-180 = N).
inline float azimuth_to_open_meteo(float compass) {
  float a = std::fmod(compass - 180.0f, 360.0f);
  if (a > 180.0f)
    a -= 360.0f;
  if (a <= -180.0f)
    a += 360.0f;
  return a;
}

/// Faiman cell temperature (deg C).
inline float cell_temperature(float t_amb, float g_wm2, float wind_ms) {
  return t_amb + g_wm2 / (FAIMAN_U0 + FAIMAN_U1 * std::max(wind_ms, 0.0f));
}

/// DC power (W) of an array for plane-of-array irradiance, before efficiency/calibration factors.
inline float raw_power_w(float kwp, float g_wm2, float t_amb, float wind_ms) {
  if (!(g_wm2 > 0.0f) || !(kwp > 0.0f))
    return 0.0f;
  const float tc = cell_temperature(t_amb, g_wm2, wind_ms);
  const float p = kwp * 1000.0f * (g_wm2 / 1000.0f) * (1.0f + GAMMA_PMAX * (tc - 25.0f));
  return std::max(p, 0.0f);
}

/// Combine per-plane raw vectors into one AC forecast.
/// raw[i] is plane i's vector, whose element 0 is at index offset[i] of the common grid.
/// factor[i] = hub efficiency * plane efficiency * calibration; cap[i] <= 0 means no cap.
inline std::vector<float> combine(const std::vector<std::vector<float>> &raw, const std::vector<int> &offset,
                                  const std::vector<float> &factor, const std::vector<float> &cap, size_t length,
                                  float hub_cap) {
  std::vector<float> out(length, 0.0f);
  for (size_t i = 0; i < raw.size(); i++) {
    for (size_t j = 0; j < raw[i].size(); j++) {
      const long k = static_cast<long>(j) + offset[i];
      if (k < 0 || k >= static_cast<long>(length))
        continue;
      float v = raw[i][j];
      if (std::isnan(v))
        v = 0.0f;
      v *= factor[i];
      if (cap[i] > 0.0f)
        v = std::min(v, cap[i]);
      out[k] += v;
    }
  }
  if (hub_cap > 0.0f)
    for (auto &v : out)
      v = std::min(v, hub_cap);
  return out;
}

/// One calibration step: exponential smoothing of a measured/modelled ratio, clamped.
inline float calibrate_step(float k, float measured_w, float modelled_w, float alpha = 0.05f) {
  if (!(modelled_w > 100.0f) || !(measured_w >= 0.0f) || std::isnan(measured_w))
    return k;  // too little sun for a meaningful ratio
  const float ratio = measured_w / modelled_w;
  float nk = k + alpha * (ratio - k);
  return std::min(std::max(nk, 0.5f), 1.5f);
}

}  // namespace pv_model
}  // namespace open_meteo
}  // namespace esphome
