#pragma once

#include "esphome/core/helpers.h"
#include "esphome/components/select/select.h"
#include "../bno055.h"

namespace esphome {
namespace bno055 {

// Mounting orientation (placements P0..P7 of the datasheet). The hub owns the persistence and
// publishes the state, so this class only forwards the chosen index.
class BNO055MountingSelect : public select::Select, public Parented<BNO055Component> {
 protected:
  void control(size_t index) override { this->parent_->set_mounting_orientation(static_cast<uint8_t>(index)); }
};

}  // namespace bno055
}  // namespace esphome
