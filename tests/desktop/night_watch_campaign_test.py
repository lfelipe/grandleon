#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Play the authored Night Watch through the terminal and recovery paths."""

import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from market_ford_recovery_test import BATTLE, DEFEATED, MANAGE, REPO, Terminal, unit_at


def sections(slot):
    data = slot.read_bytes()
    assert data[:4] == b"GLSV"
    count, directory = struct.unpack_from("<II", data, 36)
    result = {}
    for index in range(count):
        position = directory + 32 * index
        kind, = struct.unpack_from("<I", data, position)
        offset, size = struct.unpack_from("<II", data, position + 12)
        result[kind] = data[offset:offset + size]
    return result


def compile_variant(compiler, root, name, source):
    project = root / f"{name}.json"
    package = root / f"{name}.gpk"
    project.write_text(json.dumps(source), encoding="utf-8")
    subprocess.run([compiler, project, package], check=True, timeout=10)
    return package


def command(play, package, players=1, saves=None):
    args = [play, package, "--campaign=night_watch", f"--players={players}", "--no-colour"]
    if saves is not None:
        args.extend(["--slot=watch", f"--saves={saves}"])
    return args


def tile(frame, x, y):
    for line in reversed(frame.splitlines()):
        if line.startswith(f"  {y} "):
            return line.split()[x + 1]
    raise AssertionError(frame)


def opening_transcript(args, players):
    with Terminal(args) as player:
        management = player.read(MANAGE)
        opening = player.action("proceed")
        scout = unit_at(opening, 2, 2, "Your side")
        transcript = opening + player.action("state") + player.action("units") + player.action("info 99")
        transcript += player.action(f"move {scout} 4 2")
        transcript += player.action(f"wait {scout}")
        if players == 2:
            other = unit_at(opening, 7, 3, "Your side")
            transcript += player.action(f"wait {other}")
        transcript += player.action("state") + player.action("units")
        assert "damage from out of sight" in transcript, transcript
        assert "canonical hash" not in transcript and "objective:" not in transcript, transcript
        assert "The enemy  hp" not in transcript and "2 hit" not in transcript, transcript
        return management + transcript


def verify_projection(play, package, variant, root):
    for players in (1, 2):
        baseline_saves = root / f"baseline-{players}"
        variant_saves = root / f"concealed-{players}"
        assert opening_transcript(command(play, package, players, baseline_saves), players) == opening_transcript(
            command(play, variant, players, variant_saves), players
        ), "concealed positions and additional enemy turns changed the public transcript"
        slot = (variant_saves if players == 1 else variant_saves / "local-2") / "watch.gls"
        commands = sections(slot)[0x4E574A31][45:]
        assert any(commands[at] == 0 and struct.unpack_from("<hh", commands, at + 2) == (1, 5)
                   for at in range(0, len(commands), 74)), "the private patrol move must actually execute"
    print("PASS Night Watch private moves and enemies leave complete public transcripts unchanged")


def verify_resume(play, package, saves, players):
    args = command(play, package, players, saves)
    slot = (saves if players == 1 else saves / "local-2") / "watch.gls"
    with Terminal(args) as player:
        player.read(MANAGE)
        opening = player.action("proceed")
        scout = unit_at(opening, 2, 2, "Your side")
        assert tile(opening, 4, 2) == "?"
        if players == 2:
            other = unit_at(opening, 7, 3, "Your side")
            player.action(f"wait {scout}")
            revealed = player.action(f"move {other} 5 3")
            assert tile(revealed, 4, 2).isdigit(), revealed
            assert "objective:" in player.action("state")
        else:
            revealed = player.action(f"move {scout} 3 1")
            guard = tile(revealed, 4, 2)
            assert guard.isdigit() and f"target {guard}" in player.action("state")
            assert "HP 15/15" in player.action(f"info {guard}")
            player.action(f"wait {scout}")
            retreat = player.action(f"move {scout} 2 2")
            assert tile(retreat, 4, 2) == "," and "objective:" not in player.action("state")
            assert "no such unit" in player.action(f"info {guard}")
        saved = slot.read_bytes()
        assert 0x4E574A31 in sections(slot)

    with Terminal([*args, "--resume"]) as player:
        recovered = player.read(BATTLE)
        assert "resumed" in recovered and "Manage>" not in recovered
        assert tile(recovered, 4, 2) == (tile(revealed, 4, 2) if players == 2 else ","), recovered
        state = player.action("state")
        assert ("objective:" in state) == (players == 2), state
        assert "canonical hash" not in recovered + state and slot.read_bytes() == saved
    print(f"PASS Night Watch cold resume preserves {'second-seat reveal' if players == 2 else 'retreat'}")


def verify_retry(play, package, saves):
    args = command(play, package, saves=saves)
    slot = saves / "watch.gls"
    with Terminal(args) as player:
        player.read(MANAGE)
        opening = player.action("proceed")
        start = slot.read_bytes()
        scout = unit_at(opening, 2, 2, "Your side")
        revealed = player.action(f"move {scout} 3 1")
        assert tile(revealed, 4, 2).isdigit()
        player.action(f"wait {scout}", DEFEATED)
        fallen = slot.read_bytes()
        assert fallen != start
    with Terminal([*args, "--resume"]) as player:
        before_retry = player.read(DEFEATED)
        assert "resumed" in before_retry
        fresh = player.action("retry")
        assert tile(fresh, 4, 2) == "?" and tile(fresh, 2, 2) == scout, fresh
        assert slot.read_bytes() == start
    with Terminal([*args, "--resume"]) as player:
        assert tile(player.read(BATTLE), 4, 2) == "?"
    print("PASS Night Watch cold defeat retry restores opening position and exploration")


def verify_revisit(play, package, saves):
    args = command(play, package, saves=saves)
    resume = [*args, "--resume"]
    slot = saves / "watch.gls"
    with Terminal(args) as player:
        player.read(MANAGE)
        yard = player.action("proceed")
        scout = unit_at(yard, 2, 2, "Your side")
        assert tile(yard, 4, 2) == "?"
        guard = tile(player.action(f"move {scout} 3 1"), 4, 2)
        player.action(f"attack {scout} {guard}")
        assert "Your side won." in player.action(f"attack {scout} {guard}", MANAGE)
        saved = sections(slot)
        assert 0x4E574A31 not in saved and len(saved[0x45585031]) == 30

    with Terminal(resume) as player:
        assert "resumed" in player.read(MANAGE)
        gate = player.action("proceed")
        scout = unit_at(gate, 1, 4, "Your side")
        assert tile(gate, 4, 2) == "?"
        guard = tile(player.action(f"move {scout} 3 4"), 4, 4)
        player.action(f"attack {scout} {guard}")
        assert "Your side won." in player.action(f"attack {scout} {guard}", MANAGE)
        saved = sections(slot)
        assert 0x4E574A31 not in saved and len(saved[0x45585031]) == 48

    with Terminal(resume) as player:
        player.read(MANAGE)
        revisited = player.action("proceed")
        assert unit_at(revisited, 2, 2, "Your side")
        assert tile(revisited, 4, 2) == "," and tile(revisited, 4, 4) == "?"
        assert "objective:" not in player.action("state")
    print("PASS Night Watch remembers completed terrain across two cold starts and a revisit")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--play", type=Path, required=True)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    fixture = REPO / "tests/fixtures/campaign_projects/night_watch.json"
    with tempfile.TemporaryDirectory(prefix="grandleon-night-watch-") as temporary:
        root = Path(temporary)
        package = root / "night-watch.gpk"
        subprocess.run([args.compiler, fixture, package], check=True, timeout=10)
        denser = json.loads(fixture.read_text(encoding="utf-8"))
        placements = denser["campaigns"][0]["flow"]["nodes"][0]["placements"]
        placements += [dict(placements[-1], id="hidden_one", x=0, y=5, behavior="patrol",
                            patrolPoints=[{"x": 1, "y": 5}, {"x": 0, "y": 5}]),
                       dict(placements[-1], id="hidden_two", x=2, y=5)]
        verify_projection(args.play, package, compile_variant(args.compiler, root, "denser", denser), root)
        for players in (1, 2):
            verify_resume(args.play, package, root / f"{players}p", players)
        lethal = json.loads(fixture.read_text(encoding="utf-8"))
        lethal["allowBattleRetry"] = True
        lethal["classes"][2]["baseStats"]["strength"] = 40
        verify_retry(args.play, compile_variant(args.compiler, root, "lethal", lethal), root / "retry")
        loop = json.loads(fixture.read_text(encoding="utf-8"))
        loop["classes"][2]["baseStats"]["strength"] = 1
        loop["campaigns"][0]["flow"]["nodes"][1]["transitions"][0]["targetNodeId"] = "courtyard"
        verify_revisit(args.play, compile_variant(args.compiler, root, "loop", loop), root / "revisit")


if __name__ == "__main__":
    main()
