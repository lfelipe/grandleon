#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise campaign recovery in the demo review ROM or settings in a production ROM."""
import argparse
from pathlib import Path
import os
import re
import struct
import subprocess


def image(name, payload):
    entry = struct.pack(">32sI", name.encode(), len(payload))
    body = entry + payload
    checksum = 2166136261
    for byte in body:
        checksum = (checksum ^ byte) * 16777619 & 0xffffffff
    return (struct.pack(">4sHHII", b"GLSD", 1, 1, len(payload), checksum) + body).ljust(32768, b"\0")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path, help="staged Pyrite project with built ROM")
    parser.add_argument("output", type=Path, help="new evidence directory")
    parser.add_argument("case", choices=("refused", "battle", "aftermath", "settings"))
    args = parser.parse_args()
    rom = (args.project / "grandleon_pyrite_game.z64").resolve(strict=True)
    generated = (args.project / "src/user/GeneratedProject.hpp").read_text()
    slot = re.search(r'grandleon_project_save_1p\[\] = "([^"]+)"', generated)[1]
    capacity = 32768 - 16 - 4 * 36
    if args.case == "refused":
        initial = image(slot, b"bad campaign")
        expected = "CHECKPOINT PYRITE_SAVE_REFUSED resume=1"
    elif args.case in ("battle", "settings"):
        initial = image("other_game", bytes(capacity))
        expected = ("CHECKPOINT PYRITE_BATTLE_SAVE_FAILED" if args.case == "battle"
                    else "PYRITE_AUDIO_SETTINGS music=40 effects=75")
    else:
        # Demo battle entry needs 512 bytes. Its completed report needs 628.
        initial = image("other_game", bytes(capacity - 560))
        expected = "CHECKPOINT PYRITE_AFTERMATH_SAVE_FAILED"

    out = args.output.resolve()
    saves = out / "saves" / "Nintendo 64"
    saves.mkdir(parents=True, exist_ok=False)
    cartridge = saves / (rom.stem + ".ram")
    cartridge.write_bytes(initial)
    repo = Path(__file__).resolve().parents[4]
    environment = dict(os.environ, GRANDLEON_N64_BUILD_DIR=str(out),
        GRANDLEON_N64_ARES_SAVES=str(saves.parent), GRANDLEON_N64_ARES_ALLOW_TIMEOUT="1",
        GRANDLEON_N64_ARES_SECONDS="55", GRANDLEON_N64_ARES_REQUIRE="^" + expected)
    if args.case == "settings":
        environment.update(GRANDLEON_N64_ARES_SECONDS="32", GRANDLEON_N64_ARES_INPUT_SEQUENCE=(
            "wait:13,press:Up/0.25,wait:1,press:Return/0.25,wait:1,press:Left/0.25,"
            "wait:1,press:Return/0.25,wait:1,view-shot:settings-failed.png"))
    subprocess.run([repo / "platform/nintendo64/ares/run-ares.sh", rom], env=environment, check=True)
    log = (out / "ares" / (rom.stem + ".log")).read_text()
    assert log.count(expected) == 1, "The failed operation repeated without another edit"
    if args.case == "settings":
        assert log.count("PYRITE_AUDIO_SETTINGS ") == 1, "Retry changed the volume a second time"
    assert "RESULT PASS" not in log and "CHECKPOINT PYRITE_CAMPAIGN_COMPLETE" not in log
    if args.case != "aftermath":
        assert cartridge.read_bytes() == initial, "The refused operation changed the save"


if __name__ == "__main__":
    main()
