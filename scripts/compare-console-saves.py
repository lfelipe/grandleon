#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compare raw PlayStation memory-card or Nintendo 64 SRAM dumps."""

import argparse
import hashlib
import json
from pathlib import Path


DUMP_BYTES = {"ps1": 128 * 1024, "n64": 32 * 1024}
PS1_FRAME_BYTES = 128


def read_dump(path, size):
    with path.open("rb") as source:
        data = source.read(size + 1)
    if len(data) != size:
        raise ValueError(f"{path} must be a raw {size}-byte dump")
    return {"file": path.name, "bytes": size, "sha256": hashlib.sha256(data).hexdigest()}, data


def describe_changes(offsets, platform):
    ranges = []
    for offset in offsets:
        if ranges and offset == ranges[-1]["offset"] + ranges[-1]["bytes"]:
            ranges[-1]["bytes"] += 1
        else:
            ranges.append({"offset": offset, "bytes": 1})
    changes = {"changed_bytes": len(offsets), "ranges": ranges}
    if platform == "ps1":
        changes["physical_frames"] = sorted({offset // PS1_FRAME_BYTES for offset in offsets})
    return changes


def changed_offsets(first, second):
    return [index for index, (old, new) in enumerate(zip(first, second, strict=True)) if old != new]


def compare(platform, before_path, captured_path, reference_path=None, recovery_path=None):
    size = DUMP_BYTES[platform]
    before_id, before = read_dump(before_path, size)
    captured_id, captured = read_dump(captured_path, size)
    offsets = changed_offsets(before, captured)
    result = {
        "platform": platform,
        "before": before_id,
        "captured": captured_id,
        "before_to_captured": describe_changes(offsets, platform),
    }

    if reference_path is not None:
        reference_id, reference = read_dump(reference_path, size)
        other_values = [offset for offset in offsets if captured[offset] != reference[offset]]
        if not offsets:
            comparison = "matches_before"
        elif captured == reference:
            comparison = "matches_completed_reference"
        elif other_values:
            comparison = "contains_other_values"
        else:
            comparison = "mix_of_before_and_reference_bytes"
        result["completed_reference"] = reference_id
        result["reference_comparison"] = comparison
        result["changes_matching_neither_endpoint"] = describe_changes(other_values, platform)

    if recovery_path is not None:
        recovery_id, recovered = read_dump(recovery_path, size)
        result["after_recovery"] = recovery_id
        result["captured_to_after_recovery"] = describe_changes(changed_offsets(captured, recovered), platform)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=DUMP_BYTES)
    parser.add_argument("before", type=Path, help="dump before the operation")
    parser.add_argument("captured", type=Path, help="dump immediately after the operation or interruption")
    parser.add_argument("--completed-reference", type=Path, help="matching dump after a successful operation")
    parser.add_argument("--after-recovery", type=Path, help="dump after the cold recovery attempt")
    args = parser.parse_args()
    try:
        result = compare(args.platform, args.before, args.captured, args.completed_reference, args.after_recovery)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
