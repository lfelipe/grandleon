#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check whether a device can start an on-screen Android measurement."""

import argparse
import re
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("serial", help="ADB device serial")
    args = parser.parse_args()

    try:
        policy = subprocess.run(
            ["adb", "-s", args.serial, "shell", "dumpsys", "window", "policy"],
            check=True,
            capture_output=True,
            text=True,
            timeout=10,
        ).stdout
    except (OSError, subprocess.SubprocessError) as error:
        detail = getattr(error, "stderr", None)
        parser.exit(1, f"Could not read window policy on {args.serial}. {detail or error}\n")

    keyguard = re.search(
        r"(?m)^( +)KeyguardServiceDelegate[^\S\n]*\n((?:\1 +[^\n]*\n)+)", policy
    )
    state = dict(re.findall(r"(?m)^ +([A-Za-z]+)=(\S+)$", keyguard[2])) if keyguard else {}
    expected = {
        "showing": "false",
        "inputRestricted": "false",
        "screenState": "SCREEN_STATE_ON",
        "interactiveState": "INTERACTIVE_STATE_AWAKE",
    }
    details = ", ".join(f"{field}={state.get(field, 'unknown')}" for field in expected)
    if any(field not in state for field in expected):
        parser.exit(1, f"Android did not report display and keyguard readiness on {args.serial}. {details}\n")
    if any(state[field] != value for field, value in expected.items()):
        parser.exit(1, f"Wake and unlock {args.serial} before capturing frames. {details}\n")

    print(f"{args.serial} display is on and unlocked")


if __name__ == "__main__":
    main()
