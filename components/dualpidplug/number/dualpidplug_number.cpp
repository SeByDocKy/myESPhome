#include "dualpidplug_number.h"

#include <cmath>

#include "esphome/core/log.h"
#include "esphome/core/version.h"

namespace esphome::dualpidplug {

static const char *const TAG = "dualpidplug.number";

void DualPidPlugNumber::setup() {
  // The range of the maximum powers follows the hub limits
  if (this->param_ == PARAM_MAX_CHARGING_POWER || this->param_ == PARAM_MAX_DISCHARGING_POWER)
    this->traits.set_max_value(this->parent_->get_hub_limit(this->param_ == PARAM_MAX_CHARGING_POWER));
  float value = this->parent_->get_param(this->param_);
  if (!this->is_gain_()) {
#if ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 7, 0)
    this->pref_ = this->make_entity_preference<float>();
#else
    this->pref_ = global_preferences->make_preference<float>(this->get_object_id_hash());
#endif
    float stored;
    if (this->pref_.load(&stored) && !std::isnan(stored)) {
      value = stored;
      this->parent_->set_param(this->param_, value);
    }
  }
  this->publish_state(value);
}

void DualPidPlugNumber::dump_config() { LOG_NUMBER("", "dualpidplug number", this); }

void DualPidPlugNumber::control(float value) {
  this->publish_state(value);
  this->parent_->set_param(this->param_, value);
  if (!this->is_gain_())
    this->pref_.save(&value);
}

}  // namespace esphome::dualpidplug
