#include "esphome/core/version.h"
#include "absorbing_setpoint_number.h"

namespace esphome::offsr {

void AbsorbingSetpointNumber::setup() {
  float value;
  #if ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 7, 0)
  this->pref_ = this->make_entity_preference<float>();
  #else
  this->pref_ = global_preferences->make_preference<float>(this->get_object_id_hash());
  #endif
  if (!this->pref_.load(&value)) value = this->parent_->get_absorbing_setpoint();
  this->parent_->set_absorbing_setpoint(value);
  this->publish_state(value);
	
}

void AbsorbingSetpointNumber::control(float value) {
  this->publish_state(value);
  this->parent_->set_absorbing_setpoint(value);
  this->pref_.save(&value);
}

}  // namespace esphome::offsr
