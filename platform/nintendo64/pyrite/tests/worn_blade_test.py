#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Select a physical weapon with the production N64 controller interface."""

import argparse
import json
from pathlib import Path
import re
import struct

from market_ford_test import REPO, play, press, slots, start, with_quota


WORN_JOURNAL = 0x57424C31
BACKUP = 3340546012723525377
ORDINARY = (1 << 64) - 1
ACTION_BYTES = 82


def write_project(path):
    source = REPO / "tests/fixtures/campaign_projects/worn_blade.json"
    project = json.loads(source.read_text())
    scout = project["campaigns"][0]["roster"][0]
    scout["carryCapacity"] = 9
    scout["startingWeaponCopies"].extend(
        {"id": f"knife_trial_{uses}", "weaponId": "knife", "uses": uses}
        for uses in range(4, 9)
    )
    path.write_text(json.dumps(project, indent=2) + "\n")


def campaign(cartridge):
    save, = (data for key, data in slots(cartridge).items() if key.endswith(b"_2p"))
    return save


def sections(cartridge):
    save = campaign(cartridge)
    count, directory = struct.unpack_from("<II", save, 36)
    bodies = {}
    for index in range(count):
        kind, _, _, _, offset, size = struct.unpack_from("<IHHIII", save, directory + 32 * index)
        bodies[kind] = save[offset:offset + size]
    return bodies


def journal(cartridge):
    data = sections(cartridge)[WORN_JOURNAL]
    _, _, _, players, _, state, actions = struct.unpack_from("<QQQBQQI", data)
    assert players == 2 and len(data) == 45 + ACTION_BYTES * actions
    records = [struct.unpack_from("<BBhhQQQQQQIQQQ", data, 45 + index * ACTION_BYTES)
               for index in range(actions)]
    return state, [(record[0], record[9], record[-1]) for record in records]


def transfer(rom, output):
    boot = start() + ["await:PYRITE_STAGE_OVERVIEW_END"]
    # The two Up presses go through Back to Next. Drop the standard copy
    # from page two to hold collection open, then select tracked slot seven.
    first = boot + press("Return", "Return", "Return", "Return",
                         "Up", "Up", "Return", "Down", "Down", "Return", "Up", "Return")
    first += ["await:PYRITE_WORN_COMMAND"]
    first += press("Up", "Return", "Down", "Return", "Up", "Up", "Return", "Return")
    first += ["await:PYRITE_WORN_AIM", "view-shot:seventh-knife.png"]
    first += press("f", "Tab", "Return") + ["await:PYRITE_WORN_AIM#2"]
    first += press("Return") + ["await:PYRITE_COMBAT_RESTORE", "wait:2"]
    # Choose the Scout again at the left of the confirmed target. Drop the
    # worn backup, move away, and have the second controller claim that pile.
    first += press("Left", "Return", "Return", "Return", "Return",
                   "Up", "Up", "Return", "Return", "Up", "Return")
    first += ["await:PYRITE_WORN_COMMAND#3"] + press("Up", "Return", "Tab", "Return", "Up", "Return")
    first += ["await:PYRITE_WORN_COMMAND#4", "wait:2"] + press("Tab")
    first += press("f", "d", "f") + ["await:PYRITE_WORN_COMMAND#5", "wait:2"]
    first += press("f", "s", "f", "s", "f", "w", "f")
    first += ["await:PYRITE_WORN_COMMAND#6", "view-shot:second-seat-pack.png"]
    log, handed = play(rom, output, "transfer", first, "PYRITE_WORN_COMMAND accepted command=8",
                        seconds=90, linger=32)
    aims = re.findall(r"^CHECKPOINT PYRITE_WORN_AIM seat=(\d+) slot=(\d+) copy=(\d+) uses=(\d+)", log, re.M)
    assert aims == [("1", "7", str(BACKUP), "3")] * 2, aims
    handed_hash, actions = journal(handed)
    assert [kind for kind, _, _ in actions] == [9, 1, 9, 0, 0, 8], actions
    assert [copy for _, _, copy in actions] == [ORDINARY, BACKUP, BACKUP, 0, 0, 0]
    dropped = re.findall(r"command=9 copy=\d+ ground=0 hash=\d+", log)
    assert len(dropped) == 2 and actions[-1][1] != 0
    assert "rdram=4194304" in log
    print(f"N64_WORN_TRANSFER_PASS hash={handed_hash} save_bytes={len(campaign(handed))}", flush=True)
    return handed


def recovery(rom, output, handed):
    handed_hash, actions = journal(handed)
    assert [kind for kind, _, _ in actions] == [9, 1, 9, 0, 0, 8]
    boot = start() + ["await:PYRITE_STAGE_OVERVIEW_BEGIN_1", "wait:2"]
    nearly_full = with_quota(handed, free=ACTION_BYTES - 1)
    refused, untouched = play(rom, output, "near-full",
        boot + press("grave", "Return"), "PYRITE_WORN_COMMAND checkpoint_failed command=11",
        nearly_full, seconds=60)
    assert f"PYRITE_WORN_BOARD resume hash={handed_hash} actions=6" in refused and untouched == nearly_full

    second = boot + press("grave", "Return", delay=0.8) + ["await:PYRITE_AFTERMATH"]
    second += press("Return", delay=1) + ["await:PYRITE_STAGE_OVERVIEW_BEGIN_2",
                                         "advance:Return/PYRITE_STAGE_OVERVIEW_END/2"]
    # A second-stage ground item keeps the used knife available for another
    # cold inspection after Patrol strikes.
    second += press("Return", "Return", "Return", "Return", "Return", "Up", "Return")
    second += ["await:PYRITE_WORN_COMMAND#2"] + press("Up", "Return", "Tab")
    second += press("f", "f", "s", "f", "f", "f")
    second += ["await:PYRITE_WORN_AIM", "await:PYRITE_WORN_COMMAND#3"]
    log, used = play(rom, output, "gate", second, "PYRITE_WORN_COMMAND accepted command=1",
                     handed, seconds=76, linger=32)
    assert f"PYRITE_WORN_BOARD resume hash={handed_hash} actions=6" in log
    assert f"PYRITE_WORN_AIM seat=2 slot=1 copy={BACKUP} uses=2" in log
    used_hash, actions = journal(used)
    assert [kind for kind, _, _ in actions] == [9, 1] and actions[-1][-1] == BACKUP
    cold, identical = play(rom, output, "gate-cold", start() + ["await:PYRITE_WORN_BOARD"],
                            f"PYRITE_WORN_BOARD resume hash={used_hash} actions=2", used, seconds=44)
    assert identical == used and "stage=2" in cold
    settlement(rom, output, used)
    print(f"N64_WORN_BLADE_PASS stage_two_hash={used_hash} save_bytes={len(campaign(used))}", flush=True)


def settlement(rom, output, used):
    route = start() + ["await:PYRITE_STAGE_OVERVIEW_BEGIN_2", "wait:2"]
    route += press("grave", "Return", delay=0.8) + ["await:PYRITE_AFTERMATH"]
    route += press("Return") + ["await:PYRITE_CAMPAIGN_COMPLETE"]
    _, settled = play(rom, output, "settled", route, "PYRITE_CAMPAIGN_COMPLETE",
                      used, seconds=62, linger=32)
    bodies = sections(settled)
    assert WORN_JOURNAL not in bodies
    data = bodies[10]  # Weapon copy ledger
    count, = struct.unpack_from("<I", data)
    assert len(data) == 4 + count * 46
    copies = {identity: (owner, uses) for identity, owner, uses in struct.iter_unpack("<QQ28xH", data[4:])}
    assert copies[BACKUP] == (2, 1)
    print(f"N64_WORN_SETTLE_PASS save_bytes={len(campaign(settled))}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path, nargs="?")
    parser.add_argument("output", type=Path, nargs="?")
    parser.add_argument("--write-project", type=Path)
    parser.add_argument("--prepared-sram", type=Path)
    options = parser.parse_args()
    if options.write_project:
        write_project(options.write_project)
    elif options.rom and options.output:
        rom, output = options.rom.resolve(strict=True), options.output.resolve()
        handed = options.prepared_sram.read_bytes() if options.prepared_sram else transfer(rom, output)
        recovery(rom, output, handed)
    else:
        parser.error("provide a ROM and output directory, or --write-project")
