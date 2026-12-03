#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the replay instrumentation before launching an emulator."""
import unittest

from playstation_project_combat import instrument_controller
from playstation_native_motion import ROOT


class InstrumentationTest(unittest.TestCase):
    def setUp(self):
        self.controller = (
            ROOT / 'platform/playstation/mipsync/tests/combat_probe.lua'
        ).read_text()

    def test_intact_controller_supports_all_variants(self):
        for area_preview in (False, True):
            for multi_target in (False, True):
                result = instrument_controller(self.controller, area_preview, multi_target)
                self.assertEqual('actions[548] = nil' in result, area_preview)
                self.assertEqual('sequence(player_two_actions, 970,' in result, multi_target)
                self.assertEqual(result.count('grandleon_presentation_tick(runtime_frame)'), 1)

    def test_missing_and_duplicated_seams_are_refused(self):
        seams = (
            'actions[10] = 0x4000\n',
            'grandleon_combat_breakpoint =',
            'sequence(player_two_actions, 770, {',
            '  runtime_frame = runtime_frame + 1\n',
        )
        for seam in seams:
            for replacement in ('', seam * 2):
                with self.subTest(seam=seam, replacement=replacement):
                    changed = self.controller.replace(seam, replacement)
                    with self.assertRaisesRegex(ValueError, 'missing or duplicated replay seam'):
                        instrument_controller(changed, area_preview=True, multi_target=True)


if __name__ == '__main__':
    unittest.main()
