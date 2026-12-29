#pragma once

#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"
#include "../bno055.h"

namespace esphome {
namespace bno055 {

// Header-only: this entity is just a typed (kind) data holder, published to by the hub.
class BNO055Sensor : public sensor::Sensor, public Parented<BNO055Component> {
 public:
  void set_kind(BNO055SensorType kind) { this->kind_ = kind; }
  BNO055SensorType get_kind() const { return this->kind_; }

 protected:
  BNO055SensorType kind_{BNO055SensorType::HEADING};
};

}  // namespace bno055
}  // namespace esphome
