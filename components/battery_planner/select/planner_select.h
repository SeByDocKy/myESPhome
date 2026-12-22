#pragma once

#include "esphome/components/select/select.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#include "../battery_planner.h"

namespace esphome {
namespace battery_planner {

/// control_mode: follow_load (index 0, default), plan (1) or self_consumption (2), restored from flash.
class ControlModeSelect : public select::Select, public Component, public Parented<BatteryPlanner> {
 public:
  void setup() override {
    this->pref_ = this->make_entity_preference<uint8_t>();
    uint8_t idx = 0;
    if (!this->pref_.load(&idx) || idx > 2)
      idx = 0;
    this->parent_->set_control_mode(static_cast<ControlMode>(idx));
    this->publish_state(this->option_at(idx));
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void control(const std::string &value) override {
    const auto idx = this->index_of(value);
    if (!idx.has_value())
      return;
    const uint8_t i = static_cast<uint8_t>(*idx);
    this->parent_->set_control_mode(static_cast<ControlMode>(i));
    this->pref_.save(&i);
    this->publish_state(value);
  }
  ESPPreferenceObject pref_;
};

/// price_profile / price_profile_next: choose among the profiles of price_schedule. The values are
/// stored by the hub (they also change at each tariff day boundary), the select only mirrors them.
enum class ProfileKind : uint8_t { NOW = 0, NEXT = 1 };

class PriceProfileSelect : public select::Select, public Component, public Parented<BatteryPlanner> {
 public:
  void set_kind(ProfileKind k) { this->kind_ = k; }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void control(const std::string &value) override {
    const auto idx = this->index_of(value);
    if (!idx.has_value())
      return;
    if (this->kind_ == ProfileKind::NOW)
      this->parent_->set_profile_now_index(*idx);
    else
      this->parent_->set_profile_next_index(*idx);
  }
  ProfileKind kind_{ProfileKind::NOW};
};

/// choose_tarification: flat (0), offpeak (1) and, when a tempo switch is given, tempo (2). Restored from flash.
/// flat / offpeak set the two price profiles of the planner (once: a manual choice with the profile selects still
/// works afterwards) and switch the tempo switch off; tempo switches it on, so that the colours of the day choose
/// the profiles. The select follows the switch when it is changed elsewhere. Works without the tempo component.
class TariffSelect : public select::Select, public Component, public Parented<BatteryPlanner> {
 public:
  void set_profiles(const std::string &flat, const std::string &offpeak) {
    this->ids_[0] = flat;
    this->ids_[1] = offpeak;
  }
#ifdef USE_SWITCH
  void set_tempo_switch(switch_::Switch *s) {
    this->tempo_switch_ = s;
    this->has_tempo_ = true;
  }
#endif
  float get_setup_priority() const override { return setup_priority::DATA; }

  void setup() override {
    this->pref_ = this->make_entity_preference<uint8_t>();
    uint8_t idx = 0;
    const bool have = this->pref_.load(&idx) && idx < (this->has_tempo_ ? 3 : 2);
    if (!have)
      idx = this->has_tempo_ ? 2 : 0;
    this->cur_ = idx;
    if (idx < 2)
      this->last_fixed_ = idx;
    this->publish_state(this->option_at(idx));
    // first boot only: the planner restores its own profiles at the next ones
    if (!have && idx < 2)
      this->apply_fixed_(idx);
#ifdef USE_SWITCH
    if (this->tempo_switch_ != nullptr)
      this->tempo_switch_->add_on_state_callback([this](bool on) { this->on_switch_(on); });
#endif
  }

  void loop() override {
#ifdef USE_SWITCH
    // once all components are set up: the restored switch is the truth for "tempo"
    if (this->tempo_switch_ != nullptr)
      this->on_switch_(this->tempo_switch_->state);
#endif
    this->disable_loop();
  }

 protected:
  void control(const std::string &value) override {
    const auto idx = this->index_of(value);
    if (!idx.has_value())
      return;
    const uint8_t i = static_cast<uint8_t>(*idx);
    this->show_(i);
    if (i == 2) {
#ifdef USE_SWITCH
      if (this->tempo_switch_ != nullptr)
        this->tempo_switch_->turn_on();
#endif
    } else {
#ifdef USE_SWITCH
      if (this->tempo_switch_ != nullptr)
        this->tempo_switch_->turn_off();
#endif
      this->apply_fixed_(i);
    }
  }

  void apply_fixed_(uint8_t i) {
    const std::string &id = this->ids_[i];
    if (!(this->parent_->set_profile_now(id) && this->parent_->set_profile_next(id)))
      ESP_LOGW("battery_planner.tariff", "Unknown price profile '%s'", id.c_str());
  }

  void on_switch_(bool on) {
    if (on)
      this->show_(2);
    else if (this->cur_ == 2)
      this->show_(this->last_fixed_);  // tempo switched off elsewhere: back to the last fixed tariff
  }

  void show_(uint8_t i) {
    this->cur_ = i;
    if (i < 2)
      this->last_fixed_ = i;
    this->pref_.save(&i);
    this->publish_state(this->option_at(i));
  }

  std::string ids_[2];
  uint8_t cur_{0}, last_fixed_{0};
  bool has_tempo_{false};
#ifdef USE_SWITCH
  switch_::Switch *tempo_switch_{nullptr};
#endif
  ESPPreferenceObject pref_;
};

}  // namespace battery_planner
}  // namespace esphome
