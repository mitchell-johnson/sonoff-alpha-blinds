# The remote's signal

Alpha's WSXE1103 remote uses the same signal as Wistar remotes. The format was worked out by
[bricodx](https://github.com/bricodx/wistar-volet-mqtt). This page adds what a multi-channel
Alpha remote does differently, as observed on one WSXE1103.

## On the air

433.92 MHz, on/off keyed, Manchester coded, about 400 µs per half bit. A `1` is on then off.

1. Preamble: 220 on/off pulses
2. 4.06 ms of silence
3. Four copies of: a start bit `1`, then 64 bits, then 6.19 ms of silence

## The 64 bits

| Byte | Contents |
|---|---|
| 0 | check |
| 1 | header XOR check |
| 2 | command XOR check |
| 3–5 | address (3 bytes, the last one is the channel byte), each XOR check |
| 6 | counter XOR command (multi-channel remotes: also XOR the channel byte) |
| 7 | check again |

`check` is a CRC-8 (polynomial 0x07, starting at 0) over the unmasked header, command and
address, followed by byte 6 exactly as sent.

| Command | Value |
|---|---|
| UP | `0x80` |
| STOP | `0x40` |
| DOWN | `0x20` |
| UP + DOWN together | `0xA0` |

## Single-channel and multi-channel remotes

| | Single channel (what this project imitates) | WSXE1103 |
|---|---|---|
| Header | `0x00` | the channel: `0x01`, `0x02`, … |
| Command | as above | as above, with the lowest bit set (`0x81`, `0x41`, …) |
| Channel byte | `0xFF` | the same value on every channel |
| Counter | goes down by one per press | goes up by one per press, as decoded here |

The header value for channel 3 wasn't recorded, so `pair_watch.py` accepts both `0x03` and
`0x04`.

The counter matters: a motor can ignore a remote whose counter doesn't move on. The firmware
saves it to flash after every press so it survives a power cut.
