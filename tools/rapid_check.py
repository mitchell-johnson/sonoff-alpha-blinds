"""Send quick STOP presses as Blind 3 and count how many the Sonoff hears itself.

Usage: rapid_check.py 0.85    (seconds between presses)
Run it before pairing Blind 3, or the blind will get the presses too.
"""
import asyncio, os, re, sys, time
from aioesphomeapi import APIClient, LogLevel

async def main(spacing, count=8):
    c = APIClient("blinds.local", 6053, None, noise_psk=os.environ.get("BLINDS_API_KEY")); await c.connect(login=True)
    t0 = time.monotonic(); sent = heard = 0
    def on_log(m):
        nonlocal sent, heard
        t = re.sub(r"\x1b\[[0-9;]*m", "", m.message.decode(errors="replace"))
        if "[C]" in t: return
        sent += "Sending" in t; heard += "own signal" in t
        if any(w in t for w in ("wistar", "[W]", "[E]")): print(f"{time.monotonic()-t0:6.2f} {t[:110]}")
    c.subscribe_logs(on_log, log_level=LogLevel.LOG_LEVEL_DEBUG)
    cover = next(e for e in (await c.list_entities_services())[0] if e.name == "Blind 3")
    await asyncio.sleep(1)
    for _ in range(count): c.cover_command(cover.key, stop=True); await asyncio.sleep(spacing)
    await asyncio.sleep(1.5); await c.disconnect()
    print(f"spacing {spacing}: sent {sent}, heard {heard}")
asyncio.run(main(float(sys.argv[1])))
