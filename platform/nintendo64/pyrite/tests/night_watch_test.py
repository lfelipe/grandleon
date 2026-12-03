#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive local sight and cold SRAM recovery through the production N64 player."""
import argparse
from pathlib import Path
import re
import struct

from market_ford_test import campaign_section_types, play, press, slots, start


SIGHT_JOURNAL = 0x4E574A31
EXPLORATION_ARCHIVE = 0x45585031


def launch(players):
    if players == 2:
        return start()
    return ["wait:2", "advance:Return/PYRITE_TITLE/2.5", "wait:1",
            "advance:Return/PYRITE_PLAYERS/2.5", "wait:1", "advance:Return/PYRITE_SAVE/2.5"]


def views(log):
    return [(phase, int(visible), int(remembered), int(enemies)) for phase, visible, remembered, enemies in
            re.findall(r"^CHECKPOINT PYRITE_SIGHT (\w+) visible=(\d+) remembered=(\d+) enemies=(\d+)", log, re.M)]


def campaign_save(image, players):
    save, = [value for name, value in slots(image).items() if name.endswith(f"_{players}p".encode())]
    return save


def retained_sections(save):
    count, directory = struct.unpack_from("<II", save, 36)
    entries = (struct.unpack_from("<IHHIII", save, directory + 32 * entry) for entry in range(count))
    return {kind: save[offset:offset + size] for kind, _, _, _, offset, size in entries}


def drive(rom, work, players):
    route = launch(players) + ["await:PYRITE_SIGHT", "await:PYRITE_STAGE_OVERVIEW_END",
                              "view-shot:opening.png"]
    if players == 1:
        route += press("Return", "Up", "Right", "Return")
        route += ["await:PYRITE_SIGHT#2", "wait:1", "view-shot:revealed.png"]
        route += press("Down", "Return") + ["await:PYRITE_COMBAT_RESTORE", "wait:1"]
        route += press("Return", "Left", "Down", "Return")
        route += ["await:PYRITE_SIGHT#3", "wait:1", "view-shot:remembered.png"]
        route += press("Return") + ["await:PYRITE_SIGHT_ANONYMOUS_DAMAGE"]
    else:
        route += press("Return", "Return", "Return", delay=0.8) + ["wait:3", "view-shot:player-two-turn.png"]
        route += press("f", "a", "a", "f", delay=0.8)
        route += ["await:PYRITE_SIGHT#2", "wait:1", "view-shot:revealed-by-player-two.png"]
    log, saved = play(rom, work, f"play-{players}p", route, "PYRITE_SIGHT update",
                      seconds=70, linger=34, players=players)
    opening, revealed, *rest = views(log)
    assert opening[0] == "opening" and opening[2:] == (0, 0), opening
    assert revealed[0] == "update" and revealed[3] == 1, revealed
    expected = revealed
    if players == 1:
        expected, = rest
        assert expected[0] == "update" and expected[1] == opening[1] and expected[2] > 0 and expected[3] == 0, expected
        assert "PYRITE_SIGHT_ANONYMOUS_DAMAGE amount=5" in log
    else:
        assert not rest, rest
    assert SIGHT_JOURNAL in campaign_section_types(campaign_save(saved, players))
    resume = launch(players) + ["await:PYRITE_SIGHT", "wait:2", "view-shot:cold-resume.png"]
    cold_log, cold = play(rom, work, f"resume-{players}p", resume, "PYRITE_SIGHT resume",
                          saved, seconds=35, players=players)
    assert views(cold_log) == [("resume", *expected[1:])]
    assert "resumed=1 refused=0" in cold_log and cold == saved
    print(f"N64_NIGHT_WATCH_PASS players={players} exact_cold_resume=true", flush=True)


def settle(rom, work):
    saved = None
    prior = {}
    for name, outward, back in (("courtyard", ("Up", "Right"), ("Left", "Up")),
                                ("gate", ("Right", "Right"), ("Left",))):
        route = launch(1) + ["await:PYRITE_STAGE_OVERVIEW_END"]
        route += press("Return", *outward, "Return", delay=0.8)
        route += ["await:PYRITE_SIGHT#2", "wait:1.5"] + press("Return", "Return", delay=0.9)
        route += ["await:PYRITE_COMBAT_RESTORE#2", "wait:1"]
        route += press(*back, "Return", "Return", "Return", "Return", delay=0.8)
        route += ["await:PYRITE_AFTERMATH", "view-shot:aftermath.png"]
        required = "PYRITE_AFTERMATH"
        if name == "gate":
            route += press("Return", delay=1.5) + ["await:PYRITE_CAMPAIGN_COMPLETE"]
            required = "PYRITE_CAMPAIGN_COMPLETE"
        log, saved = play(rom, work, name, route, required, saved, seconds=60, linger=34, players=1)
        assert views(log)[0][2:] == (0, 0) and "PYRITE_AFTERMATH outcome=1" in log
        save = campaign_save(saved, 1)
        sections = retained_sections(save)
        assert SIGHT_JOURNAL not in sections
        archive = sections[EXPLORATION_ARCHIVE]
        encounter_count, = struct.unpack_from("<I", archive, 8)
        assert encounter_count == len(prior) + 1
        current = {}
        for encounter, width, height, bits in struct.iter_unpack("<QHH6s", archive[12:]):
            assert (width, height) == (8, 6)
            current[encounter] = int.from_bytes(bits, "little")
        assert len(current) == encounter_count and prior.items() <= current.items()
        discovered, = current.keys() - prior.keys()
        assert current[discovered] & (1 << (20 if name == "courtyard" else 36))
        prior = current
    print("N64_NIGHT_WATCH_SETTLEMENT_PASS battles=2 independent_encounter_archives=true", flush=True)


def retry(rom, work):
    route = launch(1) + ["await:PYRITE_STAGE_OVERVIEW_END"]
    route += press("Return", "Up", "Right", "Return", delay=0.8)
    route += ["await:PYRITE_SIGHT#2", "wait:1.5"] + press("Down", "Return", delay=0.8)
    route += ["await:PYRITE_COMBAT_RESTORE", "wait:2", "view-shot:defeat.png"]
    log, saved = play(rom, work, "defeat", route, "PYRITE_SIGHT update visible=0",
                      seconds=60, linger=34, players=1)
    opening, revealed, fallen = views(log)
    assert opening[2:] == (0, 0) and revealed[3] == 1 and fallen[1] == 0 and fallen[2] > 0
    route = launch(1) + ["await:PYRITE_SIGHT", "wait:3"] + press("Return")
    route += ["await:PYRITE_BATTLE_RETRY", "wait:2", "view-shot:retry.png"]
    log, saved = play(rom, work, "rewind", route, "PYRITE_BATTLE_RETRY", saved,
                      seconds=55, linger=34, players=1)
    assert views(log) == [("resume", *fallen[1:]), ("retry", *opening[1:])]
    save = campaign_save(saved, 1)
    sections = retained_sections(save)
    assert len(sections[SIGHT_JOURNAL]) == 45 and EXPLORATION_ARCHIVE not in sections
    print("N64_NIGHT_WATCH_RETRY_PASS cold_defeat=true opening_journal_bytes=45", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--players", type=int, choices=(1, 2))
    scenario = parser.add_mutually_exclusive_group()
    scenario.add_argument("--settle", action="store_true", help="Win both battles and check the saved exploration")
    scenario.add_argument("--retry", action="store_true", help="Use a lethal Night Watch ROM with retry enabled")
    arguments = parser.parse_args()
    rom = arguments.rom.resolve(strict=True)
    work = arguments.output.resolve()
    if arguments.settle:
        settle(rom, work)
    elif arguments.retry:
        retry(rom, work)
    else:
        for count in [arguments.players] if arguments.players else [1, 2]:
            drive(rom, work, count)
