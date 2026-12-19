#include "open_weather.h"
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
namespace open_weather {

static const char *const TAG = "open_weather";
static const size_t MAX_BODY = 48 * 1024;  // 192 steps x 3 variables is about 8 kB; refuse anything bigger
static const uint32_t HTTP_TIMEOUT_MS = 8000;
static const uint32_t TASK_STACK_BYTES = 12288;  // TLS handshake + JSON parsing

static bool time_valid_() { return ::time(nullptr) > 1700000000; }

void OpenWeatherComponent::setup() {
#ifdef USE_ESP32
  xTaskCreate(OpenWeatherComponent::task_main_, "open_weather", TASK_STACK_BYTES, this, 1, &this->task_);
  if (this->task_ == nullptr)
    ESP_LOGE(TAG, "Could not create the background task");
#endif
}

void OpenWeatherComponent::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Open-Meteo forecast provider:\n"
                "  Latitude/longitude: %.4f, %.4f\n"
                "  Steps requested: %u\n"
                "  Timestamps mark the interval end: %s",
                this->latitude_, this->longitude_, (unsigned) this->steps_, YESNO(this->interval_end_));
  ESP_LOGCONFIG(TAG, "  Attached to a solar_forecast hub: %s", YESNO(this->hub_ != nullptr));
}

void OpenWeatherComponent::set_status_(const std::string &s) {
  if (s == this->status_)
    return;
  this->status_ = s;
  ESP_LOGI(TAG, "Status: %s", s.c_str());
#ifdef USE_TEXT_SENSOR
  if (this->status_sensor_ != nullptr)
    this->status_sensor_->publish_state(s);
#endif
}

void OpenWeatherComponent::update() {
  if (this->hub_ == nullptr) {
    this->set_status_("not attached to a solar_forecast hub");
    return;
  }
  if (this->planes().empty())
    return;
  if (!time_valid_()) {
    this->set_status_("waiting for time");
    this->set_timeout("retry", 10000, [this]() { this->update(); });  // do not wait a whole interval
    return;
  }
  if (this->busy_.load())
    return;  // previous cycle still running
#ifdef USE_ESP32
  if (this->task_ == nullptr) {
    this->set_status_("task not running");
    return;
  }
  this->job_planes_ = this->planes();  // copy: the task works on its own snapshot
  this->busy_.store(true);
  xTaskNotifyGive(this->task_);
#else
  this->set_status_("ESP-IDF only");
#endif
}

void OpenWeatherComponent::loop() {
  if (!this->done_.load())
    return;
  solar_forecast::ProviderResult r;
  {
    std::lock_guard<std::mutex> lock(this->result_mutex_);
    r = std::move(this->result_);
    this->done_.store(false);
  }
  const uint32_t dur = r.duration_ms;
  const bool ok = r.ok;
  this->set_status_(ok ? "ok" : "update failed: " + r.error);
#ifdef USE_SENSOR
  if (this->request_time_sensor_ != nullptr)
    this->request_time_sensor_->publish_state(dur);
#endif
  ESP_LOGD(TAG, "Fetch cycle took %" PRIu32 " ms", dur);
  this->busy_.store(false);
  this->submit(std::move(r));
}

#ifdef USE_ESP32
void OpenWeatherComponent::task_main_(void *arg) {
  auto *self = static_cast<OpenWeatherComponent *>(arg);
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    self->run_cycle_(self->job_planes_);
  }
}
#else
void OpenWeatherComponent::task_main_(void *) {}
#endif

// Runs in the background task: never touches entities, the hub or the component's other state.
void OpenWeatherComponent::run_cycle_(std::vector<solar_forecast::PlaneSpec> planes) {
  const uint32_t t_start = millis();
  solar_forecast::ProviderResult res;
  res.ok = true;
  res.raw.resize(planes.size());
  res.first.resize(planes.size());
  for (size_t i = 0; i < planes.size(); i++) {
    ParsedPlane pp;
    std::string err;
    if (!this->fetch_plane_(planes[i], pp, err)) {
      res.ok = false;
      res.error = planes[i].name + ": " + err;
      break;
    }
    if (i == 0)
      res.step = pp.step;
    else if (pp.step != res.step) {
      res.ok = false;
      res.error = "planes returned different time steps";
      break;
    }
    res.raw[i] = std::move(pp.raw);
    // Open-Meteo radiation values are averages over the 15 min before the timestamp
    res.first[i] = pp.first - (this->interval_end_ ? static_cast<time_t>(pp.step) : 0);
  }
  res.duration_ms = millis() - t_start;
  std::lock_guard<std::mutex> lock(this->result_mutex_);
  this->result_ = std::move(res);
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

bool OpenWeatherComponent::fetch_plane_(const solar_forecast::PlaneSpec &pl, ParsedPlane &out, std::string &error) {
#ifdef USE_ESP32
  char url[512];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&minutely_15=temperature_2m,wind_speed_10m,global_tilted_irradiance"
           "&tilt=%.1f&azimuth=%.1f&wind_speed_unit=ms&timeformat=unixtime"
           "&forecast_minutely_15=%u&past_minutely_15=0",
           this->latitude_, this->longitude_, pl.tilt, pv_model::azimuth_to_open_weather(pl.azimuth), this->steps_);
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
  return parse_open_weather(body.data, pl.kwp, out, error);
#else
  error = "ESP-IDF only";
  return false;
#endif
}


}  // namespace open_weather
}  // namespace esphome
