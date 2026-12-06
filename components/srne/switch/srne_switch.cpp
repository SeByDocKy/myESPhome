#include "srne_switch.h"
#include "esphome/core/log.h"

namespace esphome::srne {

static const char *const TAG = "srne.switch";

void SrneSwitch::dump_config() {
  LOG_SWITCH("", "SRNE Switch", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X  mode: %s", this->reg_,
                this->kind_ == SwitchKind::MANUAL_LOAD ? "manual mode first" : "direct");
}

void SrneSwitch::on_registers(const uint16_t *regs) { this->publish_state(this->decode_(regs) != 0); }

void SrneSwitch::write_state(bool state) {
  if (this->kind_ == SwitchKind::MANUAL_LOAD) {
    if (state)
      this->parent_->load_dc_on();
    else
      this->parent_->load_dc_off();
    this->publish_state(state);
    return;
  }
  if (this->parent_->write_register(this->reg_, state ? 1 : 0))
    this->publish_state(state);
}

}  // namespace esphome::srne
