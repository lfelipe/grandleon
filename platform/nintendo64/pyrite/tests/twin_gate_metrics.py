#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Record and compare the 4 MiB N64 solo Twin Gate review from a saved route."""
import argparse
from fractions import Fraction
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

SCHEMA = "grandleon.n64-twin-gate-metrics.v1"
RDRAM = 4 * 1024 * 1024
SRAM = 32 * 1024
CONTEXTS = ("all", "overview", "camera", "units", "combat", "settled")
TIMING_FIELDS = ("intervals", "interval_avg_us", "interval_max_us", "intervals_over_40ms",
                 "submissions", "submit_avg_us", "submit_max_us")
ROUTE_CHECKPOINTS = (
    "CHECKPOINT PYRITE_TITLE", "CHECKPOINT PYRITE_SAVE mode=continue",
    "CHECKPOINT PYRITE_CAMPAIGN_STAGE index=7 map=16555495258387034275",
    "CHECKPOINT PYRITE_CASTLE_CLOSED cells=18",
    "CHECKPOINT PYRITE_STAGE_OVERVIEW_BEGIN_7 stage=7",
    "CHECKPOINT PYRITE_STAGE_OVERVIEW_END skipped=0", "CHECKPOINT PYRITE_CAMERA_HORIZONTAL",
    "CHECKPOINT PYRITE_CAMERA_NORTHWEST", "CHECKPOINT PYRITE_CAMERA_VERTICAL",
    "CHECKPOINT PYRITE_CAMERA_SOUTHEAST", "CHECKPOINT PYRITE_STAGE_SETTLED index=7",
    "CHECKPOINT PYRITE_CASTLE_REVEALED cells=18", "CHECKPOINT PYRITE_CASTLE_ROOM_REVIEW",
)
MEAN_TOLERANCE = Fraction(3, 100)
RETRACE_US = 1_000_000 // 60


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def fields(line):
    pairs = [word.split("=", 1) for word in line.split() if "=" in word]
    result = dict(pairs)
    require(len(result) == len(pairs), "duplicate field in a native log line")
    return result


def one_record(lines, prefix, *, optional=False):
    hits = [(index, fields(line)) for index, line in enumerate(lines) if line.startswith(prefix + " ")]
    if optional and not hits:
        return None, {}
    require(len(hits) == 1, f"expected one {prefix} record")
    return hits[0]


def integers(record, names):
    return {name: int(record[name]) for name in names}


def validate_timing(name, timing):
    require(timing["intervals"] > 0 and timing["submissions"] >= timing["intervals"] and
            0 < timing["interval_avg_us"] <= timing["interval_max_us"] and
            0 < timing["submit_avg_us"] <= timing["submit_max_us"] and
            0 <= timing["intervals_over_40ms"] <= timing["intervals"],
            f"{name} timing is incomplete or out of range")


def validate_heap(memory, keep, ground=0):
    require(memory["rdram"] == RDRAM and memory["cells"] == 280 and
            keep > 0 and ground >= 0 and keep + ground <= memory["used"] and memory["free"] > 0 and
            memory["used"] + memory["free"] <= RDRAM, "Twin Gate heap samples do not fit the 4 MiB route")


def parse_log(text):
    lines = [line.strip() for line in text.splitlines()]
    require("Vulkan Enabled: using paraLLEl-RDP" in lines, "capture must use ares paraLLEl-RDP")
    _, launch = one_record(lines, "GRANDLEON_PYRITE_LAUNCH")
    require(launch["campaign"] == "steel_and_cedar" and launch["renderer"] == "pyrite-tiny3d" and
            launch["review_driver"] == "1", "capture must use the Steel and Cedar review ROM")
    begun, begin = one_record(lines, "GRANDLEON_PYRITE_CAMPAIGN_BEGIN")
    require(integers(begin, ("players", "requested_resume", "resumed", "refused")) ==
            {"players": 1, "requested_resume": 1, "resumed": 1, "refused": 0},
            "the review must resume the saved solo campaign")

    route = []
    for marker in ROUTE_CHECKPOINTS:
        require(lines.count(marker) == 1, f"expected one {marker}")
        route.append(lines.index(marker))
    require(route == sorted(route) and route[0] < begun < route[1], "route checkpoints are out of order")

    memory_at, raw_memory = one_record(lines, "GRANDLEON_N64_BOARD_MEMORY")
    commands_at, raw_commands = one_record(lines, "GRANDLEON_N64_KEEP_COMMANDS")
    board_at, board = one_record(lines, "GRANDLEON_PYRITE_CAMPAIGN_BOARD")
    require(route[1] < commands_at < memory_at < board_at < route[2],
            "heap samples must belong to the Twin Gate board opening")
    require(board["encounter"] == "10079193699890858521" and board["map"] == "16555495258387034275" and
            board["stage"] == "7" and board["size"] == "20x14" and board["players"] == "1",
            "review opened a different board")
    memory = integers(raw_memory, ("cells", "used", "free", "rdram"))
    keep = integers(raw_commands, ("retained_bytes", "free"))
    ground_at, raw_ground = one_record(lines, "GRANDLEON_N64_GROUND_COMMANDS", optional=True)
    retained_ground = 0
    if ground_at is not None:
        require(commands_at < ground_at < memory_at, "ground commands must belong to the Twin Gate board opening")
        ground = integers(raw_ground, ("retained_bytes", "free"))
        retained_ground = ground["retained_bytes"]
        require(retained_ground > 0 and ground["free"] == memory["free"], "ground commands and board-open heap disagree")
    require(keep["free"] - retained_ground == memory["free"], "command allocations and board-open heap disagree")
    validate_heap(memory, keep["retained_bytes"], retained_ground)

    aftermath, raw_result = one_record(lines, "CHECKPOINT PYRITE_AFTERMATH")
    completion, raw_end = one_record(lines, "CHECKPOINT PYRITE_CAMPAIGN_COMPLETE")
    result_at, gameplay = one_record(lines, "GRANDLEON_PYRITE_GAMEPLAY")
    require(lines.count("RESULT PASS PYRITE_GAMEPLAY") == 1 and
            route[-1] < aftermath < completion < result_at < lines.index("RESULT PASS PYRITE_GAMEPLAY"),
            "capture did not reach the winning campaign ending")
    end = integers(raw_end, ("battles", "slot_bytes"))
    result = integers(raw_result, ("stage", "outcome", "commands", "enemy", "fallen", "objectives", "slot_bytes"))
    require(result["stage"] == 7 and result["outcome"] == 1 and end["battles"] == 7 and
            0 < int(begin["slot_bytes"]) <= SRAM and 0 < result["slot_bytes"] <= SRAM and
            0 < end["slot_bytes"] <= SRAM and result["commands"] > 0 and result["enemy"] > 0 and
            integers(gameplay, ("battles", "slot_bytes")) == end and int(gameplay["rdram"]) == RDRAM and
            int(gameplay["commands"]) == result["commands"] and int(gameplay["enemy_commands"]) == result["enemy"],
            "Twin Gate result and campaign summary disagree")
    end["gameplay_hash"] = int(gameplay["hash"])
    require(end["gameplay_hash"] > 0, "campaign summary lacks a gameplay hash")

    timing = {}
    for index, line in enumerate(lines):
        if not line.startswith("GRANDLEON_N64_BOARD_TIMING "):
            continue
        row = fields(line)
        name = row["context"]
        require(route[-1] < index < aftermath and row["stage"] == "7" and
                name in CONTEXTS and name not in timing, "timing record is misplaced, repeated or for another context")
        timing[name] = integers(row, TIMING_FIELDS)
        validate_timing(name, timing[name])
    require(set(timing) == set(CONTEXTS), "missing Twin Gate timing contexts")
    for name, stats in timing.items():
        require(stats["intervals"] <= timing["all"]["intervals"] and stats["submissions"] <= timing["all"]["submissions"],
                f"{name} sample count exceeds the route")
    return {
        "opening_slot_bytes": int(begin["slot_bytes"]), "board": board, "victory": result, "ending": end,
        "board_open_heap": memory, "retained_keep_commands_bytes": keep["retained_bytes"],
        "retained_ground_commands_bytes": retained_ground, "timing": timing,
    }


def compare(baseline, candidate):
    for key in ("schema", "emulator", "starting_sram_sha256", "opening_slot_bytes", "board", "victory", "ending"):
        require(candidate[key] == baseline[key], f"comparison requires a matched {key}")
    require(candidate["schema"] == SCHEMA, "unknown Twin Gate metrics schema")
    failures, warnings, changes = [], [], {}
    for name in ("settled", "camera"):
        old, new = baseline["timing"][name], candidate["timing"][name]
        validate_timing(name, old)
        validate_timing(name, new)
        require((old["intervals"], old["submissions"]) == (new["intervals"], new["submissions"]),
                f"{name} timing sample counts differ")
        changed = {}
        for label, key in (("update_interval", "interval_avg_us"), ("cpu_submission", "submit_avg_us")):
            relative = Fraction(new[key], old[key]) - 1
            changed[label + "_delta_percent"] = round(float(relative * 100), 3)
            if relative > MEAN_TOLERANCE:
                failures.append(f"{name}: {label.replace('_', ' ')} mean grew by more than 3%")
        peak = new["interval_max_us"] - old["interval_max_us"]
        changed["longest_update_interval_delta_us"] = peak
        changed["intervals_over_40ms_delta"] = new["intervals_over_40ms"] - old["intervals_over_40ms"]
        if peak >= RETRACE_US:
            warnings.append(f"{name}: longest update interval grew by at least one nominal retrace; repeat the run")
        changes[name] = changed
    old_heap, new_heap = baseline["board_open_heap"], candidate["board_open_heap"]
    old_ground = baseline.get("retained_ground_commands_bytes", 0)
    new_ground = candidate.get("retained_ground_commands_bytes", 0)
    validate_heap(old_heap, baseline["retained_keep_commands_bytes"], old_ground)
    validate_heap(new_heap, candidate["retained_keep_commands_bytes"], new_ground)
    return {
        "baseline_rom": baseline["rom_sha256"], "candidate_rom": candidate["rom_sha256"],
        "passed": not failures, "failures": failures, "warnings": warnings, "timing": changes,
        "board_open_free_bytes": new_heap["free"],
        "board_open_free_delta_bytes": new_heap["free"] - old_heap["free"],
        "retained_keep_commands_delta_bytes": candidate["retained_keep_commands_bytes"]
        - baseline["retained_keep_commands_bytes"],
        "retained_ground_commands_delta_bytes": new_ground - old_ground,
    }


def record(rom, seed, output):
    require(seed.stat().st_size == SRAM, "provide the 32 KiB pre-Twin Gate SRAM image")
    require(not output.exists() or (output.is_dir() and not any(output.iterdir())), "output directory must be empty")
    output.mkdir(parents=True, exist_ok=True)
    staged_rom = output / "grandleon_pyrite_game.z64"
    saves = output / "saves"
    cartridge = saves / "Nintendo 64" / "grandleon_pyrite_game.ram"
    cartridge.parent.mkdir(parents=True)
    shutil.copyfile(rom, staged_rom)
    shutil.copyfile(seed, cartridge)
    rom_hash, starting_sram = digest(staged_rom), digest(cartridge)
    runner = Path(__file__).resolve().parents[2] / "ares/run-ares.sh"
    env = {
        **os.environ, "GRANDLEON_N64_BUILD_DIR": str(output), "GRANDLEON_N64_ARES_SAVES": str(saves),
        "GRANDLEON_N64_ARES_LOG": "twin-gate.log", "GRANDLEON_N64_ARES_INPUT_SEQUENCE": "",
        "GRANDLEON_N64_ARES_SECOND_CONTROLLER": "0", "GRANDLEON_N64_ARES_AUDIO_DRIVER": "None",
        "GRANDLEON_ARES_SCREENSHOT_AFTER": "", "GRANDLEON_N64_ARES_FILM_AFTER": "",
        "GRANDLEON_N64_ARES_ALLOW_TIMEOUT": "0", "GRANDLEON_N64_ARES_LINGER": "0",
        "GRANDLEON_N64_ARES_RECORD_IMAGE": "1", "GRANDLEON_N64_ARES_MIN_CHECKS": "0",
        "GRANDLEON_N64_ARES_REQUIRE": "^RESULT PASS PYRITE_GAMEPLAY",
    }
    with (output / "runner.log").open("w") as log:
        subprocess.run([str(runner), str(staged_rom)], env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
    require(digest(staged_rom) == rom_hash, "ROM changed while the capture was running")
    image, revision = (output / "ares/run-image.txt").read_text().splitlines()
    require(re.fullmatch(r"sha256:[0-9a-f]{64}", image) and re.fullmatch(r"[0-9a-f]{40}", revision),
            "capture lacks immutable ares provenance")
    log_path = output / "ares/twin-gate.log"
    report = {
        "schema": SCHEMA, "rom_sha256": rom_hash, "starting_sram_sha256": starting_sram,
        "emulator": {"image_id": image, "commit": revision, "rdp": "paraLLEl-RDP", "audio_driver": "None"},
        "log_sha256": digest(log_path), **parse_log(log_path.read_text()),
    }
    (output / "twin-gate-metrics.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    capture = commands.add_parser("record")
    capture.add_argument("rom", type=Path)
    capture.add_argument("seed_sram", type=Path)
    capture.add_argument("output", type=Path)
    capture.add_argument("--baseline", type=Path)
    comparison = commands.add_parser("compare")
    comparison.add_argument("baseline", type=Path)
    comparison.add_argument("candidate", type=Path)
    args = parser.parse_args()
    baseline = json.loads(args.baseline.read_text()) if args.baseline is not None else None
    if args.action == "record":
        candidate = record(args.rom.resolve(), args.seed_sram.resolve(), args.output.resolve())
        if baseline is None:
            print(json.dumps(candidate, indent=2))
            return 0
    else:
        candidate = json.loads(args.candidate.read_text())
    result = compare(baseline, candidate)
    if args.action == "record":
        (args.output / "twin-gate-comparison.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except subprocess.CalledProcessError as error:
        raise SystemExit(f"twin_gate_metrics: ares runner exited {error.returncode}. See runner.log.") from error
    except (OSError, KeyError, TypeError, ValueError) as error:
        raise SystemExit(f"twin_gate_metrics: {error}") from error
