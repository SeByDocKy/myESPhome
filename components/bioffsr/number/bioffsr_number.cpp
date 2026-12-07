#include "bioffsr_number.h"
#include "esphome/core/log.h"

namespace esphome::bioffsr {

static const char *const TAG = "bioffsr.number";

void BioffsrNumber::setup() {
  float value;
  this->pref_ = global_preferences->make_preference<float>(this->get_object_id_hash());
  // Without a saved value, the default of the hub is published
  if (!this->pref_.load(&value))
    value = this->parent_->get_number(this->kind_);
  this->parent_->set_number(this->kind_, value);
  this->publish_state(value);
}

void BioffsrNumber::dump_config() { LOG_NUMBER("", "BIOFFSR Number", this); }

void BioffsrNumber::control(float value) {
  this->publish_state(value);
  this->parent_->set_number(this->kind_, value);
  this->pref_.save(&value);
}

}  // namespace esphome::bioffsr
