#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Play authored routes through the terminal and native Godot session."""

import argparse
import json
from pathlib import Path
import os
import re
import subprocess
import tempfile


REPO = Path(__file__).resolve().parents[3]


def run(*argv, **kwargs):
    result = subprocess.run(list(map(str, argv)), capture_output=True, text=True, timeout=60, **kwargs)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def waves_project():
    fixture = REPO / "tests/fixtures/source_projects/valid/surviving-waves.json"
    project = json.loads(fixture.read_text())
    battle = project["campaigns"][0]["flow"]["nodes"][0]
    battle["turnOrder"] = "sideBlocks"
    battle["deployment"] = {"id": "ford_camp", "tiles": [{"x": 0, "y": 1}, {"x": 0, "y": 2}]}
    return project


def retry_project():
    project = waves_project()
    project["allowBattleRetry"] = True
    project["classes"][0]["baseStats"]["health"] = 1
    project["objectives"][0]["rounds"] = 1
    battle = project["campaigns"][0]["flow"]["nodes"][0]
    del battle["deployment"]
    battle["placements"].pop()
    battle["placements"][1].update(x=1, y=1)
    return project


def reply_project():
    fixture = REPO / "tests/fixtures/source_projects/valid/encounter-talk.json"
    project = json.loads(fixture.read_text())
    battle, end = project["campaigns"][0]["flow"]["nodes"]
    rival = battle["placements"][1]
    rival.update(x=1, y=0)
    rival["talk"].update(replyFlagId="rival_answer", nextReplyId=3, questions=[{
        "id": 1, "text": "Will you take the trail?",
        "answers": [{"id": 1, "text": "Show us."}, {"id": 2, "text": "Stay here."}],
    }])
    battle["transitions"] = [
        {"id": "rival_trail", "targetNodeId": "trail", "priority": 0,
         "when": {"kind": "worldFlagEquals", "flagId": "rival_answer", "value": 1}},
        {"id": "rival_camp", "targetNodeId": "camp", "priority": 1},
    ]
    story = {
        "trail": ("The marshal takes the trail.", "farewell"),
        "camp": ("The marshal waits at camp.", "end"),
        "farewell": ("{{member:guide}} leads the way home.", "end"),
    }
    project["dialogues"] = []
    nodes = [battle]
    for key, (line, following) in story.items():
        project["dialogues"].append({
            "id": key, "name": key.title(), "lines": [{"speaker": "Guide", "text": line}],
        })
        nodes.append({
            "id": key, "name": key.title(), "kind": "story", "dialogueIds": [key],
            "transitions": [{"id": "finish", "targetNodeId": following, "priority": 0}],
        })
    nodes[1]["recruits"] = [{"id": "guide", "name": "New Guide", "unitTypeId": "guardian"}]
    project["campaigns"][0]["flow"]["nodes"] = [*nodes, end]
    return project


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("godot", "stage", "content-compiler", "play"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    replies = reply_project()
    routes = [
        ("waves", waves_project(), "deploy 2 0 2\nbegin\n" + "wait 2\n" * 7),
        ("retry", retry_project(), "wait 1\nretry\nmove 1 0 2\n"),
        ("trail", replies, "talk 1 2\n1\n"),
        ("camp", replies, "talk 1 2\n2\n"),
    ]
    with tempfile.TemporaryDirectory(prefix="grandleon-route-") as temporary:
        work = Path(temporary)
        environment = os.environ.copy()
        for variable in ("DATA", "CONFIG", "CACHE"):
            directory = work / variable.lower()
            directory.mkdir()
            environment[f"XDG_{variable}_HOME"] = str(directory)
        for name, project, commands in routes:
            source, package = work / f"{name}.json", work / f"{name}.gpk"
            source.write_text(json.dumps(project), encoding="utf-8")
            run(args.content_compiler, source, package)
            terminal = run(args.play, package, "--campaign=main", f"--slot={name}",
                           f"--saves={work / 'terminal'}", "--no-colour",
                           input="proceed\n" + commands)
            assert "refused:" not in terminal and "THE END" in terminal, terminal
            terminal_hash = re.search(r"Your side won\.\s+canonical hash: ([\da-f]+)", terminal)
            assert terminal_hash, terminal
            if name == "waves":
                assert len(re.findall(r"arrived at \d+,\d+", terminal)) == 2, terminal
                assert len(re.findall(r"\b2 waited", terminal)) == 7, terminal
            elif name == "retry":
                assert "Defeat. Type retry" in terminal and "1 moved to 0,2" in terminal, terminal
            elif name == "trail":
                assert "New Guide leads the way home." in terminal, terminal
            else:
                assert "The marshal waits at camp." in terminal and "New Guide" not in terminal, terminal

            godot = run(args.godot, "--headless", "--path", args.stage, "--script",
                        Path(__file__).with_name("campaign_route_comparison.gd"),
                        "--", package, work / f"godot-{name}", name, env=environment)
            native_hash = re.search(rf"CAMPAIGN_ROUTE_PASS route={name} hash=(-?[\da-f]+)", godot)
            assert native_hash, godot
            normalized = int(native_hash[1], 16) & ((1 << 64) - 1)
            assert normalized == int(terminal_hash[1], 16), (terminal_hash[1], native_hash[1])
            print(f"PASS terminal/Godot campaign route={name} hash={normalized:016x}")


if __name__ == "__main__":
    main()
