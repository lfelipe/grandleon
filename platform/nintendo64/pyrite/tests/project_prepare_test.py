#!/usr/bin/env python3
"""Focused generic Pyrite export checks for two authored projects."""

from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from PIL import Image


REPO = Path(__file__).resolve().parents[4]
PYRITE = REPO / "platform/nintendo64/pyrite"
ART = REPO / "platform/console_art/generate-character-art.py"
PREPARE = PYRITE / "scripts/prepare-project.py"


def run_project(project: Path, root: Path, *, expected_status: int = 0) -> tuple[str, Path]:
    art = root / "console-art"
    staged = root / "project"
    (staged / "assets").mkdir(parents=True)
    (staged / "generated").mkdir()
    (staged / "src/user").mkdir(parents=True)
    generated = subprocess.run(
        [
            "python3", str(ART), "--project", str(project),
            "--platform", "n64", "--output", str(art),
        ],
        capture_output=True,
        text=True,
    )
    assert generated.returncode == 0, generated.stderr
    completed = subprocess.run(
        [
            "python3", str(PREPARE), "--project", str(project),
            "--art-manifest", str(art / "manifest.json"),
            "--project-root", str(staged),
        ],
        capture_output=True,
        text=True,
    )
    assert completed.returncode == expected_status, completed.stderr
    return completed.stderr, staged


def count(header: str, name: str) -> int:
    match = re.search(rf"{name} = (\d+)U;", header)
    assert match is not None, name
    return int(match.group(1))


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> None:
    sys.path.insert(0, str(PREPARE.parent))
    spec = importlib.util.spec_from_file_location("pyrite_prepare", PREPARE)
    prepare = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(prepare)
    # A valid long story chain must not hit Python's recursion limit.
    chain = [{"id": str(i), "kind": "story", "transitions": [
        {"targetNodeId": str(i + 1)}]} for i in range(1500)]
    chain.append({"id": "1500", "kind": "encounter", "transitions": [
        {"targetNodeId": "end"}]})
    chain.append({"id": "end", "kind": "terminal"})
    project = {"campaigns": [{"flow": {"entryNodeId": "0", "nodes": chain}}]}
    route = prepare.reachable_campaign(project)[1]
    assert len(route) == 1502
    assert [node["id"] for node in route if node["kind"] == "encounter"] == ["1500"]
    chain[-2]["transitions"][0]["targetNodeId"] = "0"
    try:
        prepare.reachable_campaign(project)
        raise AssertionError("cyclic asset routes must be refused")
    except prepare.ProjectError as error:
        assert "cycle" in str(error)
    chain[-2]["transitions"][0]["targetNodeId"] = "missing"
    try:
        prepare.reachable_campaign(project)
        raise AssertionError("missing target nodes must be refused")
    except prepare.ProjectError as error:
        assert "missing" in str(error)

    demo_source = REPO / "games/demo/source/project.json"
    steel_source = REPO / "games/steel_and_cedar/source/project.json"
    with tempfile.TemporaryDirectory(prefix="grandleon-pyrite-export-") as temp:
        base = Path(temp)
        demo_log, demo = run_project(demo_source, base / "demo")
        steel_log, steel = run_project(steel_source, base / "steel")
        # Defeat routes can continue to another battle. Every reachable
        # encounter needs its assets, including those off the victory route.
        personal_source = REPO / "platform/playstation/mipsync/tests/fixtures/personal-character-campaign.json"
        _personal_log, personal = run_project(personal_source, base / "personal")
        personal_header = (personal / "src/user/GeneratedProject.hpp").read_text()
        assert count(personal_header, "grandleon_project_encounter_count") == 3
        assert len(list((personal / "assets").glob("combat_stage_*.png"))) == 3

        demo_header = (demo / "src/user/GeneratedProject.hpp").read_text()
        steel_header = (steel / "src/user/GeneratedProject.hpp").read_text()
        assert 'grandleon_project_review_driver = false;' in steel_header
        assert '"The Bridge at Dawn"' in demo_header
        assert '"Steel and Cedar"' in steel_header
        assert '"grandleon.demo"' in demo_header
        assert '"grandleon.steel_and_cedar"' in steel_header
        assert "steel_and_cedar" not in demo_header
        assert count(demo_header, "grandleon_project_encounter_count") == 1
        assert count(steel_header, "grandleon_project_encounter_count") == 7
        assert count(demo_header, "grandleon_project_max_map_cells") == 24
        assert count(steel_header, "grandleon_project_max_map_cells") == 280
        assert count(demo_header, "grandleon_project_max_visibility_cells") == 0
        assert count(steel_header, "grandleon_project_max_visibility_cells") == 18
        sight_source = REPO / "tests/fixtures/campaign_projects/night_watch.json"
        _sight_log, sight = run_project(sight_source, base / "night-watch")
        sight_header = (sight / "src/user/GeneratedProject.hpp").read_text()
        assert count(sight_header, "grandleon_project_encounter_count") == 2
        assert count(sight_header, "grandleon_project_max_visibility_cells") == 48
        maps = json.loads(steel_source.read_text())["maps"]
        for battle in maps:
            prefix = f"surface_{prepare.stable_id(battle['id']):016x}_"
            assert list((steel / "assets").glob(prefix + "*.png")), battle["id"]
        village = next(battle for battle in maps if battle["id"] == "gate_village")
        renamed = base / "renamed-ground"
        renamed.mkdir()
        prepare.write_surface_bakes(REPO, [{**village, "id": "new_market"}], 0,
                                    renamed, renamed / "bake.hpp")
        original_prefix = f"surface_{prepare.stable_id(village['id']):016x}_"
        original_pages = sorted((steel / "assets").glob(original_prefix + "*.png"))
        renamed_pages = sorted(renamed.glob("surface_*.png"))
        assert [digest(path) for path in renamed_pages] == [digest(path) for path in original_pages]
        assert "6 drawings, 6 terrain kinds" in demo_log
        assert "13 drawings, 9 terrain kinds" in steel_log
        assert len(list((demo / "assets").glob("unit_*.png"))) == 66
        assert len(list((steel / "assets").glob("unit_*.png"))) == 143
        for staged in (demo, steel):
            with Image.open(staged / "assets/material_atlas.png") as atlas:
                assert atlas.size == (60, 60)

        wide_project = json.loads(demo_source.read_text())
        families = [aliases[0] for aliases, *_ in prepare.TERRAIN_KINDS]
        wide_project["maps"][0]["terrain"][:len(families)] = families
        wide_source = base / "wide-atlas.json"
        wide_source.write_text(json.dumps(wide_project), encoding="utf-8")
        wide = base / "wide-atlas"
        (wide / "src/user").mkdir(parents=True)
        result = subprocess.run([
            "python3", str(PREPARE), "--project", str(wide_source),
            "--art-manifest", str(base / "demo/console-art/manifest.json"),
            "--project-root", str(wide),
        ], check=True, capture_output=True, text=True)
        assert "6 drawings, 13 terrain kinds" in result.stderr
        wide_header = (wide / "src/user/GeneratedProject.hpp").read_text()
        assert "grandleon_project_atlas_columns = 4;" in wide_header
        assert "grandleon_project_atlas_cell = 16;" in wide_header
        with Image.open(wide / "assets/material_atlas.png") as atlas:
            assert atlas.size == (64, 64)
            assert atlas.getcolors(maxcolors=16) is not None

        # The cartridge can carry an extra drawing. Only a battle that
        # actually adds it to sixteen other drawings exceeds the cache.
        drawing_project = json.loads(demo_source.read_text())
        drawing_project["factions"] = [{"id": "green", "color": "green"}]
        drawing_project["classes"] = [{"id": "scout", "name": "Rogue"}]
        drawing_project["unitTypes"] = [{"id": name, "characterArchetypeId": name} for name in (
            "knight", "archer", "mage", "stormcaller", "healer", "commander", "rogue", "beast",
        )]
        campaign = drawing_project["campaigns"][0]
        battle = next(node for node in campaign["flow"]["nodes"] if node["kind"] == "encounter")
        battle["placements"] = [
            {"unitTypeId": unit["id"], "side": side}
            for unit in drawing_project["unitTypes"] for side in ("first", "second")
        ]
        drawing_project["unitTypes"].append({"id": "scout", "classId": "scout", "name": "Mage scout"})
        drawing_source = base / "drawing-limit.json"
        drawing_source.write_text(json.dumps(drawing_project), encoding="utf-8")
        drawing_log, _ = run_project(drawing_source, base / "drawing-limit")
        assert "16 drawings" in drawing_log
        drawing_project["unitTypes"].append({"id": "reserve", "factionId": "green", "name": "Mage scout"})
        battle["placements"].append({
            "unitTypeId": "reserve", "side": "second", "minimumPlayers": 2, "arrival": {"round": 3},
        })
        campaign["playerMode"] = "one"
        drawing_source.write_text(json.dumps(drawing_project), encoding="utf-8")
        drawing_log, _ = run_project(drawing_source, base / "solo-drawings")
        assert "17 drawings" in drawing_log
        campaign["playerMode"] = "choice"
        drawing_source.write_text(json.dumps(drawing_project), encoding="utf-8")
        try:
            prepare.prepare(drawing_source, base / "solo-drawings/console-art/manifest.json",
                            base / "excessive-drawings")
            raise AssertionError("co-op reinforcements must count against the battle cache")
        except prepare.ProjectError as error:
            assert "needs 17 character drawings" in str(error)
            assert "supports at most 16 per battle" in str(error)
        assert not (base / "excessive-drawings").exists()
        for staged in (demo, steel):
            for identity in ("00", "05"):
                poses = [staged / f"assets/unit_{identity}_{pose}.png" for pose in (
                    "north_idle", "north_contact", "north_move",
                    "south_idle", "south_contact", "south_move",
                )]
                assert len({digest(path) for path in poses}) == 6, "Compass views and walk phases must be genuinely different art"
                for path in poses:
                    assert json.loads(path.with_suffix(".png.conf").read_text())["format"] == 4
        assert digest(demo / "assets/material_atlas.png") != digest(
            steel / "assets/material_atlas.png"
        )
        # Generic fallback plates are shared by terrain family, not project.
        # A new layout can make both projects predominantly forest.
        for staged in (demo, steel):
            with Image.open(staged / "assets/combat_backdrop.png") as plate:
                assert plate.size == (320, 240)
        assert not list((demo / "assets").glob("dialogue_*.png"))
        for backdrop in (2, 3):
            assert f'"rom:/dialogue_{backdrop}.sprite"' in steel_header
            with Image.open(steel / f"assets/dialogue_{backdrop}.png") as plate:
                assert plate.size == (320, 240) and plate.mode == "P"
        assert digest(steel / "assets/dialogue_2.png") != digest(steel / "assets/dialogue_3.png")
        # Compatible stage art must actually replace the generic plate; a
        # generated path alone can otherwise conceal a selector mismatch.
        assert digest(steel / "assets/combat_stage_00.png") != digest(
            steel / "assets/combat_backdrop.png"
        )
        assert digest(steel / "assets/combat_stage_01.png") != digest(
            steel / "assets/combat_stage_00.png"
        )

        # The same selected source and console-art manifest must reproduce the
        # exact generated contract and presentation assets.
        repeat_log, repeat = run_project(demo_source, base / "repeat")
        assert repeat_log == demo_log
        for relative in (
            "src/user/GeneratedProject.hpp",
            "generated/ProjectAssets.mk",
            "assets/material_atlas.png",
            "assets/combat_backdrop.png",
            "assets/unit_00_board_idle.png",
            "assets/unit_05_close_hurt.png",
            "assets/unit_00_north_move.png",
            "assets/unit_05_south_contact.png",
        ):
            assert digest(demo / relative) == digest(repeat / relative), relative

        subprocess.run([
            "python3", str(PREPARE), "--project", str(demo_source),
            "--art-manifest", str(base / "demo/console-art/manifest.json"),
            "--project-root", str(demo), "--review-driver",
        ], check=True, capture_output=True)
        assert 'grandleon_project_review_driver = true;' in (
            demo / "src/user/GeneratedProject.hpp"
        ).read_text()

        # Unrecognized terrain is refused before the exporter stages assets.
        unsupported = json.loads(demo_source.read_text())
        unsupported["maps"][0]["terrain"][0] = "unrecognized"
        unsupported_source = base / "unsupported.json"
        unsupported_source.write_text(json.dumps(unsupported), encoding="utf-8")
        refused_root = base / "refused"
        refused = subprocess.run(
            [
                "python3", str(PREPARE), "--project", str(unsupported_source),
                "--art-manifest", str(base / "demo/console-art/manifest.json"),
                "--project-root", str(refused_root),
            ],
            capture_output=True,
            text=True,
        )
        assert refused.returncode == 2
        assert "unrecognized' has no Nintendo 64 presentation kind" in refused.stderr
        assert "export refused" in refused.stderr
        assert not refused_root.exists()

        # Both an explicit manual border and a fill material can introduce
        # terrain absent from every playable tile.
        outside_source = base / "outside.json"
        outside = json.loads(demo_source.read_text())
        board = outside["maps"][0]
        for mode in ("fill", "blend", "manual"):
            edges = (board["width"] + 2) * (board["height"] + 2) - len(board["terrain"])
            board["surroundings"] = ({"mode": mode, "depth": 1, "terrain": ["snow"] * edges}
                                     if mode == "manual" else
                                     {"mode": mode, "depth": 1, "terrainId": "snow"})
            outside_source.write_text(json.dumps(outside), encoding="utf-8")
            prepare.prepare(outside_source, base / "demo/console-art/manifest.json", demo)
            generated = (demo / "src/user/GeneratedProject.hpp").read_text()
            slots = re.search(r"grandleon_project_terrain_slots\{\{([^}]+)", generated)[1]
            assert int(re.findall(r"(\d+)U", slots)[prepare.terrain_kind("snow")]) != 255

        # Supported larger maps keep their authored size. Oversized layouts
        # still fail before staging a cartridge that could assert after boot.
        larger = json.loads(demo_source.read_text())
        larger["maps"][0].update(width=32, height=24, terrain=["grass"] * 768)
        larger_source = base / "larger.json"
        larger_source.write_text(json.dumps(larger), encoding="utf-8")
        _large_log, large_staged = run_project(larger_source, base / "supported-large")
        assert (large_staged / "src/user/GeneratedProject.hpp").is_file()
        larger["maps"][0]["surroundings"] = {"mode": "continue", "depth": 8}
        larger_source.write_text(json.dumps(larger), encoding="utf-8")
        try:
            prepare.prepare(larger_source, base / "demo/console-art/manifest.json", large_staged)
        except prepare.ProjectError as error:
            assert "1152 exterior cells" in str(error) and "800" in str(error)
        else:
            raise AssertionError("an oversized exterior reached the cartridge")
        larger["maps"][0].update(width=33, height=24, terrain=["grass"] * 792)
        larger_source.write_text(json.dumps(larger), encoding="utf-8")
        larger_root = base / "larger-output"
        refused = subprocess.run([
            "python3", str(PREPARE), "--project", str(larger_source),
            "--art-manifest", str(base / "demo/console-art/manifest.json"),
            "--project-root", str(larger_root),
        ], capture_output=True, text=True)
        assert refused.returncode == 2, refused.stderr
        assert "33×24 (792 cells)" in refused.stderr
        assert "supports at most 768 cells" in refused.stderr
        assert not larger_root.exists(), "unsupported maps must not leave a partial cartridge export"
        assert json.loads(larger_source.read_text())["maps"][0]["width"] == 33

    print("generic Pyrite project preparation passed: demo != Steel; refusal closed")


if __name__ == "__main__":
    main()
