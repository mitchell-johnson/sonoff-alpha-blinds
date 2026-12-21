import collections, contextlib, io, os, unittest
import flash_radio as fr

HEX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "passthrough_main_OB38S003.hex")

fr.SETTLE = 0

class FakeProgrammer:
    """Answers like OnbrightFlasher.ino, including its command echo."""
    def __init__(self, chip="A", protected=False, corrupt=None, after_erase="A"):
        self.after_erase = after_erase
        self.chip, self.protected, self.corrupt = chip, protected, corrupt
        self.out = collections.deque(["", "Ready.", "Entering [idle] state."])
        self.flash, self.log = {}, []
    def readline(self):
        return (self.out.popleft() + "\r\n").encode() if self.out else b""
    def write(self, data):
        cmd = data.decode().strip(); self.log.append(cmd); say = self.out.extend; say([cmd])
        if cmd == "handshake":
            say(["State changing to handshake", "cycle power to target (start with power off and then turn on)", "Lines at 900 ms: SCL=0 SDA=0 tries=1", "Lines at 950 ms: SCL=1 SDA=1 tries=2", "Handshake succeeded"])
            say(["Status: 2", "NACK on transmit of address", "Chip read type FAILED", "Chip type reported was: 0xD0"] if self.protected
                else ["Status: 0", "Success", f"Chip read: 0x{self.chip}"])
        elif cmd == "signature" and self.log.count("signature") < 3:  # still busy erasing
            say(["Read chip type...", "Status: 2", "NACK on transmit of address", "Chip read type FAILED", "Chip type reported was: 0xD0"])
        elif cmd == "signature": say(["Read chip type...", "Status: 0", "Success", f"Chip read: 0x{self.after_erase}"])
        elif cmd == "erase": self.flash.clear(); say(["Erasing chip...", "Status: 0", "Chip erase successful"])
        elif cmd.startswith("setfuse"): say(["Set configuration byte...", "Status: 0", "Wrote configuration byte"])
        elif cmd.startswith(":"):
            raw = bytes.fromhex(cmd[1:])
            for i, b in enumerate(raw[4:-1]): self.flash[(raw[1] << 8 | raw[2]) + i] = b
            say(["Write successful", f"Wrote {raw[0]} bytes"])
        elif cmd.startswith("read "):
            a = int(cmd[5:]); v = self.flash.get(a, 255) ^ (1 if a == self.corrupt else 0)
            say(["Reading flash...", "Status: 0", "Success", f"Flash at ({a}) is: {v}"])
        elif cmd == "mcureset": say(["MCU reset..."])

def run(port):
    with contextlib.redirect_stdout(io.StringIO()): fr.Programmer(port).run(fr.load_hex(HEX))

class Tests(unittest.TestCase):
    def test_writes_whole_file(self):
        p = FakeProgrammer(); run(p)
        self.assertEqual(p.flash, {a + i: b for _, a, d in fr.load_hex(HEX) for i, b in enumerate(d)})
        self.assertEqual(p.log.count("erase"), 1)
    def test_protected_chip_is_accepted(self): run(FakeProgrammer(protected=True))
    def test_wrong_chip_is_never_erased(self):
        p = FakeProgrammer(chip="7")
        with self.assertRaises(fr.FlashError): run(p)
        self.assertNotIn("erase", p.log)
    def test_nothing_written_if_type_wrong_after_erase(self):
        p = FakeProgrammer(protected=True, after_erase="7")
        with self.assertRaisesRegex(fr.FlashError, "nothing was written"): run(p)
        self.assertEqual(p.flash, {})
    def test_bad_readback_is_reported(self):
        with self.assertRaisesRegex(fr.FlashError, "byte 100"): run(FakeProgrammer(corrupt=100))

if __name__ == "__main__": unittest.main()
