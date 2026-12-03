#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive exact weapon selection and card recovery through the exported PS1 disc."""

import argparse
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

from market_ford_test import SCRIPTS, container, full, play, prepare_bindings, replace_slots, slots
from night_watch_test import retained_sections


BACKUP = 3340546012723525377
ORDINARY = (1 << 64) - 1


def journal(card):
    data = retained_sections(card)[0x57424C31]
    _, _, _, seats, _, state, count = struct.unpack_from("<QQQBQQI", data)
    assert seats == 2 and len(data) == 45 + 82 * count
    actions = [struct.unpack_from("<BBhhQQQQQQIQQQ", data, 45 + 82 * index) for index in range(count)]
    return f"{state:016x}", [(action[0], action[9], action[-1]) for action in actions]


def mismatched_manifests(build):
    stage = build / "stages/01"
    with tempfile.TemporaryDirectory() as scratch:
        output = Path(scratch)
        solo = json.loads((stage / "one.json").read_text())
        solo["weapon_condition_fingerprint"] = str(int(solo["weapon_condition_fingerprint"]) ^ 1)
        variant = output / "altered.json"
        variant.write_text(json.dumps(solo))
        result = subprocess.run([sys.executable, SCRIPTS.parent / "tools/generate_simulation.py",
                                 stage / "two.json", output / "generated", "--one-player-manifest", variant],
                                capture_output=True, text=True)
        assert result.returncode != 0 and "disagree on weapon condition" in result.stderr


def hash64(data):
    state = 14695981039346656037
    for byte in data:
        state = ((state ^ byte) * 1099511628211) & ORDINARY
    return state


def invalid_condition(card):
    # Match the ordinary envelope checks so rejection comes from authored wear.
    card = full(card, leave=1000)
    entries = slots(container(card)[0])
    save = bytearray(entries[b"campaign"])
    count, directory = struct.unpack_from("<II", save, 36)
    for index in range(count):
        row = directory + index * 32
        kind, _, _, _, offset, size = struct.unpack_from("<IHHIII", save, row)
        if kind != 10:
            continue
        records, = struct.unpack_from("<I", save, offset)
        assert size == 4 + records * 46
        for slot in range(records):
            record = offset + 4 + slot * 46
            identity, owner = struct.unpack_from("<QQ", save, record)
            if identity == BACKUP:
                uses, = struct.unpack_from("<H", save, record + 44)
                assert owner == 2 and uses == 1
                struct.pack_into("<H", save, record + 44, 65535)
                struct.pack_into("<Q", save, row + 24, hash64(save[offset:offset + size]))
                struct.pack_into("<Q", save, 48, 0)
                struct.pack_into("<Q", save, 48, hash64(save[:directory + count * 32]))
                entries[b"campaign"] = bytes(save)
                return replace_slots(card, entries)
    raise AssertionError("the settled campaign lacks the transferred copy")


def verify(build, work, nm):
    work.mkdir(parents=True)
    mismatched_manifests(build)
    prepare_bindings(build, work, nm, worn=True)

    def run(phase, initial=None):
        return play(build, work, phase, 2, initial, probe="worn_blade", tag="WORN")

    log, handed = run("transfer")
    aims = re.findall(r"^MIPSYNC_WORN_AIM seat=(\d+) slot=(\d+) copy=([0-9a-f]+) uses=(\d+)", log, re.M)
    assert aims == [("1", "7", f"{BACKUP:016x}", "3")] * 2, aims
    handed_hash, actions = journal(handed)
    assert [kind for kind, _, _ in actions] == [9, 1, 9, 0, 0, 8], actions
    assert [copy for _, _, copy in actions] == [ORDINARY, BACKUP, BACKUP, 0, 0, 0]
    assert actions[-1][1] != 0
    print(f"PS1_WORN_TRANSFER_PASS hash={handed_hash}", flush=True)

    almost_full = full(handed, leave=81)
    refused, unchanged = run("near-full", almost_full)
    assert f"MIPSYNC_WORN_BOARD resume hash={handed_hash} actions=6" in refused
    assert "MIPSYNC_WORN_COMMAND checkpoint_failed command=11" in refused and unchanged == almost_full

    log, used = run("gate", handed)
    assert f"MIPSYNC_WORN_AIM seat=2 slot=1 copy={BACKUP:016x} uses=2" in log
    used_hash, actions = journal(used)
    assert [kind for kind, _, _ in actions] == [9, 1] and actions[-1][-1] == BACKUP
    log, cold = run("gate-cold", used)
    assert f"MIPSYNC_WORN_BOARD resume hash={used_hash} actions=2" in log and cold == used
    log, settled = run("settle", used)
    assert "MIPSYNC_WORN_SETTLED" in log and 0x57424C31 not in retained_sections(settled)
    altered = invalid_condition(settled)
    log, unchanged = run("invalid-card", altered)
    assert "continue=0" in log and unchanged == altered
    print(f"PS1_WORN_BLADE_PASS stage_two_hash={used_hash}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--nm", default="nm")
    options = parser.parse_args()
    verify(options.build.resolve(strict=True), options.output.resolve(), options.nm)
