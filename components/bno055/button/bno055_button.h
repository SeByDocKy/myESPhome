#pragma once

#include "esphome/core/component.h"
#include "esphome/components/button/button.h"
#include "../bno055.h"

namespace esphome {
namespace bno055 {

// Header-only: each button simply forwards the press to the hub.
class BNO055SaveCalibrationButton : public button::Button, public Parented<BNO055Component> {
 protected:
  void press_action() override { this->parent_->save_calibration_now(); }
};

class BNO055ResetCalibrationButton : public button::Button, public Parented<BNO055Component> {
 protected:
  void press_action() override { this->parent_->reset_calibration(); }
};

}  // namespace bno055
}  // namespace esphome
