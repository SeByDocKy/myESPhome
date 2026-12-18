#pragma once
// Parsing of the api-couleur-tempo.fr "jourTempo" response, e.g.
//   {"dateJour":"2026-12-19","codeJour":1,"periode":"2026-2027","libCouleur":"Bleu"}
// Depends only on ArduinoJson, so it can be unit-tested on a PC.
#include <ArduinoJson.h>
#include <cctype>
#include <cstdint>
#include <string>

namespace esphome {
namespace tempo {

enum class Color : uint8_t { UNKNOWN = 0, BLUE = 1, WHITE = 2, RED = 3 };

inline const char *color_name(Color c) {
  switch (c) {
    case Color::BLUE: return "blue";
    case Color::WHITE: return "white";
    case Color::RED: return "red";
    default: return "unknown";
  }
}

struct TempoDay {
  std::string date;  // "YYYY-MM-DD" as reported by the API
  Color color{Color::UNKNOWN};
};

inline std::string lower_(std::string s) {
  for (auto &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

/// Colour from the French label (Bleu / Blanc / Rouge, any case); UNKNOWN for anything else.
inline Color color_from_label(const std::string &label) {
  const std::string l = lower_(label);
  if (l == "bleu" || l == "blue")
    return Color::BLUE;
  if (l == "blanc" || l == "white")
    return Color::WHITE;
  if (l == "rouge" || l == "red")
    return Color::RED;
  return Color::UNKNOWN;
}

/// Colour from the numeric code (1 = blue, 2 = white, 3 = red; 0 = not defined yet).
inline Color color_from_code(int code) {
  switch (code) {
    case 1: return Color::BLUE;
    case 2: return Color::WHITE;
    case 3: return Color::RED;
    default: return Color::UNKNOWN;
  }
}

/// Returns true if the body is a valid day record (the colour may still be UNKNOWN when the day is not
/// defined yet). On failure `error` says why.
inline bool parse_tempo_day(const std::string &body, TempoDay &out, std::string &error) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    error = "invalid JSON";
    return false;
  }
  JsonObject root = doc.as<JsonObject>();
  if (root.isNull() || !root["dateJour"].is<const char *>()) {
    error = "no 'dateJour' in response";
    return false;
  }
  out.date = root["dateJour"].as<const char *>();
  if (out.date.size() > 10)
    out.date.resize(10);  // tolerate a full ISO timestamp
  Color c = Color::UNKNOWN;
  if (root["libCouleur"].is<const char *>())
    c = color_from_label(root["libCouleur"].as<const char *>());
  if (c == Color::UNKNOWN && root["codeJour"].is<int>())
    c = color_from_code(root["codeJour"].as<int>());
  out.color = c;
  return true;
}

}  // namespace tempo
}  // namespace esphome
