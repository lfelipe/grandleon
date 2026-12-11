#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the package backdrop IDs against both console export paths."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile


REPO = Path(__file__).resolve().parents[1]
NAMES = (
    "", "throne_hall", "night_camp", "deep_wood", "mountain_dusk",
    "open_sea", "star_field", "crypt",
    "tavern_hearth", "village_square", "war_tent",
    "ancient_ruins", "desert_bazaar", "command_bridge",
)
TEXTURE_PLATES = list(range(1, len(NAMES)))


def run(*args):
    result = subprocess.run(list(map(str, args)), capture_output=True, text=True, check=False)
    assert result.returncode == 0, result.stdout + result.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--content-compiler", type=Path, required=True)
    parser.add_argument("--scene-export", type=Path, required=True)
    args = parser.parse_args()
    ps1_tools = REPO / "platform/playstation/mipsync/tools"
    fixture = REPO / "platform/playstation/mipsync/tests/fixtures/personal-character-campaign.json"
    project = json.loads(fixture.read_text())
    intro = project["campaigns"][0]["flow"]["nodes"][0]
    intro["dialogueIds"] = []
    for index, name in enumerate(NAMES):
        dialogue_id = f"scene_{index}"
        intro["dialogueIds"].append(dialogue_id)
        dialogue = {
            "id": dialogue_id, "name": dialogue_id,
            "lines": [{"speaker": "Narrator", "text": name or "fallback"}],
        }
        if name:
            dialogue["backgroundId"] = name
        project["dialogues"].append(dialogue)

    with tempfile.TemporaryDirectory(prefix="grandleon-backdrop-") as directory:
        work = Path(directory)
        source = work / "project.json"
        source.write_text(json.dumps(project), encoding="utf-8")
        package = work / "game.gpk"
        manifest = work / "scene.json"
        run(args.content_compiler, source, package)
        run(args.scene_export, package, "personal_rules/casualties", 1, manifest)
        campaign = json.loads(manifest.read_text())["campaign"]
        story, = [node for node in campaign["nodes"] if node["id"] == campaign["entry_node_id"]]
        lines = [(line["text"], line["backdrop"]) for line in story["dialogue_lines"]]
        assert lines == [(name or "fallback", index) for index, name in enumerate(NAMES)], lines

        ps1 = work / "ps1"
        run(sys.executable, ps1_tools / "generate_scene.py", manifest, REPO, ps1)
        metrics = json.loads((ps1 / "scene-metrics.json").read_text())
        ps1_plates = metrics["vram"]["dialogue_plates"]
        assert len(ps1_plates) >= 12 and ps1_plates == TEXTURE_PLATES[:len(ps1_plates)], metrics["vram"]

        art = work / "art"
        run(sys.executable, REPO / "platform/console_art/generate-character-art.py",
            "--project", source, "--platform", "n64", "--output", art)
        n64 = work / "n64"
        for path in ["assets", "generated", "src/user"]:
            (n64 / path).mkdir(parents=True)
        run(sys.executable, REPO / "platform/nintendo64/pyrite/scripts/prepare-project.py",
            "--project", source, "--art-manifest", art / "manifest.json", "--project-root", n64)
        header = (n64 / "src/user/GeneratedProject.hpp").read_text()
        table = re.search(r"grandleon_project_dialogue_plates\{\{\s*(.*?)\s*\}\}", header)
        assert table, "The generated N64 dialogue plate table is missing"
        expected = [
            f'"rom:/dialogue_{index}.sprite"' if index in TEXTURE_PLATES else "nullptr"
            for index in range(len(NAMES))
        ]
        assert table.group(1).split(",") == expected, table.group(1)
        assert sorted(path.stem for path in (n64 / "assets").glob("dialogue_*.png")) == sorted(
            f"dialogue_{index}" for index in TEXTURE_PLATES
        )

    print("PASS all authored backdrop IDs and console texture/fallback tables")


if __name__ == "__main__":
    main()
