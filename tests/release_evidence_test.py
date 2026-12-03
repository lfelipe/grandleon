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


if __name__ == "__main__":
    unittest.main()
