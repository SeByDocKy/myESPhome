#pragma once

#include "esphome/core/defines.h"

#ifdef USE_NUMBER

#include "esphome/components/number/number.h"
#include "esphome/core/helpers.h"
#include "../multirs.h"

namespace esphome {
namespace multirs {

/// One writable value of the Multi RS (see NumberKind). The state is the value the device reports as active
/// (register 0x0210) and only changes once the device has confirmed a new limit.
class MultiRSNumber : public number::Number, public Parented<MultiRS> {
 public:
  // int on purpose: cv.enum() emits integer literals in the generated code
  void set_kind(int kind) { this->kind_ = static_cast<NumberKind>(kind); }
  NumberKind get_kind() const { return this->kind_; }

 protected:
  void control(float value) override { this->parent_->write_number(this->kind_, value); }

  NumberKind kind_{NUMBER_AC_IN_CURRENT_LIMIT};
};

}  // namespace multirs
}  // namespace esphome

#endif  // USE_NUMBER
