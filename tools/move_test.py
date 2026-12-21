"""Move one blind briefly: move_test.py "Blind 1" up|down SECONDS. Always ends with STOP."""
import asyncio, os, re, sys, time
from aioesphomeapi import APIClient, LogLevel

async def main(name, direction, seconds):
    client = APIClient("blinds.local", 6053, None, noise_psk=os.environ.get("BLINDS_API_KEY"))
    await client.connect(login=True)
    def on_log(message):
        text = re.sub(r"\x1b\[[0-9;]*m", "", message.message.decode(errors="replace"))
        if "wistar:" in text and "[C]" not in text:
            print(time.strftime("%T"), text[:120], flush=True)
    client.subscribe_logs(on_log, log_level=LogLevel.LOG_LEVEL_DEBUG)
    cover = next(e for e in (await client.list_entities_services())[0] if e.name == name)
    await asyncio.sleep(1)
    try:
        client.cover_command(cover.key, position={"up": 1.0, "down": 0.0}[direction])
        await asyncio.sleep(seconds)
    finally:
        client.cover_command(cover.key, stop=True)
        await asyncio.sleep(1.5)
        client.cover_command(cover.key, stop=True)  # in case the first was not received
        await asyncio.sleep(1.5)
        await client.disconnect()

asyncio.run(main(sys.argv[1], sys.argv[2], float(sys.argv[3])))
