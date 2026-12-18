// Host unit test of the Tempo response parser.
// build: g++ -std=c++17 -I<ArduinoJson>/src test_tempo_parse.cpp -o t && ./t
#include "tempo_parse.h"
#include <cassert>
#include <cstdio>
using namespace esphome::tempo;

int main() {
  TempoDay d;
  std::string e;
  // the two real responses of the API (2026-12-18)
  assert(parse_tempo_day(R"({"dateJour":"2026-12-18","codeJour":1,"periode":"2026-2027","libCouleur":"Bleu"})", d, e));
  assert(d.date == "2026-12-18" && d.color == Color::BLUE);
  assert(parse_tempo_day(R"({"dateJour":"2026-12-19","codeJour":1,"periode":"2026-2027","libCouleur":"Bleu"})", d, e));
  assert(d.date == "2026-12-19" && d.color == Color::BLUE);
  // other colours, labels in any case
  assert(parse_tempo_day(R"({"dateJour":"2026-12-20","codeJour":3,"libCouleur":"ROUGE"})", d, e) && d.color == Color::RED);
  assert(parse_tempo_day(R"({"dateJour":"2026-12-21","codeJour":2,"libCouleur":"blanc"})", d, e) && d.color == Color::WHITE);
  // label missing: the numeric code is used
  assert(parse_tempo_day(R"({"dateJour":"2026-12-22","codeJour":3})", d, e) && d.color == Color::RED);
  // not defined yet: valid record, unknown colour
  assert(parse_tempo_day(R"({"dateJour":"2026-12-23","codeJour":0,"libCouleur":"Non défini"})", d, e) && d.color == Color::UNKNOWN);
  assert(parse_tempo_day(R"({"dateJour":"2026-12-24","codeJour":0})", d, e) && d.color == Color::UNKNOWN);
  // full timestamp is trimmed to the date
  assert(parse_tempo_day(R"({"dateJour":"2026-12-25T00:00:00+01:00","codeJour":1})", d, e) && d.date == "2026-12-25");
  // errors
  assert(!parse_tempo_day("nope", d, e) && e == "invalid JSON");
  assert(!parse_tempo_day(R"({"codeJour":1})", d, e) && e == "no 'dateJour' in response");
  assert(!parse_tempo_day(R"([])", d, e));
  assert(!parse_tempo_day(R"({"status":"unavailable"})", d, e));
  puts("tempo parse OK");
  return 0;
}
