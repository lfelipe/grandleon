#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Drive the desktop campaign measurer through collection and an escort exit."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile


def run(*command):
    result = subprocess.run(command, capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--content-compiler", type=Path, required=True)
    parser.add_argument("--measure", type=Path, required=True)
    args = parser.parse_args()

    source = Path(__file__).resolve().parents[1] / "games/steel_and_cedar/source/project.json"
    project = json.loads(source.read_text(encoding="utf-8"))
    # Enter both detours without making discovery and conversation choices on
    # behalf of the player. The authored encounters and objectives still run.
    for node in project["campaigns"][0]["flow"]["nodes"]:
        for transition in node.get("transitions", []):
            if transition["id"] in {"orchard_detour", "deepwood_detour"}:
                transition["when"] = {
                    "kind": "objectiveResult", "objectiveId": "defeat_all", "result": "victory",
                }

    with tempfile.TemporaryDirectory(prefix="grandleon-measure-") as temporary:
        draft = Path(temporary) / "detours.json"
        package = draft.with_suffix(".gpk")
        draft.write_text(json.dumps(project), encoding="utf-8")
        run(args.content_compiler, draft, package)
        for players in (1, 2):
            transcript = run(args.measure, package, "--campaign=steel_and_cedar",
                             f"--players={players}", "--advancing", "--commands")
            assert "RESULT clean ended=1" in transcript, transcript
            assert "PLAY continue\n" in transcript, transcript
            assert re.findall(r"^BOARD (\d+) outcome=won", transcript, re.M) == list("1234567"), transcript
            assert re.search(r"^BOARD 4 outcome=won .* commands=1$", transcript, re.M), transcript
            encounters = re.findall(r"^ENCOUNTER ([1-9]\d*) node ([1-9]\d*)$", transcript, re.M)
            assert len(set(encounters)) == 7, transcript
            assert set(re.findall(r"^SEAT (\d+)$", transcript, re.M)) == set("12"[:players]), transcript
            attacks = re.findall(r"^PLAY attack ", transcript, re.M)
            equipment = re.findall(r"^EQUIP \d+\nWHERE target \d+ \d+\nPLAY attack ", transcript, re.M)
            assert attacks and len(attacks) == len(equipment), transcript
            progression = run(args.measure, package, "--campaign=steel_and_cedar",
                              f"--players={players}", "--advancing", "--commands", "--progression")
            assert re.sub(r"^(?:LOADOUT|REWARDS|SHOP) .*\n", "", progression, flags=re.M) == transcript
            seats = [(str(board), str(seat)) for board in range(1, 8) for seat in range(1, players + 1)]
            assert re.findall(r"^LOADOUT board=(\d+) seat=(\d+) fielded=[1-9]\d* ", progression, re.M) == seats
            rewards = re.findall(r"^REWARDS board=(\d+) seat=(\d+) xp=(\d+) earners=(\d+)"
                                 r" levels=(\d+) fallen=(\d+)$", progression, re.M)
            assert [(board, seat) for board, seat, *_ in rewards] == seats
            for index, fallen in enumerate(re.findall(r"^AFTERMATH fallen (\d+)$", transcript, re.M), 1):
                assert sum(int(row[-1]) for row in rewards if row[0] == str(index)) == int(fallen)
            assert any(int(row[2]) > 0 for row in rewards)
            assert "SHOP board=" in progression


if __name__ == "__main__":
    main()
