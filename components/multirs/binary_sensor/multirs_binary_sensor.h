#pragma once

#include "esphome/core/defines.h"

#ifdef USE_BINARY_SENSOR

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/core/helpers.h"
#include "../multirs.h"

namespace esphome {
namespace multirs {

/// One binary entity of the Multi RS, dispatched by its kind (see BinarySensorKind).
class MultiRSBinarySensor : public binary_sensor::BinarySensor, public Parented<MultiRS> {
 public:
  // int on purpose: cv.enum() emits integer literals in the generated code
  void set_kind(int kind) { this->kind_ = static_cast<BinarySensorKind>(kind); }
  BinarySensorKind get_kind() const { return this->kind_; }

 protected:
  BinarySensorKind kind_{BINARY_CHARGING};
};

}  // namespace multirs
}  // namespace esphome

#endif  // USE_BINARY_SENSOR
