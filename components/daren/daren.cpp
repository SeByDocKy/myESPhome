#include "daren.h"
#include "esphome/core/log.h"

namespace esphome {
namespace daren {

static const char *const TAG = "daren";

static const uint32_t FRAME_GAP_MS = 50;  // silence between two exchanges
static const size_t MAX_FRAME = 512;

void DarenHub::setup() {
  if (this->flow_control_pin_ != nullptr) {
    this->flow_control_pin_->setup();
    this->flow_control_pin_->digital_write(false);
  }
  this->rx_.reserve(MAX_FRAME);
}

void DarenHub::dump_config() {
  ESP_LOGCONFIG(TAG, "Daren BMS bus:");
  LOG_PIN("  Flow control pin: ", this->flow_control_pin_);
  ESP_LOGCONFIG(TAG, "  Response timeout: %u ms", (unsigned) this->response_timeout_);
  ESP_LOGCONFIG(TAG, "  Packs: %u", (unsigned) this->clients_.size());
}

void DarenHub::loop() {
  if (this->pending_ == nullptr) {
    if (millis() - this->done_at_ >= FRAME_GAP_MS)
      this->send_next_();
    return;
  }
  this->receive_();
  if (this->pending_ != nullptr && millis() - this->sent_at_ > this->response_timeout_)
    this->fail_("timeout");
}

void DarenHub::send_next_() {
  // Round robin so that one pack cannot starve the others.
  for (size_t i = 0; i < this->clients_.size(); i++) {
    DarenClient *client = this->clients_[this->next_client_];
    this->next_client_ = (this->next_client_ + 1) % this->clients_.size();
    if (!client->next_request(this->request_))
      continue;

    // Drop whatever is left from a previous exchange.
    uint8_t byte;
    while (this->available() && this->read_byte(&byte)) {
    }
    this->rx_.clear();

    ESP_LOGV(TAG, "TX %.*s", (int) this->request_.size() - 1, this->request_.c_str());
    if (this->flow_control_pin_ != nullptr)
      this->flow_control_pin_->digital_write(true);
    this->write_array(reinterpret_cast<const uint8_t *>(this->request_.data()), this->request_.size());
    if (this->flow_control_pin_ != nullptr) {
      this->flush();  // DE must stay high until the last bit has left
      this->flow_control_pin_->digital_write(false);
    }
    this->pending_ = client;
    this->sent_at_ = millis();
    return;
  }
}

void DarenHub::receive_() {
  uint8_t byte;
  while (this->pending_ != nullptr && this->available() && this->read_byte(&byte)) {
    if (byte == '~') {
      this->rx_.assign(1, '~');
    } else if (byte == '\r') {
      if (!this->rx_.empty())
        this->handle_frame_();
      this->rx_.clear();
    } else if (!this->rx_.empty()) {
      if (this->rx_.size() >= MAX_FRAME) {
        this->rx_.clear();
      } else {
        this->rx_ += static_cast<char>(byte);
      }
    }
  }
}

void DarenHub::handle_frame_() {
  // Some half duplex adapters echo what we send.
  if (this->request_.compare(0, this->rx_.size(), this->rx_) == 0 && this->rx_.size() + 1 == this->request_.size())
    return;
  ESP_LOGV(TAG, "RX %s", this->rx_.c_str());

  Frame frame;
  switch (parse_frame(this->rx_, frame)) {
    case FrameError::NONE:
      break;
    case FrameError::CHECKSUM:
      this->fail_("bad checksum");
      return;
    case FrameError::LENGTH:
      this->fail_("bad length");
      return;
    default:
      this->fail_("bad frame");
      return;
  }
  if (frame.address != this->pending_->get_address())
    return;  // not for us, keep waiting
  if (frame.code != 0) {
    ESP_LOGW(TAG, "Pack 0x%02X returned error code 0x%02X", frame.address, frame.code);
    this->fail_("error reply");
    return;
  }
  DarenClient *client = this->pending_;
  this->pending_ = nullptr;
  this->done_at_ = millis();
  client->on_reply(frame.info);
}

void DarenHub::fail_(const char *reason) {
  ESP_LOGD(TAG, "Pack 0x%02X: %s", this->pending_->get_address(), reason);
  DarenClient *client = this->pending_;
  this->pending_ = nullptr;
  this->done_at_ = millis();
  this->rx_.clear();
  client->on_failure();
}

}  // namespace daren
}  // namespace esphome
