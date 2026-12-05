# SPDX-License-Identifier: MIT
"""Exercise timing and budget failures without a console toolchain."""
import copy
import csv
from pathlib import Path
import tempfile
import unittest

from castle_metrics import (
    CPU_HZ, DISPLAY_OBSERVER, LEGACY_DISPLAY_OBSERVER, PHASES, RETRACE_CYCLES, SCHEMA, STILLS,
    compare, read_display_deadlines, read_ordered_packets, read_packet_types, read_presented_frames,
    read_renderer_cycles, read_timing,
)


class CastleMetricsTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.capture = Path(scratch.name)
        self.windows = [(phase, offset, offset + 80) for phase, offset in zip(PHASES, (20, 150, 280))]
        self.samples = []
        for phase, start, end in self.windows:
            self.samples.append(("outside", RETRACE_CYCLES * (start - 2), start - 2))
            self.samples.extend((phase, RETRACE_CYCLES * update, update) for update in range(start, end, 2))
            self.samples.append(("outside", RETRACE_CYCLES * end, end))
        self.write_csv("scroll-windows.csv", ["phase", "first_update", "end_update"], self.windows)
        self.baseline = self.report()

    def write_csv(self, file, header, rows):
        with (self.capture / file).open("w", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(header)
            writer.writerows(rows)

    def report(self):
        self.write_trace()
        return {
            "schema": SCHEMA, "players": 2, "cpu_hz": CPU_HZ,
            "observer": DISPLAY_OBSERVER, "scene_sha256": "scene",
            "probe_sha256": "probe", "emulator_image_id": "image",
            "identities": {"game.bin": "disc"},
            "stills": dict.fromkeys(STILLS, "frame"),
            "memory": {"ram": {"bytes": 2096924, "capacity": 2097152},
                       "texture_vram": {"bytes": 200256, "capacity": 720896},
                       "packets": {"bytes": 38860, "capacity": 57344}},
            "phases": read_timing(self.capture),
        }

    def write_trace(self, skip=()):
        self.write_csv("scroll-swaps.csv", ["index", "phase", "cycle", "update"],
                       [(index, *row) for index, row in enumerate(self.samples) if index not in skip])

    def test_steady_trace_and_memory_deltas(self):
        candidate = self.report()
        candidate["memory"]["ram"]["bytes"] += 4
        result = compare(self.baseline, candidate)
        self.assertTrue(result["passed"])
        self.assertEqual(result["phases"]["room"]["fps_delta_percent"], 0)
        self.assertEqual(result["memory"]["ram"]["headroom_bytes"], 224)
        self.assertEqual(result["memory"]["ram"]["used_delta_bytes"], 4)

    def test_renderer_cycles_group_calls_within_display_windows(self):
        name = "cache_world_visibility"
        self.write_csv("renderer-cycles.csv", ["function", "update", "calls", "cycles"], [
            (name, 20, 2, CPU_HZ // 100), (name, 22, 3, CPU_HZ // 50),
            (name, 150, 1, CPU_HZ // 100),
            ("ps1_ui_render", 20, 1, CPU_HZ // 100),
        ])
        profile = read_renderer_cycles(self.capture / "renderer-cycles.csv", self.baseline["phases"])
        self.assertEqual(profile["phases"]["room"][name], {
            "sampled_updates": 2, "calls": 5,
            "mean_ms_per_sampled_update": 15, "peak_ms_per_sampled_update": 20,
        })
        self.assertEqual(profile["phases"]["horizontal"][name]["calls"], 1)
        self.assertEqual(profile["phases"]["room"]["ps1_ui_render"]["calls"], 1)
        self.assertEqual(profile["phases"]["vertical"], {})

    def test_display_deadlines_distinguish_packet_build_from_gpu_completion(self):
        phases = {phase: {"window": [first, end], "intervals": 2}
                  for phase, first, end in (("room", 10, 15), ("horizontal", 17, 23), ("vertical", 26, 31))}
        events = [(tick * RETRACE_CYCLES, "vsync", tick, tick, 0, 0) for tick in range(32)]
        swaps = []
        for index, tick in enumerate((8, 10, 12, 14, 17, 20, 22, 26, 28, 30)):
            arrival = tick * RETRACE_CYCLES
            phase = next((name for name, data in phases.items()
                          if data["window"][0] <= tick < data["window"][1]), "outside")
            swaps.append((index, phase, arrival + 120, tick))
            timings = {"clear": arrival - 2400, "submit": arrival - 1000, "ready": arrival - 100}
            if tick == 20:
                timings["clear"] = arrival - RETRACE_CYCLES - 250
                timings["submit"] = arrival - RETRACE_CYCLES + 250
            if tick == 26:
                timings["clear"] = arrival - RETRACE_CYCLES - 1500
                timings["submit"] = arrival - RETRACE_CYCLES - 500
            for kind, cycle in timings.items():
                step = cycle // RETRACE_CYCLES
                events.append((cycle, kind, step, step, 0, 0))
            events.append((arrival + 120, "display", tick, tick, tick - 2, 0))
        self.write_csv("scroll-swaps.csv", ["index", "phase", "cycle", "update"], swaps)
        header = ["event", "update", "retrace", "cycle", "image_tick", "mode"]
        trace = [(kind, update, retrace, cycle, image, mode)
                 for cycle, kind, update, retrace, image, mode in sorted(events)]
        self.write_csv("display-deadlines.csv", header, trace)
        summary = read_display_deadlines(self.capture, phases)["phases"]
        self.assertEqual(summary["room"]["snapshot_ages"], {2: 3})
        self.assertEqual(summary["horizontal"]["late_draws"], [
            {"update": 17, "build_update": 16, "hold_retraces": 3,
             "stage_at_last_miss": "before_build", "ready_delta_cycles": RETRACE_CYCLES - 100},
            {"update": 20, "build_update": 18, "hold_retraces": 3,
             "stage_at_last_miss": "building_packets", "ready_delta_cycles": RETRACE_CYCLES - 100},
        ])
        self.assertEqual(summary["vertical"]["late_draws"][0]["stage_at_last_miss"], "submitted")
        self.write_csv("display-deadlines.csv", header,
                       [row for row in trace if not (row[0] == "ready" and row[1] == 19)])
        with self.assertRaisesRegex(ValueError, "display flip is missing"):
            read_display_deadlines(self.capture, phases)

    def test_renderer_cycles_reject_duplicate_and_out_of_window_samples(self):
        name = "cache_world_visibility"
        for rows in ([(name, 20, 1, 500), (name, 20, 1, 500)], [(name, 19, 1, 500)]):
            with self.subTest(rows=rows):
                self.write_csv("renderer-cycles.csv", ["function", "update", "calls", "cycles"], rows)
                with self.assertRaisesRegex(ValueError, "invalid renderer cycle sample"):
                    read_renderer_cycles(self.capture / "renderer-cycles.csv", self.baseline["phases"])

    def test_visibility_mesh_trace_accounts_for_every_renderer_call(self):
        path = self.capture / "renderer-cycles.csv"
        self.write_csv(path.name, ["function", "update", "calls", "cycles"], [
            ("cache_world_visibility", 150, 2, 500), ("cache_world_visibility", 152, 1, 100),
        ])
        rows = [(150, "0x80080000", 300), (150, "0x80080004", 200), (152, "0x80080000", 100)]
        header = ["update", "mesh", "cycles"]
        self.write_csv("visibility-meshes.csv", header, rows)
        profile = read_renderer_cycles(path, self.baseline["phases"])
        self.assertEqual(profile["visibility_meshes"]["phases"]["horizontal"], {
            "0x80080000": {"calls": 2, "cycles": 400}, "0x80080004": {"calls": 1, "cycles": 200},
        })
        self.write_csv("visibility-meshes.csv", header, rows[:-1])
        with self.assertRaisesRegex(ValueError, "visibility mesh trace disagrees"):
            read_renderer_cycles(path, self.baseline["phases"])

    def test_packet_profile_totals_by_draw_and_phase(self):
        self.write_csv("packet-types.csv", ["draw", "update", "opcode", "packets", "bytes"], [
            (1, 20, "24", 2, 64), (1, 20, "34", 1, 40), (2, 22, "24", 1, 32),
            (5, 150, "3c", 2, 104), (8, 280, "24", 3, 96),
        ])
        result = read_packet_types(self.capture / "packet-types.csv", self.baseline["phases"])
        self.assertEqual(result["phases"]["room"], {
            "draws": 2, "opcodes": {"24": {"packets": 3, "bytes": 96}, "34": {"packets": 1, "bytes": 40}},
        })
        self.assertEqual(result["phases"]["horizontal"]["opcodes"]["3c"], {"packets": 2, "bytes": 104})

    def test_packet_profile_rejects_duplicate_or_incomplete_samples(self):
        header = ["draw", "update", "opcode", "packets", "bytes"]
        sample = (1, 20, "24", 1, 32)
        self.write_csv("packet-types.csv", header, [sample, sample])
        with self.assertRaisesRegex(ValueError, "invalid DMA packet type sample"):
            read_packet_types(self.capture / "packet-types.csv", self.baseline["phases"])
        self.write_csv("packet-types.csv", header, [sample])
        with self.assertRaisesRegex(ValueError, "missing phase"):
            read_packet_types(self.capture / "packet-types.csv", self.baseline["phases"])

    def test_ordered_packet_comparison_matches_update_and_submission(self):
        original = b"\x01\x01\x02\x03\x24\x01\x04\x05\x06\x30"
        for draw in ("20-0", "150-0", "150-1", "280-0"):
            (self.capture / f"ot-{draw}.bin").write_bytes(original)
        self.baseline["ordered_packets"] = read_ordered_packets(self.capture, self.baseline["phases"])
        candidate = self.report()
        (self.capture / "ot-150-1.bin").write_bytes(original[5:] + original[:5])
        (self.capture / "ot-151-0.bin").write_bytes(original)
        candidate["ordered_packets"] = read_ordered_packets(self.capture, candidate["phases"])
        result = compare(self.baseline, candidate)
        self.assertTrue(result["passed"])
        self.assertEqual(result["ordered_packets"]["horizontal"], {
            "baseline_draws": 2, "candidate_draws": 3, "matched_draws": 2,
            "byte_identical_draws": 1, "changed_draws": [[150, 1]],
        })
        del candidate["ordered_packets"]
        self.assertEqual(compare(self.baseline, candidate)["ordered_packets"]["horizontal"]["matched_draws"], 0)

    def test_ordered_packets_reject_invalid_streams_and_incomplete_ordinals(self):
        packet = b"\x01\x01\x02\x03\x24"
        for update in (20, 150, 280):
            (self.capture / f"ot-{update}-0.bin").write_bytes(packet)
        broken = self.capture / "ot-150-1.bin"
        for payload in (b"\0", packet[:-1]):
            with self.subTest(payload=payload):
                broken.write_bytes(payload)
                with self.assertRaisesRegex(ValueError, "invalid ordered DMA packet"):
                    read_ordered_packets(self.capture, self.baseline["phases"])
        broken.unlink()
        (self.capture / "ot-150-2.bin").write_bytes(packet)
        with self.assertRaisesRegex(ValueError, "missing a submission"):
            read_ordered_packets(self.capture, self.baseline["phases"])
        (self.capture / "ot-150-2.bin").unlink()
        (self.capture / "ot-149-0.bin").write_bytes(packet)
        with self.assertRaisesRegex(ValueError, "outside the timing windows"):
            read_ordered_packets(self.capture, self.baseline["phases"])

    def test_presented_frames_check_scrolling_at_shared_updates(self):
        frames = {phase: start for phase, start, _ in self.windows}
        for update in frames.values():
            (self.capture / f"presented-{update:03}.bin").write_bytes(bytes(320 * 240 * 2))
        self.baseline["presented_frames"] = read_presented_frames(self.capture, self.baseline["phases"])
        candidate = self.report()
        horizontal = frames["horizontal"]
        (self.capture / f"presented-{horizontal:03}.bin").write_bytes(b"\x01\x00" * 320 * 240)
        room = self.capture / f"presented-{frames['room']:03}.bin"
        room.rename(self.capture / f"presented-{frames['room'] + 1:03}.bin")
        candidate["presented_frames"] = read_presented_frames(self.capture, candidate["phases"])
        candidate["phases"]["horizontal"]["intervals"] += 5
        report = compare(self.baseline, candidate)
        self.assertTrue(report["passed"])
        self.assertEqual(report["changed_stills"], [])
        self.assertEqual(report["presented_frames"]["horizontal"]["changed_updates"], [horizontal])
        self.assertEqual(report["presented_frames"]["room"]["matched_updates"], 0)
        self.assertIn("room: no presented frame samples share an update", report["warnings"])
        self.assertEqual(compare(self.baseline, candidate, target_phase="horizontal")["failures"],
                         ["horizontal: target comparison requires unchanged presented frames"])
        del candidate["presented_frames"]
        self.assertEqual(compare(self.baseline, candidate, target_phase="horizontal")["failures"],
                         ["presented frames were recorded by only one capture"])

    def test_presented_frames_reject_truncated_images_and_unmeasured_updates(self):
        path = self.capture / "presented-150.bin"
        path.write_bytes(b"short frame")
        with self.assertRaisesRegex(ValueError, "invalid presented framebuffer"):
            read_presented_frames(self.capture, self.baseline["phases"])
        path.unlink()
        (self.capture / "presented-145.bin").write_bytes(bytes(320 * 240 * 2))
        with self.assertRaisesRegex(ValueError, "outside the timing windows"):
            read_presented_frames(self.capture, self.baseline["phases"])

    def test_missing_middle_samples_fails_cadence(self):
        del self.samples[10:13]
        result = compare(self.baseline, self.report())
        self.assertFalse(result["passed"])
        self.assertIn("room: observed cadence fell by more than 3%", result["failures"])

    def test_target_requires_full_gain_and_matches_every_checkpoint(self):
        candidate = self.report()
        old_phase = self.baseline["phases"]["horizontal"]
        new_phase = candidate["phases"]["horizontal"]
        old_phase["intervals"], new_phase["intervals"] = 20, 21
        result = compare(self.baseline, candidate, target_phase="horizontal")
        self.assertEqual(result["failures"], ["horizontal: observed cadence improved by less than 10%"])
        self.assertEqual(result["target"], {"phase": "horizontal", "minimum_gain_percent": 10})
        new_phase["intervals"] = 22
        self.assertTrue(compare(self.baseline, candidate, target_phase="horizontal")["passed"])
        candidate["stills"]["far-corner"] = "changed"
        self.assertTrue(compare(self.baseline, candidate)["passed"])
        result = compare(self.baseline, candidate, target_phase="horizontal")
        self.assertFalse(result["passed"])
        self.assertEqual(result["changed_stills"], ["far-corner"])
        del candidate["stills"]["closed"]
        with self.assertRaisesRegex(ValueError, "all three checkpoint stills"):
            compare(self.baseline, candidate, target_phase="horizontal")

    def test_longest_hold_grows_with_same_interval_count(self):
        self.samples = [(phase, cycle + 2 * RETRACE_CYCLES - 1 if 160 <= update <= 230 else cycle, update)
                        for phase, cycle, update in self.samples]
        candidate = self.report()
        self.assertEqual(candidate["phases"]["horizontal"]["longest_hold_updates"], [158, 160])
        self.assertEqual(candidate["phases"]["horizontal"]["holds_at_least_four_retraces"], 1)
        result = compare(self.baseline, candidate)
        self.assertFalse(result["passed"])
        self.assertEqual(result["phases"]["horizontal"]["interval_delta"], 0)
        self.assertEqual(result["phases"]["horizontal"]["long_hold_count_delta"], 1)
        self.assertEqual(result["failures"], ["horizontal: longest hold grew by at least two nominal retraces"])

    def test_entry_hold_regresses_without_changing_in_window_cadence(self):
        first = next(index for index, row in enumerate(self.samples) if row[0] == "vertical")
        phase, cycle, update = self.samples[first - 1]
        self.samples[first - 1] = phase, cycle - 2 * RETRACE_CYCLES, update
        candidate = self.report()
        self.assertEqual(candidate["phases"]["vertical"]["entry_hold"], {
            "cycles": 4 * RETRACE_CYCLES, "ms": 66.6667, "updates": [278, 280],
        })
        comparison = compare(self.baseline, candidate)
        self.assertEqual(comparison["phases"]["vertical"]["fps_delta_percent"], 0)
        self.assertEqual(comparison["phases"]["vertical"]["approximate_entry_hold_delta_retraces"], 2)
        self.assertEqual(comparison["failures"], ["vertical: entry hold grew by at least two nominal retraces"])

    def test_previous_reports_can_still_be_compared(self):
        self.baseline["observer"] = LEGACY_DISPLAY_OBSERVER
        for phase in self.baseline["phases"].values():
            del phase["holds_at_least_four_retraces"]
            del phase["longest_hold_updates"]
            del phase["hold_counts_by_retrace"]
            del phase["entry_hold"]
        result = compare(self.baseline, self.report())
        self.assertTrue(result["passed"])
        self.assertNotIn("long_hold_count_delta", result["phases"]["horizontal"])
        self.assertNotIn("hold_count_delta_by_retrace", result["phases"]["horizontal"])
        self.assertNotIn("entry_hold_delta_ms", result["phases"]["vertical"])
        self.assertIn("entry holds could not be compared", result["warnings"][0])

    def test_one_extra_retrace_requests_repeat(self):
        phase, cycle, update = self.samples[10]
        self.samples[10] = (phase, cycle + RETRACE_CYCLES, update)
        candidate = self.report()
        self.assertEqual(candidate["phases"]["room"]["hold_counts_by_retrace"], {"1": 1, "2": 37, "3": 1})
        result = compare(self.baseline, candidate)
        self.assertTrue(result["passed"])
        self.assertEqual(len(result["warnings"]), 1)
        self.assertEqual(result["phases"]["room"]["hold_count_delta_by_retrace"], {"1": 1, "2": -2, "3": 1})

    def test_truncated_window_rejected_even_with_a_long_internal_gap(self):
        self.samples[7] = ("room", RETRACE_CYCLES * 43, 43)
        del self.samples[8:13]
        self.write_trace(skip=range(1, 6))
        with self.assertRaisesRegex(ValueError, "missing or reordered"):
            read_timing(self.capture)

    def test_unbracketed_or_disordered_capture_rejected(self):
        original = list(self.samples)
        del self.samples[:1]
        with self.assertRaisesRegex(ValueError, "needs a recorded display sample before and after"):
            self.report()
        self.samples = original
        self.samples[10], self.samples[11] = self.samples[11], self.samples[10]
        with self.assertRaisesRegex(ValueError, "out of order"):
            self.report()

    def test_unmatched_scene_or_over_budget_rejected(self):
        candidate = copy.deepcopy(self.baseline)
        candidate["scene_sha256"] = "different"
        with self.assertRaisesRegex(ValueError, "scene_sha256"):
            compare(self.baseline, candidate)
        candidate = copy.deepcopy(self.baseline)
        candidate["memory"]["packets"]["bytes"] = 57345
        with self.assertRaisesRegex(ValueError, "packets exceeds"):
            compare(self.baseline, candidate)


if __name__ == "__main__":
    unittest.main()
