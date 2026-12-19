#include "tempo.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#ifdef USE_ESP32
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#endif
#include <cinttypes>
#include <cstdio>

namespace esphome {
namespace tempo {

static const char *const TAG = "tempo";
static const size_t MAX_BODY = 4 * 1024;  // a day record is about 90 bytes
static const uint32_t HTTP_TIMEOUT_MS = 8000;
static const uint32_t TASK_STACK_BYTES = 10240;  // TLS handshake + JSON parsing
static const uint32_t RETRY_MS = 120000;         // retry delay after a failed request
static const uint32_t WAIT_TIME_MS = 10000;      // retry delay while the clock is not set

static bool time_valid_() { return ::time(nullptr) > 1700000000; }

// "YYYY-MM-DD" of the local date of `t`, `day_offset` calendar days later (exact across DST changes)
static std::string local_date_(time_t t, int day_offset) {
  struct tm tm;
  if (localtime_r(&t, &tm) == nullptr)
    return std::string();
  tm.tm_mday += day_offset;
  tm.tm_hour = 12;  // noon: no DST ambiguity when normalising
  tm.tm_isdst = -1;
  mktime(&tm);
  char buf[16];
  strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
  return buf;
}

void TempoComponent::setup() {
#ifdef USE_ESP32
  xTaskCreate(TempoComponent::task_main_, "tempo", TASK_STACK_BYTES, this, 1, &this->task_);
  if (this->task_ == nullptr)
    ESP_LOGE(TAG, "Could not create the background task");
#endif
  this->set_status_("starting");
}

void TempoComponent::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Tempo colour of the day:\n"
                "  URL: %s/{today,tomorrow}",
                this->base_url_.c_str());
#ifdef USE_TEMPO_PLANNER
  if (this->planner_ != nullptr)
    ESP_LOGCONFIG(TAG, "  Profiles: blue '%s', white '%s', red '%s'", this->profile_ids_[1].c_str(),
                  this->profile_ids_[2].c_str(), this->profile_ids_[3].c_str());
#endif
  LOG_UPDATE_INTERVAL(this);
}

void TempoComponent::set_status_(const std::string &s) {
  if (s == this->status_)
    return;
  this->status_ = s;
  ESP_LOGI(TAG, "Status: %s", s.c_str());
#ifdef USE_TEXT_SENSOR
  if (this->status_sensor_ != nullptr)
    this->status_sensor_->publish_state(s);
#endif
}

void TempoComponent::publish_() {
#ifdef USE_TEXT_SENSOR
  if (this->today_sensor_ != nullptr)
    this->today_sensor_->publish_state(color_name(this->today_color_));
  if (this->tomorrow_sensor_ != nullptr)
    this->tomorrow_sensor_->publish_state(color_name(this->tomorrow_color_));
#endif
}

// Selects the price profiles of the planner that match the colours. The tariff day of Tempo starts at
// the planner's tariff_day_start (06:00): from then on "now" is today's colour and "next" tomorrow's;
// before it, the current tariff day is still yesterday's (the planner keeps its profile) and "next" is today's.
void TempoComponent::set_follow(bool v) {
  if (v == this->follow_)
    return;
  this->follow_ = v;
  ESP_LOGD(TAG, "Follow Tempo: %s", v ? "on" : "off");
  if (v && time_valid_())
    this->apply_to_planner_(::time(nullptr));  // catch up with the colours already known
}

void TempoComponent::apply_to_planner_(time_t now) {
#ifdef USE_TEMPO_PLANNER
  if (!this->follow_ || this->planner_ == nullptr || !this->planner_->has_price_schedule())
    return;
  struct tm tm;
  if (localtime_r(&now, &tm) == nullptr)
    return;
  const int minute = tm.tm_hour * 60 + tm.tm_min;
  const bool known_today = this->today_color_ != Color::UNKNOWN;
  const bool known_tomorrow = this->tomorrow_color_ != Color::UNKNOWN;
  auto set = [&](bool now_profile, Color c) {
    const std::string &id = this->profile_ids_[static_cast<uint8_t>(c)];
    const bool ok = now_profile ? this->planner_->set_profile_now(id) : this->planner_->set_profile_next(id);
    if (!ok)
      ESP_LOGW(TAG, "Unknown price profile '%s'", id.c_str());
  };
  if (minute >= this->planner_->get_tariff_day_start()) {
    if (known_today)
      set(true, this->today_color_);
    if (known_tomorrow)
      set(false, this->tomorrow_color_);
  } else if (known_today) {
    set(false, this->today_color_);
  }
#endif
}

void TempoComponent::update() {
  if (!time_valid_()) {
    this->set_status_("waiting for time");
    this->set_timeout("retry", WAIT_TIME_MS, [this]() { this->update(); });
    return;
  }
  const time_t now = ::time(nullptr);
  const std::string today = local_date_(now, 0);
  const std::string tomorrow = local_date_(now, 1);

  // Day change: yesterday's "tomorrow" is today; anything else cached is stale
  if (this->today_date_ != today) {
    if (this->tomorrow_date_ == today && this->tomorrow_color_ != Color::UNKNOWN) {
      this->today_color_ = this->tomorrow_color_;
      this->today_date_ = today;
    } else {
      this->today_color_ = Color::UNKNOWN;
      this->today_date_.clear();
    }
  }
  if (this->tomorrow_date_ != tomorrow) {
    this->tomorrow_color_ = Color::UNKNOWN;
    this->tomorrow_date_.clear();
  }
  this->publish_();
  this->apply_to_planner_(now);

  const bool need_today = this->today_color_ == Color::UNKNOWN;
  const bool need_tomorrow = this->tomorrow_color_ == Color::UNKNOWN;
  if (!need_today && !need_tomorrow) {
    this->set_status_("ok");
    return;
  }
  if (this->busy_.load())
    return;
#ifdef USE_ESP32
  if (this->task_ == nullptr) {
    this->set_status_("task not running");
    return;
  }
  this->job_.base_url = this->base_url_;
  this->job_.need_today = need_today;
  this->job_.need_tomorrow = need_tomorrow;
  this->req_today_ = today;
  this->req_tomorrow_ = tomorrow;
  this->busy_.store(true);
  xTaskNotifyGive(this->task_);
#else
  this->set_status_("ESP-IDF only");
#endif
}

#ifdef USE_ESP32
void TempoComponent::task_main_(void *arg) {
  auto *self = static_cast<TempoComponent *>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    self->run_job_();
  }
}
#else
void TempoComponent::task_main_(void *) {}
#endif

// Background task: touches only job_ and result_
void TempoComponent::run_job_() {
  Result r;
  if (this->job_.need_today) {
    r.today.attempted = true;
    this->fetch_day_(this->job_.base_url + "/today", r.today);
  }
  if (this->job_.need_tomorrow) {
    r.tomorrow.attempted = true;
    this->fetch_day_(this->job_.base_url + "/tomorrow", r.tomorrow);
  }
  std::lock_guard<std::mutex> lock(this->mtx_);
  this->result_ = std::move(r);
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

bool TempoComponent::fetch_day_(const std::string &url, DayResult &out) {
#ifdef USE_ESP32
  ESP_LOGD(TAG, "GET %s", url.c_str());
  HttpBody body;
  esp_http_client_config_t cfg = {};
  cfg.url = url.c_str();
  cfg.method = HTTP_METHOD_GET;
  cfg.timeout_ms = HTTP_TIMEOUT_MS;
  cfg.event_handler = http_event_;
  cfg.user_data = &body;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  cfg.buffer_size = 1024;
  esp_http_client_handle_t client = esp_http_client_init(&cfg);
  if (client == nullptr) {
    out.error = "http client init failed";
    return false;
  }
  esp_http_client_set_header(client, "Accept", "application/json");
  const esp_err_t err = esp_http_client_perform(client);
  const int status = esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);
  if (err != ESP_OK) {
    out.error = std::string("request failed: ") + esp_err_to_name(err);
    return false;
  }
  if (status == 404) {
    out.not_found = true;  // not published yet
    return false;
  }
  if (status != 200) {
    out.error = "HTTP status " + std::to_string(status);
    return false;
  }
  if (body.overflow) {
    out.error = "response too large";
    return false;
  }
  out.ok = parse_tempo_day(body.data, out.day, out.error);
  return out.ok;
#else
  out.error = "ESP-IDF only";
  return false;
#endif
}

// Accepts a day only if the API reports the date that was asked for (guards against stale caches)
void TempoComponent::apply_result_(const Result &r, const std::string &today_date, const std::string &tomorrow_date) {
  std::string error;
  if (r.today.attempted) {
    if (r.today.ok && r.today.day.date == today_date) {
      this->today_color_ = r.today.day.color;
      this->today_date_ = today_date;
    } else if (r.today.ok) {
      error = "today: API date " + r.today.day.date + " instead of " + today_date;
    } else if (!r.today.not_found) {
      error = "today: " + r.today.error;
    }
  }
  if (r.tomorrow.attempted) {
    if (r.tomorrow.ok && r.tomorrow.day.date == tomorrow_date) {
      this->tomorrow_color_ = r.tomorrow.day.color;  // UNKNOWN while RTE has not announced it
      this->tomorrow_date_ = tomorrow_date;
    } else if (r.tomorrow.ok) {
      error = "tomorrow: API date " + r.tomorrow.day.date + " instead of " + tomorrow_date;
    } else if (!r.tomorrow.not_found) {
      error = "tomorrow: " + r.tomorrow.error;
    }
  }
  if (!error.empty()) {
    this->set_status_("update failed: " + error);
    this->set_timeout("retry", RETRY_MS, [this]() { this->update(); });
  } else if (this->today_color_ == Color::UNKNOWN) {
    this->set_status_("today's colour not available");
    this->set_timeout("retry", RETRY_MS, [this]() { this->update(); });
  } else if (this->tomorrow_color_ == Color::UNKNOWN) {
    this->set_status_("ok (tomorrow not announced yet)");
  } else {
    this->set_status_("ok");
  }
}

void TempoComponent::loop() {
  if (!this->done_.load())
    return;
  Result r;
  {
    std::lock_guard<std::mutex> lock(this->mtx_);
    r = std::move(this->result_);
    this->done_.store(false);
  }
  this->busy_.store(false);
  this->apply_result_(r, this->req_today_, this->req_tomorrow_);
  ESP_LOGD(TAG, "Today: %s (%s), tomorrow: %s (%s)", color_name(this->today_color_), this->today_date_.c_str(),
           color_name(this->tomorrow_color_), this->tomorrow_date_.c_str());
  this->publish_();
  this->apply_to_planner_(::time(nullptr));
}

}  // namespace tempo
}  // namespace esphome
