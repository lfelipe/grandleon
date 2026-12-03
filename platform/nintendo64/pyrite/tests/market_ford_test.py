#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Buy, reload, and settle Market Ford using a production ROM and two real pad profiles."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess


REPO = Path(__file__).resolve().parents[4]
SRAM_BYTES = 32768
PAYLOAD_BYTES = SRAM_BYTES - 16 - 4 * 36
MERCHANT_JOURNAL = 0x4d424a31


def checksum(body):
    value = 2166136261
    for byte in body:
        value = (value ^ byte) * 16777619 & 0xffffffff
    return value


def slots(image):
    magic, version, count, size, fingerprint = struct.unpack_from(">4sHHII", image)
    assert len(image) == SRAM_BYTES and magic == b"GLSD" and version == 1 and count <= 4
    body = image[16:16 + count * 36 + size]
    assert checksum(body) == fingerprint
    offset = 36 * count
    result = {}
    for index in range(count):
        name, length = struct.unpack_from(">32sI", body, 36 * index)
        result[name.rstrip(b"\0")] = body[offset:offset + length]
        offset += length
    assert len(result) == count and offset == len(body)
    return result


def with_quota(image, free=0):
    entries = slots(image)
    active, = entries
    assert active.endswith(b"_2p")
    entries[active[:-2] + b"1p"] = b"other campaign slot"
    entries[b"pyrite_settings"] = b"PYS\x05\x00\x02en\x2d\x4b\x00"
    payload_size = PAYLOAD_BYTES - free
    entries[b"fill_fixture"] = bytes(payload_size - sum(map(len, entries.values())))
    names = sorted(entries)
    body = b"".join(struct.pack(">32sI", name, len(entries[name])) for name in names)
    body += b"".join(entries[name] for name in names)
    return (struct.pack(">4sHHII", b"GLSD", 1, len(names), payload_size, checksum(body)) + body).ljust(SRAM_BYTES, b"\0")


def campaign_section_types(save):
    assert save[:4] == b"GLSV"
    count, directory = struct.unpack_from("<II", save, 36)
    return {struct.unpack_from("<I", save, directory + 32 * index)[0] for index in range(count)}


def press(*keys, delay=0.48):
    return [action for key in keys for action in (f"press:{key}/0.22", f"wait:{delay}")]


def start():
    # Give the cold ares window time to present and poll the player chooser.
    return ["wait:5", "advance:Return/PYRITE_TITLE/3", "wait:4", "press:Down/0.7", "wait:2",
            "advance:Return/PYRITE_PLAYERS/3", "wait:2", "advance:Return/PYRITE_SAVE/3"]


def open_offer():
    return (start() + ["await:PYRITE_MERCHANT", "wait:3"] + press("f", "f", "s", "f")
            + ["view-shot:offer.png"])


def states(log, name):
    return re.findall(rf"^CHECKPOINT PYRITE_MERCHANT {name} hash=(\d+) actions=(\d+) gold=(\d+) stock=(\d+)", log, re.M)


def play(rom, work, phase, sequence, required, initial=None, seconds=55, linger=0, players=2):
    directory = work / phase
    cartridge = directory / "saves" / "Nintendo 64" / (rom.stem + ".ram")
    cartridge.parent.mkdir(parents=True)
    if initial is not None:
        cartridge.write_bytes(initial)
    env = dict(os.environ, GRANDLEON_N64_BUILD_DIR=str(directory),
               GRANDLEON_N64_ARES_SAVES=str(cartridge.parent.parent), GRANDLEON_N64_ARES_LOG="play.log",
               GRANDLEON_N64_ARES_REQUIRE="^CHECKPOINT " + required,
               GRANDLEON_N64_ARES_SECONDS=str(seconds), GRANDLEON_N64_ARES_ALLOW_TIMEOUT="1",
               GRANDLEON_N64_ARES_LINGER=str(linger),
               GRANDLEON_N64_ARES_SECOND_CONTROLLER="1", GRANDLEON_N64_ARES_INPUT_SEQUENCE=",".join(sequence))
    with (directory / "runner.log").open("w") as log:
        subprocess.run([REPO / "platform/nintendo64/ares/run-ares.sh", rom], env=env,
                       stdout=log, stderr=subprocess.STDOUT, check=True, timeout=seconds + 100)
    evidence = directory / "ares"
    text = (evidence / "play.log").read_text()
    assert "review_driver=0" in text and f"players={players}" in text and "rdram=4194304" in text
    assert (evidence / "input-sequence.status").read_text().strip() == "0"
    return text, cartridge.read_bytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--prepared-sram", type=Path, help="Reuse the co-op checkpoint after Mira's initial move")
    args = parser.parse_args()
    rom, work = args.rom.resolve(strict=True), args.output.resolve()
    work.mkdir(parents=True)
    if args.prepared_sram:
        prepared = args.prepared_sram.read_bytes()
    else:
        setup = (start() + ["await:PYRITE_STAGE_OVERVIEW_END", "wait:1"]
                 + press("Return", "Return", "Down", "Return") + ["wait:1.5"]
                 + press("Return", delay=10) + ["await:PYRITE_AFTERMATH"] + press("Return", delay=6)
                 + ["await:PYRITE_STAGE_OVERVIEW_END#2", "wait:1"] + press("f", "a", "f") + ["wait:8"])
        # ares v148 flushes cartridge memory to disk every 30 seconds.
        _, prepared = play(rom, work, "start", setup, "PYRITE_MERCHANT opening", seconds=115)
    assert MERCHANT_JOURNAL in campaign_section_types(next(iter(slots(prepared).values())))

    full = with_quota(prepared)
    refusal = (open_offer() + press("f") + ["await:PYRITE_MERCHANT_WRITE_FAILED", "view-shot:full-sram.png"]
               + press("g", delay=2) + ["view-shot:back-to-save.png"] + press("Return")
               + ["await:PYRITE_MERCHANT#2", "wait:6"])
    refused, refused_sram = play(rom, work, "full", refusal, "PYRITE_MERCHANT_WRITE_FAILED", full, 61)
    before, returned = states(refused, "resume")
    assert before == returned and before[1:] == ("1", "10", "1") and refused_sram == full
    assert not states(refused, "purchase")

    buy = open_offer() + press("f") + ["await:PYRITE_MERCHANT#2", "view-shot:purchased.png", "wait:6"]
    bought, paid_sram = play(rom, work, "buy", buy, "PYRITE_MERCHANT purchase", prepared, 63)
    paid, = states(bought, "purchase")
    buyer = "PYRITE_MERCHANT_BUYER seat=2 x=3 y=1 acted=1 points_left=0 items=1"
    assert paid[1:] == ("2", "4", "0") and buyer in bought
    active, = slots(paid_sram)
    assert MERCHANT_JOURNAL in campaign_section_types(slots(paid_sram)[active])

    command_size = len(slots(paid_sram)[active]) - len(slots(prepared)[active])
    enemy_full = with_quota(paid_sram, free=command_size)
    enemy = (start() + ["await:PYRITE_MERCHANT", "wait:3"] + press("Return", "Return", "Down", "Return")
             + ["await:PYRITE_MERCHANT_WRITE_FAILED", "view-shot:enemy-save-failed.png"]
             + press("Tab", delay=2) + press("Return")
             + ["await:PYRITE_MERCHANT#2", "await:PYRITE_MERCHANT_WRITE_FAILED#2", "wait:6"])
    stalled, stalled_sram = play(rom, work, "enemy-full", enemy, "PYRITE_MERCHANT_WRITE_FAILED", enemy_full, 61)
    first, second = states(stalled, "resume")
    assert first == paid and second[1:] == ("3", "4", "0")
    assert stalled.count("CHECKPOINT PYRITE_MERCHANT_WRITE_FAILED") == 2
    prior_slots, last_slots = slots(enemy_full), slots(stalled_sram)
    assert len(last_slots[active]) - len(prior_slots[active]) == command_size
    assert {k: v for k, v in prior_slots.items() if k != active} == {k: v for k, v in last_slots.items() if k != active}

    cold = (start() + ["await:PYRITE_MERCHANT", "wait:3"] + press("Return", "Right", "Return")
            + ["wait:2"] + press("Down", "Return") + ["view-shot:sold-out.png"]
            + press("Tab", "Down", "Return") + ["wait:6"] + press("f", "d", "f")
            + ["wait:2"] + press("s", "f", "f") + ["wait:7", "await:PYRITE_AFTERMATH"]
            + press("Return") + ["await:PYRITE_CAMPAIGN_COMPLETE", "view-shot:complete.png", "wait:6"])
    recovered, settled = play(rom, work, "cold", cold, "PYRITE_CAMPAIGN_COMPLETE", paid_sram, 77, linger=34)
    assert states(recovered, "resume") == [paid] and buyer in recovered
    assert "PYRITE_AFTERMATH outcome=1" in recovered
    assert MERCHANT_JOURNAL not in campaign_section_types(slots(settled)[active])
    print("N64_MARKET_FORD_PASS co-op purchase, exact cold resume, full SRAM refusal for buyer and AI, settlement")


if __name__ == "__main__":
    main()
