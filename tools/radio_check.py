"""Send STOP from one emulated remote and report what the Sonoff's own receiver hears.

Harmless before pairing: motors ignore addresses they have not learned.
"""
import asyncio
import os
import re
import sys

from aioesphomeapi import APIClient, LogLevel


async def main(name):
    client = APIClient("blinds.local", 6053, None, noise_psk=os.environ.get("BLINDS_API_KEY"))
    await client.connect(login=True)
    lines = []

    def on_log(message):
        text = re.sub(r"\x1b\[[0-9;]*m", "", message.message.decode(errors="replace"))
        if "wistar" in text and "[C]" not in text:
            lines.append(text)
            print(text, flush=True)

    client.subscribe_logs(on_log, log_level=LogLevel.LOG_LEVEL_DEBUG)
    entities, _ = await client.list_entities_services()
    cover = next(e for e in entities if e.name == name)
    await asyncio.sleep(1)
    client.cover_command(cover.key, stop=True)
    await asyncio.sleep(4)
    await client.disconnect()
    sys.exit(0 if any("Heard own signal" in line for line in lines) else 1)


asyncio.run(main(sys.argv[1] if len(sys.argv) > 1 else "Blind 1"))
