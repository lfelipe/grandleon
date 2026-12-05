#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Report and compare PS1 Three Courts display submissions and memory use."""
import argparse
from bisect import bisect_right
from collections import Counter, deque
import csv
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import re
from statistics import median

CPU_HZ = 33_868_800
RETRACE_CYCLES = CPU_HZ // 60
MAIN_RAM_CAPACITY = 2 * 1024 * 1024
TEXTURE_CAPACITY = 704 * 512 * 2
PHASES = ("room", "horizontal", "vertical")
STILLS = ("closed", "entry", "far-corner")
SCHEMA = "grandleon.ps1-castle-metrics.v1"
DISPLAY_OBSERVER = "PlayStation display flip, emulated CPU cycles"
LEGACY_DISPLAY_OBSERVER = "PutDispEnv execution, emulated CPU cycles"
RATE_TOLERANCE = Fraction(3, 100)
TARGET_GAIN = Fraction(1, 10)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def read_rows(path, fields):
    with path.open(newline="") as file:
        rows = csv.DictReader(file)
        require(rows.fieldnames == fields, f"{path.name} has an unexpected header")
        for row in rows:
            require(set(row) == set(fields) and all(value for value in row.values()),
                    f"{path.name} has a missing or extra field")
            yield row


def read_timing(capture):
    windows = {}
    previous_end = 0
    for row in read_rows(capture / "scroll-windows.csv", ["phase", "first_update", "end_update"]):
        phase = row["phase"]
        first, end = int(row["first_update"]), int(row["end_update"])
        require(phase in PHASES and phase not in windows and previous_end <= first < end,
                "invalid or overlapping timing windows")
        windows[phase] = (first, end)
        previous_end = end
    require(tuple(windows) == PHASES, "trace must declare all three timing windows in order")

    samples = {phase: [] for phase in PHASES}
    events = []
    previous_cycle, previous_update = -1, -1
    rows = read_rows(capture / "scroll-swaps.csv", ["index", "phase", "cycle", "update"])
    for index, row in enumerate(rows):
        require(int(row["index"]) == index, "missing or reordered display sample")
        phase, cycle, update = row["phase"], int(row["cycle"]), int(row["update"])
        expected = next((tag for tag, (first, end) in windows.items() if first <= update < end), "outside")
        require(phase == expected, "display sample lies outside its phase")
        require(cycle > previous_cycle and update >= previous_update,
                "display sample clocks or updates are out of order")
        events.append((cycle, update))
        if phase != "outside":
            samples[phase].append(index)
        previous_cycle, previous_update = cycle, update

    measured = {}
    for phase, indexes in samples.items():
        require(len(indexes) >= 3, f"{phase} needs at least two complete display holds")
        first, end = windows[phase]
        low, high = indexes[0], indexes[-1]
        require(low > 0 and high + 1 < len(events) and events[low - 1][1] < first and events[high + 1][1] >= end,
                f"{phase} needs a recorded display sample before and after its update window")
        observed = events[low:high + 1]
        before = events[low - 1]
        entry_hold = observed[0][0] - before[0]
        holds = [b[0] - a[0] for a, b in zip(observed, observed[1:])]
        span = observed[-1][0] - observed[0][0]
        longest = max(holds)
        longest_index = holds.index(longest)
        # Round to nominal retraces so clock drift does not split a hold across buckets.
        hold_counts = Counter((2 * hold + RETRACE_CYCLES) // (2 * RETRACE_CYCLES) for hold in holds)
        measured[phase] = {
            "window": [first, end], "first_sample_update": observed[0][1],
            "last_sample_update": observed[-1][1], "intervals": len(holds),
            "span_cycles": span, "longest_hold_cycles": longest,
            "mean_fps": round(len(holds) * CPU_HZ / span, 4),
            "longest_hold_ms": round(longest * 1000 / CPU_HZ, 4),
            "longest_hold_updates": [observed[longest_index][1], observed[longest_index + 1][1]],
            "entry_hold": {"cycles": entry_hold, "ms": round(entry_hold * 1000 / CPU_HZ, 4),
                           "updates": [before[1], observed[0][1]]},
            "hold_counts_by_retrace": {str(retraces): count for retraces, count in sorted(hold_counts.items())},
            "holds_at_least_four_retraces": sum(count for retraces, count in hold_counts.items() if retraces >= 4),
        }
    return measured


def read_display_deadlines(capture, phases):
    path = capture / "display-deadlines.csv"
    events = [(row["event"], int(row["update"]), int(row["retrace"]), int(row["cycle"]), int(row["image_tick"]))
              for row in read_rows(path, ["event", "update", "retrace", "cycle", "image_tick", "mode"])]
    kinds = {"update", "vsync", "clear", "submit", "ready", "display"}
    require(all(kind in kinds for kind, *_ in events) and all(
        a[1] <= b[1] and a[2] <= b[2] and a[3] <= b[3] for a, b in zip(events, events[1:])
    ), "display deadline events are unknown or out of order")
    vsync = [cycle for kind, _, _, cycle, _ in events if kind == "vsync"]
    require(len(vsync) >= 2 and all(abs(b - a - RETRACE_CYCLES) < RETRACE_CYCLES // 1000
                                   for a, b in zip(vsync, vsync[1:])), "invalid GPU retrace sequence")
    swap_rows = read_rows(capture / "scroll-swaps.csv", ["index", "phase", "cycle", "update"])
    require([(update, cycle) for kind, update, _, cycle, _ in events if kind == "display"] ==
            [(int(row["update"]), int(row["cycle"])) for row in swap_rows],
            "deadline display events disagree with the swap trace")

    clear, submitted, previous_display = None, None, None
    ready_draws = deque()
    draws = {phase: [] for phase in PHASES}
    for kind, update, retrace, cycle, image_tick in events:
        if kind == "clear":
            require(clear is None, "ordering table cleared twice before submission")
            clear = (update, cycle)
        elif kind == "submit":
            require(clear is not None and submitted is None, "submission needs an ordering table and an idle GPU")
            submitted = (*clear, cycle)
            clear = None
        elif kind == "ready":
            require(submitted is not None, "GPU completion needs a submission")
            ready_draws.append((*submitted, cycle))
            submitted = None
        elif kind == "display":
            index = bisect_right(vsync, cycle) - 1
            previous, previous_display = previous_display, (index, retrace)
            if not ready_draws:
                require(previous is None, "display flip is missing a completed GPU submission")
                continue
            build_update, clear_cycle, submit_cycle, ready_cycle = ready_draws.popleft()
            phase = next((tag for tag, stats in phases.items()
                          if stats["window"][0] <= update < stats["window"][1]), None)
            if phase is None or previous is None:
                continue
            hold = index - previous[0]
            age = retrace - image_tick
            require(previous[0] >= 0 and hold == retrace - previous[1] and hold > 0 and age > 0,
                    "display hold disagrees with the GPU retraces or uses an invalid snapshot tick")
            late = None
            if hold >= 3:
                deadline = vsync[index - 1]
                stage = next((label for label, edge in (("before_build", clear_cycle),
                              ("building_packets", submit_cycle), ("submitted", ready_cycle))
                              if edge >= deadline), "ready")
                late = {"update": update, "build_update": build_update, "hold_retraces": hold,
                        "stage_at_last_miss": stage, "ready_delta_cycles": ready_cycle - deadline}
            draws[phase].append((age, submit_cycle - clear_cycle, ready_cycle - submit_cycle, late))

    summary = {}
    for phase, samples in draws.items():
        require(len(samples) == phases[phase]["intervals"] + 1,
                f"{phase} deadline trace needs every display sample")
        ages, build_cycles, gpu_cycles, _ = zip(*samples)
        summary[phase] = {
            "draws": len(samples), "snapshot_ages": dict(sorted(Counter(ages).items())),
            "median_packet_build_ms": round(median(build_cycles) * 1000 / CPU_HZ, 4),
            "median_submission_to_ready_ms": round(median(gpu_cycles) * 1000 / CPU_HZ, 4),
            "late_draws": [sample[3] for sample in samples if sample[3] is not None],
        }
    return {"trace_sha256": digest(path), "phases": summary}


def read_renderer_cycles(path, phases):
    samples = {phase: {} for phase in PHASES}
    visibility_updates = {}
    previous = ("", -1)
    for row in read_rows(path, ["function", "update", "calls", "cycles"]):
        name, update = row["function"], int(row["update"])
        calls, cycles = int(row["calls"]), int(row["cycles"])
        phase = next((tag for tag, stats in phases.items()
                      if stats["window"][0] <= update < stats["window"][1]), None)
        require(re.fullmatch(r"[a-z_][a-z0-9_]*", name) and phase and calls > 0 and cycles > 0
                and (name, update) > previous, "invalid renderer cycle sample")
        samples[phase].setdefault(name, []).append((calls, cycles))
        if name == "cache_world_visibility":
            visibility_updates[update] = (calls, cycles, phase)
        previous = (name, update)
    require(any(samples.values()), "renderer cycle trace contained no calls")
    profile = {
        "observer": "linked function entry to return, inclusive emulated CPU cycles",
        "trace_sha256": digest(path),
        "phases": {
            phase: {
                name: {
                    "sampled_updates": len(rows),
                    "calls": sum(calls for calls, _ in rows),
                    "mean_ms_per_sampled_update": round(sum(cycles for _, cycles in rows) * 1000
                                                        / (len(rows) * CPU_HZ), 4),
                    "peak_ms_per_sampled_update": round(max(cycles for _, cycles in rows) * 1000 / CPU_HZ, 4),
                }
                for name, rows in functions.items()
            }
            for phase, functions in samples.items()
        },
    }
    meshes = path.with_name("visibility-meshes.csv")
    if meshes.is_file():
        profile["visibility_meshes"] = read_visibility_meshes(meshes, visibility_updates)
    return profile


def read_visibility_meshes(path, visibility_updates):
    phases = {phase: {} for phase in PHASES}
    calls_by_update, cycles_by_update = Counter(), Counter()
    previous_update = -1
    for row in read_rows(path, ["update", "mesh", "cycles"]):
        update, mesh, cycles = int(row["update"]), row["mesh"], int(row["cycles"])
        require(update >= previous_update and update in visibility_updates and cycles > 0
                and re.fullmatch(r"0x80[01][0-9a-f]{5}", mesh) and int(mesh, 16) % 4 == 0,
                "invalid visibility mesh sample")
        calls_by_update[update] += 1
        cycles_by_update[update] += cycles
        phase = visibility_updates[update][2]
        totals = phases[phase].setdefault(mesh, {"calls": 0, "cycles": 0})
        totals["calls"] += 1
        totals["cycles"] += cycles
        previous_update = update
    require(visibility_updates and all(
        (calls_by_update[update], cycles_by_update[update]) == (calls, cycles)
        for update, (calls, cycles, _) in visibility_updates.items()
    ), "visibility mesh trace disagrees with renderer calls or cycles")
    return {"trace_sha256": digest(path), "phases": phases}


def read_presented_frames(capture, phases):
    frames = {phase: {} for phase in PHASES}
    for path in sorted(capture.glob("presented-*.bin")):
        match = re.fullmatch(r"presented-(\d{3})\.bin", path.name)
        require(match is not None and path.stat().st_size == 320 * 240 * 2,
                f"invalid presented framebuffer: {path.name}")
        update = int(match[1])
        phase = next((tag for tag, stats in phases.items()
                      if stats["window"][0] <= update < stats["window"][1]), None)
        require(phase is not None, f"presented framebuffer lies outside the timing windows: {path.name}")
        frames[phase][match[1]] = digest(path)
    require(all(frames.values()), "presented frame trace needs samples in each timing window")
    return frames


def read_packet_types(path, phases):
    profile = {phase: {"draws": 0, "opcodes": {}} for phase in PHASES}
    previous_draw, previous_update, previous_opcode = 0, -1, ""
    for row in read_rows(path, ["draw", "update", "opcode", "packets", "bytes"]):
        draw, update = int(row["draw"]), int(row["update"])
        opcode = row["opcode"]
        packets, size = int(row["packets"]), int(row["bytes"])
        phase = next((tag for tag, stats in phases.items()
                      if stats["window"][0] <= update < stats["window"][1]), None)
        require(phase and draw > 0 and re.fullmatch(r"[0-9a-f]{2}", opcode)
                and (draw, opcode) > (previous_draw, previous_opcode)
                and update >= previous_update and (draw != previous_draw or update == previous_update)
                and packets > 0 and size % 4 == 0 and 8 * packets <= size <= 1024 * packets,
                "invalid DMA packet type sample")
        phase_totals = profile[phase]
        if draw != previous_draw:
            phase_totals["draws"] += 1
        totals = phase_totals["opcodes"].setdefault(opcode, {"packets": 0, "bytes": 0})
        totals["packets"] += packets
        totals["bytes"] += size
        previous_draw, previous_update, previous_opcode = draw, update, opcode
    require(all(totals["draws"] for totals in profile.values()), "missing phase in DMA packet type trace")
    return {
        "observer": "nonempty DMA packets at DrawOTag, grouped by first GP0 opcode",
        "trace_sha256": digest(path),
        "phases": profile,
    }


def read_ordered_packets(capture, phases):
    streams = {phase: {} for phase in PHASES}
    ordinals = {}
    for path in sorted(capture.glob("ot-*-*.bin")):
        match = re.fullmatch(r"ot-(0|[1-9][0-9]*)-(0|[1-9][0-9]*)\.bin", path.name)
        require(match is not None, f"invalid ordered DMA capture name: {path.name}")
        update, ordinal = int(match[1]), int(match[2])
        phase = next((tag for tag, stats in phases.items()
                      if stats["window"][0] <= update < stats["window"][1]), None)
        require(phase is not None, f"ordered DMA capture lies outside the timing windows: {path.name}")
        data = path.read_bytes()
        offset = 0
        while offset < len(data):
            words = data[offset]
            offset += 1 + 4 * words
            require(words > 0 and offset <= len(data), f"invalid ordered DMA packet: {path.name}")
        streams[phase][f"{update}-{ordinal}"] = hashlib.sha256(data).hexdigest()
        ordinals.setdefault(update, set()).add(ordinal)
    require(all(streams.values()), "ordered DMA captures need submissions in each timing window")
    require(all(max(indexes) == len(indexes) - 1 for indexes in ordinals.values()),
            "ordered DMA capture is missing a submission at an update")
    return streams


def measure(capture, build, scene, emulator, *, ordered_packets=False):
    source = json.loads(scene.read_text())
    players = source["local_players"]
    require((source["width"], source["height"]) == (32, 24) and players in (1, 2),
            "comparison uses a 32×24 Three Courts scene for one or two seats")
    stage = build / "stages/01"
    manifest_path = stage / "build-manifest.json"
    manifest = json.loads(manifest_path.read_text())
    disc = json.loads((capture / "disc-verification.txt").read_text())
    require(disc["boot_stage"] == "STG01.EXE", "the verified disc must boot the measured stage")
    scene_hash = digest(scene)
    require(scene_hash == digest(stage / ("one.json" if players == 1 else "two.json")),
            "scene bytes do not match the measured stage")
    cue = build / "game.cue"
    require(re.findall(r'(?im)^\s*FILE\s+"([^"]+)"\s+BINARY\s*$', cue.read_text()) == ["game.bin"],
            "CUE does not reference the verified campaign BIN")
    identities = {
        "game.bin": digest(build / "game.bin"),
        "game.cue": digest(cue),
        "grandleon_mipsync.elf": digest(stage / "build/grandleon_mipsync.elf"),
        "grandleon_mipsync.exe": disc["verified_stages"]["STG01.EXE"],
    }
    require(identities["game.bin"] == disc["campaign_bin_sha256"], "campaign BIN changed after disc verification")
    for artifact, expected in identities.items():
        require(manifest["artifacts"][artifact]["sha256"] == expected,
                f"build manifest does not match the measured {artifact}")
    require(re.fullmatch(r"sha256:[0-9a-f]{64}", emulator), "record the exact Docker image ID")

    log = (capture / "emulator.log").read_text()
    messages = {line.rstrip() for line in log.splitlines()}
    require(f"MIPSYNC_MODULAR_CASTLE_PASS explored=9 total=170 players={players}" in messages
            and f"MIPSYNC_MODULAR_SCROLL_PASS cursor=31,23 explored=9 players={players}" in messages,
            "capture did not complete the controller route")
    watermark = re.findall(r"(?m)^MIPSYNC_PACKET_WATERMARK players=(\d+) peak=(\d+) capacity=(\d+) draws=(\d+)\s*$", log)
    require(len(watermark) == 1, "capture must contain one packet watermark")
    observed_players, peak, capacity, draws = map(int, watermark[0])
    ram, vram = manifest["main_ram"], manifest["scene"]["vram"]
    require(observed_players == players and capacity == ram["packet_bytes_per_frame"] and draws > 0,
            "packet measurement does not match the linked stage")
    require(vram["texture_bytes"] + vram["vram_reserved_bytes"] == TEXTURE_CAPACITY,
            "texture bookkeeping does not match the stage VRAM budget")
    memory = {
        "ram": {"bytes": ram["playable_slice_committed_bytes"], "capacity": ram["main_ram_bytes"]},
        "texture_vram": {"bytes": vram["texture_bytes"], "capacity": TEXTURE_CAPACITY},
        "packets": {"bytes": peak, "capacity": capacity, "draws": draws},
    }
    validate_memory(memory)
    frames = {}
    for name in STILLS:
        still = capture / f"castle-{name}.bin"
        require(still.stat().st_size == 320 * 240 * 2, f"incomplete {name} checkpoint framebuffer")
        frames[name] = digest(still)
    result = {
        "schema": SCHEMA, "players": players, "cpu_hz": CPU_HZ,
        "observer": DISPLAY_OBSERVER,
        "scene_sha256": scene_hash, "probe_sha256": digest(Path(__file__).with_name("modular_castle_probe.lua")),
        "emulator_image_id": emulator, "identities": identities, "stills": frames,
        "trace_sha256": digest(capture / "scroll-swaps.csv"),
        "windows_sha256": digest(capture / "scroll-windows.csv"),
        "memory": memory, "phases": read_timing(capture),
    }
    renderer_cycles = capture / "renderer-cycles.csv"
    if renderer_cycles.is_file():
        result["renderer_profile"] = read_renderer_cycles(renderer_cycles, result["phases"])
    packet_types = capture / "packet-types.csv"
    if packet_types.is_file():
        result["packet_profile"] = read_packet_types(packet_types, result["phases"])
    if (capture / "display-deadlines.csv").is_file():
        result["display_deadlines"] = read_display_deadlines(capture, result["phases"])
    if ordered_packets:
        result["ordered_packets"] = read_ordered_packets(capture, result["phases"])
    if any(capture.glob("presented-*.bin")):
        result["presented_frames"] = read_presented_frames(capture, result["phases"])
    return result


def validate_memory(memory):
    require(memory["ram"]["capacity"] == MAIN_RAM_CAPACITY and memory["texture_vram"]["capacity"] == TEXTURE_CAPACITY,
            "report RAM or texture VRAM capacity differs from the PS1 budget")
    for name in ("ram", "texture_vram", "packets"):
        usage = memory[name]
        require(0 < usage["bytes"] <= usage["capacity"], f"{name} exceeds its budget or has no measurement")


def compare(baseline, candidate, *, target_phase=None):
    if target_phase is not None:
        require(target_phase in PHASES, "unknown target phase")
        require(all(set(report["stills"]) == set(STILLS) for report in (baseline, candidate)),
                "target comparison needs all three checkpoint stills")
    require(all(report["observer"] in (DISPLAY_OBSERVER, LEGACY_DISPLAY_OBSERVER)
                for report in (baseline, candidate)), "unknown display observer")
    for field in ("schema", "players", "cpu_hz", "scene_sha256", "probe_sha256", "emulator_image_id"):
        require(baseline[field] == candidate[field], f"comparison needs a matched {field}")
    require(candidate["schema"] == SCHEMA and candidate["cpu_hz"] == CPU_HZ, "unknown timing report schema")
    validate_memory(baseline["memory"])
    validate_memory(candidate["memory"])
    failures, warnings, phases, memory = [], [], {}, {}
    missing_entry_hold = False
    for phase in PHASES:
        old, new = (report["phases"][phase] for report in (baseline, candidate))
        require(old["window"] == new["window"], f"{phase} window differs from the baseline")
        for stats in (old, new):
            require(stats["intervals"] >= 2 and 0 < stats["longest_hold_cycles"] <= stats["span_cycles"],
                    f"{phase} has invalid hold or interval counts")
        relative_rate = Fraction(new["intervals"] * old["span_cycles"], old["intervals"] * new["span_cycles"])
        hold_delta = new["longest_hold_cycles"] - old["longest_hold_cycles"]
        hold_steps = round(Fraction(hold_delta, RETRACE_CYCLES))
        phases[phase] = {
            "fps_delta_percent": round(float((relative_rate - 1) * 100), 3),
            "interval_delta": new["intervals"] - old["intervals"],
            "hold_delta_ms": round(hold_delta * 1000 / CPU_HZ, 4),
            "approximate_hold_delta_retraces": hold_steps,
        }
        long_holds = "holds_at_least_four_retraces"
        if long_holds in old and long_holds in new:
            phases[phase]["long_hold_count_delta"] = new[long_holds] - old[long_holds]
        histogram = "hold_counts_by_retrace"
        if histogram in old and histogram in new:
            phases[phase]["hold_count_delta_by_retrace"] = {
                retraces: new[histogram].get(retraces, 0) - old[histogram].get(retraces, 0)
                for retraces in sorted(old[histogram].keys() | new[histogram].keys(), key=int)
            }
        if relative_rate < 1 - RATE_TOLERANCE:
            failures.append(f"{phase}: observed cadence fell by more than 3%")
        if phase == target_phase and relative_rate < 1 + TARGET_GAIN:
            failures.append(f"{phase}: observed cadence improved by less than 10%")
        if hold_steps >= 2:
            failures.append(f"{phase}: longest hold grew by at least two nominal retraces")
        elif hold_steps == 1:
            warnings.append(f"{phase}: longest hold grew by one nominal retrace; repeat the matched run")
        for stats in (old, new):
            if "entry_hold" in stats:
                before, first = stats["entry_hold"]["updates"]
                begin, end = stats["window"]
                require(stats["entry_hold"]["cycles"] > 0 and before < begin <= first < end
                        and first == stats["first_sample_update"],
                        f"{phase} has an invalid entry hold")
        if "entry_hold" in old and "entry_hold" in new:
            entry_delta = new["entry_hold"]["cycles"] - old["entry_hold"]["cycles"]
            entry_steps = round(Fraction(entry_delta, RETRACE_CYCLES))
            phases[phase]["entry_hold_delta_ms"] = round(entry_delta * 1000 / CPU_HZ, 4)
            phases[phase]["approximate_entry_hold_delta_retraces"] = entry_steps
            if entry_steps >= 2:
                failures.append(f"{phase}: entry hold grew by at least two nominal retraces")
            elif entry_steps == 1:
                warnings.append(f"{phase}: entry hold grew by one nominal retrace. Repeat the matched run")
        elif "entry_hold" in old or "entry_hold" in new:
            missing_entry_hold = True
    if missing_entry_hold:
        warnings.append("entry holds could not be compared for every phase. Remeasure the older capture")
    for name in ("ram", "texture_vram", "packets"):
        old, new = (report["memory"][name] for report in (baseline, candidate))
        memory[name] = {
            "used_delta_bytes": new["bytes"] - old["bytes"],
            "headroom_bytes": new["capacity"] - new["bytes"],
            "capacity_delta_bytes": new["capacity"] - old["capacity"],
        }
    changed_stills = [name for name, value in baseline["stills"].items() if candidate["stills"][name] != value]
    if target_phase is not None and changed_stills:
        failures.append("target comparison requires unchanged checkpoint stills")
    old_frames, new_frames = (report.get("presented_frames") for report in (baseline, candidate))
    presented = {}
    if old_frames is not None and new_frames is not None:
        for phase in PHASES:
            old, new = old_frames[phase], new_frames[phase]
            shared = old.keys() & new.keys()
            changed = sorted(int(update) for update in shared if old[update] != new[update])
            presented[phase] = {"baseline_samples": len(old), "candidate_samples": len(new),
                                "matched_updates": len(shared), "changed_updates": changed}
            if not shared:
                message = f"{phase}: no presented frame samples share an update"
                (failures if phase == target_phase else warnings).append(message)
            elif changed and phase == target_phase:
                failures.append(f"{phase}: target comparison requires unchanged presented frames")
    elif old_frames is not None or new_frames is not None:
        (failures if target_phase else warnings).append("presented frames were recorded by only one capture")
    result = {
        "players": candidate["players"], "baseline_bin": baseline["identities"]["game.bin"],
        "candidate_bin": candidate["identities"]["game.bin"],
        "passed": not failures, "failures": failures, "warnings": warnings,
        "phases": phases, "memory": memory,
        "changed_stills": changed_stills,
    }
    if presented:
        result["presented_frames"] = presented
    if "ordered_packets" in baseline or "ordered_packets" in candidate:
        result["ordered_packets"] = {}
        for phase in PHASES:
            old, new = (report.get("ordered_packets", {}).get(phase, {}) for report in (baseline, candidate))
            shared = old.keys() & new.keys()
            changed = sorted([int(part) for part in draw.split("-")]
                             for draw in shared if old[draw] != new[draw])
            result["ordered_packets"][phase] = {
                "baseline_draws": len(old), "candidate_draws": len(new), "matched_draws": len(shared),
                "byte_identical_draws": len(shared) - len(changed), "changed_draws": changed,
            }
    if target_phase is not None:
        result["target"] = {"phase": target_phase, "minimum_gain_percent": int(TARGET_GAIN * 100)}
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    report = commands.add_parser("measure")
    report.add_argument("capture", type=Path)
    report.add_argument("build", type=Path)
    report.add_argument("scene", type=Path)
    report.add_argument("image_id")
    report.add_argument("--ordered-packets", action="store_true", help="record ordered DMA capture hashes")
    comparison = commands.add_parser("compare")
    comparison.add_argument("baseline", type=Path)
    comparison.add_argument("candidate", type=Path)
    comparison.add_argument("--target-phase", choices=PHASES,
                            help="require 10%% higher cadence, matching stills and matching shared frames if both sampled")
    args = parser.parse_args()
    result = (measure(args.capture, args.build, args.scene, args.image_id,
                      ordered_packets=args.ordered_packets) if args.action == "measure"
              else compare(json.loads(args.baseline.read_text()), json.loads(args.candidate.read_text()),
                           target_phase=args.target_phase))
    print(json.dumps(result, indent=2))
    return 0 if result.get("passed", True) else 1


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (KeyError, OSError, TypeError, ValueError) as error:
        raise SystemExit(f"castle_metrics: {error}") from error
