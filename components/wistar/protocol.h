// Wistar / Alpha blind remote signal: frame building and decoding.
// No ESPHome or hardware dependencies, so it can be tested on a computer.
//
// Protocol worked out by bricodx (github.com/bricodx/wistar-volet-mqtt, MIT) and
// cross-checked against jasonxcool/esphome-rollus-wistar-cover (MIT).
//
// 433.92 MHz on/off keying, Manchester, ~401 us per half bit:
//   preamble (440 half bits), 4.06 ms silence, then 4 copies of
//   [start bit 1][64 bits] separated by 6.19 ms silence (~1.95 ms on the WSXE1103).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace esphome {
namespace wistar {

enum Command : uint8_t { CMD_UP = 0x80, CMD_STOP = 0x40, CMD_DOWN = 0x20, CMD_PAIR = 0xA0 };

static const size_t FRAME_BYTES = 8;

struct Frame {
  uint8_t header;    // 0 on single-channel remotes; bit 0 is channel 1, bit 1 channel 2, ...
  uint8_t command;   // low bit is set by some multi-channel remotes
  uint32_t address;  // 24 bits; the last byte is the channel
  uint8_t counter;
};

inline uint8_t crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++)
      crc = (crc & 0x80) ? (uint8_t) ((crc << 1) ^ 0x07) : (uint8_t) (crc << 1);
  }
  return crc;
}

// Frame of a single-channel remote: address must end in 0xFF.
void build_frame(uint8_t command, uint32_t address, uint8_t counter, uint8_t out[FRAME_BYTES]);

// Returns false unless every check byte matches.
bool parse_frame(const uint8_t raw[FRAME_BYTES], Frame *out);

// Whole button press as signed microseconds: positive = carrier on.
std::vector<int32_t> build_press(const uint8_t frame[FRAME_BYTES]);

// Rebuilds frames from a stream of (level, duration) pulses. Uses a fixed amount of
// memory and simply starts again on noise, because the receiver outputs noise
// whenever nobody is transmitting.
class PulseDecoder {
 public:
  // Returns true when this pulse completed 64 bits, now available in raw().
  bool feed(bool level, uint32_t duration_us);
  const uint8_t *raw() const { return this->raw_; }

 protected:
  bool push_half_(bool level);
  bool receiving_{false};
  bool first_half_{false};
  uint8_t half_count_{0};
  uint8_t raw_[FRAME_BYTES]{};
};

}  // namespace wistar
}  // namespace esphome
