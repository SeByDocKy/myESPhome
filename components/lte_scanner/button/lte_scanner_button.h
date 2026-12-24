#pragma once

#include "esphome/components/button/button.h"
#include "esphome/core/helpers.h"
#include "../lte_scanner.h"

namespace esphome::lte_scanner {

class RescanButton : public button::Button, public Parented<LteScanner> {
 protected:
  void press_action() override { this->parent_->rescan(); }
};

}  // namespace esphome::lte_scanner
