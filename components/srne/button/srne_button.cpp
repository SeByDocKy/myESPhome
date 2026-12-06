#include "srne_button.h"

namespace esphome::srne {

void SrneButton::press_action() {
  switch (this->kind_) {
    case ButtonKind::REFRESH:
      this->parent_->refresh();
      break;
    case ButtonKind::LOAD_ON:
      this->parent_->load_dc_on();
      break;
    case ButtonKind::LOAD_OFF:
      this->parent_->load_dc_off();
      break;
  }
}

}  // namespace esphome::srne
