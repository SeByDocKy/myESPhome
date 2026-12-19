#pragma once
// Parsing of an Open-Meteo "minutely_15" response into a raw PV power vector.
// Depends only on ArduinoJson and pv_model.h, so it can be unit-tested on a PC.
#include <ArduinoJson.h>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include "pv_model.h"

namespace esphome {
namespace open_weather {

struct ParsedPlane {
  std::vector<float> raw;  // W per step, efficiency = 1, calibration = 1
  time_t first{0};         // epoch of raw[0] as reported by the API
  uint32_t step{900};      // seconds
};

/// Returns true on success; on failure `error` says why.
inline bool parse_open_weather(const std::string &body, float kwp, ParsedPlane &out, std::string &error) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    error = "invalid JSON";
    return false;
  }
  JsonObject root = doc.as<JsonObject>();
  if (root["error"].is<bool>() && root["error"].as<bool>()) {
    error = std::string("API error: ") + (root["reason"] | "unknown");
    return false;
  }
  JsonObject m = root["minutely_15"];
  if (m.isNull()) {
    error = "no 'minutely_15' object in response";
    return false;
  }
  JsonArray t = m["time"];
  JsonArray ta = m["temperature_2m"];
  JsonArray ws = m["wind_speed_10m"];
  JsonArray gi = m["global_tilted_irradiance"];
  if (t.isNull() || gi.isNull() || t.size() < 2 || gi.size() != t.size()) {
    error = "missing or inconsistent arrays (time / global_tilted_irradiance)";
    return false;
  }
  const long long t0 = t[0].as<int64_t>();
  const long long t1 = t[1].as<int64_t>();
  if (t1 <= t0 || t0 < 1700000000LL) {
    error = "invalid time axis";
    return false;
  }
  out.step = static_cast<uint32_t>(t1 - t0);
  out.first = static_cast<time_t>(t0);
  out.raw.assign(t.size(), 0.0f);
  for (size_t i = 0; i < t.size(); i++) {
    // null values (end of the model horizon) are treated as 0 W
    const float g = gi[i].isNull() ? 0.0f : gi[i].as<float>();
    const float tamb = (ta.isNull() || ta[i].isNull()) ? 15.0f : ta[i].as<float>();
    const float wind = (ws.isNull() || ws[i].isNull()) ? 1.0f : ws[i].as<float>();
    out.raw[i] = pv_model::raw_power_w(kwp, g, tamb, wind);
  }
  return true;
}

}  // namespace open_weather
}  // namespace esphome
