#include "open_weather_parse.h"  // build: g++ -std=c++17 -I<ArduinoJson>/src test_parse.cpp
#include <cassert>
#include <cstdio>
using namespace esphome::open_weather;
int main(){
  ParsedPlane p; std::string e;
  std::string ok = R"({"minutely_15":{"time":[1800000000,1800000900,1800001800],"temperature_2m":[20.5,21,null],"wind_speed_10m":[2.0,3.1,1],"global_tilted_irradiance":[0,500.5,null]}})";
  assert(parse_open_weather(ok,1.8f,p,e)); assert(p.first==1800000000&&p.step==900&&p.raw.size()==3&&p.raw[0]==0&&p.raw[1]>600&&p.raw[2]==0);
  assert(!parse_open_weather(R"({"error":true,"reason":"bad"})",1,p,e) && e=="API error: bad");
  assert(!parse_open_weather(R"({"hourly":{}})",1,p,e)); assert(!parse_open_weather("nope",1,p,e));
  puts("parse OK");
}
