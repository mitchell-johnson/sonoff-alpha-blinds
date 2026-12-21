import os, sys, unittest
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
from pair_watch import HEARD, Sequence

def run(commands, start=250, step=1, gap=1.0):
    s = Sequence()
    for i, c in enumerate(commands):
        s.press(c, (start + i * step) & 0xFF, i * gap)
    return s.ready(1.5)

class Tests(unittest.TestCase):
    def test_exact_sequence_across_counter_wrap(self): self.assertTrue(run(["UP+DOWN"] + ["STOP"] * 8))
    def test_other_counts_are_refused(self):
        for n in (0, 1, 2, 4, 6, 7, 9): self.assertFalse(run(["UP+DOWN"] + ["STOP"] * n), n)
    def test_up_or_down_cancels(self):
        for c in ("UP", "DOWN"): self.assertFalse(run(["UP+DOWN"] + ["STOP"] * 7 + [c, "STOP"]))
    def test_stops_without_start(self): self.assertFalse(run(["STOP"] * 9))
    def test_missed_press_still_counts(self):
        s = Sequence()
        for c, n in [("UP+DOWN", 10)] + [("STOP", n) for n in (11, 12, 14, 15, 16, 17, 18)]: s.press(c, n, 1)
        self.assertTrue(s.ready(1.5))
    def test_missed_last_press_is_answered_after_a_longer_pause(self):
        s = Sequence()  # as really heard on the second try: every other press missing
        for c, n in [("UP+DOWN", 146), ("STOP", 147), ("STOP", 149), ("STOP", 151), ("STOP", 153)]: s.press(c, n, 1)
        self.assertFalse(s.ready(1.6)); self.assertTrue(s.ready(2.6))
    def test_missed_start_is_answered_after_a_longer_pause(self):
        s = Sequence()
        for n in range(4): s.press("STOP", n, n * 1.5)
        self.assertFalse(s.ready(1.6)); self.assertTrue(s.ready(2.6))
    def test_up_after_missed_start_is_not_answered(self):
        s = Sequence()
        for c in ("STOP", "STOP", "STOP", "UP"): s.press(c, 1, 1)
        self.assertFalse(s.ready(9))
    def test_too_slow(self): self.assertFalse(run(["UP+DOWN"] + ["STOP"] * 8, gap=4))
    def test_restart_after_mistake(self): self.assertTrue(run(["UP+DOWN", "STOP", "UP", "UP+DOWN"] + ["STOP"] * 8))
    def test_log_line(self):
        for c in ("UP+DOWN", "STOP"):
            m = HEARD.search(f"[I][wistar:148]: Heard remote 0x5A3C23: {c}, header 0x02, command 0xA1, counter 137")
            self.assertEqual(m.groups(), ("5A3C23", c, "02", "137"))

unittest.main()
