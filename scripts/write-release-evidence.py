#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Record or verify exact distribution files and acceptance evidence for a release candidate."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


REPO = Path(__file__).resolve().parents[1]


def named_values(values, option):
    result = {}
    for item in values:
        name, separator, value = item.partition("=")
        if not name or not separator or not value or name in result:
            raise ValueError(f"{option} needs a unique NAME=VALUE for each entry: {item}")
        result[name] = value
    return result


def file_record(name, output):
    path = Path(name)
    if path.resolve() == output.resolve() or (output.exists() and path.samefile(output)):
        raise ValueError("The output must be separate from all input files")
    with path.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
        size = stream.tell()
    return {"file": path.name, "bytes": size, "sha256": digest}


def git(source_root, *args):
    return subprocess.check_output(["git", "-C", str(source_root), *args], text=True).strip()


def require_tested_artifact(report, recorded, expected, check):
    contents = report.read_bytes()
    if len(contents) != recorded["bytes"] or hashlib.sha256(contents).hexdigest() != recorded["sha256"]:
        raise ValueError(f"Report for {check} changed while checking the artifact binding")
    result = json.loads(contents)
    tested = result.get("tested_artifact") if isinstance(result, dict) and result.get("passed") is True else None
    if (not isinstance(tested, dict) or type(tested.get("bytes")) is not int or
            any(tested.get(field) != expected[field] for field in ("bytes", "sha256"))):
        raise ValueError(f"Passing report for {check} does not identify the exact artifact bytes")


def verify_manifest(path, search_roots, with_logs):
    manifest = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(manifest, dict) or manifest.get("schema") != "grandleon.release-evidence.v1":
        raise ValueError("Expected a Grandleon v1 release evidence manifest")
    roots = list(dict.fromkeys(root.resolve() for root in [path.parent, *search_roots]))
    for root in roots:
        if not root.is_dir():
            raise ValueError(f"Search directory does not exist: {root}")

    verified = 0
    for group in ("artifacts", "notices", "checks"):
        entries = manifest.get(group)
        if not isinstance(entries, dict) or (group != "checks" and not entries):
            raise ValueError(f"Invalid manifest group: {group}")
        for key, recorded in entries.items():
            target = None
            if group == "checks" and isinstance(recorded, dict) and "artifact" in recorded:
                target = recorded["artifact"]
                if (not isinstance(target, str) or target not in manifest["artifacts"] or
                        recorded.get("verdict") != "passed"):
                    raise ValueError(f"Invalid artifact binding in {group}/{key}")
            if group == "checks" and not with_logs:
                continue
            name = recorded.get("file") if isinstance(recorded, dict) else None
            if (not isinstance(name, str) or name in ("", ".", "..") or
                    "/" in name or "\\" in name or Path(name).name != name):
                raise ValueError(f"Invalid filename in {group}/{key}")
            if group == "checks" and recorded.get("verdict") not in ("passed", "failed"):
                raise ValueError(f"Invalid verdict in {group}/{key}")
            matches = [root / name for root in roots if (root / name).is_file()]
            if len(matches) != 1:
                raise ValueError(f"Expected one file for {group}/{key} ({name}), found {len(matches)}")
            actual = file_record(matches[0], path)
            if (type(recorded.get("bytes")) is not int or recorded["bytes"] != actual["bytes"] or
                    recorded.get("sha256") != actual["sha256"]):
                raise ValueError(f"Size or SHA-256 mismatch for {group}/{key} ({matches[0]})")
            if target is not None:
                require_tested_artifact(matches[0], recorded, manifest["artifacts"][target], key)
            verified += 1
    print(f"Verified {verified} release files against {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path, help="Write a new evidence manifest")
    mode.add_argument("--verify", type=Path, help="Verify files against an existing evidence manifest")
    parser.add_argument("--search-root", type=Path, action="append", default=[],
                        help="Also look for files in this directory when verifying")
    parser.add_argument("--with-logs", action="store_true", help="Verify check logs along with release files")
    parser.add_argument("--source-root", type=Path,
                        help="Checkout that produced the artifacts, when separate from this script")
    parser.add_argument("--artifact", metavar="NAME=FILE", action="append", default=[])
    parser.add_argument("--notice", metavar="NAME=FILE", action="append", default=[])
    parser.add_argument("--toolchain", metavar="NAME=VERSION", action="append", default=[])
    parser.add_argument("--passed", metavar="CHECK=LOG", action="append", default=[])
    parser.add_argument("--failed", metavar="CHECK=LOG", action="append", default=[])
    parser.add_argument("--artifact-check", metavar="CHECK=ARTIFACT", action="append", default=[],
                        help="Bind a passing JSON report to a named artifact using its tested_artifact identity")
    parser.add_argument("--unverified", metavar="SCENARIO", action="append", default=[])
    args = parser.parse_args()
    if args.verify:
        if any((args.source_root, args.artifact, args.notice, args.toolchain, args.passed, args.failed,
                args.artifact_check, args.unverified)):
            parser.error("Evidence inputs require --output")
        try:
            verify_manifest(args.verify, args.search_root, args.with_logs)
        except (OSError, ValueError) as error:
            parser.exit(1, f"Release evidence refused: {error}\n")
        return

    if args.search_root or args.with_logs:
        parser.error("--search-root and --with-logs require --verify")
    if not (args.artifact and args.notice and args.toolchain):
        parser.error("--output requires --artifact, --notice and --toolchain")
    try:
        source_root = (args.source_root or REPO).resolve()
        if Path(git(source_root, "rev-parse", "--show-toplevel")).resolve() != source_root:
            raise ValueError("--source-root must be the root of the source checkout")
        revision = git(source_root, "rev-parse", "HEAD")
        dirty = bool(git(source_root, "status", "--porcelain"))
        artifacts = named_values(args.artifact, "--artifact")
        notices = named_values(args.notice, "--notice")
        toolchains = named_values(args.toolchain, "--toolchain")
        passed = named_values(args.passed, "--passed")
        failed = named_values(args.failed, "--failed")
        bindings = named_values(args.artifact_check, "--artifact-check")
        if passed.keys() & failed.keys():
            raise ValueError("Each check must have one verdict")
        manifest = {
            "schema": "grandleon.release-evidence.v1",
            "version": (source_root / "RELEASE_VERSION").read_text().strip(),
            "source": {"revision": revision, "dirty": dirty},
            "toolchains": toolchains,
            "artifacts": {key: file_record(path, args.output) for key, path in artifacts.items()},
            "notices": {key: file_record(path, args.output) for key, path in notices.items()},
            "checks": {
                name: {"verdict": verdict, **file_record(path, args.output)}
                for verdict, checks in (("passed", passed), ("failed", failed))
                for name, path in checks.items()
            },
            "unverified": sorted(set(args.unverified)),
        }
        for check, artifact in bindings.items():
            if check not in passed or artifact not in artifacts:
                raise ValueError(f"An artifact binding needs a passing report and an artifact: {check}={artifact}")
            report = manifest["checks"][check]
            require_tested_artifact(Path(passed[check]), report, manifest["artifacts"][artifact], check)
            report["artifact"] = artifact
        basenames = {}
        for group in ("artifacts", "notices", "checks"):
            for record in manifest[group].values():
                name = record["file"]
                identity = (record["bytes"], record["sha256"])
                if basenames.setdefault(name, identity) != identity:
                    raise ValueError(f"Stage the different inputs named {name} under distinct filenames")
        args.output.parent.mkdir(parents=True, exist_ok=True)
        staging = None
        try:
            with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", newline="\n",
                    dir=args.output.parent, prefix=".release-evidence-", delete=False) as staged:
                staging = Path(staged.name)
                json.dump(manifest, staged, sort_keys=True, indent=2)
                staged.write("\n")
            staging.replace(args.output)
        finally:
            if staging is not None:
                staging.unlink(missing_ok=True)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Release evidence refused: {error}\n")


if __name__ == "__main__":
    main()
