#!/usr/bin/env python3
"""Verify readability session downloads against their observer kit."""

import argparse
from collections import Counter, defaultdict
from decimal import Decimal, InvalidOperation
import hashlib
import json
import math
from pathlib import Path
import subprocess
from zipfile import BadZipFile, ZipFile


SCHEMA = "grandleon.readability-study.v1"
GROUPS = "ABCD"
LIGHTING = ("day-full", "dusk-full", "day-reduced", "dusk-reduced")
MOTION = (
    (("greywater", "full"), ("deepwood", "reduced")),
    (("greywater", "reduced"), ("deepwood", "full")),
    (("deepwood", "full"), ("greywater", "reduced")),
    (("deepwood", "reduced"), ("greywater", "full")),
)
ANSWER_FIELDS = {
    "lighting": {"target", "cue", "confidence"},
    "motion": {"strike", "counter", "visual_notes", "confidence"},
}


def read_kit(archive):
    index = archive.read("captures.js").decode("utf-8").strip()
    prefix = "const study = "
    if not index.startswith(prefix) or not index.endswith(";"):
        raise ValueError("unexpected observer kit capture index")
    study = json.loads(index[len(prefix):-1])
    if study["schema"] != SCHEMA:
        raise ValueError("unsupported observer kit schema")
    return study["platforms"]


def expected_trials(player, design, group):
    if design == "lighting":
        condition = LIGHTING[group]
        return [("greywater", condition, player["lighting"][condition])]
    return [(layout, mode, player["motion"][layout][mode]) for layout, mode in MOTION[group]]


def check_trial(response, trial, design):
    layout, condition, capture = trial
    if (response["layout"], response["condition"], response["capture"]) != trial:
        raise ValueError(f"expected {layout} {condition} in this position with its kit capture")

    presentation = response["presentation"]
    width, height = presentation["viewport"]
    ratio = presentation["device_pixel_ratio"]
    image_width, image_height = capture["dimensions"]
    if (type(width) is not int or type(height) is not int or width <= 0 or height <= 0
            or type(ratio) not in (int, float) or not math.isfinite(ratio) or ratio <= 0
            or width * ratio < image_width or height * ratio < image_height):
        raise ValueError(f"viewport could not fit {layout} {condition} at native size")
    duration = presentation["duration_ms"]
    marks = presentation["marks_ms"]
    max_marks = 1 if design == "lighting" else 2
    if (type(duration) is not int or duration <= 0 or not isinstance(marks, list)
            or len(marks) > max_marks or any(type(mark) is not int or mark < 0 for mark in marks)
            or marks != sorted(marks) or (design == "lighting" and marks and marks[-1] > duration)):
        raise ValueError(f"invalid timing for {layout} {condition}")

    answers = response["answers"]
    if (not isinstance(answers, dict) or answers.keys() != ANSWER_FIELDS[design]
            or any(not isinstance(value, str) for value in answers.values())
            or answers["confidence"] not in {"low", "medium", "high"}):
        raise ValueError(f"invalid answer fields for {layout} {condition}")


def check_session(path, players):
    session = json.loads(path.read_text(encoding="utf-8"))
    if session["schema"] != SCHEMA:
        raise ValueError("unsupported session schema")
    for field in ("participant", "display"):
        value = session[field]
        if not isinstance(value, str) or not value.strip():
            raise ValueError(f"missing {field}")

    design, platform, group = (session[key] for key in ("study", "platform", "group"))
    if design not in ANSWER_FIELDS or platform not in players or group not in ("0", "1", "2", "3"):
        raise ValueError("invalid study, player or group")
    trials = expected_trials(players[platform], design, int(group))
    responses = session["responses"]
    if not isinstance(responses, list) or len(responses) != len(trials):
        raise ValueError(f"expected {len(trials)} completed responses")
    for response, trial in zip(responses, trials, strict=True):
        check_trial(response, trial, design)
    return session


def check_motion_marks(session, archive, duration_by_clip):
    for response in session["responses"]:
        marks = response["presentation"]["marks_ms"]
        if not marks:
            continue

        clip = response["capture"]["file"]
        if clip not in duration_by_clip:
            try:
                output = subprocess.check_output(
                    ["ffprobe", "-v", "error", "-show_entries", "format=duration",
                     "-of", "csv=p=0", "pipe:0"],
                    input=archive.read(clip),
                )
                seconds = Decimal(output.decode("ascii").strip())
                if not seconds.is_finite() or seconds <= 0:
                    raise ValueError("expected a positive clip duration")
                duration_by_clip[clip] = math.ceil(seconds * 1000)
            except (InvalidOperation, OSError, subprocess.CalledProcessError, ValueError) as error:
                raise ValueError(f"could not read clip duration for {clip}: {error}") from error
        if marks[-1] > duration_by_clip[clip]:
            raise ValueError(f"impact mark falls after the end of {clip}")


def summarize(kit, paths):
    sessions = []
    participants = {}
    coverage = defaultdict(Counter)
    duration_by_clip = {}
    with ZipFile(kit) as archive:
        players = read_kit(archive)
        for path in paths:
            try:
                session = check_session(path, players)
                participant = session["participant"].strip().casefold()
                if participant in participants:
                    raise ValueError(f"participant code already used in {participants[participant]}")
                if session["study"] == "motion":
                    check_motion_marks(session, archive, duration_by_clip)
            except (OSError, ValueError, KeyError, TypeError, OverflowError) as error:
                raise ValueError(f"{path}: {error}") from error
            participants[participant] = path
            setup = (session["study"], session["platform"], session["display"].strip())
            coverage[setup][GROUPS[int(session["group"])]] += 1
            sessions.append(session)

    with kit.open("rb") as source:
        digest = hashlib.file_digest(source, "sha256").hexdigest()
    return {
        "kit_sha256": digest,
        "coverage": [
            {"study": design, "platform": platform, "display": display,
             "groups": {group: counts[group] for group in GROUPS}}
            for (design, platform, display), counts in sorted(coverage.items())
        ],
        "sessions": sessions,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kit", type=Path, help="verified observer ZIP used to run the sessions")
    parser.add_argument("sessions", type=Path, nargs="+", help="downloaded session JSON files")
    args = parser.parse_args()
    try:
        report = summarize(args.kit, args.sessions)
    except (OSError, BadZipFile, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, ensure_ascii=True, indent=2))


if __name__ == "__main__":
    main()
