#pragma once
#include <deque>
#include <string>
#include <vector>
#include "esphome/components/cover/cover.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/preferences.h"
#include "protocol.h"

namespace esphome {
namespace wistar {

class WistarRadio;

// One emulated remote: its own address and its own press counter.
class WistarRemote {
 public:
  WistarRemote(WistarRadio *radio, uint32_t address) : radio_(radio), address_(address) {}
  void load();
  void send(Command command);
  uint8_t next_counter();
  uint32_t address() const { return this->address_; }

 protected:
  WistarRadio *radio_;
  uint32_t address_;
  uint8_t counter_{0x80};
  ESPPreferenceObject saved_counter_;
};

using HeardTriggerBase = Trigger<std::string, uint8_t, uint8_t>;

// Drives the radio through two plain GPIOs (the radio chip runs passthrough firmware).
class WistarRadio : public Component {
 public:
  void set_tx_pin(InternalGPIOPin *pin) { this->tx_pin_ = pin; }
  void set_rx_pin(InternalGPIOPin *pin) { this->rx_pin_ = pin; }
  void add_remote(WistarRemote *remote) { this->remotes_.push_back(remote); }
  void queue(WistarRemote *remote, Command command);
  // Presses of an original remote on this channel update the cover's estimated position.
  void follow(uint32_t address, uint8_t channel_bit, cover::Cover *cover) {
    this->follows_.push_back({address, channel_bit, cover});
  }
  void add_heard_trigger(HeardTriggerBase *trigger) { this->heard_triggers_.push_back(trigger); }

  void setup() override;
  void loop() override;
  void dump_config() override;
  // As early as possible: a high TX pin keys the transmitter.
  float get_setup_priority() const override { return setup_priority::BUS; }

 protected:
  struct Press {
    WistarRemote *remote;
    Command command;
  };
  struct Follow {
    uint32_t address;
    uint8_t channel_bit;
    cover::Cover *cover;
  };
  void start_(const Press &press);
  void heard_(const Frame &frame);
  size_t number_of_(const WistarRemote *remote) const;
  void receive_();

  InternalGPIOPin *tx_pin_{nullptr};
  InternalGPIOPin *rx_pin_{nullptr};
  std::vector<WistarRemote *> remotes_;
  std::vector<Follow> follows_;
  std::vector<HeardTriggerBase *> heard_triggers_;
  std::deque<Press> queue_;
  bool following_{false};  // the motor already got this command, so don't send it
  std::vector<int32_t> pulses_;
  bool sending_{false};
  uint32_t last_send_end_{0};
  PulseDecoder decoder_;
  uint8_t last_raw_[FRAME_BYTES]{};
  uint32_t last_frame_time_{0};
};

class HeardTrigger : public HeardTriggerBase {
 public:
  explicit HeardTrigger(WistarRadio *radio) { radio->add_heard_trigger(this); }
};

template<typename... Ts> class SendAction : public Action<Ts...> {
 public:
  SendAction(WistarRemote *remote, Command command) : remote_(remote), command_(command) {}
  void play(const Ts &...x) override { this->remote_->send(this->command_); }

 protected:
  WistarRemote *remote_;
  Command command_;
};

}  // namespace wistar
}  // namespace esphome
