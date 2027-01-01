#include "esphome/core/version.h"
#include "bioffsr_select.h"
#include "esphome/core/log.h"

#include <cstdlib>

namespace esphome::bioffsr {

static const char *const TAG = "bioffsr.select";

void BioffsrSelect::setup() {
  if (this->traits.get_options().empty())
    return;
  uint8_t index;
  #if ESPHOME_VERSION_CODE >= VERSION_CODE(2026, 7, 0)
  this->pref_ = this->make_entity_preference<uint8_t>();
  #else
  this->pref_ = global_preferences->make_preference<uint8_t>(this->get_object_id_hash());
  #endif
  if (!this->pref_.load(&index))
    index = this->initial_index_;
  if (index >= this->traits.get_options().size())
    index = 0;
  this->apply_(index);
  this->publish_state(index);
}

void BioffsrSelect::dump_config() { LOG_SELECT("", "BIOFFSR Select", this); }

void BioffsrSelect::control(size_t index) {
  if (index >= this->traits.get_options().size())
    return;
  this->apply_(index);
  this->publish_state(index);
  const uint8_t saved = static_cast<uint8_t>(index);
  this->pref_.save(&saved);
}

void BioffsrSelect::apply_(size_t index) {
  switch (this->kind_) {
    case SelectKind::COEFF_MULTIPLIER:
      // The option text is the multiplier
      this->parent_->set_coeff_multiplier(strtof(this->traits.get_options()[index], nullptr));
      break;
  }
}

}  // namespace esphome::bioffsr
