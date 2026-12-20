#pragma once

#include "esphome/components/button/button.h"
#include "esphome/core/helpers.h"
#include "../solcast.h"

namespace esphome {
namespace solcast {

/// "Update now": fetches the forecast outside of the schedule. It still counts against the daily API quota and is
/// refused (the status text sensor says so) when the quota is used up.
class SolcastUpdateButton : public button::Button, public Parented<SolcastComponent> {
 protected:
  void press_action() override { this->parent_->force_update(); }
};

}  // namespace solcast
}  // namespace esphome
