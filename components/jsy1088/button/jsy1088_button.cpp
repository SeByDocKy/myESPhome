#include "jsy1088_button.h"

namespace esphome::jsy1088 {

void Jsy1088ResetEnergyButton::press_action() { this->parent_->reset_energy(this->channel_); }

void Jsy1088RefreshButton::press_action() { this->parent_->refresh(); }

}  // namespace esphome::jsy1088
