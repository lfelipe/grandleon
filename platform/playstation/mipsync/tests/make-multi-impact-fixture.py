#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Create the Steel and Cedar source used by the --multi-target disc probe."""
import argparse
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    project = json.loads(args.source.read_text())
    project["battleCloseups"] = False
    ability = next(entry for entry in project["abilities"] if entry["id"] == "field_mend")
    ability.update(kind="damage", areaShape="diamond", radius=8, power=1, accuracy=100)
    nodes = project["campaigns"][0]["flow"]["nodes"]
    placements = next(node for node in nodes if node["id"] == "bell_orchard")["placements"]
    archer = next(unit for unit in placements if unit["id"] == "orchard_archer")
    coop_enemy = next(unit for unit in placements if unit["id"] == "orchard_coop")
    placements.append(dict(archer, id="extra_archer_one", x=6, y=3))
    placements.append(dict(coop_enemy, id="extra_archer_two", x=7, y=3))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("x") as output:
        json.dump(project, output, indent=2)


if __name__ == "__main__":
    main()
