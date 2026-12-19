#pragma once
// Pure C++ PV model helpers: no ESPHome dependency, so they can be unit-tested on a PC.
#include <algorithm>
#include <cmath>

namespace esphome {
namespace open_weather {
namespace pv_model {

constexpr float GAMMA_PMAX = -0.004f;  // power temperature coefficient (1/K), crystalline silicon
constexpr float FAIMAN_U0 = 25.0f;     // W/(m2 K)
constexpr float FAIMAN_U1 = 6.84f;     // W s/(m3 K)

/// Compass azimuth (0 = N, 90 = E, 180 = S, 270 = W) -> Open-Meteo azimuth (0 = S, -90 = E, 90 = W, +-180 = N).
inline float azimuth_to_open_weather(float compass) {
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

}  // namespace pv_model
}  // namespace open_weather
}  // namespace esphome
