#ifdef USE_ESP8266
#include "wistar.h"
#include <algorithm>
#include <cstring>
#include <Arduino.h>
#include "esphome/core/log.h"

namespace esphome {
namespace wistar {

static const char *const TAG = "wistar";
static const uint32_t PAUSE_BETWEEN_PRESSES_MS = 150;
static const uint32_t SAME_PRESS_MS = 500;
static const size_t MAX_QUEUE = 12;

// ---- Sending: hardware timer 1 plays the pulse list, so Wi-Fi keeps running ----

static const uint32_t TICKS_PER_US = 5;  // 80 MHz / 16
static ISRInternalGPIOPin tx_isr_pin;
static const int32_t *volatile tx_pulses = nullptr;
static volatile size_t tx_count = 0;
static volatile size_t tx_index = 0;
static volatile bool tx_active = false;

static void IRAM_ATTR on_tx_timer() {
  if (tx_index >= tx_count) {
    tx_isr_pin.digital_write(false);
    timer1_disable();
    tx_active = false;
    return;
  }
  const int32_t pulse = tx_pulses[tx_index];
  tx_index = tx_index + 1;
  tx_isr_pin.digital_write(pulse > 0);
  timer1_write((pulse > 0 ? pulse : -pulse) * TICKS_PER_US);
}

// ---- Receiving: the pin interrupt stores pulses, loop() decodes them ----

static const size_t RX_SIZE = 1024;  // power of two
static const uint16_t RX_LEVEL = 0x8000;
static ISRInternalGPIOPin rx_isr_pin;
static volatile uint16_t rx_buffer[RX_SIZE];
static volatile uint16_t rx_head = 0;
static uint16_t rx_tail = 0;
static volatile uint32_t rx_last_edge = 0;

static void IRAM_ATTR on_rx_edge(WistarRadio * /*unused*/) {
  const uint32_t now = micros();
  uint32_t duration = now - rx_last_edge;
  rx_last_edge = now;
  if (duration >= RX_LEVEL)
    duration = RX_LEVEL - 1;
  // The pulse that just ended had the opposite level.
  const uint16_t level = rx_isr_pin.digital_read() ? 0 : RX_LEVEL;
  rx_buffer[rx_head] = level | duration;
  rx_head = (rx_head + 1) & (RX_SIZE - 1);
}

static const char *command_name(uint8_t command) {
  switch (command & 0xFE) {
    case CMD_UP:
      return "UP";
    case CMD_STOP:
      return "STOP";
    case CMD_DOWN:
      return "DOWN";
    case CMD_PAIR:
      return "UP+DOWN";
    default:
      return "unknown";
  }
}

// ---- WistarRemote ----

void WistarRemote::load() {
  this->saved_counter_ = global_preferences->make_preference<uint8_t>(0x57000000UL | this->address_, true);
  this->saved_counter_.load(&this->counter_);  // keeps the default if nothing was saved
}

uint8_t WistarRemote::next_counter() {
  const uint8_t counter = this->counter_--;  // real remotes count down and wrap
  this->saved_counter_.save(&this->counter_);
  return counter;
}

void WistarRemote::send(Command command) { this->radio_->queue(this, command); }

// ---- WistarRadio ----

void WistarRadio::setup() {
  this->tx_pin_->setup();
  this->tx_pin_->digital_write(false);
  tx_isr_pin = this->tx_pin_->to_isr();
  timer1_isr_init();
  timer1_attachInterrupt(on_tx_timer);

  this->rx_pin_->setup();
  rx_isr_pin = this->rx_pin_->to_isr();
  this->rx_pin_->attach_interrupt(on_rx_edge, this, gpio::INTERRUPT_ANY_EDGE);

  for (auto *remote : this->remotes_)
    remote->load();
}

void WistarRadio::queue(WistarRemote *remote, Command command) {
  if (this->following_)
    return;
  if (this->queue_.size() >= MAX_QUEUE) {
    ESP_LOGW(TAG, "Too many commands waiting, dropped %s", command_name(command));
    return;
  }
  this->queue_.push_back({remote, command});
}

// Our own addresses stay out of the log, because knowing one is enough to imitate that remote.
size_t WistarRadio::number_of_(const WistarRemote *remote) const {
  return std::find(this->remotes_.begin(), this->remotes_.end(), remote) - this->remotes_.begin() + 1;
}

void WistarRadio::start_(const Press &press) {
  uint8_t frame[FRAME_BYTES];
  const uint8_t counter = press.remote->next_counter();
  build_frame(press.command, press.remote->address(), counter, frame);
  this->pulses_ = build_press(frame);
  ESP_LOGI(TAG, "Sending %s as remote %u", command_name(press.command), (unsigned) this->number_of_(press.remote));
  tx_pulses = this->pulses_.data();
  tx_count = this->pulses_.size();
  tx_index = 0;
  tx_active = true;
  this->sending_ = true;
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE);
  timer1_write(100 * TICKS_PER_US);
}

void WistarRadio::heard_(const Frame &frame) {
  // The cover runs its open, close or stop action inside perform(), where queue() ignores it.
  this->following_ = true;
  for (const Follow &follow : this->follows_) {
    if (follow.address != frame.address || !(follow.channel_bit & frame.header))
      continue;
    auto call = follow.cover->make_call();
    switch (frame.command & 0xFE) {
      case CMD_UP:
        call.set_command_open();
        break;
      case CMD_STOP:
        call.set_command_stop();
        break;
      case CMD_DOWN:
        call.set_command_close();
        break;
      default:
        continue;
    }
    call.perform();
  }
  this->following_ = false;
  for (auto *trigger : this->heard_triggers_)
    trigger->trigger(command_name(frame.command), frame.header, frame.counter);
}

void WistarRadio::receive_() {
  while (rx_tail != rx_head) {
    const uint16_t pulse = rx_buffer[rx_tail];
    rx_tail = (rx_tail + 1) & (RX_SIZE - 1);
    if (!this->decoder_.feed(pulse & RX_LEVEL, pulse & (RX_LEVEL - 1)))
      continue;
    const uint8_t *raw = this->decoder_.raw();
    Frame frame;
    if (!parse_frame(raw, &frame)) {
      ESP_LOGD(TAG, "64 bits that fail the checks: %02x %02x %02x %02x %02x %02x %02x %02x", raw[0], raw[1], raw[2],
               raw[3], raw[4], raw[5], raw[6], raw[7]);
      continue;
    }
    const uint32_t now = millis();
    const bool repeat = now - this->last_frame_time_ < SAME_PRESS_MS && memcmp(raw, this->last_raw_, FRAME_BYTES) == 0;
    this->last_frame_time_ = now;
    memcpy(this->last_raw_, raw, FRAME_BYTES);
    if (repeat)
      continue;
    const bool own = std::any_of(this->remotes_.begin(), this->remotes_.end(),
                                 [&](const WistarRemote *remote) { return remote->address() == frame.address; });
    if (own) {
      ESP_LOGI(TAG, "Heard own signal: %s", command_name(frame.command));
    } else {
      ESP_LOGI(TAG, "Heard remote 0x%06X: %s, header 0x%02X, command 0x%02X, counter %u", (unsigned) frame.address,
               command_name(frame.command), frame.header, frame.command, frame.counter);
      this->heard_(frame);
    }
  }
}

void WistarRadio::loop() {
  this->receive_();
  if (this->sending_) {
    if (tx_active)
      return;
    this->sending_ = false;
    this->last_send_end_ = millis();
    // Losing the counter would make the motor ignore us, so store it now. Writing flash
    // blocks interrupts, which is why it must wait until the signal has finished.
    global_preferences->sync();
  }
  if (!this->queue_.empty() && millis() - this->last_send_end_ >= PAUSE_BETWEEN_PRESSES_MS) {
    const Press press = this->queue_.front();
    this->queue_.pop_front();
    this->start_(press);
  }
}

void WistarRadio::dump_config() {
  ESP_LOGCONFIG(TAG, "Wistar radio:");
  LOG_PIN("  TX pin: ", this->tx_pin_);
  LOG_PIN("  RX pin: ", this->rx_pin_);
  ESP_LOGCONFIG(TAG, "  Remotes: %u, following: %u", (unsigned) this->remotes_.size(), (unsigned) this->follows_.size());
}

}  // namespace wistar
}  // namespace esphome
#endif
