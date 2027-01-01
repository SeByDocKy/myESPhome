#include "esphome/core/version.h"
#include "kd_number.h"

namespace esphome {
namespace minipid {

void KdNumber::setup() {
  float value;
  #if ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 7, 0)
  this->pref_ = this->make_entity_preference<float>();
  #else
  this->pref_ = global_preferences->make_preference<float>(this->get_object_id_hash());
  #endif
  if (!this->pref_.load(&value)) value = this->parent_->get_kd();
  this->parent_->set_kd(value);
  this->publish_state(value);
}

void KdNumber::control(float value) {
  this->publish_state(value);
  this->parent_->set_kd(value);
  this->pref_.save(&value);
}

}  // namespace minipid
}  // namespace esphome
