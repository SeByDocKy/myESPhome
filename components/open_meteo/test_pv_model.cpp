#include "pv_model.h"
#include <cstdio>
#include <cassert>
using namespace esphome::open_meteo::pv_model;
int main(){
  assert(azimuth_to_open_meteo(180)==0); assert(azimuth_to_open_meteo(90)==-90);
  assert(azimuth_to_open_meteo(270)==90); assert(std::fabs(azimuth_to_open_meteo(0))==180);
  assert(azimuth_to_open_meteo(360)==180 || azimuth_to_open_meteo(360)==-180);
  float p=raw_power_w(1.0f,1000,25,1); printf("STC-ish: Tc=%.1f P=%.1f\n",cell_temperature(25,1000,1),p);
  assert(raw_power_w(1,0,20,1)==0);
  std::vector<std::vector<float>> raw={{100,200,300},{50,50,50}}; std::vector<int> off={0,1};
  auto o=combine(raw,off,{1.0f,2.0f},{250.0f,0},5,0);
  // plane0 capped at 250 -> 100,200,250,0,0 ; plane1 *2 at idx1..3 -> 100
  assert(o[0]==100 && o[1]==300 && o[2]==350 && o[3]==100 && o[4]==0);
  auto o2=combine(raw,off,{1,2},{0,0},5,300); assert(o2[2]==300);
  float k=1; for(int i=0;i<200;i++) k=calibrate_step(k,800,1000); printf("k->%.3f\n",k); assert(std::fabs(k-0.8f)<0.01);
  assert(calibrate_step(1.0f,10,50)==1.0f);
  puts("pv_model OK");
}
