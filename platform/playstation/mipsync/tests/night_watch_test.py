#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Verify projected sight and cold card recovery on the production PS1 disc."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

from market_ford_test import SCRIPTS, container, full, play, prepare_bindings, replace_slots, slots


SIGHT_JOURNAL = 0x4E574A31
EXPLORATION_ARCHIVE = 0x45585031


def retained_sections(card):
    save = slots(container(card)[0])[b"campaign"]
    assert save[:4] == b"GLSV"
    count, directory = struct.unpack_from("<II", save, 36)
    entries = (struct.unpack_from("<IHHIII", save, directory + 32 * i) for i in range(count))
    return {kind: save[offset:offset + size] for kind, _, _, _, offset, size in entries}


def views(log):
    return {name: tuple(map(int, (stage, visible, remembered, enemies)))
            for name, stage, visible, remembered, enemies in re.findall(
                r"^PS1_SIGHT_VIEW (\w+) stage=(\d+) visible=(\d+) remembered=(\d+) enemies=(\d+)", log, re.M)}


def run(build, work, phase, players, saved=None):
    return play(build, work, phase, players, saved, probe="night_watch", tag="SIGHT")


def verify_full_card(build, work, completed):
    _, checkpoint = run(build, work, "retreat_checkpoint", 1)
    journal_before = retained_sections(checkpoint)[SIGHT_JOURNAL]
    # There is space for the ally's Wait and no space for the next enemy action.
    action_bytes = (len(retained_sections(completed)[SIGHT_JOURNAL]) - len(journal_before)) // 2
    assert action_bytes == 74
    crowded = full(checkpoint, leave=action_bytes)
    log, blocked = run(build, work, "enemy_full", 1, crowded)
    assert views(log)["blocked"] == (1, 12, 5, 0)
    assert "MIPSYNC_SIGHT anonymous_damage" not in log and "ai_fallback_wait" not in log
    before_slots, blocked_slots = (slots(container(card)[0]) for card in (crowded, blocked))
    assert {k: v for k, v in before_slots.items() if k != b"campaign"} == {
        k: v for k, v in blocked_slots.items() if k != b"campaign"}
    assert len(retained_sections(blocked)[SIGHT_JOURNAL]) == len(journal_before) + action_bytes
    blocked_slots[b"fill_fixture"] = b""
    reopened, continued = run(build, work, "enemy_resume", 1, replace_slots(blocked, blocked_slots))
    assert reopened.count("MIPSYNC_SIGHT anonymous_damage=5") == 1
    assert views(reopened)["resumed"] == (1, 12, 5, 0)
    assert slots(container(continued)[0])[b"campaign"] == slots(container(completed)[0])[b"campaign"]


def drive(build, work, players, *, full_card=True):
    log, saved = run(build, work, "play", players)
    rendered = views(log)
    if players == 1:
        assert rendered["opening"] == (1, 12, 0, 0)
        assert rendered["revealed"][3] == 1
        assert rendered["remembered"] == rendered["retreated"] == (1, 12, 5, 0)
        assert "MIPSYNC_SIGHT anonymous_damage=5" in log
        expected = rendered["retreated"]
    else:
        assert rendered["opening"][2:] == (0, 0)
        assert rendered["second_seat"] == (1, 24, 4, 1)
        assert "stage=1 seat=2 button=4000 mode=1" in log
        expected = rendered["second_seat"]
    assert SIGHT_JOURNAL in retained_sections(saved)
    cold_log, unchanged = run(build, work, "resume", players, saved)
    assert views(cold_log) == {"resumed": expected}
    assert "MIPSYNC_SIGHT resume" in cold_log and unchanged == saved
    if players == 1 and full_card:
        verify_full_card(build, work, saved)
    print(f"PS1_NIGHT_WATCH_PASS players={players} exact_cold_resume=true", flush=True)


def compare_concealment(build, work, baseline):
    drive(build, work, 1, full_card=False)
    control, variant = (root / "play-1p" for root in (baseline, work))
    assert views((control / "emulator.log").read_text()) == views((variant / "emulator.log").read_text())
    for checkpoint in ("opening", "retreated"):
        a, b = (struct.unpack("<76800H", (directory / f"{checkpoint}.bin").read_bytes())
                for directory in (control, variant))
        # Take the packed RGB555 fog colour from the upper-right board.
        fog = a[125 * 320 + 212]
        mask = [i for i in range(75 * 320, 196 * 320) if a[i] == fog]
        assert len(mask) > 10_000 and all(a[i] == b[i] for i in mask), checkpoint
    print("PS1_NIGHT_WATCH_CONCEALMENT_PASS matched_fog_pixels=true", flush=True)


def settle(build, work):
    saved, previous = None, {}
    for stage, key in enumerate(("courtyard", "gate"), 1):
        if stage == 2:
            checkpoint_log, checkpoint = run(build, work, "gate_checkpoint", 1, saved)
            resume_log, identical = run(build, work, "resume_gate", 1, checkpoint)
            assert views(checkpoint_log)["gate_checkpoint"] == views(resume_log)["resumed"]
            checkpoint_sections = retained_sections(checkpoint)
            assert SIGHT_JOURNAL in checkpoint_sections and identical == checkpoint
            assert checkpoint_sections[EXPLORATION_ARCHIVE] == retained_sections(saved)[EXPLORATION_ARCHIVE]
        log, saved = run(build, work, key, 1, saved)
        assert "MIPSYNC_SIGHT_SETTLED" in log and views(log)["opening"][0] == stage
        assert views(log)["opening"][2:] == (0, 0)
        sections = retained_sections(saved)
        assert SIGHT_JOURNAL not in sections
        archive = sections[EXPLORATION_ARCHIVE]
        count, = struct.unpack_from("<I", archive, 8)
        assert count == len(previous) + 1
        current = {}
        for encounter, width, height, bits in struct.iter_unpack("<QHH6s", archive[12:]):
            assert (width, height) == (8, 6)
            current[encounter] = int.from_bytes(bits, "little")
        assert len(current) == count and previous.items() <= current.items()
        discovered, = current.keys() - previous.keys()
        assert current[discovered] & (1 << (20 if stage == 1 else 36))
        previous = current
    print("PS1_NIGHT_WATCH_SETTLEMENT_PASS battles=2 independent_encounter_archives=true", flush=True)


def retry(build, work):
    _, opening = run(build, work, "retry_opening", 1)
    opening_slots = slots(container(opening)[0])
    log, saved = run(build, work, "defeat", 1, opening)
    assert "MIPSYNC_SIGHT update visible=0 remembered=17 enemies=0" in log
    assert "MIPSYNC_SIGHT_SETTLED" not in log
    assert SIGHT_JOURNAL in retained_sections(saved)
    resumed, rewound = run(build, work, "rewind", 1, saved)
    assert "MIPSYNC_SIGHT resume visible=0 remembered=17 enemies=0" in resumed
    assert "MIPSYNC_BATTLE_RETRY" in resumed and views(resumed) == {"rewound": (1, 12, 0, 0)}
    sections = retained_sections(rewound)
    assert len(sections[SIGHT_JOURNAL]) == 45 and EXPLORATION_ARCHIVE not in sections
    assert slots(container(rewound)[0]) == opening_slots
    cold, identical = run(build, work, "resume", 1, rewound)
    assert views(cold) == {"resumed": (1, 12, 0, 0)} and identical == rewound
    print("PS1_NIGHT_WATCH_RETRY_PASS cold_defeat=true opening_journal_bytes=45", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--players", choices=(1, 2), type=int)
    routes = parser.add_mutually_exclusive_group()
    routes.add_argument("--settle", action="store_true")
    routes.add_argument("--retry", action="store_true", help="use a lethal build with retry enabled")
    routes.add_argument("--concealment-baseline", type=Path, help="solo evidence from the ordinary Night Watch disc")
    args = parser.parse_args()
    build, work = args.build.resolve(strict=True), args.output.resolve()
    work.mkdir(parents=True)
    with (work / "disc-identity.json").open("w") as evidence:
        subprocess.run([sys.executable, SCRIPTS / "verify-campaign-disc.py", build], stdout=evidence, check=True)
    prepare_bindings(build, work, os.environ.get("GRANDLEON_PSN00B_NM", "nm"), sight=True)
    if args.settle:
        settle(build, work)
    elif args.retry:
        retry(build, work)
    elif args.concealment_baseline:
        compare_concealment(build, work, args.concealment_baseline)
    else:
        for players in [args.players] if args.players else [1, 2]:
            drive(build, work, players)
