#pragma once

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/components/uart/uart.h"

#include "daren_protocol.h"

#include <string>
#include <vector>

namespace esphome {
namespace daren {

// One battery pack on the bus.
class DarenClient {
 public:
  // Fills `request` with the next frame to send; returns false if nothing is due.
  virtual bool next_request(std::string &request) = 0;
  // Reply to the last request: valid frame, matching address, RTN = 0.
  virtual void on_reply(const std::string &info) = 0;
  // No valid reply to the last request.
  virtual void on_failure() = 0;
  virtual uint8_t get_address() const = 0;
};

class DarenHub : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_flow_control_pin(GPIOPin *pin) { this->flow_control_pin_ = pin; }
  void set_response_timeout(uint32_t timeout) { this->response_timeout_ = timeout; }
  void register_client(DarenClient *client) { this->clients_.push_back(client); }

 protected:
  void send_next_();
  void receive_();
  void handle_frame_();
  void fail_(const char *reason);

  GPIOPin *flow_control_pin_{nullptr};
  uint32_t response_timeout_{500};
  std::vector<DarenClient *> clients_;
  size_t next_client_{0};
  DarenClient *pending_{nullptr};
  std::string request_;
  std::string rx_;
  uint32_t sent_at_{0};
  uint32_t done_at_{0};
};

}  // namespace daren
}  // namespace esphome
