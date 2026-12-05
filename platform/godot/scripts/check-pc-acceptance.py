#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Create, export and win a campaign using an installed Linux/Windows bundle."""
import argparse
from contextlib import contextmanager
import hashlib
import json
import ntpath
import os
from pathlib import Path, PureWindowsPath
import shutil
import signal
import stat
import subprocess
import tarfile
import tempfile
import time
import uuid
import zipfile

ROOT = Path(__file__).resolve().parents[3]
IS_WINDOWS_RESERVED = getattr(ntpath, "isreserved", lambda part: PureWindowsPath(part).is_reserved())


@contextmanager
def archive_snapshot(archive, destination):
    # Both the digest and the install must come from the same snapshot.
    with tempfile.TemporaryFile(dir=destination.parent) as snapshot:
        with archive.open("rb") as stream:
            shutil.copyfileobj(stream, snapshot, length=1024 * 1024)
        size = snapshot.tell()
        snapshot.seek(0)
        digest = hashlib.file_digest(snapshot, "sha256").hexdigest()
        snapshot.seek(0)
        yield snapshot, {"file": archive.name, "bytes": size, "sha256": digest}


def install_windows_archive(archive, destination):
    with archive_snapshot(archive, destination) as (snapshot, identity):
        with zipfile.ZipFile(snapshot) as package:
            paths = set()
            launcher_roots = []
            for entry in package.infolist():
                components = tuple(entry.orig_filename.removesuffix("/").split("/"))
                if any(part in ("", ".", "..") or part.endswith((" ", ".")) or
                       any(ord(char) < 32 or char in '\\:<>"|?*' for char in part) or
                       IS_WINDOWS_RESERVED(part) for part in components):
                    raise ValueError(f"Unsafe archive path: {entry.orig_filename!r}")
                folded = tuple(part.casefold() for part in components)
                if folded in paths or stat.S_ISLNK(entry.external_attr >> 16):
                    raise ValueError(f"Duplicate or linked archive path: {entry.orig_filename!r}")
                paths.add(folded)
                if not entry.is_dir() and components[-1] == "launch-pc.cmd" and len(components) <= 2:
                    launcher_roots.append(components[:-1])
            if len(launcher_roots) != 1:
                raise ValueError("Expected one Windows launcher at the archive root or in one enclosing folder")
            root, = launcher_roots
            if root and any(not entry.filename.startswith(root[0] + "/") for entry in package.infolist()):
                raise ValueError("The Windows archive must contain a single enclosing folder")
            package.extractall(destination)
    return destination.joinpath(*root), identity


def install_linux_archive(archive, destination):
    with archive_snapshot(archive, destination) as (snapshot, identity):
        with tarfile.open(fileobj=snapshot, mode="r:gz") as package:
            paths = set()
            launcher_roots = []
            for entry in package.getmembers():
                components = tuple(entry.name.split("/"))
                if any(part in ("", ".", "..") or "\\" in part for part in components):
                    raise ValueError(f"Unsafe archive path: {entry.name!r}")
                if components in paths or not (entry.isdir() or entry.isfile()):
                    raise ValueError(f"Duplicate or unsupported archive entry: {entry.name!r}")
                paths.add(components)
                if (entry.isfile() and entry.mode & 0o100
                        and components[-1] == "launch-pc.sh" and len(components) <= 2):
                    launcher_roots.append(components[:-1])
            if len(launcher_roots) != 1:
                raise ValueError("Expected one executable Linux launcher at the archive root or in one enclosing folder")
            root, = launcher_roots
            if root and any(path[:1] != root for path in paths):
                raise ValueError("The Linux archive must contain a single enclosing folder")
            package.extractall(destination, filter="data")
    return destination.joinpath(*root), identity


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    installed = parser.add_mutually_exclusive_group(required=True)
    installed.add_argument("--bundle", type=Path, help="Use an existing installation directory")
    installed.add_argument("--archive", type=Path, help="Install and verify a Linux tar.gz or Windows ZIP download")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--wine", type=Path, help="Run a Windows bundle under Wine")
    parser.add_argument("--ui-timeout", type=int, default=90,
                        help="Seconds to wait for a standalone player UI transition or automation reply")
    args = parser.parse_args()
    if args.ui_timeout < 1:
        parser.error("--ui-timeout must be positive")
    output = args.output.resolve()
    if output.exists():
        parser.error("Use a new output directory so old results cannot pass this run")
    bundle = args.bundle.resolve() if args.bundle else None
    windows = (not args.archive.name.endswith((".tar.gz", ".tgz")) if args.archive
               else (bundle / "launch-pc.cmd").is_file())
    if args.wine and not windows:
        parser.error("--wine needs a Windows bundle")
    if windows and os.name != "nt" and not args.wine:
        parser.error("Windows bundles need Windows or --wine")
    if bundle and (output.is_relative_to(bundle) or bundle.is_relative_to(output)):
        parser.error("The output and installed bundle must be separate directories")
    output.mkdir(parents=True)

    def native(path):
        path = Path(path).resolve()
        return "Z:" + path.as_posix() if args.wine else str(path)

    prefix = [str(args.wine)] if args.wine else []
    install = output / "source creator revisão"
    tested_artifact = None
    if args.archive:
        installer = install_windows_archive if windows else install_linux_archive
        try:
            source, tested_artifact = installer(args.archive.resolve(), install)
        except (OSError, ValueError, EOFError, tarfile.TarError, zipfile.BadZipFile) as error:
            parser.exit(1, f"PC archive refused: {error}\n")
    else:
        shutil.copytree(bundle, install)
        source = install
    # Isolate the author's project library on Windows as well as Linux.
    # This is an ordinary project-settings override in our disposable copy.
    (source / "project/override.cfg").write_text(
        '[application]\nconfig/use_custom_user_dir=true\n'
        f'config/custom_user_dir_name="GrandleonAcceptance-{uuid.uuid4().hex}"\n',
        encoding="utf-8",
    )
    # The headless authoring run invokes the Windows engine directly so the
    # harness can observe the engine process and its own output. The standalone
    # acceptance run below exercises the packaged launcher.
    native_windows = windows and not args.wine
    runtime = "Godot_v4.7.2-stable_win64.exe" if windows else "godot"
    result_path = output / "exported-game.txt"
    export_root = output / "exported games revisão"
    command = prefix + [str(source / runtime), "--headless"]
    if native_windows:
        command.append("--verbose")
    command += ["--path", native(source / "project"), "--script",
                native(ROOT / "platform/godot/tests/editor_acceptance_test.gd"),
                "--", "--choice-export", "--player-shell=" + native(source),
                "--export-root=" + native(export_root),
                "--result-path=" + native(result_path)]
    environment = os.environ.copy()
    for name, folder in [("XDG_DATA_HOME", "data"), ("XDG_CONFIG_HOME", "config"),
                         ("XDG_CACHE_HOME", "cache")]:
        environment[name] = str(output / "author" / folder)
        Path(environment[name]).mkdir(parents=True)
    author_timeout_seconds = 460 if native_windows else 300
    with (output / "author.log").open("w", encoding="utf-8") as log:
        subprocess.run(command, env=environment, stdout=log, stderr=subprocess.STDOUT,
                       check=True, timeout=author_timeout_seconds)
    authored = (output / "author.log").read_text(encoding="utf-8", errors="replace")
    if "editor authoring and export acceptance passed" not in authored or "ERROR:" in authored:
        raise RuntimeError("Authoring/export failed; see author.log")
    exported_path = result_path.read_text(encoding="utf-8").strip()
    if args.wine:
        if not exported_path.lower().startswith("z:/"):
            raise RuntimeError("Export escaped the Wine host drive")
        exported_path = exported_path[2:]
    game = Path(exported_path).resolve()
    if not game.is_relative_to(export_root) or not (game / "PLAYER-ONLY").is_file():
        raise RuntimeError("Export must be a player-only game inside this run")
    if (game / "project/creator.tscn").exists():
        raise RuntimeError("Standalone still includes the creator")
    # Prove the game no longer needs its source creator, not just its GPK.
    shutil.rmtree(install)
    automation = output / "automation"
    environment.update(GRANDLEON_WINDOWED="1", GRANDLEON_AUTOMATION_DIR=native(automation))
    environment.pop("GRANDLEON_PLAYERS", None)
    if args.wine:
        launch = prefix + [str(game / runtime), "--path", native(game / "project"), "--",
                           "--package=res://game.gpk", "--campaign=first_adventure",
                           "--player-only", "--automation-dir=" + native(automation)]
    elif windows:
        launch = ["cmd.exe", "/d", "/c", "launch-pc.cmd",
                           "--automation-dir=" + native(automation)]
    else:
        launch = [str(game / "launch-pc.sh")]
    game_log = (output / "player.log").open("w", encoding="utf-8")
    process = subprocess.Popen(launch, cwd=game, env=environment, stdout=game_log,
                               stderr=subprocess.STDOUT, start_new_session=os.name != "nt")

    def wait_for(callback, description):
        deadline = time.monotonic() + args.ui_timeout
        while time.monotonic() < deadline:
            value = callback()
            if value:
                return value
            if process.poll() is not None:
                raise RuntimeError(f"Player exited while waiting for {description}")
            time.sleep(0.05)
        raise TimeoutError(description)

    def control(operation, **fields):
        identifier = uuid.uuid4().hex
        request = automation / "inbox" / (identifier + ".json")
        temporary = request.with_suffix(".tmp")
        temporary.write_text(json.dumps({"op": operation, **fields}), encoding="utf-8")
        temporary.replace(request)
        response = automation / "results" / request.name

        def read_response():
            try:
                return response.read_text(encoding="utf-8")
            except FileNotFoundError:
                return None
            except PermissionError:
                # A newly published Windows reply may still be held open.
                if os.name != "nt":
                    raise
                return None

        result = json.loads(wait_for(read_response, "readable automation reply"))
        if not result.get("ok"):
            raise RuntimeError(result)
        return result

    def inspect():
        state = control("inspect")
        return state, "\n".join(row.get("text", "") for row in state.get("controls", []))

    def text_when(phrase):
        state, text = inspect()
        return (state, text) if phrase in text else None

    def press(key):
        control("press", key=key)

    try:
        wait_for((automation / "ready.json").is_file, "standalone launch")
        wait_for(lambda: text_when("INCLUDED GAME"), "standalone home")
        press("enter")
        _, choices = wait_for(lambda: text_when("WHO IS PLAYING?"), "standalone player chooser")
        if not all(label in choices.upper() for label in ("1 PLAYER", "2 PLAYERS", "HOST ON LAN")):
            raise RuntimeError("Standalone campaign must expose both local modes and LAN hosting")
        press("enter")
        wait_for(lambda: text_when("lantern is lit"), "authored opening")
        press("enter")
        wait_for(lambda: text_when("Stay close"), "second authored line")
        press("enter")

        def battle_ready():
            state, text = inspect()
            if "START BATTLE" in text:
                press("ctrl_enter")
            elif "DEPLOY" in text:
                press("b")
            return state if "ROUND 1" in text and "DEPLOY" not in text else None

        wait_for(battle_ready, "authored battle")
        for _ in range(2):
            press("e")
            if "Rowan" in inspect()[1]:
                break
        else:
            raise RuntimeError("The edited hero must be playable in the exported game")
        press("tab")  # Attack focuses a legal target using the normal player UI.
        press("enter")
        victory = wait_for(lambda: text_when("CAMPAIGN COMPLETE"), "campaign victory")
        control("screenshot", name="victory")
        control("quit")
        if process.wait(timeout=30) != 0:
            raise RuntimeError("Player returned a failure on exit")
        result = {
            "passed": True, "platform": "Windows" if windows else "Linux",
            "wine": bool(args.wine), "launcher_used": not bool(args.wine),
            "creator_copy_removed": not install.exists(),
            "ui_timeout_seconds": args.ui_timeout,
            "exported_game": str(game), "victory": victory[0],
        }
        if tested_artifact is not None:
            result["tested_artifact"] = tested_artifact
        (output / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print("PC create, export, independent launch and victory acceptance passed")
    finally:
        if process.poll() is None:
            if os.name == "nt":
                subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"], check=False)
            else:
                os.killpg(process.pid, signal.SIGTERM)
            process.wait(timeout=30)
        game_log.close()


if __name__ == "__main__":
    main()
