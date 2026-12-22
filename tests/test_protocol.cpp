#include "../components/wistar/protocol.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace esphome::wistar;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static int count_frames(PulseDecoder &d, const std::vector<int32_t> &p, const uint8_t *want, int jitter = 0) {
  int n = 0;
  for (int32_t v : p) {
    int32_t us = std::abs(v) + (jitter ? (std::rand() % (2 * jitter + 1)) - jitter : 0);
    if (d.feed(v > 0, us)) { CHECK(std::memcmp(d.raw(), want, FRAME_BYTES) == 0); n++; }
  }
  return n;
}

int main() {
  // Worked example published by bricodx.
  const uint8_t example[8] = {0x4e, 0x4e, 0xce, 0x14, 0x72, 0xb1, 0xa4, 0x4e};
  uint8_t f[8];
  build_frame(CMD_UP, 0x5A3CFF, 0x24, f);
  CHECK(std::memcmp(f, example, 8) == 0);

  Frame out;
  CHECK(parse_frame(example, &out));
  CHECK(out.command == CMD_UP && out.address == 0x5A3CFF && out.counter == 0x24 && out.header == 0);

  // Multi-channel remote with the shape captured from a WSXE1103 and a made-up address: channel byte 0x23.
  const uint8_t body[6] = {0x01, 0x81, 0x5A, 0x3C, 0x23, 0x81 ^ 0x23 ^ 134};
  uint8_t multi[8];
  multi[0] = multi[7] = crc8(body, 6);
  for (int i = 0; i < 5; i++) multi[i + 1] = body[i] ^ multi[0];
  multi[6] = body[5];
  CHECK(parse_frame(multi, &out));
  CHECK(out.header == 1 && out.command == 0x81 && out.address == 0x5A3C23 && out.counter == 134);

  // All zeros has a valid checksum but is not a button press.
  const uint8_t zeros[8] = {};
  CHECK(!parse_frame(zeros, &out));

  // Any single flipped bit must be rejected.
  for (int b = 0; b < 64; b++) {
    uint8_t bad[8]; std::memcpy(bad, example, 8); bad[b / 8] ^= 1 << (b % 8);
    CHECK(!parse_frame(bad, &out));
  }

  // Transmission shape: strictly alternating levels, documented gaps and length.
  auto press = build_press(example);
  int64_t total = 0; int gap406 = 0, gap619 = 0;
  for (size_t i = 0; i < press.size(); i++) {
    CHECK(press[i] != 0);
    if (i) CHECK((press[i] > 0) != (press[i - 1] > 0));
    total += std::abs(press[i]);
    if (press[i] < -4000 && press[i] > -4600) gap406++;
    if (press[i] < -6100 && press[i] > -7000) gap619++;
  }
  CHECK(press.front() > 0);
  CHECK(gap406 == 1); CHECK(gap619 == 4);
  CHECK(total > 400000 && total < 430000);

  // Every command, counter and a spread of addresses survives encode -> pulses -> decode.
  for (uint8_t cmd : {CMD_UP, CMD_STOP, CMD_DOWN, CMD_PAIR})
    for (int c = 0; c < 256; c++) {
      uint32_t addr = ((uint32_t) (std::rand() & 0xFFFF) << 8) | 0xFF;
      build_frame(cmd, addr, c, f);
      PulseDecoder d;
      CHECK(count_frames(d, build_press(f), f, 100) == 4);
      CHECK(parse_frame(f, &out) && out.command == cmd && out.address == addr && out.counter == c);
    }

  // The WSXE1103 leaves only ~1.95 ms between copies, so a final 1 bit's low half plus that
  // gap was measured as 2.35 ms. Every counter value must still be heard, in all four copies.
  for (int c = 0; c < 256; c++) {
    const uint8_t b[6] = {0x01, 0x41, 0x5A, 0x3C, 0x23, (uint8_t) (0x41 ^ 0x23 ^ c)};
    uint8_t m[8];
    m[0] = m[7] = crc8(b, 6);
    for (int i = 0; i < 5; i++) m[i + 1] = b[i] ^ m[0];
    m[6] = b[5];
    auto real = build_press(m);
    for (auto &v : real) if (v < -6000) v += 6190 - 1950;
    PulseDecoder d;
    d.feed(false, 32767);
    CHECK(count_frames(d, real, m, 60) == 4);
  }

  // Decodes straight after random noise, and noise alone yields no valid frames.
  PulseDecoder d; int valid = 0;
  for (int i = 0; i < 2000000; i++)
    if (d.feed(i & 1, 20 + std::rand() % 1500) && parse_frame(d.raw(), &out)) valid++;
  CHECK(valid == 0);
  CHECK(count_frames(d, build_press(example), example, 60) == 4);

  printf(failures ? "%d FAILED\n" : "all protocol tests passed\n", failures);
  return failures != 0;
}
