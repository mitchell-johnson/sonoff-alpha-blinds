"""Program the Sonoff R2 V2.2 radio chip through a D1 mini running OnbrightFlasher.

Usage: flash_radio.py PORT FIRMWARE.hex
Erases once, writes, then reads every byte back. Stops at the first problem.
"""
import re
import sys
import time

CHIP_TYPE = "0xA"
SETTLE = 0.5  # the chip ignores us while it erases or stores settings
POWER_ON_TIMEOUT = 1500


class FlashError(Exception):
    pass


def load_hex(path):
    """Return [(line, address, data)] for the data records, checking every checksum."""
    records = []
    ended = False
    for number, line in enumerate(open(path), 1):
        line = line.strip()
        if not line:
            continue
        if ended or not line.startswith(":"):
            raise FlashError(f"{path}:{number}: not a valid hex file")
        raw = bytes.fromhex(line[1:])
        if sum(raw) & 0xFF or len(raw) != raw[0] + 5 or raw[3] not in (0, 1):
            raise FlashError(f"{path}:{number}: bad record")
        if raw[3] == 1:
            ended = True
        else:
            records.append((line, raw[1] << 8 | raw[2], raw[4:-1]))
    if not ended or not records:
        raise FlashError(f"{path}: incomplete")
    return records


class Programmer:
    def __init__(self, port):
        self.port = port
        self.verbose = True

    def send(self, text):
        self.port.write(f"{text}\r\n".encode())

    def wait_for(self, pattern, timeout, fail=None):
        """Read lines until one matches; returns (match, all lines read)."""
        deadline = time.monotonic() + timeout
        seen = []
        while time.monotonic() < deadline:
            line = self.port.readline().decode(errors="replace").strip()
            if not line:
                continue
            seen.append(line)
            if self.verbose:
                print(time.strftime("%T"), line, flush=True)
            if fail and re.search(fail, line):
                raise FlashError(f"programmer said: {line}")
            match = re.search(pattern, line)
            if match:
                return match, seen
        raise FlashError(f"no reply matching {pattern!r}; last lines: {seen[-5:]}")

    def connect(self):
        self.wait_for(r"^Ready\.", 15)
        self.send("handshake")
        self.wait_for(r"cycle power to target", 5)
        print(">>> NOW plug in the Sonoff's own micro-USB power cable", flush=True)
        self.wait_for(r"Handshake succeeded", POWER_ON_TIMEOUT)
        # A factory-locked chip refuses this query and the reported type is then noise
        # (see OnbrightFlasher's flashing guide), so only a successful read can rule it out.
        match, _ = self.wait_for(r"^Chip read(?:: (0x[0-9A-F]+)| type FAILED)", 5)
        if match[1] not in (None, CHIP_TYPE):
            raise FlashError(f"unexpected chip type {match[1]}; nothing was erased")
        print("Radio chip found" + (" (locked)" if match[1] is None else ""), flush=True)

    def erase(self):
        self.send("erase")
        self.wait_for(r"Chip erase successful", 15, fail=r"FAILED")
        # Unlocked now, so the chip must identify itself before anything is written.
        for _ in range(6):
            time.sleep(SETTLE)
            self.send("signature")
            match, _ = self.wait_for(r"^Chip read(?:: (0x[0-9A-F]+)| type FAILED)", 5)
            if match[1]:
                break
        if match[1] != CHIP_TYPE:
            raise FlashError(f"erased, but chip type is {match[1]}; nothing was written")
        self.send("setfuse 18 249")  # reset pin works as reset
        self.wait_for(r"Wrote configuration byte", 5, fail=r"FAILED")
        time.sleep(SETTLE)

    def write(self, records):
        for line, _, data in records:
            self.send(line)
            match, _ = self.wait_for(r"^Wrote (\d+) bytes", 5, fail=r"FAILED")
            if int(match[1]) != len(data):
                raise FlashError(f"short write: {match[0]}")

    def verify(self, records):
        for _, address, data in records:
            for offset, expected in enumerate(data):
                self.send(f"read {address + offset}")
                match, _ = self.wait_for(rf"^Flash at \({address + offset}\) is: (\d+)", 5, fail=r"FAILED")
                if int(match[1]) != expected:
                    raise FlashError(f"byte {address + offset}: wrote {expected}, read {match[1]}")

    def run(self, records):
        self.connect()
        self.erase()
        print("Erased", flush=True)
        self.write(records)
        print(f"Wrote {sum(len(r[2]) for r in records)} bytes", flush=True)
        self.verbose = False  # hundreds of single-byte reads
        self.verify(records)
        print("Verified every byte", flush=True)
        self.send("mcureset")
        self.wait_for(r"MCU reset", 5)


def main():
    import serial

    records = load_hex(sys.argv[2])
    with serial.Serial(sys.argv[1], 115200, timeout=0.2) as port:
        # Restart the D1 mini into its normal program (RTS drives reset, DTR drives GPIO0).
        port.dtr = False
        port.rts = True
        time.sleep(0.1)
        port.rts = False
        Programmer(port).run(records)
    print("DONE")


if __name__ == "__main__":
    try:
        main()
    except FlashError as error:
        sys.exit(f"STOPPED: {error}")
