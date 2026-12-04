# SPDX-License-Identifier: MIT
"""Prove the Twin Gate comparison rejects mismatched and incomplete evidence."""
import copy
import unittest

from twin_gate_metrics import CONTEXTS, ROUTE_CHECKPOINTS, SCHEMA, compare, parse_log


def review_log():
    lines = [
        "Vulkan Enabled: using paraLLEl-RDP",
        "GRANDLEON_PYRITE_LAUNCH campaign=steel_and_cedar renderer=pyrite-tiny3d review_driver=1",
        ROUTE_CHECKPOINTS[0],
        "GRANDLEON_PYRITE_CAMPAIGN_BEGIN players=1 requested_resume=1 resumed=1 refused=0 slot_bytes=2241",
        ROUTE_CHECKPOINTS[1],
        "GRANDLEON_N64_KEEP_COMMANDS retained_bytes=29904 free=215192",
        "GRANDLEON_N64_BOARD_MEMORY cells=280 used=1602032 free=215192 rdram=4194304",
        "GRANDLEON_PYRITE_CAMPAIGN_BOARD encounter=10079193699890858521 map=16555495258387034275 size=20x14 players=1 stage=7 apron=440",
        *ROUTE_CHECKPOINTS[2:],
    ]
    for context in CONTEXTS:
        lines.append(f"GRANDLEON_N64_BOARD_TIMING stage=7 context={context} intervals=243 interval_avg_us=33523 "
                     "interval_max_us=50474 intervals_over_40ms=70 submissions=244 "
                     "submit_avg_us=15472 submit_max_us=28222")
    lines.extend([
        "CHECKPOINT PYRITE_AFTERMATH outcome=1 objectives=2 fallen=1 stage=7 commands=39 enemy=14 slot_bytes=2317",
        "CHECKPOINT PYRITE_CAMPAIGN_COMPLETE battles=7 slot_bytes=2537",
        "GRANDLEON_PYRITE_GAMEPLAY frames=120 fps_x100=3000 rdram=4194304 battles=7 commands=39 "
        "enemy_commands=14 slot_bytes=2537 hash=10258911572012409073",
        "RESULT PASS PYRITE_GAMEPLAY",
    ])
    return "\n".join(lines)


class TwinGateMetricsTest(unittest.TestCase):
    def setUp(self):
        self.log = review_log()
        self.baseline = {
            "schema": SCHEMA, "rom_sha256": "reference", "starting_sram_sha256": "seed",
            "emulator": {"image_id": "image"},
            **parse_log(self.log),
        }

    def test_repeat_passes_and_reports_free_heap(self):
        candidate = copy.deepcopy(self.baseline)
        candidate["board_open_heap"]["free"] -= 1024
        result = compare(self.baseline, candidate)
        self.assertTrue(result["passed"])
        self.assertEqual(result["board_open_free_delta_bytes"], -1024)
        self.assertEqual(result["timing"]["settled"]["update_interval_delta_percent"], 0)

    def test_ground_recordings_explain_the_change_in_free_heap(self):
        marker = "GRANDLEON_N64_BOARD_MEMORY cells=280 used=1602032 free=215192 rdram=4194304"
        ground = "GRANDLEON_N64_GROUND_COMMANDS retained_bytes=8400 free=206792"
        board = marker.replace("used=1602032 free=215192", "used=1610432 free=206792")
        log = self.log.replace(marker, ground + "\n" + board)
        baseline = copy.deepcopy(self.baseline)
        del baseline["retained_ground_commands_bytes"]
        candidate = {**self.baseline, **parse_log(log)}
        result = compare(baseline, candidate)
        self.assertEqual(result["retained_ground_commands_delta_bytes"], 8400)
        self.assertEqual(result["board_open_free_delta_bytes"], -8400)
        with self.assertRaisesRegex(ValueError, "command allocations"):
            parse_log(log.replace("retained_bytes=8400", "retained_bytes=8000"))
        with self.assertRaisesRegex(ValueError, "ground commands must belong"):
            parse_log(log.replace(ground + "\n" + board, board + "\n" + ground))

    def test_partial_or_duplicate_timing_cannot_pass_as_full_sweep(self):
        for marker in (ROUTE_CHECKPOINTS[2], "PYRITE_CAMERA_NORTHWEST", "context=settled"):
            with self.subTest(marker=marker), self.assertRaises(ValueError):
                parse_log("\n".join(line for line in self.log.splitlines() if marker not in line))
        row = next(line for line in self.log.splitlines() if "context=settled" in line)
        with self.assertRaisesRegex(ValueError, "repeated"):
            parse_log(self.log.replace(row, row + "\n" + row))

    def test_requires_saved_solo_base_memory_and_a_complete_ending(self):
        for old, new in (("resumed=1", "resumed=0"), ("rdram=4194304", "rdram=8388608"),
                         ("battles=7", "battles=5"), ("RESULT PASS", "RESULT FAIL")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                parse_log(self.log.replace(old, new))

    def test_mismatched_provenance_or_gameplay_refuses_comparison(self):
        for key in ("emulator", "starting_sram_sha256", "ending"):
            with self.subTest(key=key):
                candidate = copy.deepcopy(self.baseline)
                candidate[key] = "different"
                with self.assertRaisesRegex(ValueError, f"matched {key}"):
                    compare(self.baseline, candidate)
        candidate = copy.deepcopy(self.baseline)
        candidate["timing"]["camera"]["intervals"] -= 1
        with self.assertRaisesRegex(ValueError, "sample counts differ"):
            compare(self.baseline, candidate)

    def test_slower_cpu_submission_fails_despite_constant_final_fps(self):
        candidate = copy.deepcopy(self.baseline)
        candidate["timing"]["settled"]["submit_avg_us"] = 17129
        result = compare(self.baseline, candidate)
        self.assertFalse(result["passed"])
        self.assertEqual(result["failures"], ["settled: cpu submission mean grew by more than 3%"])

    def test_long_sample_and_impossible_heap_are_reported(self):
        candidate = copy.deepcopy(self.baseline)
        candidate["timing"]["camera"]["interval_max_us"] += 17000
        self.assertEqual(len(compare(self.baseline, candidate)["warnings"]), 1)
        candidate["board_open_heap"]["free"] = 4194304
        with self.assertRaisesRegex(ValueError, "do not fit"):
            compare(self.baseline, candidate)


if __name__ == "__main__":
    unittest.main()
