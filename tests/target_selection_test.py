#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check campaign selection and player mode from one source through export."""

import argparse
import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile


REPO = Path(__file__).resolve().parents[1]
MODES = {"one": (1,), "two": (2,), "choice": (1, 2)}
OPENINGS = {
    "one": ("The scholar rides alone.", "A estudiosa cavalga sozinha."),
    "two": ("The two scouts arrive together.", "Os dois batedores chegam juntos."),
    "choice": ("Meet me at the ferry.", "Encontre-me na balsa."),
}


def run(*args, expected=0):
    result = subprocess.run(list(map(str, args)), input="quit\n", capture_output=True, text=True)
    assert result.returncode == expected, (args, result.stdout, result.stderr)
    return result.stdout + result.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("content-compiler", "package-check", "play", "scene-export"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    fixture = REPO / "platform/playstation/mipsync/tests/fixtures/personal-character-campaign.json"
    project = json.loads(fixture.read_text())
    campaign = project["campaigns"][0]
    project["campaigns"] = []
    translations = {"language": "pt-BR", "entries": []}
    project["translations"] = [translations]
    for mode, (opening, localized) in OPENINGS.items():
        chapter = copy.deepcopy(campaign)
        chapter.update(id=mode + "_campaign", playerMode=mode)
        project["campaigns"].append(chapter)
        dialogue_id = "launch_" + mode
        chapter["flow"]["entryNodeId"] = dialogue_id
        nodes = chapter["flow"]["nodes"]
        nodes[0].update(id=dialogue_id, dialogueIds=[dialogue_id])
        if mode == "choice":
            nodes[0]["transitions"][0]["targetNodeId"] = "ferry_ledger"
            nodes.insert(1, {
                "id": "ferry_ledger",
                "name": "The ferry ledger",
                "kind": "story",
                "transitions": [{"id": "cross", "targetNodeId": "casualties", "priority": 0}],
            })
        dialogue = copy.deepcopy(project["dialogues"][0])
        dialogue["id"] = dialogue_id
        dialogue["lines"][0]["text"] = opening
        project["dialogues"].append(dialogue)
        translations["entries"].append({
            "id": f"dialogues.{dialogue_id}.lines.0.text", "source": opening, "text": localized,
        })

    with tempfile.TemporaryDirectory(prefix="grandleon-selection-") as temporary:
        work = Path(temporary)
        source = work / "project.json"
        source.write_text(json.dumps(project), encoding="utf-8")
        package = work / "game.gpk"
        scene = work / "scene.json"
        run(args.content_compiler, source, package)
        assert "campaigns=3" in run(args.package_check, "--campaign", package)
        assert "no campaign named missing" in run(
            args.package_check, "--campaign=missing", package, expected=65
        )
        art = work / "art"
        run(sys.executable, REPO / "platform/console_art/generate-character-art.py",
            "--project", source, "--platform", "n64", "--output", art)
        for index, (mode, supported) in enumerate(MODES.items(), start=1):
            key = mode + "_campaign"
            opening, localized = OPENINGS[mode]
            selector = f"--campaign={key}"
            report = run(args.package_check, selector, package).splitlines()[0]
            verified = dict(field.split("=", 1) for field in report.split()[3:])
            assert verified["campaign"] == key and verified["player-mode"] == mode, verified
            assert int(verified["player-configurations"]) == 3 * len(supported), verified
            for players in (1, 2):
                if players not in supported:
                    assert "campaign player mode is " + mode in run(
                        args.play, package, selector, f"--players={players}", expected=64
                    )
                    assert "campaign player mode is " + mode in run(
                        args.scene_export, package, key + "/casualties", players, scene, expected=65
                    )
                    continue
                terminal = run(args.play, package, selector, f"--players={players}")
                assert opening in terminal, terminal
                assert all(other[0] not in terminal for name, other in OPENINGS.items() if name != mode)
                run(args.scene_export, package, key + "/casualties", players, scene)
                exported = json.loads(scene.read_text())
                assert int(exported["campaign"]["id"]) == int(verified["id"])
                assert int(exported["campaign"]["entry_node_id"]) == int(verified["entry"])
                assert exported["campaign"]["player_mode"] == index
                assert exported["campaign"]["current_node_id"] != exported["campaign"]["entry_node_id"]
                language, = [item for item in exported["languages"] if item["code"] == "pt-BR"]
                entry, = [node for node in language["nodes"] if int(node["id"]) == int(verified["entry"])]
                assert entry["dialogue"] == localized, entry
                generator = REPO / "platform/playstation/mipsync/tools/generate_simulation.py"
                generated = work / f"ps1-{mode}-{players}"
                run(sys.executable, generator, scene, generated)
                assert (generated / "stage-is-boot.txt").read_text() == "1\n"
                if mode == "choice":
                    run(args.scene_export, package, key + "/required_loss", players, scene)
                    run(sys.executable, generator, scene, generated)
                    assert (generated / "stage-is-boot.txt").read_text() == "0\n"
                    boot_id = exported["campaign"]["current_node_id"]
                    header = (generated / "grandleon_simulation.hpp").read_text()
                    assert f"grandleon_generated_boot_node_id = {boot_id}ULL;" in header

            # The editor stages the selected campaign first for this exporter.
            selected = project["campaigns"][index - 1]
            staged = {**project, "campaigns": [selected, *(
                other for other in project["campaigns"] if other is not selected
            )]}
            source.write_text(json.dumps(staged), encoding="utf-8")
            n64 = work / key
            for path in ["assets", "generated", "src/user"]:
                (n64 / path).mkdir(parents=True)
            run(sys.executable, REPO / "platform/nintendo64/pyrite/scripts/prepare-project.py",
                "--project", source, "--art-manifest", art / "manifest.json", "--project-root", n64)
            header = (n64 / "src/user/GeneratedProject.hpp").read_text()
            assert f'grandleon_project_campaign_source[] = "{key}"' in header
            assert f'grandleon_project_campaign_id = {verified["id"]}ULL' in header
            assert f'grandleon_project_first_encounter_id = {exported["encounter_id"]}ULL' in header

    print("PASS selected campaign, entry, localization and 1P/2P policy")


if __name__ == "__main__":
    main()
