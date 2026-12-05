#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Cold-launch an installed Android preview and record its startup framebuffer."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time

from PIL import Image


PACKAGE = "org.grandleon.app.dev"
ACTIVITY = PACKAGE + "/com.godot.game.GodotAppLauncher"
SHADER_LINK_ERROR = re.compile(r"(?:Scene|Canvas)ShaderGLES3: Program linking failed")


def installed_digest(adb):
    lines = adb("shell", "pm", "path", PACKAGE).decode().splitlines()
    if len(lines) != 1 or not re.fullmatch(r"package:/[A-Za-z0-9/_~+=.@-]+\.apk", lines[0]):
        raise ValueError(f"Install the development preview as a single APK for {PACKAGE}")
    package_path = lines[0].removeprefix("package:")
    try:
        adb("shell", "command -v sha256sum")
    except subprocess.CalledProcessError as error:
        if error.returncode != 1:
            raise
        # Android 7 ships without sha256sum. Hash the installed bytes without
        # loading an entire APK into memory or writing to the device.
        with tempfile.TemporaryFile() as installed:
            adb("shell", "-T", "cat", package_path, timeout=120, stdout=installed)
            installed.seek(0)
            return hashlib.file_digest(installed, "sha256").hexdigest()
    checksum = adb("shell", "sha256sum", package_path, timeout=120).decode()
    match = re.match(r"([0-9a-f]{64})\s", checksum)
    if not match:
        raise ValueError("Android did not return the installed APK's SHA-256 digest")
    return match[1]


def installed_abi(adb):
    package = adb("shell", "dumpsys", "package", PACKAGE).decode()
    abis = re.findall(r"(?m)^\s*primaryCpuAbi=([^\s]+)\s*$", package)
    if len(abis) != 1 or abis[0] == "null":
        raise ValueError("Android did not report the installed app's primary ABI")
    return abis[0]


def kernel_page_size(adb):
    mappings = adb("shell", "-T", "cat", "/proc/self/smaps").decode()
    sizes_kib = [int(size) for size in re.findall(
        r"(?m)^KernelPageSize:[ \t]+([0-9]+)[ \t]+kB[ \t\r]*$", mappings
    )]
    if not sizes_kib or min(sizes_kib) == 0:
        raise ValueError("Android did not report kernel page sizes in /proc/self/smaps")
    return min(sizes_kib) * 1024


def rendered_landscape(screenshot):
    with Image.open(io.BytesIO(screenshot)) as image:
        if image.width <= image.height:
            return False
        frame = image.convert("RGB")
        edge_width = frame.width // 4
        # The main loop can start while the centered boot logo is still shown.
        # Both sides of the Home screen contain menus or text.
        left = frame.crop((0, 0, edge_width, frame.height))
        right = frame.crop((frame.width - edge_width, 0, frame.width, frame.height))
        return left.getcolors(maxcolors=24) is None and right.getcolors(maxcolors=24) is None


def verify_startup(adb, adb_command, output, timeout, result):
    adb("shell", "am", "force-stop", PACKAGE)
    stop_deadline = time.monotonic() + min(timeout, 5)
    while adb("shell", f"pidof {PACKAGE} || true").strip():
        if time.monotonic() >= stop_deadline:
            raise ValueError("The prior player process is still running")
        time.sleep(0.1)

    # The renderer can log its startup before Android returns from am start.
    # Keep that part of logcat even if a busy guest rotates its ring buffer.
    startup_log = output / "startup-logcat.txt"
    with startup_log.open("wb") as capture:
        recorder = subprocess.Popen(
            [*adb_command, "logcat", "-b", "main", "-v", "threadtime", "-T", "1",
             "godot:V", "Godot:V", "*:S"],
            stdout=capture, stderr=subprocess.STDOUT,
        )
    try:
        wait_for_startup(adb, output, timeout, result, startup_log)
    except (OSError, ValueError, subprocess.SubprocessError):
        try:
            crash_log = adb("logcat", "-d", "-b", "crash", "-t", "100", timeout=min(15, timeout))
            (output / "startup-crash.txt").write_bytes(crash_log)
        except (OSError, subprocess.SubprocessError):
            # Preserve the launch failure if the device has disconnected.
            pass
        raise
    finally:
        if recorder.poll() is None:
            recorder.terminate()
            try:
                recorder.wait(timeout=2)
            except subprocess.TimeoutExpired:
                recorder.kill()
                recorder.wait()


def wait_for_startup(adb, output, timeout, result, startup_log):
    launch = adb("shell", "am", "start", "-W", "-n", ACTIVITY, timeout=timeout).decode()
    (output / "launch.txt").write_text(launch, encoding="utf-8")
    launch_state = next((line.strip() for line in launch.splitlines()
                         if line.strip().startswith("LaunchState:")), None)
    # A launcher activity can leave the launch classification unset. The
    # force-stop and process check above establish the cold start in that case.
    if "Status: ok" not in launch or launch_state not in (
        None, "LaunchState: COLD", "LaunchState: UNKNOWN (0)",
    ):
        raise ValueError("Android did not report a successful cold launch")
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        pid = adb("shell", f"pidof {PACKAGE} || true").decode().strip()
        if pid.isdecimal():
            break
        # On a slow guest, am start can return before zygote has named the process.
        time.sleep(0.25)
    else:
        raise ValueError("Android did not expose the player process within the startup deadline")
    result["cold_pid"] = int(pid)
    pid_line = re.compile(rf"^\S+\s+\S+\s+{pid}\s+")

    drew_frame = False
    startup_messages = {}
    while time.monotonic() < deadline:
        current_pid = adb("shell", f"pidof {PACKAGE} || true").decode().strip()
        if current_pid != pid:
            raise ValueError("The cold-launched player exited before startup verification")
        log = adb("logcat", "-d", "--pid", pid).decode(errors="replace")
        streamed = [line for line in startup_log.read_text(errors="replace").splitlines()
                    if pid_line.match(line)]
        for line in [*streamed, *log.splitlines()]:
            if "Compatibility - Using Device: " in line:
                startup_messages.setdefault("renderer", line)
            if "OnGodotMainLoopStarted" in line:
                startup_messages.setdefault("main_loop", line)
        result["renderer"] = startup_messages.get("renderer", "").partition("Using Device: ")[2]
        retained = [line for line in startup_messages.values() if line not in log]
        (output / "logcat.txt").write_text("\n".join([*retained, log]), encoding="utf-8")
        displays = adb("shell", "dumpsys", "window", "displays").decode(errors="replace")
        focus = [line for line in displays.splitlines() if "mCurrentFocus=" in line]
        if not focus:
            windows = adb("shell", "dumpsys", "window", "windows").decode(errors="replace")
            focus = [line for line in windows.splitlines() if "mCurrentFocus=" in line]
        has_focus = any(PACKAGE + "/" in line for line in focus)
        screenshot = None
        if has_focus:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            try:
                screenshot = adb("exec-out", "screencap", "-p", timeout=min(20, remaining))
            except subprocess.TimeoutExpired:
                # A busy guest can stall a single capture while still drawing.
                # Retry within the startup deadline and require two fresh frames.
                pass
            if screenshot is not None:
                (output / "home.png").write_bytes(screenshot)
        if SHADER_LINK_ERROR.search(log) or any(SHADER_LINK_ERROR.search(line) for line in streamed):
            raise ValueError("Godot's GLES scene or canvas shader failed to link")
        ready = has_focus and bool(result["renderer"]) and "main_loop" in startup_messages
        frame_ready = ready and screenshot is not None and rendered_landscape(screenshot)
        if frame_ready and drew_frame:
            return
        drew_frame = frame_ready
        time.sleep(0.75)
    raise ValueError("The player did not draw a detailed landscape frame in the foreground")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", required=True, help="ADB serial of the device or emulator with the preview installed")
    parser.add_argument("--adb", default="adb", help="Android platform-tools adb executable")
    parser.add_argument("--apk", required=True, type=Path, help="Exact development preview APK installed on this device")
    parser.add_argument("--output", required=True, type=Path, help="New directory for the screenshot, logs, and verdict")
    parser.add_argument("--timeout", type=int, default=60, help="Seconds allowed for launch and for the first frame")
    parser.add_argument("--adb-timeout", type=int, default=20, help="Seconds allowed for an ordinary ADB command")
    parser.add_argument("--page-size", type=int, help="Require the page size reported by Android userspace in bytes")
    parser.add_argument("--kernel-page-size", type=int, help="Require the base kernel mapping size in bytes")
    parser.add_argument("--kernel-arch", help="Require the guest kernel architecture reported by uname, such as aarch64")
    parser.add_argument("--app-abi", help="Require the installed app's primary ABI, such as arm64-v8a")
    args = parser.parse_args()
    if args.timeout < 1:
        parser.error("--timeout must be positive")
    if args.adb_timeout < 1:
        parser.error("--adb-timeout must be positive")
    if args.page_size is not None and args.page_size < 1:
        parser.error("--page-size must be positive")
    if args.kernel_page_size is not None and args.kernel_page_size < 1:
        parser.error("--kernel-page-size must be positive")

    adb_command = [args.adb, "-s", args.serial]

    def adb(*command, timeout=args.adb_timeout, stdout=subprocess.PIPE):
        return subprocess.run([*adb_command, *command],
                              stdout=stdout, stderr=subprocess.PIPE, check=True, timeout=timeout).stdout

    result = {"serial": args.serial, "apk": args.apk.name, "verdict": "failed", "passed": False}
    try:
        args.output.mkdir(parents=True, exist_ok=False)
    except OSError as error:
        parser.exit(1, f"Cannot create the startup evidence directory: {error}\n")
    try:
        properties = {
            "model": "ro.product.model",
            "abi": "ro.product.cpu.abi",
            "sdk": "ro.build.version.sdk",
            "hardware": "ro.hardware",
        }
        result["device"] = {
            name: adb("shell", "getprop", prop).decode().strip()
            for name, prop in properties.items()
        }
        result["device"]["emulated"] = (
            result["device"]["hardware"] in ("cutf_cvm", "ranchu")
            or any(adb("shell", "getprop", prop).strip() == b"1"
                   for prop in ("ro.kernel.qemu", "ro.boot.qemu"))
        )
        if args.kernel_arch is not None:
            kernel_arch = adb("shell", "uname", "-m").decode().strip()
            result["device"]["kernel_arch"] = kernel_arch
            if kernel_arch != args.kernel_arch:
                raise ValueError(f"Android kernel architecture is {kernel_arch}, expected {args.kernel_arch}")
        if args.page_size is not None:
            page_size = int(adb("shell", "getconf", "PAGE_SIZE").strip())
            result["device"]["page_size"] = page_size
            if page_size != args.page_size:
                raise ValueError(f"Android uses {page_size}-byte pages, expected {args.page_size}")
        if args.kernel_page_size is not None:
            size = kernel_page_size(adb)
            result["device"]["kernel_page_size"] = size
            if size != args.kernel_page_size:
                raise ValueError(f"Android kernel maps {size}-byte pages, expected {args.kernel_page_size}")
        with args.apk.open("rb") as stream:
            apk_size = os.fstat(stream.fileno()).st_size
            result["apk_sha256"] = hashlib.file_digest(stream, "sha256").hexdigest()
        result["installed_sha256"] = installed_digest(adb)
        if result["installed_sha256"] != result["apk_sha256"]:
            raise ValueError("The installed APK does not match the requested file")
        if args.app_abi is not None:
            result["device"]["native_bridge"] = adb("shell", "getprop", "ro.dalvik.vm.native.bridge").decode().strip()
            result["app_abi"] = installed_abi(adb)
            if result["app_abi"] != args.app_abi:
                raise ValueError(f"Android installed {result['app_abi']} libraries, expected {args.app_abi}")
        verify_startup(adb, adb_command, args.output, args.timeout, result)
        if installed_digest(adb) != result["installed_sha256"]:
            raise ValueError("The installed APK changed during the startup check")
        if args.app_abi is not None and installed_abi(adb) != result["app_abi"]:
            raise ValueError("The installed app's ABI changed during the startup check")
        result["tested_artifact"] = {"file": args.apk.name, "bytes": apk_size, "sha256": result["apk_sha256"]}
        result["verdict"] = "passed"
        result["passed"] = True
    except subprocess.CalledProcessError as error:
        result["error"] = error.stderr.decode(errors="replace").strip() or str(error)
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        result["error"] = str(error)
    (args.output / "startup.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    if result["verdict"] == "failed":
        parser.exit(1, f"Android startup check failed: {result['error']}\n")
    print("Android startup check passed")


if __name__ == "__main__":
    main()
