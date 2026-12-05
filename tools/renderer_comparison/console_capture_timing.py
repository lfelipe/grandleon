#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Measure visible image holds in a progressive console capture."""

import argparse
from bisect import bisect_left
from collections import Counter
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import re
import subprocess


def probe_video(video):
    command = [
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_streams", "-show_frames",
        "-show_entries", "stream=width,height,time_base,field_order:frame=pts,interlaced_frame,repeat_pict",
        "-of", "json", str(video),
    ]
    metadata = json.loads(subprocess.check_output(command))
    streams = metadata.get("streams", [])
    if len(streams) != 1:
        raise ValueError("Expected one selected video stream")
    stream = streams[0]
    frames = metadata.get("frames", [])
    if (stream.get("field_order") not in (None, "unknown", "progressive") or
            any(frame.get("interlaced_frame") or frame.get("repeat_pict") for frame in frames)):
        raise ValueError("Expected progressive frames without repeated fields")
    if any("pts" not in frame for frame in frames):
        raise ValueError("Every capture frame needs a presentation timestamp")
    return stream, [int(frame["pts"]) for frame in frames]


def check_timestamps(timestamps, time_base, rate):
    if len(timestamps) < 3:
        raise ValueError("The recording needs at least three timestamped frames")
    period = 1 / rate
    tolerance = max(time_base, period / 20)
    steps = [(second - first) * time_base for first, second in zip(timestamps, timestamps[1:])]
    for index, step in enumerate(steps, 1):
        if abs(step - period) > tolerance or not period / 2 < step < period * 3 / 2:
            raise ValueError(f"Capture frame {index} is not one declared retrace after frame {index - 1}")
    elapsed = sum(steps)
    expected_elapsed = (len(timestamps) - 1) * period
    if abs(elapsed - expected_elapsed) > time_base + expected_elapsed / 100:
        raise ValueError("Capture timestamps drift from the declared retrace rate")
    return (len(timestamps) - 1) / elapsed


def frame_hashes(video, crop, width, height):
    filters = "format=rgb24"
    if crop:
        x, y, cropped_width, cropped_height = crop
        if (min(x, y) < 0 or min(cropped_width, cropped_height) < 1 or
                x + cropped_width > width or y + cropped_height > height):
            raise ValueError("The crop must fit inside the captured image")
        width, height = cropped_width, cropped_height
        filters += f",crop={width}:{height}:{x}:{y}"
    command = [
        "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-noautorotate", "-i", str(video), "-map", "0:v:0",
        "-vf", filters, "-fps_mode", "passthrough", "-c:v", "rawvideo", "-threads", "1",
        "-f", "framehash", "-hash", "sha256", "-",
    ]
    hashes = []
    for row in subprocess.check_output(command, text=True).splitlines():
        if row.startswith("#"):
            continue
        fields = [field.strip() for field in row.split(",")]
        if (len(fields) != 6 or fields[0] != "0" or int(fields[4]) != width * height * 3 or
                not re.fullmatch(r"[0-9a-f]{64}", fields[5])):
            raise ValueError("A decoded image has an unexpected size or frame hash")
        hashes.append(fields[5])
    return hashes


def describe_hold(begin, finish, timestamps, time_base):
    return {
        "capture_frames": [begin, finish],
        "length_in_capture_frames": finish - begin,
        "ms": round(float((timestamps[finish] - timestamps[begin]) * time_base * 1000), 4),
    }


def measure_holds(hashes, timestamps, time_base, windows, steady=None):
    if len(hashes) != len(timestamps):
        raise ValueError("The decoded images and timestamped frames have different counts")
    if steady:
        first, end = steady
        if not 0 <= first < end - 1 < len(hashes):
            raise ValueError("The steady interval needs at least two frames from the recording")
        if len(set(hashes[first:end])) != 1:
            raise ValueError("The crop changes in the steady interval")
    changes = [index for index in range(1, len(hashes)) if hashes[index - 1] != hashes[index]]
    measured = {}
    for label, first, end in windows:
        if not label or label in measured or not 0 <= first < end <= len(hashes):
            raise ValueError(f"Invalid or duplicate measurement window: {label}")
        first_in_window = bisect_left(changes, first)
        entry_hold = None
        if 0 < first_in_window < len(changes) and changes[first_in_window] < end:
            entry_hold = describe_hold(
                changes[first_in_window - 1], changes[first_in_window], timestamps, time_base
            )
        holds = [(begin, finish) for begin, finish in zip(changes, changes[1:])
                 if first <= begin and finish <= end]
        if not holds:
            raise ValueError(f"{label} needs a hold bracketed by two visible changes")
        begin, finish = max(holds, key=lambda pair: timestamps[pair[1]] - timestamps[pair[0]])
        first_change, last_change = holds[0][0], holds[-1][1]
        elapsed = (timestamps[last_change] - timestamps[first_change]) * time_base
        counts = Counter(stop - start for start, stop in holds)
        measured[label] = {
            "capture_frames": [first, end],
            "complete_holds": len(holds),
            "mean_image_changes_per_second": round(float(len(holds) / elapsed), 4),
            "hold_counts_by_capture_frames": dict(sorted(counts.items())),
            "entry_hold": entry_hold,
            "longest_hold": describe_hold(begin, finish, timestamps, time_base),
        }
    return measured


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("video", type=Path)
    parser.add_argument("--rate", required=True, help="Console retraces per second, such as 60000/1001")
    parser.add_argument("--crop", type=int, nargs=4, metavar=("X", "Y", "WIDTH", "HEIGHT"))
    parser.add_argument("--window", nargs=3, metavar=("NAME", "FIRST", "END"), action="append", required=True,
                        help="Measure a zero-based frame range with an exclusive end")
    parser.add_argument("--steady", type=int, nargs=2, metavar=("FIRST", "END"),
                        help="Check a stationary crop over this zero-based frame range during the same recording")
    args = parser.parse_args()
    try:
        video = args.video.resolve()
        rate = Fraction(args.rate)
        if not video.is_file() or rate <= 0:
            raise ValueError("Expected a local video file and a positive retrace rate")
        windows = [(label, int(first), int(end)) for label, first, end in args.window]
        stream, timestamps = probe_video(video)
        time_base = Fraction(stream["time_base"])
        if time_base <= 0:
            raise ValueError("The video stream needs a positive time base")
        observed_rate = check_timestamps(timestamps, time_base, rate)
        hashes = frame_hashes(video, args.crop, stream["width"], stream["height"])
        phases = measure_holds(hashes, timestamps, time_base, windows, args.steady)
        with video.open("rb") as original:
            digest = hashlib.file_digest(original, "sha256").hexdigest()
    except (OSError, ValueError, ZeroDivisionError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Capture timing failed: {error}\n")
    print(json.dumps({
        "schema": "grandleon.console-capture-timing.v1",
        "capture": {"file": video.name, "sha256": digest, "frames": len(hashes),
                    "image_size": [stream["width"], stream["height"]], "time_base": str(time_base),
                    "declared_retraces_per_second": str(rate), "samples_per_second": round(float(observed_rate), 4)},
        "crop": args.crop, "steady_capture_frames": args.steady,
        "method": "Exact RGB pixel changes between capture timestamps",
        "windows": phases,
    }, indent=2))


if __name__ == "__main__":
    main()
