// Host test of the Solcast response parser.
// Build: g++ -std=c++17 -I<ArduinoJson>/src -o t test_solcast_parse.cpp && ./t
#include "solcast_parse.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace esphome::solcast;

static const char *BODY =
    "{\n \"forecasts\": [\n"
    "  {\"pv_estimate\": 0, \"pv_estimate10\": 0, \"pv_estimate90\": 0,"
    " \"period_end\": \"2026-12-20T07:30:00.0000000Z\", \"period\": \"PT30M\"},\n"
    "  {\"pv_estimate\": 0.1234, \"pv_estimate10\": 0.05, \"pv_estimate90\": 0.2,"
    " \"period_end\": \"2026-12-20T08:00:00.0000000Z\", \"period\": \"PT30M\"},\n"
    "  {\"pv_estimate\": 1.5, \"pv_estimate10\": 0.9, \"pv_estimate90\": 2.1,"
    " \"period_end\": \"2026-12-20T08:30:00.0000000Z\", \"period\": \"PT30M\"},\n"
    "  {\"pv_estimate\": null, \"pv_estimate10\": 0.4, \"pv_estimate90\": 0.8,"
    " \"period_end\": \"2026-12-20T09:00:00.0000000Z\", \"period\": \"PT30M\"}\n"
    " ]\n}";

// What a test reads: the values of the estimate asked for
struct TS {
  std::vector<float> raw;
  time_t first{0};
  uint32_t step{0};
};

// Feed the body in chunks of `chunk` bytes
static bool run(const std::string &body, const char *field, uint32_t max_span, size_t chunk, TS &out,
                std::string &err) {
  SolcastStreamParser p(max_span);
  for (size_t i = 0; i < body.size(); i += chunk) {
    if (!p.feed(body.data() + i, std::min(chunk, body.size() - i)))
      break;
  }
  SolcastSeries s;
  if (!p.finish(s, err))
    return false;
  const std::string f = field;
  out.raw = s.pick(f == "pv_estimate10" ? ESTIMATE_P10 : (f == "pv_estimate90" ? ESTIMATE_P90 : ESTIMATE_MEDIAN));
  out.first = s.first;
  out.step = s.step;
  return true;
}

int main() {
  // time helpers
  time_t t;
  assert(parse_iso_utc("1970-01-01T00:00:00Z", t) && t == 0);
  assert(parse_iso_utc("2026-12-20T07:30:00.0000000Z", t) && t == 1797751800);
  time_t t2;
  assert(parse_iso_utc("2026-12-20T07:30:00+00:00", t2) && t2 == t);
  assert(parse_iso_utc("2026-12-20T08:30:00+01:00", t2) && t2 == t);
  assert(parse_iso_utc("2026-12-20T02:30:00-05:00", t2) && t2 == t);
  assert(parse_iso_utc("2024-02-29T23:59:59Z", t) && t == 1709251199);
  assert(!parse_iso_utc("2026-12-20", t) && !parse_iso_utc("garbage", t) && !parse_iso_utc(nullptr, t));
  uint32_t s;
  assert(parse_iso_period("PT30M", s) && s == 1800);
  assert(parse_iso_period("PT60M", s) && s == 3600);
  assert(parse_iso_period("PT1H", s) && s == 3600);
  assert(parse_iso_period("PT1H30M", s) && s == 5400);
  assert(parse_iso_period("PT900S", s) && s == 900);
  assert(!parse_iso_period("P1D", s) && !parse_iso_period("PT", s) && !parse_iso_period("PT5X", s));

  // the whole body at once, then byte by byte and in odd chunks: same result
  for (size_t chunk : {size_t(100000), size_t(1), size_t(7), size_t(64)}) {
    TS o;
    std::string e;
    assert(run(BODY, "pv_estimate", 1000000, chunk, o, e));
    assert(o.raw.size() == 4 && o.step == 1800);
    assert(o.first == 1797751800 - 1800);  // period_end 07:30 -> the first period starts at 07:00
    assert(o.raw[0] == 0 && std::fabs(o.raw[1] - 123.4f) < 0.01f && o.raw[2] == 1500.0f);
    assert(o.raw[3] == 0);  // null -> 0 W
  }
  // other estimates
  {
    TS o;
    std::string e;
    assert(run(BODY, "pv_estimate10", 1000000, 13, o, e) && std::fabs(o.raw[2] - 900.0f) < 0.01f &&
           std::fabs(o.raw[3] - 400.0f) < 0.01f);
    assert(run(BODY, "pv_estimate90", 1000000, 13, o, e) && std::fabs(o.raw[2] - 2100.0f) < 0.01f);
    // p10 / p90 missing from the API: they follow the central estimate
    assert(run("{\"forecasts\":[{\"pv_estimate\":1.5,\"period_end\":\"2026-12-20T07:30:00Z\"}]}",
               "pv_estimate10", 1000000, 4, o, e) &&
           o.raw[0] == 1500.0f);
    // the central estimate itself is required
    assert(!run("{\"forecasts\":[{\"pv_estimate10\":1.5,\"period_end\":\"2026-12-20T07:30:00Z\"}]}",
                "pv_estimate", 1000000, 4, o, e) &&
           e.find("not found") != std::string::npos);
  }
  // early stop once the span is covered (the rest of the body is not needed)
  {
    SolcastStreamParser p(3600);  // two 30 min entries
    const std::string b = BODY;
    bool more = p.feed(b.data(), b.size());
    assert(!more);
    SolcastSeries o;
    std::string e;
    assert(p.finish(o, e) && o.p50.size() == 2 && o.p10.size() == 2 && o.p90.size() == 2);
  }
  // errors
  {
    TS o;
    std::string e;
    assert(!run("{\"response_status\":{\"error_code\":\"InvalidApiKey\"}}", "pv_estimate", 1000000, 5, o, e));
    assert(e == "no forecast entries in the response");
    assert(!run("{\"forecasts\":[{\"pv_estimate\":1,\"period_end\":\"2026-12-20T07:30:00Z\",\"period\":\"PT30M\"},"
                "{\"pv_estimate\":1,\"period_end\":\"2026-12-20T09:00:00Z\",\"period\":\"PT30M\"}]}",
                "pv_estimate", 1000000, 5, o, e));
    assert(e == "gap in the forecast");
    assert(!run("{\"forecasts\":[{\"pv_estimate\":1,\"period_end\":\"2026-12-20T07:30:00Z\",\"period\":\"PT30M\"},"
                "{\"pv_estimate\":1,\"period_end\":\"2026-12-20T08:30:00Z\",\"period\":\"PT60M\"}]}",
                "pv_estimate", 1000000, 5, o, e));
    assert(e == "the period changes inside the forecast");
    // connection cut in the middle of the body
    assert(!run(std::string(BODY).substr(0, 300), "pv_estimate", 1000000, 50, o, e));
    assert(e == "truncated response");
    assert(!run("{\"forecasts\":[{\"pv_estimate\":1,\"period_end\":\"nope\"}]}", "pv_estimate", 1000000, 5, o, e));
    assert(e == "invalid period_end");
    assert(!run("not json at all", "pv_estimate", 1000000, 5, o, e));
    // braces and escaped quotes inside strings must not confuse the depth counter
    assert(run("{\"forecasts\":[{\"note\":\"a } \\\" ] {\",\"pv_estimate\":2,"
               "\"period_end\":\"2026-12-20T07:30:00Z\",\"period\":\"PT30M\"}]}",
               "pv_estimate", 1000000, 3, o, e));
    assert(o.raw.size() == 1 && o.raw[0] == 2000.0f);
    // negative values are clamped to 0
    assert(run("{\"forecasts\":[{\"pv_estimate\":-0.2,\"period_end\":\"2026-12-20T07:30:00Z\"}]}", "pv_estimate", 100,
               4, o, e) &&
           o.raw[0] == 0.0f);
    // an entry larger than the safety limit is refused
    std::string big = "{\"forecasts\":[{\"x\":\"" + std::string(2000, 'a') + "\"}]}";
    assert(!run(big, "pv_estimate", 1000000, 100, o, e) && e == "forecast entry too large");
  }
  // a 14 day response (672 entries, ~85 kB): only the first 48 h are kept and the reading stops early
  {
    std::string big = "{\"forecasts\":[";
    time_t end = 1797751800;
    for (int i = 0; i < 672; i++, end += 1800) {
      struct tm g;
      gmtime_r(&end, &g);
      char e[160];
      snprintf(e, sizeof(e),
               "%s{\"pv_estimate\":%.4f,\"pv_estimate10\":%.4f,\"pv_estimate90\":%.4f,"
               "\"period_end\":\"%04d-%02d-%02dT%02d:%02d:%02d.0000000Z\",\"period\":\"PT30M\"}",
               i ? "," : "", 0.001 * i, 0.0005 * i, 0.002 * i, g.tm_year + 1900, g.tm_mon + 1, g.tm_mday, g.tm_hour,
               g.tm_min, g.tm_sec);
      big += e;
    }
    big += "]}";
    assert(big.size() > 80000);
    SolcastStreamParser p(48 * 3600);
    size_t consumed = 0;
    for (; consumed < big.size(); consumed += 1024) {
      if (!p.feed(big.data() + consumed, std::min<size_t>(1024, big.size() - consumed)))
        break;
    }
    SolcastSeries o;
    std::string e;
    assert(p.finish(o, e) && o.p50.size() == 96);
    assert(consumed < 20000);  // stopped long before the end of the body
    assert(std::fabs(o.p50[95] - 95.0f) < 0.01f && std::fabs(o.pick(ESTIMATE_P90)[95] - 190.0f) < 0.01f);
    printf("14-day body: %zu bytes, stopped after %zu bytes, %zu values kept\n", big.size(), consumed, o.p50.size());
  }
  puts("solcast parse OK");
  return 0;
}
