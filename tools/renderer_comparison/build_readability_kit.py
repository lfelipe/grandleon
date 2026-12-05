#!/usr/bin/env python3
"""Bundle verified captures for the offline STUDY-06 observer session."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PLATFORMS = {
    "godot-small": "Godot small",
    "godot-large": "Godot large",
    "playstation": "PlayStation",
    "nintendo64": "Nintendo 64",
}
MODES = ("full", "reduced")


def sha256(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def read_index(name):
    return json.loads((HERE / f"{name}-06.json").read_text(encoding="utf-8"))


def add_capture(files, index, record, name, dimensions):
    root = (ROOT / index["capture_directory"]).resolve()
    path = (root / record["file"]).resolve()
    if not path.is_relative_to(root):
        raise ValueError(f"Capture is outside its collection: {path}")
    digest = sha256(path)
    if digest != record["sha256"]:
        raise ValueError(f"Capture hash mismatch: {path}")
    probe = subprocess.check_output(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
         "stream=width,height,codec_name", "-of", "json", path],
        text=True,
    )
    stream, = json.loads(probe)["streams"]
    codec = {".png": "png", ".mp4": "h264"}[path.suffix]
    if [stream["width"], stream["height"]] != dimensions or stream["codec_name"] != codec:
        raise ValueError(f"Unexpected capture dimensions or codec: {path}")
    name = f"media/{name}{path.suffix}"
    files[name] = (path, digest)
    return {"file": name, "sha256": digest, "dimensions": dimensions}


def write_member(kit, name, data):
    kit.writestr(ZipInfo(name), data, compress_type=ZIP_DEFLATED)


def build(output):
    aim = read_index("greywater-aim")
    greywater = read_index("greywater-motion")
    deepwood = read_index("cedar-deepwood-motion")
    if aim["package_sha256"] != greywater["package_sha256"]:
        raise ValueError("The Greywater stills and clips must come from the same package")
    camera = deepwood["ps1_camera_comparison"]
    if camera["greywater_cross_check"]["package_sha256"] != greywater["package_sha256"]:
        raise ValueError("The corrected PlayStation Greywater clips must use the same package")
    page_files = {
        "index.html": HERE / "readability_session.html",
        "FACILITATOR.md": HERE / "READABILITY_STUDY.md",
    }
    files = {name: (path, sha256(path)) for name, path in page_files.items()}
    study = {"schema": "grandleon.readability-study.v1", "platforms": {}}
    for platform, label in PLATFORMS.items():
        samples = {"label": label, "lighting": {}, "motion": {}}
        study["platforms"][platform] = samples
        stills = aim["platforms"][platform]
        for shade in ("day", "dusk"):
            for mode in MODES:
                condition = f"{shade}-{mode}"
                capture = stills["conditions"][condition]
                record = capture["review"] if platform == "nintendo64" else capture["forecast"]
                dimensions = [320, 240] if platform == "nintendo64" else stills["capture_size"]
                samples["lighting"][condition] = add_capture(
                    files, aim, record, f"{platform}-{condition}", dimensions,
                )
        for layout, index in (("greywater", greywater), ("deepwood", deepwood)):
            samples["motion"][layout] = {}
            key = "godot" if layout == "deepwood" and platform == "godot-small" else platform
            for mode in MODES:
                clip = index["players"][key]["conditions"][mode]["clip"]
                if platform == "playstation":
                    if layout == "greywater":
                        candidate = camera["greywater_cross_check"]["modes"][mode]["clip"]
                    else:
                        candidate = camera["modes"][mode]["candidate"]["clip"]
                    capture_index, record = deepwood, candidate
                else:
                    capture_index, record = index, clip
                samples["motion"][layout][mode] = add_capture(
                    files, capture_index, record, f"{platform}-{layout}-{mode}", clip["dimensions"],
                )
        for mode in MODES:
            if samples["motion"]["greywater"][mode]["dimensions"] != samples["motion"]["deepwood"][mode]["dimensions"]:
                raise ValueError(f"Unmatched clip dimensions for {platform}")

    script = ("const study = " + json.dumps(study, indent=2) + ";\n").encode()
    checksums = {name: digest for name, (_, digest) in files.items()}
    checksums["captures.js"] = hashlib.sha256(script).hexdigest()
    with TemporaryDirectory(dir=output.parent) as temp:
        archive = Path(temp) / "observer.zip"
        with ZipFile(archive, "w") as kit:
            for name, (path, digest) in files.items():
                data = path.read_bytes()
                if hashlib.sha256(data).hexdigest() != digest:
                    raise ValueError(f"File changed while packaging: {path}")
                write_member(kit, name, data)
            write_member(kit, "captures.js", script)
            write_member(kit, "SHA256SUMS", "".join(
                f"{digest}  {name}\n" for name, digest in sorted(checksums.items())
            ))
        output.hardlink_to(archive)
    print(f"Packaged {len(files) - len(page_files)} verified captures in {output}")
    print(f"SHA-256 {sha256(output)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new ZIP to write")
    args = parser.parse_args()
    try:
        build(args.output.resolve())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
