#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Record or verify exact distribution files and acceptance evidence for a release candidate."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import zlib
from zipfile import BadZipFile, ZIP_DEFLATED, ZIP_STORED, ZipFile


REPO = Path(__file__).resolve().parents[1]


def named_values(values, option):
    result = {}
    for item in values:
        name, separator, value = item.partition("=")
        if not name or not separator or not value or name in result:
            raise ValueError(f"{option} needs a unique NAME=VALUE for each entry: {item}")
        result[name] = value
    return result


def artifact_bindings(values):
    result = {}
    for item in values:
        check, separator, artifact = item.partition("=")
        if not check or not separator or not artifact:
            raise ValueError(f"--artifact-check needs CHECK=ARTIFACT: {item}")
        targets = result.setdefault(check, set())
        if artifact in targets:
            raise ValueError(f"Duplicate artifact binding: {item}")
        targets.add(artifact)
    return result


def candidate_path_parts(name):
    if not isinstance(name, str) or any(c in name for c in "\\:\0"):
        raise ValueError(f"Invalid candidate path: {name!r}")
    parts = name.split("/")
    if any(part in ("", ".", "..") for part in parts):
        raise ValueError(f"Invalid candidate path: {name!r}")
    return parts


def bundled_file(root, name):
    path = root.joinpath(*candidate_path_parts(name)).resolve()
    if not path.is_relative_to(root):
        raise ValueError(f"Candidate path leaves the manifest directory: {name}")
    return path


def file_record(name, output, relative_paths=False):
    path = Path(name)
    if path.resolve() == output.resolve() or (output.exists() and path.samefile(output)):
        raise ValueError("The output must be separate from all input files")
    recorded_name = path.name
    if relative_paths:
        base = output.parent.resolve()
        try:
            recorded_name = path.resolve().relative_to(base).as_posix()
        except ValueError:
            raise ValueError(f"Candidate file must be inside the manifest directory: {path}") from None
        path = bundled_file(base, recorded_name)
    with path.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
        size = stream.tell()
    return {"file": recorded_name, "bytes": size, "sha256": digest}


def git(source_root, *args):
    return subprocess.check_output(["git", "-C", str(source_root), *args], text=True).strip()


def checkout_record(root, option):
    root = Path(root).resolve()
    if Path(git(root, "rev-parse", "--show-toplevel")).resolve() != root:
        raise ValueError(f"{option} must name the root of a source checkout: {root}")
    source = {"revision": git(root, "rev-parse", "HEAD"), "dirty": bool(git(root, "status", "--porcelain"))}
    return (root / "RELEASE_VERSION").read_text(encoding="utf-8").strip(), source


def unique_json_fields(pairs):
    fields = {}
    for key, value in pairs:
        if key in fields:
            raise ValueError(f"Duplicate JSON field: {key}")
        fields[key] = value
    return fields


def require_tested_artifacts(contents, recorded, artifacts, targets, check):
    if len(contents) != recorded["bytes"] or hashlib.sha256(contents).hexdigest() != recorded["sha256"]:
        raise ValueError(f"Report for {check} changed while checking the artifact binding")
    result = json.loads(contents, object_pairs_hook=unique_json_fields)
    if not isinstance(result, dict) or result.get("passed") is not True:
        raise ValueError(f"Artifact binding for {check} needs a passing report")
    if len(targets) == 1 and "tested_artifacts" not in result:
        tested = {targets[0]: result.get("tested_artifact")}
    else:
        tested = result.get("tested_artifacts")
        if not isinstance(tested, dict) or tested.keys() != set(targets) or "tested_artifact" in result:
            raise ValueError(f"Passing report for {check} must identify every bound artifact in tested_artifacts")
    for name in targets:
        identity = tested[name]
        expected = artifacts[name]
        if (not isinstance(identity, dict) or type(identity.get("bytes")) is not int or
                any(identity.get(field) != expected[field] for field in ("bytes", "sha256"))):
            raise ValueError(f"Passing report for {check} does not identify the exact artifact bytes for {name}")


def require_identity(size, digest, recorded, label):
    if (type(recorded.get("bytes")) is not int or recorded["bytes"] != size or
            recorded.get("sha256") != digest):
        raise ValueError(f"Size or SHA-256 mismatch for {label}")


def verify_file(file, manifest_path, recorded, label):
    actual = file_record(file, manifest_path)
    require_identity(actual["bytes"], actual["sha256"], recorded, f"{label} ({file})")


def read_manifest(contents):
    manifest = json.loads(contents.decode("utf-8"), object_pairs_hook=unique_json_fields)
    if not isinstance(manifest, dict) or manifest.get("schema") != "grandleon.release-evidence.v1":
        raise ValueError("Expected a Grandleon v1 release evidence manifest")
    layout = manifest.get("layout", "flat")
    if layout not in ("flat", "relative"):
        raise ValueError(f"Invalid release evidence layout: {layout!r}")
    return manifest


def verification_records(manifest, with_logs):
    for group in ("artifacts", "notices", "checks"):
        entries = manifest.get(group)
        if not isinstance(entries, dict) or (group != "checks" and not entries):
            raise ValueError(f"Invalid manifest group: {group}")
        for key, recorded in entries.items():
            targets = []
            if group == "checks" and isinstance(recorded, dict) and "artifact" in recorded:
                binding = recorded["artifact"]
                targets = [binding] if isinstance(binding, str) else binding
                if (not isinstance(targets, list) or not targets or
                        any(not isinstance(name, str) or name not in manifest["artifacts"] for name in targets) or
                        len(set(targets)) != len(targets) or recorded.get("verdict") != "passed"):
                    raise ValueError(f"Invalid artifact binding in {group}/{key}")
            if group == "checks" and not with_logs:
                continue
            if not isinstance(recorded, dict) or "file" not in recorded:
                raise ValueError(f"Invalid release record in {group}/{key}")
            if group == "artifacts" and "source" in recorded:
                source = recorded["source"]
                revision = source.get("revision") if isinstance(source, dict) else None
                if (not isinstance(revision, str) or not re.fullmatch(r"[0-9a-f]{40}|[0-9a-f]{64}", revision) or
                        type(source.get("dirty")) is not bool):
                    raise ValueError(f"Invalid source checkout in {group}/{key}")
            if group == "checks" and recorded.get("verdict") not in ("passed", "failed"):
                raise ValueError(f"Invalid verdict in {group}/{key}")
            yield group, key, recorded, targets


def verify_manifest(path, search_roots, with_logs, selected_artifacts):
    manifest = read_manifest(path.read_bytes())
    if selected_artifacts:
        artifacts = manifest.get("artifacts")
        if not isinstance(artifacts, dict) or not artifacts:
            raise ValueError("Invalid manifest group: artifacts")
        for key, file in selected_artifacts.items():
            recorded = artifacts.get(key)
            if not isinstance(recorded, dict):
                raise ValueError(f"Missing or invalid artifact: {key}")
            verify_file(Path(file), path, recorded, f"artifacts/{key}")
        print(f"Verified {len(selected_artifacts)} selected artifacts against {path}")
        return
    base = path.parent.resolve()
    relative = manifest.get("layout") == "relative"
    if not relative:
        roots = list(dict.fromkeys([base, *(root.resolve() for root in search_roots)]))
        for root in roots:
            if not root.is_dir():
                raise ValueError(f"Search directory does not exist: {root}")
    verified = 0
    for group, key, recorded, targets in verification_records(manifest, with_logs):
        name = recorded["file"]
        label = f"{group}/{key}"
        if relative:
            candidates = [bundled_file(base, name)]
        elif (not isinstance(name, str) or name in ("", ".", "..") or
              "/" in name or "\\" in name or Path(name).name != name):
            raise ValueError(f"Invalid filename in {label}")
        else:
            candidates = [root / name for root in roots]
        matches = [candidate for candidate in candidates if candidate.is_file()]
        if len(matches) != 1:
            raise ValueError(f"Expected one file for {label} ({name}), found {len(matches)}")
        verify_file(matches[0], path, recorded, label)
        if targets:
            require_tested_artifacts(matches[0].read_bytes(), recorded, manifest["artifacts"], targets, key)
        verified += 1
    print(f"Verified {verified} release files against {path}")
    return manifest


def flat_asset_layout(manifest_name, records, support_name):
    if len(candidate_path_parts(support_name)) != 1:
        raise ValueError("Use the support ZIP filename in the flat release directory")
    names = set()
    direct = set()
    for group, _, record, _ in records:
        parts = candidate_path_parts(record["file"])
        names.add("/".join(parts))
        if group == "artifacts" and len(parts) == 2 and parts[0] == "downloads":
            direct.add(record["file"])
    flat_names = {Path(name).name for name in direct}
    if support_name == manifest_name or manifest_name in names or {manifest_name, support_name} & flat_names:
        raise ValueError("The manifest, support ZIP and individual downloads need distinct names in the flat release")
    return direct, flat_names | {manifest_name, support_name}, (names - direct) | {manifest_name}


def require_inventory(actual, expected, label):
    if actual != expected:
        missing = ", ".join(sorted(expected - actual)) or "none"
        extra = ", ".join(sorted(actual - expected)) or "none"
        raise ValueError(f"{label} has unexpected contents (missing: {missing}; extra: {extra})")


def verify_readback(path, asset_dir, support_name):
    contents = path.read_bytes()
    manifest = read_manifest(contents)
    if manifest.get("layout") != "relative":
        raise ValueError("Flat release readback needs a relative-path release manifest")
    records = list(verification_records(manifest, with_logs=True))
    direct, expected_assets, expected_members = flat_asset_layout(path.name, records, support_name)

    asset_dir = Path(asset_dir).resolve()
    require_inventory({entry.name for entry in asset_dir.iterdir()}, expected_assets, "The release asset directory")
    downloaded_manifest = bundled_file(asset_dir, path.name)
    if downloaded_manifest.samefile(path):
        raise ValueError("Use the separately retained candidate manifest for --verify")
    with downloaded_manifest.open("rb") as downloaded:
        if downloaded.read(len(contents) + 1) != contents:
            raise ValueError("The downloaded manifest differs from the candidate manifest")

    with ZipFile(bundled_file(asset_dir, support_name)) as archive:
        entries = archive.infolist()
        members = {entry.filename: entry for entry in entries}
        if len(entries) != len(members):
            raise ValueError("The support ZIP has duplicate entries")
        require_inventory(members.keys(), expected_members, "The support ZIP")
        for member in entries:
            if (member.orig_filename != member.filename or member.flag_bits & 1 or
                    member.compress_type not in (ZIP_STORED, ZIP_DEFLATED)):
                raise ValueError(f"Invalid support ZIP entry: {member.filename}")
        with archive.open(members[path.name]) as packed_manifest:
            if packed_manifest.read(len(contents) + 1) != contents:
                raise ValueError("The manifest in the support ZIP differs from the candidate manifest")

        for group, key, recorded, targets in records:
            name = recorded["file"]
            label = f"{group}/{key} ({name})"
            if name in direct:
                file = bundled_file(asset_dir, Path(name).name)
                size = file.stat().st_size
                stream = file.open("rb")
            else:
                member = members[name]
                size = member.file_size
                stream = archive.open(member)
            with stream:
                if type(recorded.get("bytes")) is not int or size != recorded["bytes"]:
                    raise ValueError(f"Size or SHA-256 mismatch for {label}")
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
                require_identity(stream.tell(), digest, recorded, label)
                if targets:
                    stream.seek(0)
                    require_tested_artifacts(stream.read(), recorded, manifest["artifacts"], targets, key)

    print(f"Verified {len(records)} release files from flat downloads against {path}")
    print(f"Candidate manifest SHA-256 {hashlib.sha256(contents).hexdigest()}")


def write_support_zip(manifest_path, manifest, output):
    if manifest.get("layout") != "relative":
        raise ValueError("The support ZIP needs a relative-path release manifest")
    root = manifest_path.parent.resolve()
    contents = manifest_path.read_bytes()
    if read_manifest(contents) != manifest:
        raise ValueError("The release manifest changed before preparing the support ZIP")
    verified_records = list(verification_records(manifest, with_logs=True))
    direct, _, _ = flat_asset_layout(manifest_path.name, verified_records, output.name)
    records = {}
    output_path = output.resolve()
    for _, _, record, _ in verified_records:
        name = record["file"]
        path = bundled_file(root, name)
        if path == output_path:
            raise ValueError("The support ZIP must be separate from the staged files")
        if name not in direct:
            records[name] = (path, record)
    if manifest_path.resolve() == output_path:
        raise ValueError("The support ZIP must be separate from the manifest")

    output.parent.mkdir(parents=True, exist_ok=True)
    staging = None
    try:
        with tempfile.NamedTemporaryFile(dir=output.parent, prefix=".release-support-", delete=False) as staged:
            staging = Path(staged.name)
        with ZipFile(staging, "w", compression=ZIP_DEFLATED) as archive:
            archive.writestr(manifest_path.name, contents)
            for name, (path, record) in sorted(records.items()):
                archive.write(path, name)
                with archive.open(name) as stream:
                    digest = hashlib.file_digest(stream, "sha256").hexdigest()
                    if digest != record["sha256"] or stream.tell() != record["bytes"]:
                        raise ValueError(f"Staged file changed while packaging {name}")
        staging.replace(output)
    finally:
        if staging is not None:
            staging.unlink(missing_ok=True)
    print(f"Wrote support ZIP with {len(records) + 1} files to {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path, help="Write a new evidence manifest")
    mode.add_argument("--verify", type=Path, help="Verify files against an existing evidence manifest")
    parser.add_argument("--search-root", type=Path, action="append", default=[],
                        help="Also look for files in this directory when verifying")
    parser.add_argument("--with-logs", action="store_true", help="Verify check logs along with release files")
    parser.add_argument("--support-zip", type=Path,
                        help="Verify a relative-path candidate and pack its evidence for a flat release host")
    parser.add_argument("--readback", nargs=2, metavar=("DIRECTORY", "SUPPORT-ZIP"),
                        help="Verify a flat download directory and its support ZIP against the staged manifest")
    parser.add_argument("--verify-artifact", metavar="NAME=FILE", action="append", default=[],
                        help="Verify only the supplied artifact files against --verify. Repeat for more files")
    parser.add_argument("--relative-paths", action="store_true",
                        help="Record paths relative to the output manifest's directory")
    parser.add_argument("--source-root", type=Path,
                        help="Default checkout that produced the artifacts, when separate from this script")
    parser.add_argument("--artifact", metavar="NAME=FILE", action="append", default=[])
    parser.add_argument("--artifact-source", metavar="NAME=CHECKOUT", action="append", default=[],
                        help="Record the checkout that produced a named artifact from a different revision")
    parser.add_argument("--notice", metavar="NAME=FILE", action="append", default=[])
    parser.add_argument("--toolchain", metavar="NAME=VERSION", action="append", default=[])
    parser.add_argument("--passed", metavar="CHECK=LOG", action="append", default=[])
    parser.add_argument("--failed", metavar="CHECK=LOG", action="append", default=[])
    parser.add_argument("--artifact-check", metavar="CHECK=ARTIFACT", action="append", default=[],
                        help="Bind a passing JSON report to an artifact. Repeat for a report with tested_artifacts")
    parser.add_argument("--unverified", metavar="SCENARIO", action="append", default=[])
    args = parser.parse_args()
    if args.verify:
        if any((args.relative_paths, args.source_root, args.artifact, args.artifact_source, args.notice, args.toolchain,
                args.passed, args.failed, args.artifact_check, args.unverified)):
            parser.error("Evidence inputs require --output")
        if args.verify_artifact and (args.search_root or args.with_logs):
            parser.error("--verify-artifact cannot be combined with --search-root or --with-logs")
        if args.support_zip and (args.search_root or args.verify_artifact):
            parser.error("--support-zip cannot be combined with --search-root or --verify-artifact")
        if args.readback and (args.search_root or args.with_logs or args.verify_artifact or args.support_zip):
            parser.error("--readback verifies the complete download set and cannot use other verification options")
        try:
            if args.readback:
                verify_readback(args.verify, *args.readback)
                return
            selected_artifacts = named_values(args.verify_artifact, "--verify-artifact")
            manifest = verify_manifest(args.verify, args.search_root, args.with_logs or args.support_zip is not None,
                                       selected_artifacts)
            if args.support_zip:
                write_support_zip(args.verify, manifest, args.support_zip)
        except (OSError, ValueError, BadZipFile, zlib.error) as error:
            parser.exit(1, f"Release evidence refused: {error}\n")
        return

    if args.search_root or args.with_logs or args.verify_artifact or args.support_zip or args.readback:
        parser.error("Verification options require --verify")
    if not (args.artifact and args.notice and args.toolchain):
        parser.error("--output requires --artifact, --notice and --toolchain")
    try:
        version, source = checkout_record(args.source_root or REPO, "--source-root")
        artifacts = named_values(args.artifact, "--artifact")
        artifact_sources = {}
        for name, root in named_values(args.artifact_source, "--artifact-source").items():
            if name not in artifacts:
                raise ValueError(f"--artifact-source needs an existing artifact: {name}")
            artifact_version, artifact_source = checkout_record(root, "--artifact-source")
            if artifact_version != version:
                raise ValueError(f"Source checkout for {name} is for release {artifact_version}, expected {version}")
            artifact_sources[name] = artifact_source
        notices = named_values(args.notice, "--notice")
        toolchains = named_values(args.toolchain, "--toolchain")
        passed = named_values(args.passed, "--passed")
        failed = named_values(args.failed, "--failed")
        bindings = artifact_bindings(args.artifact_check)
        if passed.keys() & failed.keys():
            raise ValueError("Each check must have one verdict")
        manifest = {
            "schema": "grandleon.release-evidence.v1",
            "version": version,
            "source": source,
            "toolchains": toolchains,
            "artifacts": {key: file_record(path, args.output, args.relative_paths) for key, path in artifacts.items()},
            "notices": {key: file_record(path, args.output, args.relative_paths) for key, path in notices.items()},
            "checks": {
                name: {"verdict": verdict, **file_record(path, args.output, args.relative_paths)}
                for verdict, checks in (("passed", passed), ("failed", failed))
                for name, path in checks.items()
            },
            "unverified": sorted(set(args.unverified)),
        }
        if args.relative_paths:
            manifest["layout"] = "relative"
        for name, artifact_source in artifact_sources.items():
            manifest["artifacts"][name]["source"] = artifact_source
        for check, targets in bindings.items():
            if check not in passed or targets - artifacts.keys():
                raise ValueError(f"Artifact binding for {check} needs a passing report and existing artifacts")
            ordered = sorted(targets)
            report = manifest["checks"][check]
            require_tested_artifacts(Path(passed[check]).read_bytes(), report, manifest["artifacts"], ordered, check)
            report["artifact"] = ordered[0] if len(ordered) == 1 else ordered
        recorded_files = {}
        for group in ("artifacts", "notices", "checks"):
            for record in manifest[group].values():
                name = record["file"]
                identity = (record["bytes"], record["sha256"])
                if recorded_files.setdefault(name, identity) != identity:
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
