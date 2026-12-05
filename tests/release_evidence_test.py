# SPDX-License-Identifier: MIT
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile


ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "scripts/write-release-evidence.py"
spec = importlib.util.spec_from_file_location("pc_acceptance", ROOT / "platform/godot/scripts/check-pc-acceptance.py")
acceptance = importlib.util.module_from_spec(spec)
spec.loader.exec_module(acceptance)


def identity(path):
    contents = path.read_bytes()
    return {"file": path.name, "bytes": len(contents), "sha256": hashlib.sha256(contents).hexdigest()}


class WindowsArchiveTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def test_install_keeps_archive_identity_for_both_layouts(self):
        for prefix in ("", "grandleon/"):
            with self.subTest(prefix=prefix):
                archive = self.root / "windows.zip"
                install = self.root / ("source creator revisão " + str(len(prefix)))
                with zipfile.ZipFile(archive, "w") as bundle:
                    bundle.writestr(prefix + "launch-pc.cmd", "@echo off")
                    bundle.writestr(prefix + "project/game.gpk", b"campaign")
                source, recorded = acceptance.install_windows_archive(archive, install)
                self.assertEqual(recorded, identity(archive))
                self.assertEqual((source / "project/game.gpk").read_bytes(), b"campaign")

    def test_refuses_ambiguous_or_unsafe_archive_paths(self):
        for entry in ("other/launch-pc.cmd", "../outside", "evil\\escape", "PROJECT/game.gpk", "project/aux.txt"):
            with self.subTest(entry=entry):
                archive = self.root / "unsafe.zip"
                install = self.root / "source creator revisão"
                with zipfile.ZipFile(archive, "w") as bundle:
                    bundle.writestr("launch-pc.cmd", "@echo off")
                    bundle.writestr("project/game.gpk", b"campaign")
                    bundle.writestr(entry, b"invalid")
                with self.assertRaises(ValueError):
                    acceptance.install_windows_archive(archive, install)
                self.assertFalse(install.exists())


class LinuxArchiveTest(unittest.TestCase):
    @staticmethod
    def write_file(bundle, name, data, mode=0o644):
        member = tarfile.TarInfo(name)
        member.mode = mode
        member.size = len(data)
        bundle.addfile(member, io.BytesIO(data))

    def test_install_preserves_archive_identity_and_executable_mode(self):
        for prefix in ("", "grandleon/"):
            with self.subTest(prefix=prefix), tempfile.TemporaryDirectory() as directory:
                archive = Path(directory) / "linux.tar.gz"
                install = Path(directory) / "source creator revisão"
                with tarfile.open(archive, "w:gz") as bundle:
                    self.write_file(bundle, prefix + "launch-pc.sh", b"#!/bin/sh\n", 0o755)
                    self.write_file(bundle, prefix + "project/game.gpk", b"campaign")
                source, recorded = acceptance.install_linux_archive(archive, install)
                self.assertEqual(recorded, identity(archive))
                self.assertTrue((source / "launch-pc.sh").stat().st_mode & 0o100)
                self.assertEqual((source / "project/game.gpk").read_bytes(), b"campaign")

    def test_refuses_links_duplicate_paths_and_files_outside_enclosing_folder(self):
        for name in ("../outside", "grandleon/launch-pc.sh", "grandleon/project/link", "outside"):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                archive = Path(directory) / "linux.tar.gz"
                install = Path(directory) / "source creator revisão"
                with tarfile.open(archive, "w:gz") as bundle:
                    self.write_file(bundle, "grandleon/launch-pc.sh", b"#!/bin/sh\n", 0o755)
                    member = tarfile.TarInfo(name)
                    if name.endswith("/link"):
                        member.type = tarfile.SYMTYPE
                        member.linkname = "game.gpk"
                    bundle.addfile(member)
                with self.assertRaises(ValueError):
                    acceptance.install_linux_archive(archive, install)
                self.assertFalse(install.exists())


class ReleaseEvidenceTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.source = self.root / "source"
        self.source.mkdir()
        version = self.source / "RELEASE_VERSION"
        version.write_text("0.6.0\n", encoding="utf-8")
        git = ["git", "-C", str(self.source), "-c", "user.name=Fixture", "-c", "user.email=test@example.com",
               "-c", "commit.gpgsign=false"]
        subprocess.run([*git, "init", "-q"], check=True)
        subprocess.run([*git, "add", "RELEASE_VERSION"], check=True)
        subprocess.run([*git, "commit", "-qm", "Fixture"], check=True)
        self.archive = self.root / "windows.zip"
        self.archive.write_bytes(b"actual archive")
        self.notice = self.root / "notice.txt"
        self.notice.write_text("License", encoding="utf-8")
        self.result = self.root / "result.json"
        self.result.write_text(json.dumps({"passed": True, "tested_artifact": identity(self.archive)}), encoding="utf-8")
        self.manifest = self.root / "evidence.json"

    def command(self, *args):
        return subprocess.run([sys.executable, str(MANIFEST), *map(str, args)], capture_output=True, text=True)

    def generate(self, *extra):
        return self.command("--output", self.manifest, "--source-root", self.source,
                            "--artifact", f"windows={self.archive}", "--notice", f"project={self.notice}",
                            "--toolchain", "test=1", "--passed", f"windows-launcher={self.result}",
                            "--artifact-check", "windows-launcher=windows", *extra)

    def test_passing_report_cannot_cover_replaced_archive(self):
        generated = self.generate()
        self.assertEqual(generated.returncode, 0, generated.stderr)
        verified = self.command("--verify", self.manifest, "--with-logs")
        self.assertEqual(verified.returncode, 0, verified.stderr)
        self.assertIn("Verified 3 release files", verified.stdout)
        original = self.manifest.read_bytes()
        self.assertNotIn("source", json.loads(original)["artifacts"]["windows"])
        self.archive.write_bytes(b"forged archive")
        refused = self.generate()
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("does not identify the exact artifact bytes", refused.stderr)
        self.assertEqual(self.manifest.read_bytes(), original)

        rehashed = json.loads(original)
        rehashed["artifacts"]["windows"] = identity(self.archive)
        self.manifest.write_text(json.dumps(rehashed), encoding="utf-8")
        hashes_only = self.command("--verify", self.manifest)
        self.assertEqual(hashes_only.returncode, 0, hashes_only.stderr)
        refused = self.command("--verify", self.manifest, "--with-logs")
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("does not identify the exact artifact bytes", refused.stderr)

    def test_disc_report_binds_both_files(self):
        image = self.root / "game.bin"
        cue = self.root / "game.cue"
        image.write_bytes(b"disc image")
        cue.write_bytes(b'FILE "game.bin" BINARY')
        self.result.write_text(json.dumps({
            "passed": True, "tested_artifacts": {"bin": identity(image), "cue": identity(cue)},
        }), encoding="utf-8")
        inputs = ("--output", self.manifest, "--source-root", self.source,
                  "--artifact", f"bin={image}", "--artifact", f"cue={cue}",
                  "--notice", f"project={self.notice}", "--toolchain", "test=1",
                  "--passed", f"boot={self.result}", "--artifact-check", "boot=bin")
        partial = self.command(*inputs)
        self.assertNotEqual(partial.returncode, 0)
        self.assertFalse(self.manifest.exists())

        generated = self.command(*inputs, "--artifact-check", "boot=cue")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        manifest = json.loads(self.manifest.read_bytes())
        self.assertEqual(manifest["checks"]["boot"]["artifact"], ["bin", "cue"])
        verified = self.command("--verify", self.manifest, "--with-logs")
        self.assertEqual(verified.returncode, 0, verified.stderr)
        self.assertIn("Verified 4 release files", verified.stdout)

        cue.write_bytes(b'FILE "another.bin" BINARY')
        manifest["artifacts"]["cue"] = identity(cue)
        self.manifest.write_text(json.dumps(manifest), encoding="utf-8")
        self.assertEqual(self.command("--verify", self.manifest).returncode, 0)
        refused = self.command("--verify", self.manifest, "--with-logs")
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("does not identify the exact artifact bytes for cue", refused.stderr)

    def test_artifact_source_override(self):
        other = self.root / "builder source"
        subprocess.run(["git", "clone", "-q", str(self.source), str(other)], check=True)
        git = ["git", "-C", str(other), "-c", "user.name=Fixture", "-c", "user.email=test@example.com",
               "-c", "commit.gpgsign=false"]
        subprocess.run([*git, "commit", "-qm", "Builder snapshot", "--allow-empty"], check=True)
        (other / "local.patch").write_text("local change\n", encoding="utf-8")
        revision = subprocess.check_output([*git, "rev-parse", "HEAD"], text=True).strip()
        builder = self.root / "builder.tar.gz"
        builder.write_bytes(b"builder archive")
        override = f"builder={other}"
        inputs = ("--artifact", f"builder={builder}", "--artifact-source", override)

        generated = self.generate(*inputs)
        self.assertEqual(generated.returncode, 0, generated.stderr)
        original = self.manifest.read_bytes()
        manifest = json.loads(original)
        self.assertNotEqual(manifest["source"]["revision"], revision)
        self.assertNotIn("source", manifest["artifacts"]["windows"])
        self.assertEqual(manifest["artifacts"]["builder"]["source"], {"revision": revision, "dirty": True})
        verified = self.command("--verify", self.manifest, "--with-logs")
        self.assertEqual(verified.returncode, 0, verified.stderr)

        unknown = self.generate("--artifact-source", override)
        self.assertNotEqual(unknown.returncode, 0)
        self.assertIn("needs an existing artifact", unknown.stderr)
        (other / "RELEASE_VERSION").write_text("0.5.0\n", encoding="utf-8")
        mismatch = self.generate(*inputs)
        self.assertNotEqual(mismatch.returncode, 0)
        self.assertIn("expected 0.6.0", mismatch.stderr)
        self.assertEqual(self.manifest.read_bytes(), original)

        manifest["artifacts"]["builder"]["source"]["dirty"] = 1
        self.manifest.write_text(json.dumps(manifest), encoding="utf-8")
        invalid = self.command("--verify", self.manifest)
        self.assertNotEqual(invalid.returncode, 0)
        self.assertIn("Invalid source checkout in artifacts/builder", invalid.stderr)

    def test_relative_bundle_preserves_same_named_disc_and_report_files(self):
        args = []
        for label in ("offline", "wsl"):
            disc = self.root / "discs" / label
            disc.mkdir(parents=True)
            image = disc / "game.bin"
            cue = disc / "game.cue"
            image.write_bytes(label.encode("ascii"))
            cue.write_bytes(b'FILE "game.bin" BINARY')
            files = {f"{label}-bin": image, f"{label}-cue": cue}
            logs = self.root / "logs" / label
            logs.mkdir(parents=True)
            report = logs / "result.json"
            report.write_text(json.dumps({
                "passed": True, "tested_artifacts": {key: identity(file) for key, file in files.items()},
            }), encoding="utf-8")
            for key, file in files.items():
                args.extend(["--artifact", f"{key}={file}", "--artifact-check", f"{label}={key}"])
            args.extend(["--passed", f"{label}={report}"])

        flat = self.generate(*args)
        self.assertNotEqual(flat.returncode, 0)
        self.assertIn("Stage the different inputs named game.bin", flat.stderr)
        generated = self.generate("--relative-paths", *args)
        self.assertEqual(generated.returncode, 0, generated.stderr)
        manifest = json.loads(self.manifest.read_bytes())
        self.assertEqual(manifest["layout"], "relative")
        self.assertEqual(manifest["artifacts"]["wsl-cue"]["file"], "discs/wsl/game.cue")
        self.assertEqual(manifest["checks"]["offline"]["file"], "logs/offline/result.json")
        verified = self.command("--verify", self.manifest, "--with-logs")
        self.assertEqual(verified.returncode, 0, verified.stderr)
        self.assertIn("Verified 9 release files", verified.stdout)

        image.write_bytes((self.root / "discs/offline/game.bin").read_bytes())
        refused = self.command("--verify", self.manifest, "--with-logs")
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("Size or SHA-256 mismatch for artifacts/wsl-bin", refused.stderr)

    def test_relative_bundle_refuses_paths_outside_its_directory(self):
        self.manifest = self.root / "staging/evidence.json"
        refused = self.generate("--relative-paths")
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("Candidate file must be inside the manifest directory", refused.stderr)
        self.assertFalse(self.manifest.exists())

        self.manifest = self.root / "evidence.json"
        generated = self.generate("--relative-paths")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        original = self.manifest.read_bytes()
        for value in ("../windows.zip", "/windows.zip", "discs/../windows.zip", "C:/windows.zip", "discs\\windows.zip"):
            with self.subTest(value=value):
                manifest = json.loads(original)
                manifest["artifacts"]["windows"]["file"] = value
                self.manifest.write_text(json.dumps(manifest), encoding="utf-8")
                refused = self.command("--verify", self.manifest, "--with-logs")
                self.assertNotEqual(refused.returncode, 0)
                self.assertIn("Invalid candidate path", refused.stderr)

    def test_support_zip_follows_manifest_paths_and_restores_flat_downloads(self):
        for original, relative in ((self.archive, "downloads/windows.zip"),
                                   (self.notice, "source/NOTICE"),
                                   (self.result, "replays/android/result.json")):
            target = self.root / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            original.rename(target)
        self.archive = self.root / "downloads/windows.zip"
        self.notice = self.root / "source/NOTICE"
        self.result = self.root / "replays/android/result.json"
        unlisted = self.result.parent / "unlisted.txt"
        unlisted.write_text("Only manifest entries belong in the support ZIP.", encoding="utf-8")
        disc = self.root / "wsl/playstation/game.cue"
        disc.parent.mkdir(parents=True)
        disc.write_text('FILE "game.bin" BINARY\n', encoding="utf-8")
        generated = self.generate("--relative-paths", "--artifact", f"wsl-cue={disc}")
        self.assertEqual(generated.returncode, 0, generated.stderr)

        support = self.root / "support.zip"
        packaged = self.command("--verify", self.manifest, "--support-zip", support)
        self.assertEqual(packaged.returncode, 0, packaged.stderr)
        restored = self.root / "readback"
        with zipfile.ZipFile(support) as archive:
            self.assertCountEqual(archive.namelist(), [self.manifest.name, "source/NOTICE",
                                                      "replays/android/result.json", "wsl/playstation/game.cue"])
            archive.extractall(restored)
        (restored / "downloads").mkdir()
        (restored / "downloads/windows.zip").write_bytes(self.archive.read_bytes())
        self.assertEqual((restored / self.manifest.name).read_bytes(), self.manifest.read_bytes())
        verified = self.command("--verify", restored / self.manifest.name, "--with-logs")
        self.assertEqual(verified.returncode, 0, verified.stderr)

        original = support.read_bytes()
        self.result.write_text("stale report", encoding="utf-8")
        refused = self.command("--verify", self.manifest, "--support-zip", support)
        self.assertNotEqual(refused.returncode, 0)
        self.assertEqual(support.read_bytes(), original)

    def test_verify_flat_readback_against_the_staged_manifest(self):
        (self.root / "downloads").mkdir()
        archive = self.root / "downloads" / self.archive.name
        self.archive.rename(archive)
        self.archive = archive
        generated = self.generate("--relative-paths")
        self.assertEqual(generated.returncode, 0, generated.stderr)

        downloaded = self.root / "download revisão"
        downloaded.mkdir()
        support = downloaded / "release support.zip"
        packaged = self.command("--verify", self.manifest, "--support-zip", support)
        self.assertEqual(packaged.returncode, 0, packaged.stderr)
        downloaded_manifest = downloaded / self.manifest.name
        downloaded_artifact = downloaded / archive.name
        manifest_bytes = self.manifest.read_bytes()
        artifact_bytes = archive.read_bytes()
        downloaded_manifest.write_bytes(manifest_bytes)
        downloaded_artifact.write_bytes(artifact_bytes)
        with zipfile.ZipFile(support) as packed:
            members = {name: packed.read(name) for name in packed.namelist()}

        def rewrite_support(entries, extra=None):
            with zipfile.ZipFile(support, "w") as packed:
                for name, contents in entries.items():
                    packed.writestr(name, contents)
                if extra:
                    packed.writestr(*extra)

        args = ("--verify", self.manifest, "--readback", downloaded, support.name)
        archive.unlink()
        self.notice.unlink()
        self.result.unlink()
        verified = self.command(*args)
        self.assertEqual(verified.returncode, 0, verified.stderr)
        self.assertIn("Verified 3 release files from flat downloads", verified.stdout)
        self.assertIn(hashlib.sha256(manifest_bytes).hexdigest(), verified.stdout)
        self.assertCountEqual(downloaded.iterdir(), [support, downloaded_manifest, downloaded_artifact])

        stale_asset = downloaded / "windows-previous.zip"
        stale_asset.write_bytes(b"Earlier download")
        refused = self.command(*args)
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("release asset directory has unexpected contents", refused.stderr)
        self.assertIn(f"extra: {stale_asset.name}", refused.stderr)

        downloaded_artifact.unlink()
        refused = self.command(*args)
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn(f"missing: {archive.name}", refused.stderr)
        self.assertIn(f"extra: {stale_asset.name}", refused.stderr)
        stale_asset.unlink()
        downloaded_artifact.write_bytes(b"#" * len(artifact_bytes))
        self.assertIn("Size or SHA-256 mismatch for artifacts/windows", self.command(*args).stderr)
        downloaded_artifact.write_bytes(artifact_bytes)

        stale = json.loads(manifest_bytes)
        stale["version"] = "0.5.0"
        stale_bytes = json.dumps(stale).encode()
        rewrite_support({**members, self.manifest.name: stale_bytes})
        self.assertIn("manifest in the support ZIP differs", self.command(*args).stderr)
        downloaded_manifest.write_bytes(stale_bytes)
        self.assertIn("downloaded manifest differs", self.command(*args).stderr)
        downloaded_manifest.write_bytes(manifest_bytes)

        rewrite_support({**members, self.result.name: b"#" * len(members[self.result.name])})
        self.assertIn("Size or SHA-256 mismatch for checks/windows-launcher", self.command(*args).stderr)
        with zipfile.ZipFile(support, "a") as packed, self.assertWarns(UserWarning):
            packed.writestr(self.result.name, members[self.result.name])
        self.assertIn("duplicate entries", self.command(*args).stderr)
        rewrite_support(members, ("../unexpected", b"extra"))
        self.assertIn("unexpected contents", self.command(*args).stderr)
        rewrite_support({name: payload for name, payload in members.items() if name != self.notice.name})
        self.assertIn("missing: notice.txt", self.command(*args).stderr)

        support.write_bytes(b"truncated")
        refused = self.command(*args)
        self.assertEqual(refused.returncode, 1, refused.stderr)
        self.assertIn("Release evidence refused", refused.stderr)

    def test_support_zip_refuses_names_that_cannot_be_published_together(self):
        downloads = self.root / "downloads"
        downloads.mkdir()
        destination = downloads / self.archive.name
        self.archive.rename(destination)
        self.archive = destination
        generated = self.generate("--relative-paths")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        for filename in (destination.name, self.manifest.name):
            with self.subTest(filename=filename):
                support = self.root / "staging" / filename
                refused = self.command("--verify", self.manifest, "--support-zip", support)
                self.assertNotEqual(refused.returncode, 0)
                self.assertIn("need distinct names", refused.stderr)
                self.assertFalse(support.exists())

        duplicate = downloads / self.manifest.name
        duplicate.write_bytes(b"another artifact")
        generated = self.generate("--relative-paths", "--artifact", f"extra={duplicate}")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        support = self.root / "staging" / "support.zip"
        refused = self.command("--verify", self.manifest, "--support-zip", support)
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("need distinct names", refused.stderr)
        self.assertFalse(support.exists())

    def test_verify_refuses_a_manifest_that_repeats_an_artifact_record(self):
        generated = self.generate()
        self.assertEqual(generated.returncode, 0, generated.stderr)
        manifest = self.manifest.read_text(encoding="utf-8")
        ambiguous = manifest.replace('"windows": {', '"windows": {"file":"omitted.zip"},\n    "windows": {', 1)
        self.manifest.write_text(ambiguous, encoding="utf-8")
        refused = self.command("--verify", self.manifest, "--with-logs")
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("Duplicate JSON field: windows", refused.stderr)

    def test_passing_report_cannot_repeat_the_verdict(self):
        report = self.result.read_text(encoding="utf-8")
        self.result.write_text('{"passed": false, ' + report[1:], encoding="utf-8")
        refused = self.generate()
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("Duplicate JSON field: passed", refused.stderr)
        self.assertFalse(self.manifest.exists())

    def test_detached_downloads_use_the_explicit_files(self):
        android = self.root / "android.apk"
        android.write_bytes(b"Android archive")
        generated = self.generate("--relative-paths", "--artifact", f"android={android}")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        client = self.root / "download revisão"
        client.mkdir()
        manifest = client / self.manifest.name
        manifest.write_bytes(self.manifest.read_bytes())
        windows_download = client / "Windows (1).zip"
        windows_download.write_bytes(self.archive.read_bytes())
        android_download = client / "Android (1).apk"
        android_download.write_bytes(android.read_bytes())

        args = ("--verify", manifest, "--verify-artifact", f"windows={windows_download}",
                "--verify-artifact", f"android={android_download}")
        verified = self.command(*args)
        self.assertEqual(verified.returncode, 0, verified.stderr)
        self.assertIn("Verified 2 selected artifacts", verified.stdout)

        windows_download.write_bytes(b"forged archive")
        refused = self.command(*args)
        self.assertEqual(refused.returncode, 1, refused.stderr)
        self.assertIn("Size or SHA-256 mismatch for artifacts/windows", refused.stderr)

    def test_download_verification_rejects_unknown_artifacts_and_log_options(self):
        generated = self.generate()
        self.assertEqual(generated.returncode, 0, generated.stderr)
        args = ("--verify", self.manifest, "--verify-artifact", f"windows={self.archive}")
        refused = self.command("--verify", self.manifest, "--verify-artifact", f"other={self.archive}")
        self.assertEqual(refused.returncode, 1, refused.stderr)
        self.assertIn("Missing or invalid artifact: other", refused.stderr)
        for extra in (("--with-logs",), ("--search-root", self.root),
                      ("--verify-artifact", f"windows={self.archive}")):
            with self.subTest(extra=extra):
                self.assertNotEqual(self.command(*args, *extra).returncode, 0)

    def test_relative_bundle_refuses_a_link_outside_its_directory(self):
        generated = self.generate("--relative-paths")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        with tempfile.TemporaryDirectory() as outside:
            target = Path(outside) / self.archive.name
            target.write_bytes(self.archive.read_bytes())
            link = self.root / "linked.zip"
            try:
                link.symlink_to(target)
            except OSError as error:
                if sys.platform == "win32":
                    self.skipTest(f"Creating symlinks requires permission on this host: {error}")
                raise
            link.replace(self.archive)
            refused = self.command("--verify", self.manifest)
            self.assertNotEqual(refused.returncode, 0)
            self.assertIn("Candidate path leaves the manifest directory", refused.stderr)


if __name__ == "__main__":
    unittest.main()
