#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Interrupt the regular terminal player at merchant battle checkpoints."""

import argparse
import json
import os
from pathlib import Path
import re
import select
import subprocess
import tempfile
import time


REPO = Path(__file__).resolve().parents[2]
MANAGE = b"Manage> "
BATTLE = b"Your side> "
DEFEATED = b"Defeat. Type retry to try again or press Enter to continue.\n"


class Terminal:
    def __init__(self, command):
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT)
        self.pending = b""

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait(timeout=5)
        self.process.stdin.close()
        self.process.stdout.close()

    def read(self, prompt):
        deadline = time.monotonic() + 10
        while prompt not in self.pending:
            ready, _, _ = select.select([self.process.stdout], [], [], max(0, deadline - time.monotonic()))
            if not ready:
                raise AssertionError(f"waiting for {prompt!r}: {self.pending!r}")
            data = os.read(self.process.stdout.fileno(), 16384)
            if not data:
                raise AssertionError(f"process closed before {prompt!r}: {self.pending!r}")
            self.pending += data
        end = self.pending.index(prompt) + len(prompt)
        text, self.pending = self.pending[:end], self.pending[end:]
        return text.decode("utf-8")

    def send(self, command):
        self.process.stdin.write((command + "\n").encode("utf-8"))
        self.process.stdin.flush()

    def action(self, command, prompt=BATTLE):
        self.send(command)
        return self.read(prompt)

    def finish(self, command):
        self.send(command)
        tail, _ = self.process.communicate(timeout=10)
        assert self.process.returncode == 0, tail.decode("utf-8")
        return (self.pending + tail).decode("utf-8")


def unit_at(output, x, y, side):
    found = re.search(rf"^\s*(\d+)\) {side}\b[^\n]* at {x},{y}\b", output, re.MULTILINE)
    assert found, output
    return found[1]


def canonical_hash(output):
    found = re.search(r"canonical hash: ([a-f0-9]+)", output)
    assert found, output
    return found[1]


def verify_mode(play, package, different_package, root, players):
    saves = root / f"{players}p"
    store = saves if players == 1 else saves / "local-2"
    slot = store / "ford.gls"
    command = [play, package, "--campaign=market_ford", f"--players={players}",
               "--slot=ford", f"--saves={saves}", "--no-colour"]
    resume = [*command, "--resume"]
    with Terminal(command) as player:
        player.read(MANAGE)
        toll = player.action("proceed")
        attacker = unit_at(toll, 1, 1, "Your side")
        raider = unit_at(toll, 2, 1, "The enemy")
        player.action(f"attack {attacker} {raider}", MANAGE)
        market = player.action("proceed")
        aren = unit_at(market, 0, 1, "Your side")
        mira = unit_at(market, 4, 1, "Your side")
        raider = unit_at(market, 4, 2, "The enemy")
        buyer, other = (aren, mira) if players == 1 else (mira, aren)
        assert "target_out_of_range" in player.action(f"buy {buyer}")
        player.action(f"move {aren} 1 1")
        player.action(f"move {mira} 3 1")
        moved_hash = canonical_hash(player.action("state"))
        moved_save = slot.read_bytes()

        # Temporarily take the backing directory offline while the player is idle.
        offline = store.with_name(store.name + "-offline")
        store.rename(offline)
        try:
            refused = player.action(f"buy {buyer}")
            assert "refused: checkpoint_failed" in refused and " bought " not in refused, refused
            assert canonical_hash(player.action("state")) == moved_hash
            assert "Stock 1. Company gold 10." in player.action("shop")
        finally:
            offline.rename(store)
        assert slot.read_bytes() == moved_save

    altered = resume.copy()
    altered[1] = different_package
    no_replay = subprocess.run(altered, input=b"quit\n", capture_output=True, timeout=10)
    assert no_replay.returncode == 65 and b"resume_refused" in no_replay.stderr, no_replay
    assert slot.read_bytes() == moved_save

    with Terminal(resume) as player:
        restored = player.read(BATTLE)
        assert "Manage> " not in restored
        assert unit_at(restored, 1, 1, "Your side") == aren
        assert unit_at(restored, 3, 1, "Your side") == mira
        assert canonical_hash(player.action("state")) == moved_hash
        bought = player.action(f"buy {buyer}")
        assert f"{buyer} bought field tonic" in bought.casefold(), bought
        assert "Stock 0. Company gold 4." in player.action("shop")
        paid_hash = canonical_hash(player.action("state"))
        paid_save = slot.read_bytes()
        assert paid_save != moved_save

    with Terminal(resume) as player:
        player.read(BATTLE)
        assert canonical_hash(player.action("state")) == paid_hash
        assert "Stock 0. Company gold 4." in player.action("shop")
        assert "field tonic" in player.action(f"pack {buyer}").casefold()
        assert "field tonic" not in player.action(f"pack {other}").casefold()
        assert "purchase_sold_out" in player.action(f"buy {other}")
        assert slot.read_bytes() == paid_save
        player.action(f"wait {other}")
        after_opponent = canonical_hash(player.action("state"))
        assert after_opponent != paid_hash and slot.read_bytes() != paid_save

    with Terminal(resume) as player:
        player.read(BATTLE)
        assert canonical_hash(player.action("state")) == after_opponent
        assert "Stock 0. Company gold 4." in player.action("shop")
        player.action(f"move {mira} 4 1")
        terminal = player.finish(f"attack {mira} {raider}")
        assert "THE END" in terminal, terminal

    finished = slot.read_bytes()
    completed = subprocess.run(resume, capture_output=True, timeout=10)
    assert completed.returncode == 0 and b"THE END" in completed.stdout and b"Battle begins" not in completed.stdout, completed
    assert b"the store: 4 x GOLD" in completed.stdout, completed.stdout
    assert slot.read_bytes() == finished
    print(f"PASS Market Ford terminal recovery with {players} player(s)")


def retry_project(source):
    project = json.loads(source.read_text(encoding="utf-8"))
    project["allowBattleRetry"] = True
    project["campaigns"][0]["flow"]["nodes"][1]["deployment"] = {
        "id": "ford_start", "tiles": [{"x": 0, "y": 1}, {"x": 1, "y": 1}],
    }
    project["classes"].append({"id": "bowman", "name": "Bowman", "allowedWeaponTypeIds": ["blade"],
                              "baseStats": {"health": 10, "strength": 40, "defense": 1, "movement": 2}})
    project["weapons"].append({"id": "longbow", "name": "Longbow", "weaponTypeId": "blade",
                              "power": 1, "range": 8, "accuracy": 100})
    opponent = next(unit for unit in project["unitTypes"] if unit["id"] == "ford_raider")
    opponent.update(classId="bowman", startingWeaponIds=["longbow"])
    return project


def verify_retry(play, compiler, source, root):
    retry_source, retry_package = root / "retry.json", root / "retry.gpk"
    retry_source.write_text(json.dumps(retry_project(source)), encoding="utf-8")
    subprocess.run([compiler, retry_source, retry_package], check=True, timeout=10)
    command = [play, retry_package, "--campaign=market_ford", "--players=1", "--slot=ford",
               f"--saves={root / 'retry'}", "--no-colour"]
    resume = [*command, "--resume"]
    with Terminal(command) as player:
        player.read(MANAGE)
        toll = player.action("proceed")
        attacker = unit_at(toll, 1, 1, "Your side")
        raider = unit_at(toll, 2, 1, "The enemy")
        player.action(f"attack {attacker} {raider}", MANAGE)
        setup = player.action("proceed", b"Deploy> ")
        aren = unit_at(setup, 0, 1, "Your side")
        mira = unit_at(setup, 4, 1, "Your side")
        player.action(f"deploy {aren} 1 1", b"Deploy> ")
        player.action("begin")
        opening_hash = canonical_hash(player.action("state"))
        assert "bought" in player.action(f"buy {aren}")
        player.action(f"wait {aren}")
        player.action(f"wait {mira}")
        remaining = player.action("units")
        survivor = re.search(r"^\s*(\d+)\) Your side\s+hp [1-9]", remaining, re.MULTILINE)
        assert survivor, remaining
        player.action(f"wait {survivor[1]}", DEFEATED)

    with Terminal(resume) as player:
        player.read(DEFEATED)
        player.action("retry")
        assert canonical_hash(player.action("state")) == opening_hash
        assert "Stock 1. Company gold 10." in player.action("shop")
        assert unit_at(player.action("units"), 1, 1, "Your side") == aren
        assert "field tonic" not in player.action(f"pack {aren}").casefold()

    with Terminal(resume) as player:
        player.read(BATTLE)
        assert canonical_hash(player.action("state")) == opening_hash
        assert "Stock 1. Company gold 10." in player.action("shop")
    print("PASS Market Ford terminal retry preserves deployment and removes the abandoned purchase")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--play", type=Path, required=True)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    source = REPO / "tests/fixtures/campaign_projects/market_ford.json"
    with tempfile.TemporaryDirectory(prefix="grandleon-market-ford-") as temporary:
        root = Path(temporary)
        package = root / "market.gpk"
        different_source, different_package = root / "changed.json", root / "changed.gpk"
        modified = json.loads(source.read_text(encoding="utf-8"))
        modified["title"] += " Revised"
        different_source.write_text(json.dumps(modified), encoding="utf-8")
        for project, output in ((source, package), (different_source, different_package)):
            subprocess.run([args.compiler, project, output], check=True, timeout=10)
        for players in (1, 2):
            verify_mode(args.play, package, different_package, root, players)
        verify_retry(args.play, args.compiler, source, root)


if __name__ == "__main__":
    main()
