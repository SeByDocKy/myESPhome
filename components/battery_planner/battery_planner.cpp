#include "battery_planner.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <cinttypes>
#include <cmath>

namespace esphome {
namespace battery_planner {

static const char *const TAG = "battery_planner";
static const uint32_t TASK_STACK_BYTES = 8192;
static const float SLOT_BLEND = 0.2f;  // weight of a new day in the learned load profile

static bool time_valid_() { return ::time(nullptr) > 1700000000; }

// Persisted state of the price profiles
struct ProfileState {
  uint8_t now;
  uint8_t next;
  uint8_t reserved[2];
  int32_t ordinal;  // tariff day the "now" profile belongs to
};

void BatteryPlanner::setup() {
  const uint32_t slots = std::max<uint32_t>(1, 86400u / this->step_s_);
  this->profile_.assign(slots, NAN);
  this->write_outputs_(0.0f, 0.0f);
  if (!this->schedule_.empty()) {
    this->schedule_pref_ = global_preferences->make_preference<ProfileState>(fnv1_hash("battery_planner_profiles"));
    ProfileState st;
    if (this->schedule_pref_.load(&st)) {
      this->schedule_.set_now_index(st.now);
      this->schedule_.set_next_index(st.next);
      this->schedule_.set_current_ordinal(st.ordinal);
    }
    this->publish_profile_selects_();
  }
#ifdef USE_ESP32
  xTaskCreate(BatteryPlanner::task_main_, "bat_planner", TASK_STACK_BYTES, this, 1, &this->task_);
  if (this->task_ == nullptr)
    ESP_LOGE(TAG, "Could not create the planner task");
#endif
#ifdef USE_BINARY_SENSOR
  if (this->plan_valid_sensor_ != nullptr)
    this->plan_valid_sensor_->publish_state(false);
#endif
  this->set_status_("starting");
}

void BatteryPlanner::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Battery planner:\n"
                "  Capacity: %.2f kWh, max charge/discharge: %.0f / %.0f W\n"
                "  SoC window: %.0f - %.0f %%, standby: %.0f W\n"
                "  Step: %u s, horizon: %d steps, grid: %d SoC x %d power levels\n"
                "  Terminal value: %.3f EUR/kWh, wear cost: %.3f EUR/kWh, export price ratio: %.2f\n"
                "  Default price: %.4f EUR/kWh, PV forecast: %s",
                this->params_.capacity_kwh, this->params_.p_max_c_kw * 1000, this->params_.p_max_d_kw * 1000,
                this->params_.soc_min * 100, this->params_.soc_max * 100, this->params_.standby_w, (unsigned) this->step_s_,
                this->params_.horizon, this->params_.n_soc, 2 * this->params_.n_levels - 1,
                this->params_.terminal_value, this->params_.wear_cost, this->params_.export_price_factor,
                this->default_price_, YESNO(this->pv_forecast_ != nullptr));
  if (!this->schedule_.empty()) {
    ESP_LOGCONFIG(TAG, "  Price profiles (tariff day starts at %02u:%02u):", (unsigned) (this->schedule_.day_start_minutes() / 60),
                  (unsigned) (this->schedule_.day_start_minutes() % 60));
    for (size_t i = 0; i < this->schedule_.size(); i++) {
      const auto &p = this->schedule_.profile(i);
      ESP_LOGCONFIG(TAG, "    '%s': %u segment(s)", p.id.c_str(), (unsigned) p.segments.size());
    }
  }
  LOG_UPDATE_INTERVAL(this);
}

void BatteryPlanner::set_status_(const std::string &s) {
  if (s == this->status_)
    return;
  this->status_ = s;
  ESP_LOGD(TAG, "Status: %s", s.c_str());
#ifdef USE_TEXT_SENSOR
  if (this->status_sensor_ != nullptr)
    this->status_sensor_->publish_state(s);
#endif
}

void BatteryPlanner::set_terminal_value(float v) { this->params_.terminal_value = v; this->params_dirty_ = true; }
void BatteryPlanner::set_wear_cost(float v) { this->params_.wear_cost = v; this->params_dirty_ = true; }
void BatteryPlanner::set_soc_min_percent(float v) {
  this->params_.soc_min = std::min(std::max(v / 100.0f, 0.0f), this->params_.soc_max - 0.05f);
  this->params_dirty_ = true;
}
void BatteryPlanner::set_soc_max_percent(float v) {
  this->params_.soc_max = std::max(std::min(v / 100.0f, 1.0f), this->params_.soc_min + 0.05f);
  this->params_dirty_ = true;
}

void BatteryPlanner::set_prices(const std::vector<float> &prices, int32_t start_epoch) {
  this->prices_ = prices;
  this->prices_start_ = start_epoch;
  this->forecast_dirty_ = true;
  ESP_LOGD(TAG, "Received %u prices from %d", (unsigned) prices.size(), (int) start_epoch);
}

void BatteryPlanner::set_load_forecast(const std::vector<float> &load_w, int32_t start_epoch) {
  this->load_fc_w_ = load_w;
  this->load_fc_start_ = start_epoch;
  this->forecast_dirty_ = true;
  ESP_LOGD(TAG, "Received %u load values from %d", (unsigned) load_w.size(), (int) start_epoch);
}

void BatteryPlanner::add_price_profile(const std::string &id, const std::vector<float> &t) {
  PriceProfile p;
  p.id = id;
  for (size_t i = 0; i + 2 < t.size(); i += 3)
    p.segments.push_back({static_cast<uint16_t>(t[i]), static_cast<uint16_t>(t[i + 1]), t[i + 2]});
  this->schedule_.add_profile(std::move(p));
}

std::string BatteryPlanner::get_profile_now_id() const {
  return this->schedule_.empty() ? std::string() : this->schedule_.profile(this->schedule_.now_index()).id;
}
std::string BatteryPlanner::get_profile_next_id() const {
  return this->schedule_.empty() ? std::string() : this->schedule_.profile(this->schedule_.next_index()).id;
}

bool BatteryPlanner::set_profile_now_index(size_t idx) {
  if (idx >= this->schedule_.size())
    return false;
  if (idx != this->schedule_.now_index()) {  // no-op (no replan, no flash write) when unchanged
    this->schedule_.set_now_index(idx);
    ESP_LOGI(TAG, "Current price profile: %s", this->get_profile_now_id().c_str());
    this->profiles_changed_();
  }
  return true;
}

bool BatteryPlanner::set_profile_next_index(size_t idx) {
  if (idx >= this->schedule_.size())
    return false;
  if (idx != this->schedule_.next_index()) {
    this->schedule_.set_next_index(idx);
    ESP_LOGI(TAG, "Next price profile: %s", this->get_profile_next_id().c_str());
    this->profiles_changed_();
  }
  return true;
}

bool BatteryPlanner::set_profile_now(const std::string &id) {
  const int i = this->schedule_.index_of(id);
  return i >= 0 && this->set_profile_now_index(static_cast<size_t>(i));
}

bool BatteryPlanner::set_profile_next(const std::string &id) {
  const int i = this->schedule_.index_of(id);
  return i >= 0 && this->set_profile_next_index(static_cast<size_t>(i));
}

void BatteryPlanner::profiles_changed_() {
  this->forecast_dirty_ = true;  // replan with the new prices
  this->save_profiles_();
  this->publish_profile_selects_();
}

void BatteryPlanner::save_profiles_() {
  ProfileState st = {};
  st.now = static_cast<uint8_t>(this->schedule_.now_index());
  st.next = static_cast<uint8_t>(this->schedule_.next_index());
  st.ordinal = this->schedule_.current_ordinal();
  this->schedule_pref_.save(&st);
}

void BatteryPlanner::publish_profile_selects_() {
#ifdef USE_SELECT
  if (this->schedule_.empty())
    return;
  if (this->profile_now_select_ != nullptr)
    this->profile_now_select_->publish_state(this->get_profile_now_id());
  if (this->profile_next_select_ != nullptr)
    this->profile_next_select_->publish_state(this->get_profile_next_id());
#endif
}

// Moves to the current tariff day: at the day boundary the "next" profile becomes the current one
void BatteryPlanner::advance_schedule_(time_t now) {
  if (this->schedule_.empty())
    return;
  if (this->schedule_.advance(now)) {
    ESP_LOGI(TAG, "Tariff day changed: profile now '%s', next '%s'", this->get_profile_now_id().c_str(),
             this->get_profile_next_id().c_str());
    this->profiles_changed_();
  }
}

// Index of the step containing t, clamped to the vector (values before the start use the first one,
// values after the end repeat the last one)
static float lookup_(const std::vector<float> &v, int32_t start, uint32_t step, time_t t, float fallback) {
  if (v.empty())
    return fallback;
  int64_t i = (static_cast<int64_t>(t) - start) / static_cast<int64_t>(step);
  if (t < start)
    i = 0;
  if (i >= static_cast<int64_t>(v.size()))
    i = static_cast<int64_t>(v.size()) - 1;
  const float x = v[i];
  return std::isnan(x) ? fallback : x;
}

float BatteryPlanner::price_at_(time_t t) const {
  // 1. prices pushed by set_prices(), for the steps they cover
  if (!this->prices_.empty()) {
    const int64_t i = (static_cast<int64_t>(t) - this->prices_start_) / static_cast<int64_t>(this->step_s_);
    const bool covered = t >= this->prices_start_ && i < static_cast<int64_t>(this->prices_.size());
    if (covered) {
      if (!std::isnan(this->prices_[i]))
        return this->prices_[i];
    } else if (this->schedule_.empty()) {
      // no schedule: legacy behaviour, repeat the first / last pushed value outside the vector
      return lookup_(this->prices_, this->prices_start_, this->step_s_, t, this->default_price_);
    }
  }
  // 2. price profiles (price_schedule)
  if (!this->schedule_.empty()) {
    const float p = this->schedule_.price_at(t);
    if (!std::isnan(p))
      return p;
  }
  // 3. default price
  return this->default_price_;
}

float BatteryPlanner::load_at_(time_t t) const {
  // kW. Pushed forecast first, then the learned daily profile, then the last measured load.
  if (!this->load_fc_w_.empty())
    return lookup_(this->load_fc_w_, this->load_fc_start_, this->step_s_, t, this->last_load_kw_ * 1000.0f) /
           1000.0f;
  const float p = this->profile_[(static_cast<uint32_t>(t) % 86400u) / this->step_s_ % this->profile_.size()];
  return std::isnan(p) ? this->last_load_kw_ : p / 1000.0f;
}

float BatteryPlanner::pv_at_(time_t t) const {
  // kW, from the solar_forecast hub; 0 when there is no valid forecast (planner stays conservative)
  if (this->pv_forecast_ == nullptr || !this->pv_forecast_->is_forecast_valid())
    return 0.0f;
  const auto &f = this->pv_forecast_->get_power_forecast();
  const uint32_t step = this->pv_forecast_->get_step_seconds();
  const time_t start = this->pv_forecast_->get_start_epoch();
  if (step == 0 || t < start)
    return 0.0f;
  const size_t i = static_cast<size_t>((t - start) / step);
  if (i >= f.size() || std::isnan(f[i]))
    return 0.0f;
  return f[i] / 1000.0f;
}

bool BatteryPlanner::sensors_ok_(float &soc, float &batt_w, float &pv_w, float &grid_w) const {
  soc = this->soc_sensor_->state;
  batt_w = this->batt_sensor_->state;
  pv_w = this->pv_sensor_->state;
  grid_w = this->grid_sensor_->state;
  return !(std::isnan(soc) || std::isnan(batt_w) || std::isnan(pv_w) || std::isnan(grid_w));
}

void BatteryPlanner::write_outputs_(float charge_kw, float discharge_kw) {
  const float fc = this->params_.p_max_c_kw > 0 ? charge_kw / this->params_.p_max_c_kw : 0.0f;
  const float fd = this->params_.p_max_d_kw > 0 ? discharge_kw / this->params_.p_max_d_kw : 0.0f;
  this->charge_out_->set_level(std::min(std::max(fc, 0.0f), 1.0f));
  this->discharge_out_->set_level(std::min(std::max(fd, 0.0f), 1.0f));
#ifdef USE_SENSOR
  if (this->charge_sp_sensor_ != nullptr)
    this->charge_sp_sensor_->publish_state(charge_kw * 1000.0f);
  if (this->discharge_sp_sensor_ != nullptr)
    this->discharge_sp_sensor_->publish_state(discharge_kw * 1000.0f);
#endif
}

// Learned daily profile of the household load: mean of each slot, blended over the days
void BatteryPlanner::update_profile_(time_t now, float load_kw) {
  const int32_t slot = (static_cast<uint32_t>(now) % 86400u) / this->step_s_;
  if (slot != this->slot_idx_) {
    if (this->slot_idx_ >= 0 && this->slot_n_ > 0) {
      float &p = this->profile_[this->slot_idx_ % this->profile_.size()];
      const float mean = this->slot_sum_ / this->slot_n_;
      p = std::isnan(p) ? mean : p + SLOT_BLEND * (mean - p);
    }
    this->slot_idx_ = slot;
    this->slot_sum_ = 0;
    this->slot_n_ = 0;
  }
  this->slot_sum_ += load_kw * 1000.0f;
  this->slot_n_++;
}

void BatteryPlanner::update() {
  float soc, batt_w, pv_w, grid_w;
  if (!this->enabled_) {
    this->write_outputs_(0.0f, 0.0f);
    this->set_status_("disabled");
    return;
  }
  if (!time_valid_()) {
    this->write_outputs_(0.0f, 0.0f);
    this->set_status_("waiting for time");
    return;
  }
  if (!this->sensors_ok_(soc, batt_w, pv_w, grid_w)) {
    this->write_outputs_(0.0f, 0.0f);
    this->set_status_("waiting for sensors");
    return;
  }
  const time_t now = ::time(nullptr);
  this->advance_schedule_(now);
#ifdef USE_SENSOR
  if (this->current_price_sensor_ != nullptr) {
    const float price = this->price_at_(now);
    if (std::isnan(this->current_price_sensor_->state) || this->current_price_sensor_->state != price)
      this->current_price_sensor_->publish_state(price);
  }
#endif
  // Household load = grid + PV - battery charge (all in W, signs as documented)
  const float load_kw = std::max(0.0f, (grid_w + pv_w - batt_w) / 1000.0f);
  this->last_load_kw_ = load_kw;
  this->update_profile_(now, load_kw);
#ifdef USE_SENSOR
  if (this->load_sensor_ != nullptr)
    this->load_sensor_->publish_state(load_kw * 1000.0f);
#endif
  // Replan at each new step, or when forecasts / parameters changed
  const time_t slot_start = now - now % this->step_s_;
  if (this->mode_ != ControlMode::SELF_CONSUMPTION && !this->busy_.load() &&
      (slot_start != this->last_plan_slot_requested_ || this->forecast_dirty_ || this->params_dirty_))
    this->launch_plan_(now);
  this->apply_outputs_(now);
}

void BatteryPlanner::launch_plan_(time_t now) {
#ifdef USE_ESP32
  if (this->task_ == nullptr) {
    this->set_status_("task not running");
    return;
  }
  if (this->params_dirty_) {  // rebuild the tables here: the task is idle
    this->planner_.configure(this->params_);
    this->params_dirty_ = false;
  }
  const time_t slot_start = now - now % this->step_s_;
  Job &j = this->job_;
  j.params = this->params_;
  j.soc = this->soc_sensor_->state / 100.0f;
  j.slot_start = slot_start;
  const int H = this->params_.horizon;
  j.load_kw.resize(H);
  j.pv_kw.resize(H);
  j.price.resize(H);
  for (int t = 0; t < H; t++) {
    const time_t tt = slot_start + static_cast<time_t>(t) * this->step_s_;
    j.load_kw[t] = this->load_at_(tt);
    j.pv_kw[t] = this->pv_at_(tt);
    j.price[t] = this->price_at_(tt);
  }
  this->last_plan_slot_requested_ = slot_start;
  this->forecast_dirty_ = false;
  this->busy_.store(true);
  xTaskNotifyGive(this->task_);
#else
  this->set_status_("ESP-IDF only");
#endif
}

#ifdef USE_ESP32
void BatteryPlanner::task_main_(void *arg) {
  auto *self = static_cast<BatteryPlanner *>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    self->run_job_();
  }
}
#else
void BatteryPlanner::task_main_(void *) {}
#endif

// Background task: touches only planner_, job_ and result_
void BatteryPlanner::run_job_() {
  const uint32_t t0 = millis();
  Result r;
  const Job &j = this->job_;
  const int u = this->planner_.plan(j.soc, j.load_kw.data(), j.pv_kw.data(), j.price.data());
  r.ok = true;
  r.slot_start = j.slot_start;
  r.charge_kw = this->planner_.charge_kw(u);
  r.discharge_kw = this->planner_.discharge_kw(u);
  r.cost = this->planner_.expected_cost();
  r.fc_net_kw = j.load_kw[0] - j.pv_kw[0];
  r.plan_w = this->planner_.plan_kw();
  for (auto &w : r.plan_w)
    w *= 1000.0f;
  r.soc_traj = this->planner_.soc_trajectory();
  r.duration_ms = millis() - t0;
  std::lock_guard<std::mutex> lock(this->mtx_);
  this->result_ = std::move(r);
  this->done_.store(true);
}

void BatteryPlanner::loop() {
  if (!this->done_.load())
    return;
  Result r;
  {
    std::lock_guard<std::mutex> lock(this->mtx_);
    r = std::move(this->result_);
    this->done_.store(false);
  }
  this->busy_.store(false);
  if (!r.ok || this->mode_ == ControlMode::SELF_CONSUMPTION)
    return;  // a plan that finishes after a switch to self_consumption is dropped
  this->plan_valid_ = true;
  this->plan_slot_ = r.slot_start;
  this->plan_c_kw_ = r.charge_kw;
  this->plan_d_kw_ = r.discharge_kw;
  this->plan_fc_net_kw_ = r.fc_net_kw;
  this->plan_cost_ = r.cost;
  this->plan_w_ = std::move(r.plan_w);
  this->plan_soc_ = std::move(r.soc_traj);
  this->last_ok_ms_ = millis();
  ESP_LOGD(TAG, "Plan: charge %.2f kW, discharge %.2f kW, cost %.3f EUR, %" PRIu32 " ms", r.charge_kw,
           r.discharge_kw, r.cost, r.duration_ms);
#ifdef USE_SENSOR
  if (this->planned_power_sensor_ != nullptr)
    this->planned_power_sensor_->publish_state((this->plan_c_kw_ - this->plan_d_kw_) * 1000.0f);
  if (this->expected_cost_sensor_ != nullptr)
    this->expected_cost_sensor_->publish_state(this->plan_cost_);
  if (this->compute_time_sensor_ != nullptr)
    this->compute_time_sensor_->publish_state(r.duration_ms);
#endif
#ifdef USE_BINARY_SENSOR
  if (this->plan_valid_sensor_ != nullptr)
    this->plan_valid_sensor_->publish_state(true);
#endif
}

// Applies the latest plan with the measured values. In follow_load mode this is the logic validated
// in the simulator: the plan selects a mode, the real (measured) load and PV set the power.
void BatteryPlanner::apply_outputs_(time_t now) {
  const time_t slot_start = now - now % this->step_s_;
  if (this->mode_ == ControlMode::SELF_CONSUMPTION) {
    // No plan involved: the measured load and PV alone set the power (works without forecasts or prices)
    float c, d;
    self_consumption_power(this->last_load_kw_, this->pv_sensor_->state / 1000.0f, this->params_.p_max_c_kw,
                           this->params_.p_max_d_kw, c, d);
    const float soc = this->soc_sensor_->state / 100.0f;
    if (soc >= this->params_.soc_max - 0.005f)
      c = 0;
    if (soc <= this->params_.soc_min + 0.005f)
      d = 0;
    this->write_outputs_(c, d);
    this->set_status_(c > 0 ? "charging" : (d > 0 ? "discharging" : "idle"));
    // no plan is computed here: do not leave the plan entities on an old value
#ifdef USE_SENSOR
    if (this->planned_power_sensor_ != nullptr &&
        (!this->planned_power_sensor_->has_state() || this->planned_power_sensor_->state != 0.0f))
      this->planned_power_sensor_->publish_state(0.0f);
#endif
#ifdef USE_BINARY_SENSOR
    if (this->plan_valid_sensor_ != nullptr &&
        (!this->plan_valid_sensor_->has_state() || this->plan_valid_sensor_->state))
      this->plan_valid_sensor_->publish_state(false);
#endif
    return;
  }
  if (!this->plan_valid_ || slot_start > this->plan_slot_ + 2 * static_cast<time_t>(this->step_s_)) {
    // no plan, or a stale one (the task failed): do nothing rather than act on old information
    this->write_outputs_(0.0f, 0.0f);
    this->set_status_(this->plan_valid_ ? "stale plan" : "waiting for first plan");
#ifdef USE_BINARY_SENSOR
    if (this->plan_valid_sensor_ != nullptr)
      this->plan_valid_sensor_->publish_state(false);
#endif
    return;
  }
  const float soc = this->soc_sensor_->state / 100.0f;
  const float pc = this->params_.p_max_c_kw, pd = this->params_.p_max_d_kw;
  float c = this->plan_c_kw_, d = this->plan_d_kw_;
  if (this->mode_ == ControlMode::FOLLOW_LOAD) {
    const float real = this->last_load_kw_ - this->pv_sensor_->state / 1000.0f;  // + = deficit
    const bool grid_charge =
        this->allow_grid_charge_ && c > 0 && c > std::max(0.0f, -this->plan_fc_net_kw_) + this->grid_margin_kw_;
    float cc = 0, dd = 0;
    if (real < 0) {
      cc = std::min(-real, pc);
      if (grid_charge)
        cc = std::max(cc, c);
    } else if (grid_charge) {
      cc = c;
    } else if (d > 0) {
      dd = std::min(real, pd);
    }
    c = cc;
    d = dd;
  } else if (!this->allow_grid_charge_) {
    // open-loop plan without grid charging: keep only what PV can supply
    const float surplus = std::max(0.0f, -(this->last_load_kw_ - this->pv_sensor_->state / 1000.0f));
    c = std::min(c, surplus);
  }
  if (soc >= this->params_.soc_max - 0.005f)
    c = 0;
  if (soc <= this->params_.soc_min + 0.005f)
    d = 0;
  this->write_outputs_(c, d);
  this->set_status_(c > 0 ? "charging" : (d > 0 ? "discharging" : "idle"));
}

}  // namespace battery_planner
}  // namespace esphome
