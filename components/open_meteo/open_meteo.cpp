#include "open_meteo.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#ifdef USE_ESP32
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#endif
#include <cinttypes>
#include <cstdio>
#include <ctime>

namespace esphome {
namespace open_meteo {

static const char *const TAG = "open_meteo";
static const size_t MAX_BODY = 48 * 1024;  // 192 steps x 3 variables is about 8 kB; refuse anything bigger
static const uint32_t HTTP_TIMEOUT_MS = 8000;
static const uint32_t TASK_STACK_BYTES = 12288;  // TLS handshake + JSON parsing

static bool time_valid_() { return ::time(nullptr) > 1700000000; }

void OpenMeteoComponent::setup() {
  this->pref_ = global_preferences->make_preference<Persist>(0x4F4D4554u);  // "OMET"
  Persist p{};
  if (this->pref_.load(&p)) {
    for (size_t i = 0; i < this->planes_.size() && i < MAX_PLANES; i++)
      if (p.k[i] >= 0.5f && p.k[i] <= 1.5f)
        this->planes_[i].k = p.k[i];
    if (p.k[MAX_PLANES] >= 0.5f && p.k[MAX_PLANES] <= 1.5f)
      this->k_common_ = p.k[MAX_PLANES];
  }
#ifdef USE_ESP32
  xTaskCreate(OpenMeteoComponent::task_main_, "open_meteo", TASK_STACK_BYTES, this, 1, &this->task_);
  if (this->task_ == nullptr)
    ESP_LOGE(TAG, "Could not create the background task");
#endif
  this->set_interval("calibrate", 60000, [this]() { this->calibrate_(); });
  this->set_interval("publish", 30000, [this]() { this->publish_(); });
  this->set_interval("save", 600000, [this]() { this->save_(); });
}

void OpenMeteoComponent::save_() {
  Persist p{};
  for (size_t i = 0; i < MAX_PLANES; i++)
    p.k[i] = i < this->planes_.size() ? this->planes_[i].k : 1.0f;
  p.k[MAX_PLANES] = this->k_common_;
  this->pref_.save(&p);
}

void OpenMeteoComponent::add_plane(const std::string &name, float kwp, float tilt, float azimuth, float eff,
                                   float max_power) {
  Plane p;
  p.name = name;
  p.kwp = kwp;
  p.tilt = tilt;
  p.azimuth = azimuth;
  p.efficiency = eff;
  p.max_power = max_power;
  this->planes_.push_back(p);
}

#ifdef USE_SENSOR
void OpenMeteoComponent::add_plane_forecast_sensor(const std::string &plane, sensor::Sensor *s) {
  for (auto &p : this->planes_)
    if (p.name == plane) {
      p.forecast_sensor = s;
      return;
    }
  ESP_LOGW(TAG, "plane_power: unknown plane '%s'", plane.c_str());
}
#endif

void OpenMeteoComponent::set_efficiency(float v) {
  this->efficiency_ = v;
  if (!this->forecast_.empty())
    this->rebuild();
}

void OpenMeteoComponent::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Open-Meteo PV forecast:\n"
                "  Latitude/longitude: %.4f, %.4f\n"
                "  Efficiency: %.2f, auto-calibrate: %s\n"
                "  Steps requested: %u, max age: %" PRIu32 " s\n"
                "  Timestamps mark the interval end: %s",
                this->latitude_, this->longitude_, this->efficiency_, YESNO(this->auto_calibrate_), this->steps_,
                this->max_age_s_, YESNO(this->interval_end_));
  if (this->max_power_ > 0)
    ESP_LOGCONFIG(TAG, "  Total max power: %.0f W", this->max_power_);
  for (auto &p : this->planes_)
    ESP_LOGCONFIG(TAG, "  Plane '%s': %.2f kWp, tilt %.0f, azimuth %.0f (compass), eff %.2f, cap %.0f W, sensor: %s",
                  p.name.c_str(), p.kwp, p.tilt, p.azimuth, p.efficiency, p.max_power, YESNO(p.has_sensor));
}

bool OpenMeteoComponent::is_forecast_valid() const {
  return this->ever_ok_ && !this->forecast_.empty() && this->get_age_seconds() <= this->max_age_s_;
}

uint32_t OpenMeteoComponent::get_age_seconds() const {
  if (!this->ever_ok_)
    return UINT32_MAX;
  return (millis() - this->last_ok_ms_) / 1000u;
}

void OpenMeteoComponent::set_status_(const std::string &s) {
  if (s == this->status_)
    return;
  this->status_ = s;
  ESP_LOGI(TAG, "Status: %s", s.c_str());
#ifdef USE_TEXT_SENSOR
  if (this->status_sensor_ != nullptr)
    this->status_sensor_->publish_state(s);
#endif
}

void OpenMeteoComponent::update() {
  if (this->planes_.empty())
    return;
  if (!time_valid_()) {
    this->set_status_("waiting for time");
    return;
  }
  if (this->busy_.load())
    return;  // previous cycle still running
#ifdef USE_ESP32
  if (this->task_ == nullptr) {
    this->set_status_("task not running");
    return;
  }
  this->busy_.store(true);
  xTaskNotifyGive(this->task_);
#else
  this->set_status_("ESP-IDF only");
#endif
}

void OpenMeteoComponent::loop() {
  if (this->done_.load())
    this->apply_results_();
}

void OpenMeteoComponent::apply_results_() {
  std::vector<ParsedPlane> res;
  std::vector<bool> ok;
  std::string err;
  uint32_t dur;
  {
    std::lock_guard<std::mutex> lock(this->result_mutex_);
    res = std::move(this->results_);
    ok = std::move(this->results_ok_);
    err = this->result_error_;
    dur = this->result_duration_ms_;
    this->done_.store(false);
  }
  bool all_ok = !ok.empty() && ok.size() == this->planes_.size();
  for (bool b : ok)
    all_ok = all_ok && b;
  if (all_ok) {
    for (size_t i = 0; i < this->planes_.size(); i++) {
      this->planes_[i].raw = std::move(res[i].raw);
      this->planes_[i].first = res[i].first;
    }
    this->step_s_ = res[0].step;
    this->ever_ok_ = true;
    this->last_ok_ms_ = millis();
    this->rebuild();
    this->set_status_("ok");
  } else {
    ESP_LOGW(TAG, "Update failed: %s", err.c_str());
    this->set_status_(this->ever_ok_ ? "update failed, using previous forecast" : "update failed");
  }
#ifdef USE_SENSOR
  if (this->request_time_sensor_ != nullptr)
    this->request_time_sensor_->publish_state(dur);
#endif
  ESP_LOGD(TAG, "Fetch cycle took %" PRIu32 " ms (%u planes)", dur, (unsigned) this->planes_.size());
  this->busy_.store(false);
  this->publish_();
}

#ifdef USE_ESP32
void OpenMeteoComponent::task_main_(void *arg) {
  auto *self = static_cast<OpenMeteoComponent *>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    self->run_cycle_();
  }
}
#else
void OpenMeteoComponent::task_main_(void *) {}
#endif

// Runs in the background task: never touches entities or the plane vectors used by the main loop.
void OpenMeteoComponent::run_cycle_() {
  const uint32_t t_start = millis();
  std::vector<ParsedPlane> res(this->planes_.size());
  std::vector<bool> ok(this->planes_.size(), false);
  std::string first_error;
  for (size_t i = 0; i < this->planes_.size(); i++) {
    std::string err;
    ok[i] = this->fetch_plane_(this->planes_[i], res[i], err);
    if (!ok[i] && first_error.empty())
      first_error = this->planes_[i].name + ": " + err;
  }
  const uint32_t dur = millis() - t_start;
  std::lock_guard<std::mutex> lock(this->result_mutex_);
  this->results_ = std::move(res);
  this->results_ok_ = std::move(ok);
  this->result_error_ = first_error;
  this->result_duration_ms_ = dur;
  this->done_.store(true);
}

#ifdef USE_ESP32
struct HttpBody {
  std::string data;
  bool overflow{false};
};

static esp_err_t http_event_(esp_http_client_event_t *evt) {
  auto *b = static_cast<HttpBody *>(evt->user_data);
  if (evt->event_id == HTTP_EVENT_ON_DATA && b != nullptr && evt->data_len > 0) {
    if (b->data.size() + evt->data_len > MAX_BODY)
      b->overflow = true;
    else
      b->data.append(static_cast<const char *>(evt->data), static_cast<size_t>(evt->data_len));
  }
  return ESP_OK;
}
#endif

bool OpenMeteoComponent::fetch_plane_(const Plane &pl, ParsedPlane &out, std::string &error) {
#ifdef USE_ESP32
  char url[512];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&minutely_15=temperature_2m,wind_speed_10m,global_tilted_irradiance"
           "&tilt=%.1f&azimuth=%.1f&wind_speed_unit=ms&timeformat=unixtime"
           "&forecast_minutely_15=%u&past_minutely_15=0",
           this->latitude_, this->longitude_, pl.tilt, pv_model::azimuth_to_open_meteo(pl.azimuth), this->steps_);
  ESP_LOGD(TAG, "GET %s", url);

  HttpBody body;
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.method = HTTP_METHOD_GET;
  cfg.timeout_ms = HTTP_TIMEOUT_MS;
  cfg.event_handler = http_event_;
  cfg.user_data = &body;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  cfg.buffer_size = 1024;
  esp_http_client_handle_t client = esp_http_client_init(&cfg);
  if (client == nullptr) {
    error = "http client init failed";
    return false;
  }
  const esp_err_t err = esp_http_client_perform(client);
  const int status = esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);
  if (err != ESP_OK) {
    error = std::string("request failed: ") + esp_err_to_name(err);
    return false;
  }
  if (status != 200) {
    error = "HTTP status " + std::to_string(status);
    return false;
  }
  if (body.overflow) {
    error = "response too large";
    return false;
  }
  ESP_LOGV(TAG, "Plane '%s': %u bytes received", pl.name.c_str(), (unsigned) body.data.size());
  return parse_open_meteo(body.data, pl.kwp, out, error);
#else
  error = "ESP-IDF only";
  return false;
#endif
}

void OpenMeteoComponent::rebuild() {
  // Common grid: starts at the earliest plane timestamp (minus one step if timestamps mark the interval end).
  time_t min_first = 0;
  bool any = false;
  for (auto &p : this->planes_) {
    if (p.raw.empty())
      continue;
    if (!any || p.first < min_first)
      min_first = p.first;
    any = true;
  }
  if (!any)
    return;
  const uint32_t step = this->step_s_ ? this->step_s_ : 900;
  size_t length = 0;
  std::vector<std::vector<float>> raw;
  std::vector<int> offset;
  std::vector<float> factor, cap;
  for (auto &p : this->planes_) {
    p.offset = p.raw.empty() ? 0 : static_cast<int>((p.first - min_first) / step);
    const float k = p.has_sensor ? p.k : this->k_common_;
    raw.push_back(p.raw);
    offset.push_back(p.offset);
    factor.push_back(this->efficiency_ * p.efficiency * (this->auto_calibrate_ || p.has_sensor ? k : 1.0f));
    cap.push_back(p.max_power);
    length = std::max(length, p.raw.size() + static_cast<size_t>(p.offset));
  }
  this->forecast_ = pv_model::combine(raw, offset, factor, cap, length, this->max_power_);
  this->start_epoch_ = min_first - (this->interval_end_ ? static_cast<time_t>(step) : 0);
}

void OpenMeteoComponent::calibrate_() {
#ifdef USE_SENSOR
  if (!this->auto_calibrate_ || !this->is_forecast_valid() || !time_valid_())
    return;
  const time_t now = ::time(nullptr);
  if (now < this->start_epoch_)
    return;
  const long g = static_cast<long>((now - this->start_epoch_) / this->step_s_);
  float meas_sum = 0, model_unmeasured = 0;
  bool meas_ok = true;
  for (auto &p : this->planes_) {
    const long j = g - p.offset;
    if (j < 0 || j >= static_cast<long>(p.raw.size()))
      return;
    const float model = p.raw[j] * this->efficiency_ * p.efficiency;
    if (p.has_sensor && p.power_sensor != nullptr) {
      const float m = p.power_sensor->state;
      if (std::isnan(m)) {
        meas_ok = false;
        continue;
      }
      meas_sum += m;
      p.k = pv_model::calibrate_step(p.k, m, model);
    } else {
      model_unmeasured += model;
    }
  }
  if (this->total_sensor_ != nullptr && meas_ok && model_unmeasured > 0) {
    const float total = this->total_sensor_->state;
    if (!std::isnan(total))
      this->k_common_ = pv_model::calibrate_step(this->k_common_, std::max(total - meas_sum, 0.0f), model_unmeasured);
  }
  this->rebuild();
#endif
}

void OpenMeteoComponent::publish_() {
  const bool valid = this->is_forecast_valid();
#ifdef USE_BINARY_SENSOR
  if (this->valid_sensor_ != nullptr)
    this->valid_sensor_->publish_state(valid);
#endif
#ifdef USE_SENSOR
  if (this->age_sensor_ != nullptr && this->ever_ok_)
    this->age_sensor_->publish_state(this->get_age_seconds() / 60.0f);
  if (this->calibration_sensor_ != nullptr)
    this->calibration_sensor_->publish_state(this->k_common_);
  if (!valid || !time_valid_())
    return;
  const time_t now = ::time(nullptr);
  if (now < this->start_epoch_)
    return;
  const size_t g = static_cast<size_t>((now - this->start_epoch_) / this->step_s_);
  if (this->forecast_power_sensor_ != nullptr && g < this->forecast_.size())
    this->forecast_power_sensor_->publish_state(this->forecast_[g]);
  for (auto &p : this->planes_) {
    if (p.forecast_sensor == nullptr)
      continue;
    const long j = static_cast<long>(g) - p.offset;
    if (j >= 0 && j < static_cast<long>(p.raw.size())) {
      const float k = p.has_sensor ? p.k : this->k_common_;
      float v = p.raw[j] * this->efficiency_ * p.efficiency * k;
      if (p.max_power > 0)
        v = std::min(v, p.max_power);
      p.forecast_sensor->publish_state(v);
    }
  }
  if (this->energy_today_sensor_ != nullptr || this->energy_tomorrow_sensor_ != nullptr) {
    struct tm lt;
    localtime_r(&now, &lt);
    const int today = lt.tm_yday + lt.tm_year * 400;
    double rem = 0, tom = 0;
    for (size_t i = g; i < this->forecast_.size(); i++) {
      const time_t ts = this->start_epoch_ + static_cast<time_t>(i * this->step_s_);
      struct tm st;
      localtime_r(&ts, &st);
      const int d = st.tm_yday + st.tm_year * 400;
      const double kwh = this->forecast_[i] * this->step_s_ / 3.6e6;
      if (d == today)
        rem += kwh;
      else if (d == today + 1 || (st.tm_yday == 0 && st.tm_year * 400 == lt.tm_year * 400 + 400))
        tom += kwh;
    }
    if (this->energy_today_sensor_ != nullptr)
      this->energy_today_sensor_->publish_state(rem);
    if (this->energy_tomorrow_sensor_ != nullptr)
      this->energy_tomorrow_sensor_->publish_state(tom);
  }
#endif
}

}  // namespace open_meteo
}  // namespace esphome
