#include "bioffsr_switch.h"
#include "esphome/core/log.h"

namespace esphome::bioffsr {

static const char *const TAG = "bioffsr.switch";

void BioffsrSwitch::setup() {
  bool state;
  this->pref_ = global_preferences->make_preference<bool>(this->get_object_id_hash());
  // Without a saved state, the default of the hub is published
  if (!this->pref_.load(&state))
    state = this->parent_->get_switch(this->kind_);
  this->publish_state(state);
  this->parent_->set_switch(this->kind_, state);
}

void BioffsrSwitch::dump_config() { LOG_SWITCH("", "BIOFFSR Switch", this); }

void BioffsrSwitch::write_state(bool state) {
  this->publish_state(state);
  this->parent_->set_switch(this->kind_, state);
  this->pref_.save(&state);
}

}  // namespace esphome::bioffsr
