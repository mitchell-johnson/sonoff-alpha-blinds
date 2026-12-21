"""Pair one emulated remote with a blind while the user works the original remote.

Alpha's steps for adding a remote: on the ORIGINAL press UP+DOWN once, then STOP 8 times
(motor vibrates); within 10 s the NEW remote sends UP+DOWN, then STOP (motor vibrates).
If reception was patchy and the start was missed, it answers a run of STOPs anyway: a motor
that is not waiting for a new remote ignores one it has not learned.

The channel the original remote is set to decides which blind is paired.

Usage: pair_watch.py 0x123456 2 3
The address is the one the Sonoff logs as "Heard remote 0x..." for your own remote, then
come the blinds that may be paired in this run.

Run it before adding the device to Home Assistant. Afterwards the device only accepts
encrypted connections, and BLINDS_API_KEY must hold its key.
"""
import asyncio
import os
import re
import sys
import time

STOPS = 8
MAX_SEQUENCE_S = 20
QUIET_S = 1.3  # lets the motor vibrate, and catches a ninth press
PARTIAL_STOPS = 3
PARTIAL_QUIET_S = 2.5  # longer than the gap between presses, well inside the motor's 10 s
HEARD = re.compile(r"Heard remote 0x([0-9A-F]{6}): (\S+), header 0x([0-9A-F]{2}), .*counter (\d+)")
BLIND_BY_HEADER = {0x01: 1, 0x02: 2, 0x03: 3, 0x04: 3}  # which one means channel 3 is unconfirmed


class Sequence:
    """Counts presses by the remote's own counter, so a missed one is noticed."""

    def __init__(self):
        self.start = None  # (counter, time) of the UP+DOWN press
        self.stops = 0
        self.partial = 0  # STOPs in a row when the UP+DOWN was missed

    def press(self, command, counter, now):
        if command == "UP+DOWN":
            self.start, self.stops, self.partial = (counter, now), 0, 0
            return "UP+DOWN heard"
        if self.start is None:
            self.partial = self.partial + 1 if command == "STOP" else 0
            return f"{command} heard (UP+DOWN was not heard)"
        count = (counter - self.start[0]) & 0xFF
        if command != "STOP" or count > STOPS or now - self.start[1] > MAX_SEQUENCE_S:
            self.start, self.stops, self.partial = None, 0, 0
            return f"sequence cancelled by {command}, press {count}"
        self.stops = count
        return f"STOP {count} of {STOPS}"

    def ready(self, quiet_s):
        if self.start is not None:
            if self.stops == STOPS:
                return quiet_s >= QUIET_S
            return self.stops >= PARTIAL_STOPS and quiet_s >= PARTIAL_QUIET_S
        return self.partial >= PARTIAL_STOPS and quiet_s >= PARTIAL_QUIET_S


async def watch(remote, blinds):
    from aioesphomeapi import APIClient, LogLevel

    lost = asyncio.Event()

    async def on_stop(expected):
        lost.set()

    client = APIClient("blinds.local", 6053, None, noise_psk=os.environ.get("BLINDS_API_KEY"))
    await client.connect(on_stop=on_stop, login=True)
    entities, _ = await client.list_entities_services()
    buttons = {n: next(e for e in entities if e.name == f"Pair Blind {n}") for n in blinds}
    sequences, last_press = {n: Sequence() for n in blinds}, 0.0

    def on_log(message):
        nonlocal last_press
        text = re.sub(r"\x1b\[[0-9;]*m", "", message.message.decode(errors="replace"))
        match = HEARD.search(text)
        if match:
            blind = BLIND_BY_HEADER.get(int(match[3], 16)) if int(match[1], 16) >> 8 == remote >> 8 else None
            if blind in sequences:
                last_press = time.monotonic()
                result = sequences[blind].press(match[2], int(match[4]), last_press)
            else:
                result = "ignored: " + match[0]
            print(time.strftime("%T"), f"[blind {blind}, 0x{match[1]}, counter {match[4]}]", result, flush=True)
        elif "wistar" in text and "[C]" not in text:
            print(time.strftime("%T"), text.strip(), flush=True)

    client.subscribe_logs(on_log, log_level=LogLevel.LOG_LEVEL_DEBUG)
    print(time.strftime("%T"), f"WATCHING for blinds {blinds}", flush=True)
    while not lost.is_set():
        await asyncio.sleep(0.05)
        for blind, sequence in sequences.items():
            if sequence.ready(time.monotonic() - last_press):
                print(time.strftime("%T"), f"SENDING UP+DOWN and STOP as the new remote for blind {blind}", flush=True)
                client.button_command(buttons[blind].key)
                sequences[blind] = Sequence()  # a repeat of the presses is answered again
                break


async def main():
    deadline = time.monotonic() + 3600
    while time.monotonic() < deadline:
        try:
            await watch(int(sys.argv[1], 16), [int(n) for n in sys.argv[2:]])
        except Exception as error:  # Wi-Fi drops: report and reconnect
            print(time.strftime("%T"), f"connection problem: {error}", flush=True)
        await asyncio.sleep(2)
    sys.exit("TIMED OUT")


if __name__ == "__main__":
    asyncio.run(main())
