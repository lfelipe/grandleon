# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


COMMAND = Path(__file__).resolve().parent.parent / "scripts/compare-console-saves.py"


class ConsoleSaveComparisonTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def dump(self, name, data):
        path = self.root / name
        path.write_bytes(data)
        return path

    def compare(self, *args):
        return subprocess.run([sys.executable, COMMAND, *args], capture_output=True, text=True)

    def test_reports_physical_frames_and_exact_recovery_changes(self):
        before = bytes(128 * 1024)
        captured = bytearray(before)
        captured[127:129] = b"\x07\x08"
        captured[55 * 128 + 1] = 9
        recovered = bytearray(captured)
        recovered[128] = 0

        before_path = self.dump("before.mcd", before)
        captured_path = self.dump("captured.mcd", captured)
        recovered_path = self.dump("after cold boot.mcd", recovered)
        run = self.compare("ps1", before_path, captured_path, "--after-recovery", recovered_path)
        self.assertEqual(run.returncode, 0, run.stderr)
        result = json.loads(run.stdout)
        self.assertEqual(result["before_to_captured"], {
            "changed_bytes": 3,
            "ranges": [{"offset": 127, "bytes": 2}, {"offset": 55 * 128 + 1, "bytes": 1}],
            "physical_frames": [0, 1, 55],
        })
        self.assertEqual(result["captured_to_after_recovery"], {
            "changed_bytes": 1,
            "ranges": [{"offset": 128, "bytes": 1}],
            "physical_frames": [1],
        })
        self.assertEqual(result["captured"]["sha256"], hashlib.sha256(captured).hexdigest())
        self.assertEqual(captured_path.read_bytes(), captured)
        self.assertEqual(recovered_path.read_bytes(), recovered)

    def test_compares_both_endpoints_and_reports_other_values(self):
        before = bytes(32 * 1024)
        reference = bytearray(before)
        reference[12:14] = b"\x11\x22"
        before_path = self.dump("before.ram", before)
        reference_path = self.dump("complete.ram", reference)
        mixed = bytearray(before)
        mixed[12] = reference[12]
        other = bytearray(mixed)
        other[13] = 5
        other[-1] = 5

        cases = (
            ("matches_before", before, []),
            ("matches_completed_reference", reference, []),
            ("mix_of_before_and_reference_bytes", mixed, []),
            ("contains_other_values", other, [13, len(before) - 1]),
        )
        for comparison, captured, offsets in cases:
            with self.subTest(comparison=comparison):
                captured_path = self.dump(comparison + ".ram", captured)
                run = self.compare("n64", before_path, captured_path,
                                   "--completed-reference", reference_path, "--after-recovery", captured_path)
                self.assertEqual(run.returncode, 0, run.stderr)
                result = json.loads(run.stdout)
                self.assertEqual(result["reference_comparison"], comparison)
                self.assertEqual(result["changes_matching_neither_endpoint"], {
                    "changed_bytes": len(offsets),
                    "ranges": [{"offset": index, "bytes": 1} for index in offsets],
                })
                self.assertEqual(result["captured_to_after_recovery"], {"changed_bytes": 0, "ranges": []})

    def test_refuses_incomplete_and_wrapped_dumps(self):
        size = 32 * 1024
        original = self.dump("before.ram", bytes(size))
        for invalid_size in (size - 1, size + 64):
            with self.subTest(invalid_size=invalid_size):
                candidate = self.dump("capture.ram", bytes(invalid_size))
                run = self.compare("n64", original, candidate)
                self.assertEqual(run.returncode, 1)
                self.assertEqual(run.stdout, "")
                self.assertIn(f"must be a raw {size}-byte dump", run.stderr)


if __name__ == "__main__":
    unittest.main()
