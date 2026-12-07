#pragma once

#include "../bioffsr.h"
#include "esphome/components/sensor/sensor.h"

namespace esphome {
namespace bioffsr {

class BIOFFSRSensor : public Component, public Parented<BIOFFSRComponent> {
 public:
  void dump_config() override;
  void setup() override;
  void set_parent(BIOFFSRComponent *parent) { this->parent_ = parent; }
  
  void set_error_sensor(sensor::Sensor *sensor) { this->error_sensor_ = sensor; }; 
  void set_output_sensor(sensor::Sensor *sensor) { this->output_sensor_ = sensor; }; 
  void set_target_sensor(sensor::Sensor *sensor) { this->target_sensor_ = sensor; }; 
  void set_output1_sensor(sensor::Sensor *sensor) { this->output1_sensor_ = sensor; }
  void set_output2_sensor(sensor::Sensor *sensor) { this->output2_sensor_ = sensor; }

 protected:
  sensor::Sensor *error_sensor_{nullptr};
  sensor::Sensor *output_sensor_{nullptr};
  sensor::Sensor *target_sensor_{nullptr};
  sensor::Sensor *output1_sensor_{nullptr};
  sensor::Sensor *output2_sensor_{nullptr};
  BIOFFSRComponent *parent_;
  
  void publish_data_();
};	
	
} // bioffsr

} // esphome
