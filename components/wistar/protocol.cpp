#include "protocol.h"

namespace esphome {
namespace wistar {

static const int32_t MARK_US = 402;
static const int32_t SPACE_US = 400;
static const int PREAMBLE_PULSES = 220;
static const int32_t PREAMBLE_GAP_US = 4060;
static const int32_t FRAME_GAP_US = 6190;
static const int FRAME_COPIES = 4;  // 8 or more means a long press

// Receive windows. A half bit is ~400 us, so two joined halves are ~800 us.
static const uint32_t HALF_MIN_US = 200;
static const uint32_t HALF_MAX_US = 600;
static const uint32_t DOUBLE_MAX_US = 1050;
static const uint32_t GAP_MIN_US = 1500;  // the WSXE1103 leaves only ~1.95 ms between copies
static const uint32_t GAP_MAX_US = 8000;

void build_frame(uint8_t command, uint32_t address, uint8_t counter, uint8_t out[FRAME_BYTES]) {
  const uint8_t a0 = address >> 16, a1 = address >> 8, a2 = address;
  const uint8_t masked_counter = counter ^ command;
  const uint8_t message[5] = {command, a0, a1, a2, masked_counter};
  const uint8_t check = crc8(message, sizeof(message));
  out[0] = check;
  out[1] = check;  // header 0, masked with the check byte
  out[2] = check ^ command;
  out[3] = check ^ a0;
  out[4] = check ^ a1;
  out[5] = check ^ a2;
  out[6] = masked_counter;
  out[7] = check;
}

bool parse_frame(const uint8_t raw[FRAME_BYTES], Frame *out) {
  const uint8_t check = raw[0];
  if (raw[7] != check)
    return false;
  uint8_t message[6];
  for (int i = 0; i < 5; i++)
    message[i] = raw[i + 1] ^ check;
  message[5] = raw[6];
  // A leading zero header does not change the CRC, so this covers both remote types.
  if (crc8(message, sizeof(message)) != check)
    return false;
  if (message[1] == 0)  // no button: all zeros passes the checksum
    return false;
  const uint8_t channel = message[4];
  out->header = message[0];
  out->command = message[1];
  out->address = ((uint32_t) message[2] << 16) | ((uint32_t) message[3] << 8) | channel;
  // Multi-channel remotes also mask the counter with the channel byte.
  out->counter = message[5] ^ message[1] ^ (out->header != 0 ? channel : 0);
  return true;
}

static void append(std::vector<int32_t> &out, bool on, int32_t duration_us) {
  const int32_t value = on ? duration_us : -duration_us;
  if (!out.empty() && (out.back() > 0) == on) {
    out.back() += value;
  } else {
    out.push_back(value);
  }
}

static void append_bit(std::vector<int32_t> &out, bool bit) {
  append(out, bit, bit ? MARK_US : SPACE_US);
  append(out, !bit, bit ? SPACE_US : MARK_US);
}

std::vector<int32_t> build_press(const uint8_t frame[FRAME_BYTES]) {
  std::vector<int32_t> out;
  out.reserve(2 * PREAMBLE_PULSES + FRAME_COPIES * 132);
  for (int i = 0; i < PREAMBLE_PULSES; i++) {
    append(out, true, MARK_US);
    append(out, false, i + 1 < PREAMBLE_PULSES ? SPACE_US : PREAMBLE_GAP_US);
  }
  for (int copy = 0; copy < FRAME_COPIES; copy++) {
    append_bit(out, true);
    for (int i = 0; i < 64; i++)
      append_bit(out, (frame[i / 8] >> (7 - i % 8)) & 1);
    append(out, false, FRAME_GAP_US);
  }
  return out;
}

bool PulseDecoder::push_half_(bool level) {
  // Halves 0 and 1 are the start bit; then two per data bit.
  if (this->half_count_ % 2 == 0) {
    this->first_half_ = level;
    this->half_count_++;
    return false;
  }
  if (level == this->first_half_) {  // not valid Manchester
    this->receiving_ = false;
    return false;
  }
  const int bit = this->half_count_ / 2 - 1;
  this->half_count_++;
  if (bit < 0) {
    this->receiving_ = this->first_half_;  // the start bit must be 1
    return false;
  }
  const uint8_t mask = 0x80 >> (bit % 8);
  if (this->first_half_) {
    this->raw_[bit / 8] |= mask;
  } else {
    this->raw_[bit / 8] &= ~mask;
  }
  if (bit < 63)
    return false;
  this->receiving_ = false;
  return true;
}

bool PulseDecoder::feed(bool level, uint32_t duration_us) {
  const bool gap = !level && duration_us >= GAP_MIN_US && duration_us <= GAP_MAX_US;
  if (this->receiving_) {
    if (duration_us >= HALF_MIN_US && duration_us <= DOUBLE_MAX_US) {
      if (this->push_half_(level))
        return true;
      return duration_us > HALF_MAX_US && this->receiving_ && this->push_half_(level);
    }
    // The low half of a final 1 bit runs straight into the gap that follows it.
    const bool complete = gap && this->half_count_ == 129 && this->push_half_(level);
    this->receiving_ = false;
    if (complete) {
      this->receiving_ = true;  // that gap also introduces the next copy
      this->half_count_ = 0;
      return true;
    }
  }
  if (gap) {
    this->receiving_ = true;
    this->half_count_ = 0;
  }
  return false;
}

}  // namespace wistar
}  // namespace esphome
