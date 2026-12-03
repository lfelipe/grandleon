#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Select, move, and recover individual weapon copies in the terminal player."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

from market_ford_recovery_test import BATTLE, MANAGE, REPO, Terminal, canonical_hash, unit_at


LOOT = b"Loot> "


def knife_slot(output, label):
    found = re.search(rf"^\s*(\d+) KNIFE x1 \[{re.escape(label)}\]$", output, re.MULTILINE)
    assert found, output
    return found[1]


def verify(play, compiler, root):
    source = REPO / "tests/fixtures/campaign_projects/worn_blade.json"
    package = root / "wear.gpk"
    subprocess.run([compiler, source, package], check=True, timeout=10)
    command = [play, package, "--campaign=worn_blade", "--players=2",
               "--slot=wear", f"--saves={root}", "--no-colour"]
    resume = [*command, "--resume"]
    slot = root / "local-2/wear.gls"

    with Terminal(command) as player:
        player.read(MANAGE)
        opening = player.action("proceed")
        scout = unit_at(opening, 1, 1, "Your side")
        guard = unit_at(opening, 2, 1, "The enemy")
        patrol = unit_at(opening, 0, 1, "Your side")
        pack = player.action(f"pack {scout}")
        ordinary = knife_slot(pack, "ordinary")
        assert "dropped equipment" in player.action(f"drop {scout} {ordinary}")
        pack = player.action(f"pack {scout}")
        selected = knife_slot(pack, "uses 3")
        before = slot.read_bytes()
        assert "[uses 1]" in player.action(f"forecast {scout} {guard}")
        assert "[uses 3]" in player.action(f"forecast {scout} {guard} {selected}")
        assert "Choose a weapon slot" in player.action(f"attack {scout} {guard} {selected} junk")
        assert slot.read_bytes() == before
        assert "died" in player.action(f"attack {scout} {guard} {selected}", LOOT)
        pack = player.action(f"pack {scout}", LOOT)
        assert "[uses 1]" in pack and pack.count("[uses 2]") == 2 and "[uses 3]" not in pack
        assert "dropped equipment" in player.action(f"drop {scout} {selected}", LOOT)
        player.action(f"move {scout} 1 0", LOOT)
        player.action(f"move {patrol} 1 1", LOOT)
        piles = player.action("loot", LOOT)
        ground = re.search(r"^\s*#(\d+) KNIFE x1 at 1,1 \[uses 2\]$", piles, re.MULTILINE)
        assert ground, piles
        player.action(f"pickup {patrol} {ground[1]}", LOOT)
        assert knife_slot(player.action(f"pack {patrol}", LOOT), "uses 2") == "1"
        saved = slot.read_bytes()
        state_hash = canonical_hash(player.action("state", LOOT))

    with Terminal(resume) as player:
        player.read(LOOT)
        assert slot.read_bytes() == saved and canonical_hash(player.action("state", LOOT)) == state_hash
        assert knife_slot(player.action(f"pack {patrol}", LOOT), "uses 2") == "1"
        player.action("continue", MANAGE)
        gate = player.action("proceed", BATTLE)
        patrol = unit_at(gate, 1, 1, "Your side")
        guard = unit_at(gate, 2, 1, "The enemy")
        assert "[uses 2]" in player.action(f"forecast {patrol} {guard} 1")
        result = player.finish(f"attack {patrol} {guard} 1")
        assert "died" in result and "THE END" in result, result

    print("PASS Worn Blade terminal exact selection, transfer, cold re-open, and second battle")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--play", type=Path, required=True)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="grandleon-worn-blade-") as temporary:
        verify(args.play, args.compiler, Path(temporary))


if __name__ == "__main__":
    main()
