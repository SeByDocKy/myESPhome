#pragma once
// Pure C++ helpers of the hub (no ESPHome dependency, unit-testable on a PC).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace esphome {
namespace solar_forecast {
namespace forecast_math {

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

/// One calibration step: exponential smoothing of a measured/modelled ratio, clamped to 0.5..1.5.
inline float calibrate_step(float k, float measured_w, float modelled_w, float alpha = 0.05f) {
  if (!(modelled_w > 100.0f) || !(measured_w >= 0.0f) || std::isnan(measured_w))
    return k;  // too little sun for a meaningful ratio
  const float ratio = measured_w / modelled_w;
  const float nk = k + alpha * (ratio - k);
  return std::min(std::max(nk, 0.5f), 1.5f);
}

}  // namespace forecast_math
}  // namespace solar_forecast
}  // namespace esphome
