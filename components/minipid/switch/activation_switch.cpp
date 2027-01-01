#include "esphome/core/version.h"
#include "activation_switch.h"

namespace esphome {
namespace minipid {
void ActivationSwitch::setup() {
  bool state;
  #if ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 7, 0)
  this->pref_ = this->make_entity_preference<bool>();
  #else
  this->pref_ = global_preferences->make_preference<bool>(this->get_object_id_hash());
  #endif
  if (!this->pref_.load(&state)) state = this->parent_->get_activation();
  this->publish_state(state);
  this->parent_->set_activation(state);
}

void ActivationSwitch::write_state(bool state) {
  this->publish_state(state);
  this->parent_->set_activation(state);
  this->pref_.save(&state);
}

}  // namespace minipid
}  // namespace esphome
