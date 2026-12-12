# SPDX-License-Identifier: MIT
from fractions import Fraction
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from console_capture_timing import check_timestamps, frame_hashes, measure_holds, probe_video


class ConsoleCaptureTimingTest(unittest.TestCase):
    def test_checks_capture_pts_without_using_the_container_frame_rate(self):
        times = [0, 17, 33, 50, 67, 83, 100, 117, 133, 150, 167]
        clock = Fraction(1, 1000)
        rate = Fraction(60000, 1001)
        self.assertAlmostEqual(float(check_timestamps(times, clock, rate)), 59.88, places=2)
        with self.assertRaisesRegex(ValueError, "not one declared retrace"):
            check_timestamps(times[:4] + times[5:], clock, rate)
        with self.assertRaisesRegex(ValueError, "not one declared retrace"):
            check_timestamps([0, 1, 1, 2], Fraction(1, 60), Fraction(60))
        with self.assertRaisesRegex(ValueError, "timestamps drift"):
            check_timestamps(list(range(0, 81, 16)), clock, rate)
        self.assertEqual(check_timestamps(list(range(5)), Fraction(1, 50), Fraction(50)), 50)

    def test_counts_complete_image_holds_and_censors_window_edges(self):
        hashes = list("aabbbccddefgg")
        timestamps = list(range(len(hashes)))
        report = measure_holds(hashes, timestamps, Fraction(1, 60), [
            ("horizontal", 2, 7), ("transition", 4, 9), ("vertical", 7, 13),
        ], (0, 2))
        self.assertEqual(report["horizontal"]["hold_counts_by_capture_frames"], {2: 1, 3: 1})
        self.assertEqual(report["horizontal"]["longest_hold"], {
            "capture_frames": [2, 5], "length_in_capture_frames": 3, "ms": 50,
        })
        self.assertEqual(report["horizontal"]["mean_image_changes_per_second"], 24)
        self.assertIsNone(report["horizontal"]["entry_hold"])
        self.assertEqual(report["transition"]["hold_counts_by_capture_frames"], {2: 2})
        self.assertEqual(report["transition"]["entry_hold"], {
            "capture_frames": [2, 5], "length_in_capture_frames": 3, "ms": 50,
        })
        self.assertEqual(report["vertical"]["hold_counts_by_capture_frames"], {1: 2, 2: 1})
        self.assertEqual(report["vertical"]["entry_hold"], {
            "capture_frames": [5, 7], "length_in_capture_frames": 2, "ms": 33.3333,
        })

        with self.assertRaisesRegex(ValueError, "crop changes"):
            measure_holds(hashes, timestamps, Fraction(1, 60), [("horizontal", 2, 7)], (0, 3))
        with self.assertRaisesRegex(ValueError, "needs a hold"):
            measure_holds(hashes, timestamps, Fraction(1, 60), [("horizontal", 0, 4)])
        with self.assertRaisesRegex(ValueError, "different counts"):
            measure_holds(hashes, timestamps[:-1], Fraction(1, 60), [("horizontal", 2, 7)])

    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "FFmpeg and ffprobe are needed")
    def test_decodes_a_lossless_crop_without_cadence_conversion(self):
        with tempfile.TemporaryDirectory() as directory:
            clip = Path(directory) / "console capture revisão.mkv"
            # Left crop repeats; a changing mark at the right edge distinguishes every full frame.
            source = bytearray()
            for frame, shade in enumerate([0, 0, 80, 80, 80, 160, 160, 240, 240]):
                source.extend(bytes([shade, shade, shade]) * 3 + bytes([frame, 0, 0]))
            subprocess.run([
                "ffmpeg", "-nostdin", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
                "-video_size", "4x1", "-framerate", "60000/1001", "-i", "pipe:",
                "-c:v", "ffv1", str(clip),
            ], input=source, check=True)
            stream, timestamps = probe_video(clip)
            clock = Fraction(stream["time_base"])
            check_timestamps(timestamps, clock, Fraction(60000, 1001))
            hashes = frame_hashes(clip, (0, 0, 3, 1), 4, 1)
            self.assertEqual(len(hashes), 9)
            self.assertEqual(len(set(frame_hashes(clip, None, 4, 1))), 9)
            report = measure_holds(hashes, timestamps, clock, [("scroll", 2, 8)], (0, 2))
            self.assertEqual(report["scroll"]["hold_counts_by_capture_frames"], {2: 1, 3: 1})
            self.assertEqual(report["scroll"]["longest_hold"]["capture_frames"], [2, 5])
            entry = measure_holds(hashes, timestamps, clock, [("transition", 3, 8)])["transition"]
            self.assertEqual(entry["entry_hold"], {
                "capture_frames": [2, 5], "length_in_capture_frames": 3, "ms": 50,
            })
            self.assertEqual(entry["longest_hold"]["length_in_capture_frames"], 2)


if __name__ == "__main__":
    unittest.main()
