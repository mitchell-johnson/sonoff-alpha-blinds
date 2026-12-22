# Alpha blinds in Home Assistant, using a Sonoff RF Bridge

Turns a **Sonoff RF Bridge R2 V2.2** into extra remotes for **Alpha** (Wistar) 433 MHz
motorised blinds, so they work in **Home Assistant** and, through its HomeKit Bridge, in
**Apple Home**. Everything runs on your own network.

These remotes change their code with every press, so the usual "learn and replay" approach
doesn't work. Instead, this firmware gives each blind a brand-new remote of its own, which you
pair with the motor like any other. Your original remote keeps working.

<img src="photos/sonoff-board-front.jpg" width="420" alt="Sonoff RF Bridge R2 V2.2 circuit board">

## What it was tested with

- Sonoff RF Bridge R2, board marked `433RFBRIGE R2 V2.2`
- Alpha remote WSXE1103, with three exterior blinds
- ESPHome 2026.12.2

That is one house. Other Alpha or Wistar remotes may work: flash the Wi-Fi and radio chips,
press a button on your remote, and look for `Heard remote` in the log.

## Before you start

- **This permanently erases the radio chip's original firmware.** There is no way to back it up.
  The Wi-Fi chip's firmware can be backed up first.
- You need to solder, or hold wires very steadily.
- **Never connect mains power or 5 V to the data pins.** The serial adapter must be 3.3 V.
- Pairing uses the motor's settings mode. Some button sequences there delete travel limits or
  remotes, so read the warning in step 5.
- Only use this with blinds you own.

You need a 3.3 V USB-to-serial adapter, a D1 mini (ESP8266), jumper wires and a few header pins.

## 1. Set up your computer

```sh
python3 -m venv .venv
.venv/bin/pip install esphome==2026.12.2 esptool platformio
cp secrets.yaml.example secrets.yaml
```

Edit `secrets.yaml` and replace every value. **Keep the remote addresses private**, because anyone
nearby who knows one can imitate that remote. Then build:

```sh
.venv/bin/esphome compile blinds.yaml
```

## 2. Flash the Wi-Fi chip

Do this **before** the radio chip. The new radio firmware transmits whenever one Wi-Fi chip pin
is high, and this firmware is what holds it low.

1. Unplug the Sonoff's micro-USB cable. The adapter will power it.
2. Connect the serial adapter to the 5-pin row next to the Wi-Fi chip: 3V3 to 3V3, GND to GND,
   TX to RX, and RX to TX. Leave LOG empty.
3. Hold the Sonoff's button while plugging the adapter into the computer, and let go after
   2–3 seconds.
4. Back up the original firmware, then write the new one. Replace `PORT` with your adapter, such
   as `/dev/cu.usbserial-0001`. The Sonoff leaves flashing mode after some failures; if it stops
   answering, repeat step 3.

```sh
.venv/bin/esptool --port PORT --after no-reset read-flash 0 0x100000 stock-backup.bin
.venv/bin/esptool --port PORT --before no-reset --after no-reset erase-flash
.venv/bin/esptool --port PORT --before no-reset write-flash --flash-mode dout --flash-size 1MB 0x0 .esphome/build/blinds/.pioenvs/blinds/firmware.bin
```

Keep the backup private: it can contain your Wi-Fi password.

## 3. Flash the radio chip

The radio chip (marked U1) can't be programmed by a serial adapter, so a D1 mini does it.

1. Fetch the programmer, build it and load it onto the D1 mini. This replaces whatever is on the
   D1 mini.

   ```sh
   cd radio-chip
   ./get_programmer.sh
   ../.venv/bin/pio run -t upload
   cd ..
   ```

2. Remove the serial adapter's wires. With the Sonoff unpowered, connect the D1 mini to the
   8-pin row. Connect nothing to the D1 mini's 5V/VBUS or 3V3 pins.

   | D1 mini | Sonoff |
   |---|---|
   | GND | GND |
   | 5 / D1 (SCL) | SCL |
   | 4 / D2 (SDA) | SDA |

   | D1 mini | Sonoff |
   |---|---|
   | <img src="photos/d1-mini-wiring.jpg" width="300" alt="Wires on the D1 mini"> | <img src="photos/sonoff-radio-chip-wiring.jpg" width="300" alt="Wires on the Sonoff"> |

3. Start the script, and wait for it to say `NOW plug in the Sonoff's own micro-USB power cable`:

   ```sh
   .venv/bin/python radio-chip/flash_radio.py PORT radio-chip/passthrough_main_OB38S003.hex
   ```

4. Plug the Sonoff in and keep everything still for 30 seconds. The chip only listens for an
   instant at power-on. The script erases it, writes it and reads every byte back, ending with
   `DONE`.

**If it doesn't answer:** with the Sonoff off, the D1 mini's light should be on, which means both
wires reach the board. If it isn't, suspect the solder joints or a wire. `wiring-probe/` measures
each wire separately. Unplug the Sonoff for 10 seconds between tries, and unplug only the Sonoff.

## 4. Join your Wi-Fi and check the radio

Remove the wires and power the Sonoff from its own micro-USB cable. On your phone, join the
Wi-Fi network **Blinds Setup** with the `setup_wifi_password` you chose, then pick your 2.4 GHz
network and enter its password.

```sh
.venv/bin/esphome logs blinds.yaml --device blinds.local
```

Press a button on your remote, close to the Sonoff. You should see a line like
`Heard remote 0x5A3C23: STOP`. If nothing appears, your remote may use another signal.

Put that address in `secrets.yaml` as `original_remote_address`, so the shown position follows your
remote, and update the Sonoff:

```sh
.venv/bin/esphome run blinds.yaml --device blinds.local
```

## 5. Pair the blinds

The tools need the `api_key` from `secrets.yaml`:

```sh
export BLINDS_API_KEY="$(.venv/bin/python -c 'import yaml; print(yaml.safe_load(open("secrets.yaml"))["api_key"])')"
.venv/bin/python tools/pair_watch.py 0x5A3C23 1 2 3
```

For each blind, with your remote close to the Sonoff:

1. Set the remote to that blind's channel. If it was used just now, wait 15 seconds.
2. Press **UP and DOWN together** once, briefly.
3. Press **STOP 8 times**, about once a second. The blind should jog.
4. **Wait without pressing anything.** The Sonoff answers as the new remote, and the blind jogs
   again. It's paired.

> [!WARNING]
> **If you lose count, don't press UP or DOWN.** Leave the remote alone for 15 seconds, then start
> again. After UP+DOWN, other numbers of STOPs followed by UP or DOWN can set or delete travel
> limits, or delete remotes. See
> [Alpha's motor instructions](https://cdn.shopify.com/s/files/1/0262/8337/6749/files/WSER_Shutter_Motor_Instructions.pdf).

Then test each one, with nothing in the blind's way:

```sh
.venv/bin/python tools/move_test.py "Blind 1" up 3
```

## 6. Add it to Home Assistant and Apple Home

1. In Home Assistant, open **Settings → Devices & services**, find **Blinds** under *Discovered*,
   and click **Add**. Paste the `api_key` from `secrets.yaml` when it asks.
2. For Apple Home, open the **HomeKit Bridge** integration's options and include the three covers.
3. Time each blind from fully open to fully closed, and set `open_duration` and `close_duration` in
   `blinds.yaml`. Then update over Wi-Fi:

   ```sh
   .venv/bin/esphome run blinds.yaml --device blinds.local
   ```

## Known limits

- **Logs show your original remote's address** when you press it, because pairing needs it. Remove
  it before posting a log anywhere.
- **Position is an estimate.** The motors never report back, so it's calculated from travel time.
- **Following the original remote depends on hearing it.** The Sonoff must be in range of where you
  use it. A full open or close corrects the position again.

## What's here

| | |
|---|---|
| `blinds.yaml` | The device's ESPHome configuration |
| `components/wistar/` | ESPHome component that imitates and hears the remotes |
| `radio-chip/` | Radio chip firmware, and the script that loads it through a D1 mini |
| `wiring-probe/` | D1 mini program that checks the programming wires |
| `tools/` | Pairing helper and radio checks |
| `tests/` | Tests that run on a computer |
| `docs/protocol.md` | How the remote's signal works |

Run the tests:

```sh
c++ -std=c++17 tests/test_protocol.cpp components/wistar/protocol.cpp -o /tmp/test_protocol && /tmp/test_protocol
python3 tests/test_pair_watch.py
python3 radio-chip/test_flash_radio.py
```

## Credits

- [bricodx/wistar-volet-mqtt](https://github.com/bricodx/wistar-volet-mqtt) worked out the signal,
  and [jasonxcool/esphome-rollus-wistar-cover](https://github.com/jasonxcool/esphome-rollus-wistar-cover)
  was used to cross-check it ([MIT licence](docs/LICENSE.wistar-protocol)).
- [mightymos/RF-Bridge-OB38S003](https://github.com/mightymos/RF-Bridge-OB38S003) made the radio
  chip firmware. The `.hex` file is from its v0.9.1 release
  ([BSD 2-Clause licence](radio-chip/LICENSE.RF-Bridge-OB38S003)).
- [mightymos/OnbrightFlasher](https://github.com/mightymos/OnbrightFlasher) made the D1 mini
  programmer. It has no open source licence, so it's downloaded from its own repository.

The firmware, tools and this guide were written with [Claude Code](https://claude.com/claude-code).

Everything else is under the [MIT licence](LICENSE). This project isn't connected with Alpha,
Wistar or Sonoff.
