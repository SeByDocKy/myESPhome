#pragma once

#include "esphome/core/component.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "../bno055.h"

namespace esphome {
namespace bno055 {

// Header-only: typed (kind) data holder, published to by the hub.
class BNO055TextSensor : public text_sensor::TextSensor, public Parented<BNO055Component> {
 public:
  void set_kind(BNO055TextSensorType kind) { this->kind_ = kind; }
  BNO055TextSensorType get_kind() const { return this->kind_; }

 protected:
  BNO055TextSensorType kind_{BNO055TextSensorType::SYSTEM_STATUS};
};

}  // namespace bno055
}  // namespace esphome
