#include "solcast.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#ifdef USE_ESP32
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#endif
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>

namespace esphome {
namespace solcast {

static const char *const TAG = "solcast";
static const uint32_t HTTP_TIMEOUT_MS = 10000;
static const uint32_t TASK_STACK_BYTES = 12288;  // TLS handshake + JSON parsing
static const uint32_t CHECK_PERIOD_MS = 20000;
static const uint32_t RETRY_FIRST_S = 900;   // after a failed update: 15 min, doubled at each failure
static const uint32_t RETRY_MAX_S = 7200;    // ... up to 2 h
static const uint32_t RESTORE_MAX_AGE_S = 12 * 3600;  // a forecast kept in flash is used after a reboot if younger

static bool time_valid_() { return ::time(nullptr) > 1700000000; }

static std::string format_local_(time_t t) {
  struct tm lt;
  localtime_r(&t, &lt);
  char buf[24];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &lt);
  return buf;
}

int32_t SolcastComponent::local_offset_(time_t t) {
  struct tm lt;
  localtime_r(&t, &lt);
  return static_cast<int32_t>(epoch_from_tm_utc(lt) - t);
}

void SolcastComponent::setup() {
  this->pref_ = global_preferences->make_preference<Persist>(0x534F4C43u);       // "SOLC"
  this->fc_pref_ = global_preferences->make_preference<PersistForecast>(0x534F4C47u);  // "SOLG"
  Persist p{};
  if (this->pref_.load(&p)) {
    this->state_ = p;
    this->last_fetch_ = static_cast<time_t>(p.last_fetch);
  }
#ifdef USE_ESP32
  xTaskCreate(SolcastComponent::task_main_, "solcast", TASK_STACK_BYTES, this, 1, &this->task_);
  if (this->task_ == nullptr)
    ESP_LOGE(TAG, "Could not create the background task");
#endif
  this->set_interval("schedule", CHECK_PERIOD_MS, [this]() { this->check_schedule_(); });
}

void SolcastComponent::dump_config() {
  const uint32_t n = static_cast<uint32_t>(this->sites_.size());
  const uint32_t upd = updates_per_day(this->api_limit_, this->reserved_, n);
  ESP_LOGCONFIG(TAG,
                "Solcast forecast provider:\n"
                "  API key: %s\n"
                "  Estimate: %s\n"
                "  Forecast kept: %u h\n"
                "  Daily API limit: %u (reserved for manual updates: %u)\n"
                "  Update window: %02u:00-%02u:00 local time, %u updates of %u site(s), every %u min",
                this->api_key_.empty() ? "MISSING" : "set", (this->estimate_ == ESTIMATE_P10 ? "estimate10" : this->estimate_ == ESTIMATE_P90 ? "estimate90" : "estimate"), (unsigned) this->forecast_hours_,
                (unsigned) this->api_limit_, (unsigned) this->reserved_, (unsigned) this->first_hour_,
                (unsigned) this->last_hour_, (unsigned) upd, (unsigned) n,
                (unsigned) (update_interval_s(this->first_hour_, this->last_hour_, upd) / 60u));
  for (const auto &s : this->sites_)
    ESP_LOGCONFIG(TAG, "  Site for plane '%s': %s", s.plane.c_str(), s.resource_id.c_str());
  if (this->sites_.size() > PERSIST_SITES)
    ESP_LOGCONFIG(TAG, "  The forecast is kept in flash for up to %u sites only: more sites fetch again at start-up",
                  (unsigned) PERSIST_SITES);
  ESP_LOGCONFIG(TAG, "  Attached to a solar_forecast hub: %s", YESNO(this->hub_ != nullptr));
}

void SolcastComponent::set_status_(const std::string &s) {
  if (s == this->status_)
    return;
  this->status_ = s;
  ESP_LOGI(TAG, "Status: %s", s.c_str());
#ifdef USE_TEXT_SENSOR
  if (this->status_sensor_ != nullptr)
    this->status_sensor_->publish_state(s);
#endif
}

uint32_t SolcastComponent::interval_s_() const {
  const uint32_t upd = updates_per_day(this->api_limit_, this->reserved_, static_cast<uint32_t>(this->sites_.size()));
  return update_interval_s(this->first_hour_, this->last_hour_, upd);
}

time_t SolcastComponent::next_due_() const {
  const uint32_t iv = this->interval_s_();
  if (iv == 0)
    return 0;
  return next_due(this->last_fetch_, iv, this->first_hour_, this->last_hour_, &SolcastComponent::local_offset_);
}

void SolcastComponent::roll_day_(time_t now) {
  const uint32_t d = utc_day(now);
  if (d != this->state_.day) {
    this->state_.day = d;
    this->state_.used = 0;
    this->save_();
    this->publish_quota_();
  }
}

void SolcastComponent::save_() {
  this->state_.last_fetch = static_cast<uint32_t>(this->last_fetch_);
  this->pref_.save(&this->state_);
}

void SolcastComponent::publish_quota_() {
#ifdef USE_SENSOR
  if (this->used_sensor_ != nullptr)
    this->used_sensor_->publish_state(this->state_.used);
  if (this->remaining_sensor_ != nullptr)
    this->remaining_sensor_->publish_state(this->state_.used < this->api_limit_ ? this->api_limit_ - this->state_.used
                                                                                : 0);
#endif
}

void SolcastComponent::publish_times_(time_t next) {
#ifdef USE_TEXT_SENSOR
  // only when the value changes: this is called at every schedule check
  if (this->last_update_sensor_ != nullptr && this->last_fetch_ > 0 && this->last_fetch_ != this->pub_last_) {
    this->pub_last_ = this->last_fetch_;
    this->last_update_sensor_->publish_state(format_local_(this->last_fetch_));
  }
  if (this->next_update_sensor_ != nullptr && next > 0 && next != this->pub_next_) {
    this->pub_next_ = next;
    this->next_update_sensor_->publish_state(format_local_(next));
  }
#endif
}

void SolcastComponent::force_update() {
  ESP_LOGI(TAG, "Manual update requested");
  this->force_ = true;
  this->check_schedule_();
}

bool SolcastComponent::build_job_(std::vector<JobSite> &job, std::string &missing) const {
  job.clear();
  for (const auto &pl : this->planes()) {
    const SiteSpec *found = nullptr;
    for (const auto &s : this->sites_)
      if (s.plane == pl.name) {
        found = &s;
        break;
      }
    if (found == nullptr) {
      missing = pl.name;
      return false;
    }
    job.push_back(JobSite{pl.name, found->resource_id});
  }
  return !job.empty();
}

void SolcastComponent::check_schedule_() {
  if (this->hub_ == nullptr) {
    this->set_status_("not attached to a solar_forecast hub");
    return;
  }
  if (this->planes().empty())
    return;
  if (!time_valid_()) {
    this->set_status_("waiting for time");
    return;
  }
  if (this->busy_.load())
    return;
  const time_t now = ::time(nullptr);
  this->roll_day_(now);

  std::vector<JobSite> job;
  std::string missing;
  if (!this->build_job_(job, missing)) {
    this->set_status_("no Solcast site for plane '" + missing + "'");
    this->force_ = false;
    return;
  }
  if (!this->warned_sites_) {
    this->warned_sites_ = true;
    for (const auto &s : this->sites_) {
      bool known = false;
      for (const auto &pl : this->planes())
        known = known || pl.name == s.plane;
      if (!known)
        ESP_LOGW(TAG, "Site '%s' is assigned to the unknown plane '%s' and is not used", s.resource_id.c_str(),
                 s.plane.c_str());
    }
  }

  if (!this->restore_tried_) {
    this->restore_tried_ = true;
    if (!this->has_data_ && this->restore_forecast_(now, job.size())) {
      this->has_data_ = true;
      this->set_status_("ok (restored from flash)");
      this->publish_forecast_(0);
    }
  }

  const uint32_t need = static_cast<uint32_t>(job.size());
  const time_t next = this->next_due_();
  bool due = this->force_ || !this->has_data_ || (next > 0 && now >= next);
  if (!this->force_ && due && now < this->retry_at_)
    due = false;  // waiting after a failure
  if (!due) {
    this->publish_times_(std::max(next, this->retry_at_));
    return;
  }
  if (this->state_.used + need > this->api_limit_) {
    char buf[96];
    snprintf(buf, sizeof(buf), "daily API limit reached (%u/%u), resumes at 00:00 UTC", (unsigned) this->state_.used,
             (unsigned) this->api_limit_);
    this->set_status_(buf);
    this->force_ = false;
    return;
  }
  if (this->api_key_.empty()) {
    this->set_status_("no API key");
    this->force_ = false;
    return;
  }
#ifdef USE_ESP32
  if (this->task_ == nullptr) {
    this->set_status_("task not running");
    return;
  }
  this->force_ = false;
  this->job_ = std::move(job);
  this->job_key_ = this->api_key_;
  this->job_span_s_ = static_cast<uint32_t>(this->forecast_hours_) * 3600u;
  this->busy_.store(true);
  xTaskNotifyGive(this->task_);
#else
  this->set_status_("ESP-IDF only");
#endif
}

void SolcastComponent::loop() {
  if (!this->done_.load())
    return;
  bool ok, quota_hit;
  std::string error;
  uint32_t duration;
  uint16_t calls;
  std::vector<SolcastSeries> series;
  {
    std::lock_guard<std::mutex> lock(this->result_mutex_);
    ok = this->result_ok_;
    error = std::move(this->result_error_);
    duration = this->result_duration_ms_;
    calls = this->result_calls_;
    quota_hit = this->result_quota_hit_;
    series = std::move(this->result_series_);
    this->done_.store(false);
  }
  const time_t now = ::time(nullptr);
  this->roll_day_(now);
  this->state_.used = static_cast<uint16_t>(std::min<uint32_t>(this->state_.used + calls, 65000u));
  if (quota_hit)
    this->state_.used = std::max<uint16_t>(this->state_.used, this->api_limit_);
  if (ok) {
    this->series_ = std::move(series);
    this->has_data_ = true;
    this->fails_ = 0;
    this->retry_at_ = 0;
    this->last_fetch_ = now;
    this->set_status_("ok");
  } else {
    this->fails_ = std::min<uint8_t>(this->fails_ + 1, 8);
    const uint32_t delay = std::min<uint32_t>(RETRY_FIRST_S << (this->fails_ - 1), RETRY_MAX_S);
    this->retry_at_ = now + delay;
    this->set_status_(quota_hit ? std::string("daily API limit reached (HTTP 429), resumes at 00:00 UTC")
                                : "update failed: " + error);
  }
  this->save_();
  if (ok)
    this->save_forecast_();
  this->publish_quota_();
  this->publish_times_(std::max(this->next_due_(), this->retry_at_));
#ifdef USE_SENSOR
  if (this->request_time_sensor_ != nullptr)
    this->request_time_sensor_->publish_state(duration);
#endif
  ESP_LOGD(TAG, "Fetch cycle: %u request(s), %" PRIu32 " ms, quota %u/%u", (unsigned) calls, duration,
           (unsigned) this->state_.used, (unsigned) this->api_limit_);
  this->busy_.store(false);
  if (ok) {
    this->publish_forecast_(duration);
  } else {
    solar_forecast::ProviderResult r;  // the hub keeps its last good data and records the error
    r.ok = false;
    r.error = error;
    r.duration_ms = duration;
    this->submit(std::move(r));
  }
}

// Sends the stored forecast (selected estimate) to the hub.
void SolcastComponent::publish_forecast_(uint32_t duration_ms) {
  if (this->series_.empty())
    return;
  solar_forecast::ProviderResult r;
  r.ok = true;
  r.duration_ms = duration_ms;
  r.step = this->series_[0].step;
  for (const auto &s : this->series_) {
    r.raw.push_back(s.pick(this->estimate_));
    r.first.push_back(s.first);
  }
  this->submit(std::move(r));
}

void SolcastComponent::set_estimate_index(uint8_t i) {
  if (i > ESTIMATE_P90 || i == this->estimate_)
    return;
  this->estimate_ = i;
  ESP_LOGI(TAG, "Estimate: %s", i == ESTIMATE_P10 ? "estimate10" : i == ESTIMATE_P90 ? "estimate90" : "estimate");
  this->publish_forecast_(0);  // no request: the three estimates were stored with the last update
}

uint32_t SolcastComponent::sites_hash_() const {
  uint32_t h = 2166136261u;  // FNV-1a
  auto mix = [&h](const std::string &s) {
    for (char c : s) {
      h ^= static_cast<uint8_t>(c);
      h *= 16777619u;
    }
    h ^= 0xFFu;
    h *= 16777619u;
  };
  for (const auto &s : this->sites_) {
    mix(s.plane);
    mix(s.resource_id);
  }
  return h;
}

void SolcastComponent::save_forecast_() {
  if (this->series_.empty() || this->series_.size() > PERSIST_SITES)
    return;
  std::unique_ptr<PersistForecast> p(new PersistForecast());
  memset(p.get(), 0, sizeof(PersistForecast));
  p->magic = 0x53434631u;
  p->sites_hash = this->sites_hash_();
  p->fetched = static_cast<uint32_t>(this->last_fetch_);
  p->sites = static_cast<uint32_t>(this->series_.size());
  p->step = static_cast<uint16_t>(this->series_[0].step);
  size_t n = PERSIST_ENTRIES;
  for (const auto &s : this->series_)
    n = std::min(n, s.p50.size());
  p->n = static_cast<uint16_t>(n);
  for (size_t i = 0; i < this->series_.size(); i++) {
    const auto &s = this->series_[i];
    p->first[i] = static_cast<uint32_t>(s.first);
    for (uint8_t e = 0; e < 3; e++) {
      const auto &v = s.pick(e);
      for (size_t k = 0; k < n; k++)
        p->w[i][e][k] = static_cast<uint16_t>(std::min(v[k] + 0.5f, 65535.0f));
    }
  }
  this->fc_pref_.save(p.get());
}

// Only if recent (12 h), for the same sites and for the same number of planes
bool SolcastComponent::restore_forecast_(time_t now, size_t n_planes) {
  if (n_planes == 0 || n_planes > PERSIST_SITES)
    return false;
  std::unique_ptr<PersistForecast> p(new PersistForecast());
  if (!this->fc_pref_.load(p.get()))
    return false;
  if (p->magic != 0x53434631u || p->sites_hash != this->sites_hash_() || p->sites != n_planes || p->n == 0 ||
      p->n > PERSIST_ENTRIES || p->step < 60)
    return false;
  const time_t fetched = static_cast<time_t>(p->fetched);
  if (fetched > now + 300 || now - fetched > RESTORE_MAX_AGE_S)
    return false;
  this->series_.assign(n_planes, SolcastSeries());
  for (size_t i = 0; i < n_planes; i++) {
    auto &s = this->series_[i];
    s.first = static_cast<time_t>(p->first[i]);
    s.step = p->step;
    for (uint8_t e = 0; e < 3; e++) {
      auto &v = e == ESTIMATE_P10 ? s.p10 : (e == ESTIMATE_P90 ? s.p90 : s.p50);
      v.assign(p->w[i][e], p->w[i][e] + p->n);
    }
  }
  this->last_fetch_ = fetched;
  ESP_LOGI(TAG, "Forecast restored from flash (%u min old)", (unsigned) ((now - fetched) / 60));
  return true;
}

#ifdef USE_ESP32
void SolcastComponent::task_main_(void *arg) {
  auto *self = static_cast<SolcastComponent *>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    self->run_cycle_(self->job_);
  }
}
#else
void SolcastComponent::task_main_(void *) {}
#endif

// Runs in the background task: never touches entities, the hub or the component's other state.
void SolcastComponent::run_cycle_(std::vector<JobSite> job) {
  const uint32_t t_start = millis();
  bool ok = true;
  std::string error;
  std::vector<SolcastSeries> all;
  uint16_t calls = 0;
  bool quota_hit = false;
  for (size_t i = 0; i < job.size(); i++) {
    SolcastSeries s;
    std::string err;
    const int status = this->fetch_site_(job[i].resource_id, this->job_span_s_, s, err);
    if (status > 0)
      calls++;  // an answer was received: the request counts against the quota
    if (status == 429)
      quota_hit = true;
    if (!err.empty()) {
      ok = false;
      error = job[i].plane + ": " + err;
      break;
    }
    if (!all.empty() && s.step != all[0].step) {
      ok = false;
      error = "sites returned different time steps";
      break;
    }
    all.push_back(std::move(s));
  }
  const uint32_t duration = millis() - t_start;
  std::lock_guard<std::mutex> lock(this->result_mutex_);
  this->result_ok_ = ok;
  this->result_error_ = std::move(error);
  this->result_duration_ms_ = duration;
  this->result_series_ = std::move(all);
  this->result_calls_ = calls;
  this->result_quota_hit_ = quota_hit;
  this->done_.store(true);
}

// Returns the HTTP status (0: no answer received). `error` stays empty on success.
int SolcastComponent::fetch_site_(const std::string &resource_id, uint32_t span_s, SolcastSeries &out,
                                  std::string &error) {
#ifdef USE_ESP32
  char url[160];
  snprintf(url, sizeof(url), "https://api.solcast.com.au/rooftop_sites/%s/forecasts?format=json",
           resource_id.c_str());
  ESP_LOGD(TAG, "GET %s", url);  // the API key travels in a header and is never logged

  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.method = HTTP_METHOD_GET;
  cfg.timeout_ms = HTTP_TIMEOUT_MS;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  cfg.buffer_size = 1024;
  esp_http_client_handle_t client = esp_http_client_init(&cfg);
  if (client == nullptr) {
    error = "http client init failed";
    return 0;
  }
  const std::string bearer = "Bearer " + this->job_key_;
  esp_http_client_set_header(client, "Authorization", bearer.c_str());
  esp_http_client_set_header(client, "Accept", "application/json");

  int status = 0;
  esp_err_t err = esp_http_client_open(client, 0);
  if (err != ESP_OK) {
    error = std::string("connection failed: ") + esp_err_to_name(err);
    esp_http_client_cleanup(client);
    return 0;
  }
  esp_http_client_fetch_headers(client);
  status = esp_http_client_get_status_code(client);
  if (status <= 0) {
    error = "no HTTP response";
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return 0;
  }
  if (status != 200) {
    switch (status) {
      case 401:
      case 403:
        error = "HTTP " + std::to_string(status) + " (API key refused)";
        break;
      case 404:
        error = "HTTP 404 (unknown rooftop site id)";
        break;
      case 429:
        error = "HTTP 429 (daily API limit reached)";
        break;
      default:
        error = "HTTP status " + std::to_string(status);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return status;
  }

  SolcastStreamParser parser(span_s);
  char buf[1024];
  bool more = true;
  int empty_reads = 0;
  while (more) {
    const int n = esp_http_client_read(client, buf, sizeof(buf));
    if (n < 0) {
      error = "read error";
      break;
    }
    if (n == 0) {
      if (esp_http_client_is_complete_data_received(client) || ++empty_reads >= 3)
        break;
      continue;
    }
    empty_reads = 0;
    more = parser.feed(buf, static_cast<size_t>(n));
  }
  esp_http_client_close(client);
  esp_http_client_cleanup(client);
  if (!error.empty())
    return status;
  parser.finish(out, error);
  return status;
#else
  error = "ESP-IDF only";
  return 0;
#endif
}

}  // namespace solcast
}  // namespace esphome
