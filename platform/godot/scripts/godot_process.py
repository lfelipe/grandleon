#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run a packaging import or export and reject Godot diagnostic failures."""
import re
import subprocess
import sys
import tempfile

ERROR = re.compile(r"SCRIPT ERROR:|(?:^|\s)ERROR:|Parse Error:")


def _print_and_scan(lines):
    failed = False
    for line in lines:
        print(line, end="", flush=True)
        failed = failed or ERROR.search(line) is not None
    return failed


def run_godot(*args, cwd=None, env=None, timeout=None):
    command = [str(arg) for arg in args]
    if timeout is None:
        with subprocess.Popen(command, cwd=cwd, env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, errors="replace") as process:
            failed = _print_and_scan(process.stdout)
            code = process.wait()
        if code:
            raise subprocess.CalledProcessError(code, command)
    else:
        with tempfile.TemporaryFile(mode="w+t", encoding="utf-8", errors="replace") as log:
            try:
                result = subprocess.run(command, cwd=cwd, env=env, stdout=log,
                                        stderr=subprocess.STDOUT, timeout=timeout)
            finally:
                log.seek(0)
                failed = _print_and_scan(log)
        result.check_returncode()
    if failed:
        raise RuntimeError("Godot reported import or export errors")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("usage: godot_process.py <godot> [arguments]")
    run_godot(*sys.argv[1:])
