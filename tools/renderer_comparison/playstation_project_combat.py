#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Record real Steel and Cedar campaign combat, including its authored hero packs.

The normal title/player/story path precedes the existing two-controller Bell
Orchard replay. Board view and reduced motion are configured through Settings.
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import playstation_native_motion as native


def instrument_controller(text, area_preview=False, multi_target=False):
    def replace_once(needle, replacement, description):
        nonlocal text
        native.require(text.count(needle) == 1, 'missing or duplicated replay seam: ' + description)
        text = text.replace(needle, replacement)

    # The UI gate advances the actual opening dialogue. Remove every fixed
    # opening press from the standalone replay before taking control.
    for frame in (10, 20, 40, 60, 80, 90):
        text, count = re.subn(rf'^actions\[{frame}\] = 0x4000\n', '', text, flags=re.M)
        native.require(count == 1, f'missing or duplicated replay seam: opening input at frame {frame}')
    replace_once(
        '  0x4000, 0x0000, 0x4000, -- Attack auto-focuses legal target 5,1; commit',
        '  0x0040, 0x4000, 0x4000, -- Down to Attack, auto-focus, commit',
        'Attack action sequence',
    )
    replace_once(
        '  0x4000,                 -- Ability 1 (Attack absent without legal targets)',
        '  0x0040, 0x4000,         -- Down past Pack, choose Ability 1',
        'Ability 1 action sequence',
    )
    if area_preview:
        # Omitting this press keeps the cross-shaped fixture centred at (3,1).
        replace_once(
            'grandleon_combat_breakpoint =',
            'actions[548] = nil\ngrandleon_combat_breakpoint =',
            'area preview breakpoint',
        )
    if multi_target:
        replace_once(
            'sequence(player_two_actions, 770, {',
            'sequence(player_two_actions, 970, {',
            'second-player action sequence',
        )
    replace_once(
        '  runtime_frame = runtime_frame + 1\n',
        '  runtime_frame = runtime_frame + 1\n'
        '  if grandleon_presentation_tick then grandleon_presentation_tick(runtime_frame) end\n',
        'controller frame observation',
    )
    return text


def record(build, output, view='close', area_preview=False, playback_controls=False, multi_target=False, camera_beats=False, opening_map_only=False):
    native.empty_directory(output)
    with (output / 'disc-verification.txt').open('w') as log:
        subprocess.run(['python3', str(native.ROOT / 'platform/playstation/mipsync/tests/verify-campaign-disc.py'),
                        str(build)], check=True, stdout=log)
    stage = build / 'stages/01/build'
    rows = [line.split() for line in subprocess.check_output(
        ['nm', '-S', str(stage / 'grandleon_mipsync.elf')], text=True).splitlines()]

    def symbol(name, private=False):
        pattern = (r'\d+' + re.escape(name) + r'E' if private else '^' + re.escape(name)) + r'(?:\.lto_priv\.\d+)?$'
        found = [r for r in rows if len(r) == 4 and re.search(pattern, r[-1])]
        native.require(len(found) == 1, f'ambiguous/missing linked symbol: {name}')
        return int(found[0][0], 16) & 0xffffffff

    module_path = native.ROOT / 'platform/playstation/mipsync/tests/personal-character-bindings.py'
    spec = importlib.util.spec_from_file_location('ps1_bindings', module_path)
    bindings = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bindings)
    layouts = bindings.dwarf_layouts(stage / 'grandleon_mipsync.elf',
                                    {'grandleon_ui_state', 'ps1_entity'} if camera_beats else {'grandleon_ui_state'})
    layout = layouts['grandleon_ui_state']
    values = {'UPDATE':symbol('grandleon_game_update'), 'AUDIO_CUE':symbol('grandleon_audio_cue'),
              'RESULT_DURATION':symbol('s_result_duration', True), 'RESULT_FRAMES':symbol('s_result_frames', True),
              'CURSOR':symbol('s_cursor', True), 'PLAYER_CURSORS':symbol('s_player_cursors', True),
              'AI_ACTIVE':symbol('s_ai_active', True)}
    # OpenBIOS briefly executes from RAM near the game's update function.
    # Match the loaded executable before the probe is allowed to drive input.
    executable = (stage / 'grandleon_mipsync.exe').read_bytes()
    load_address = struct.unpack_from('<I', executable, 0x18)[0]
    update_offset = 0x800 + values['UPDATE'] - load_address
    update_words = struct.unpack_from('<II', executable, update_offset)
    probe = output / 'probe'
    shutil.copytree(native.ROOT / 'platform/playstation/mipsync/tests', probe,
                    ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    shutil.copy2(probe / 'combat_audio_probe.lua', probe / 'combat_audio_original.lua')
    prefix = (f'grandleon_project_ui_address=0x{symbol("grandleon_game_ui_state"):08x}\n'
              f'grandleon_project_settled_offset={layout["camera_settled"]}\n'
              f'grandleon_campaign_menu_address=0x{symbol("s_campaign_menu_index", True):08x}\n'
              f'grandleon_project_update_words={{0x{update_words[0]:08x},0x{update_words[1]:08x}}}\n')
    if opening_map_only:
        prefix += 'grandleon_opening_map_only=true\n'
    if camera_beats:
        native.require(view in ('close', 'reduced-close'), 'camera beats require a close combat view')
        camera = layouts['ps1_entity']
        source = (stage.parent / 'source/generated/scene_data.c').read_text()
        index = int(re.search(r'g_grandleon_camera_entity_index = (\d+)u;', source)[1])
        address = symbol('k_ps1_entities') + index * camera['size']
        prefix += f'grandleon_camera_x={address + camera["position"]}\ngrandleon_camera_fov={address + camera["camera_fov"]}\n'
    if multi_target:
        prefix += f'grandleon_multi_target=0x{symbol("s_combat_target", True):08x}\n'
        view = 'board'
    if area_preview or multi_target:
        prefix += 'grandleon_project_area_offsets={' + ','.join(
            str(layout[key]) for key in ('area_tile_count', 'area_target_count', 'forecast_valid')) + '}\n'
    if playback_controls:
        prefix += f'grandleon_playback_pad=0x{symbol("s_pad_buffers"):08x}\n'
    prefix += ("dofile('/probe/project_combat_gate.lua')\n"
               'grandleon_capture_first_update=90\ngrandleon_capture_last_update=1000\n')
    (probe / 'combat_audio_probe.lua').write_text(prefix +
        (native.ROOT / 'tools/renderer_comparison/ps1_native_motion_observer.lua').read_text())
    controller = probe / 'combat_probe.lua'
    controller.write_text(instrument_controller(controller.read_text(), area_preview, multi_target))
    (output / 'linked-addresses.json').write_text(json.dumps(values, indent=2) + '\n')
    capture = output / 'capture'
    capture.mkdir()
    image = os.environ.get('GRANDLEON_PLAYSTATION_EMULATOR_IMAGE',
                           'grandleon/playstation-emulator:a415a98e6c347b41ca5a1d3f23bbc4eb26059687')
    command = ['timeout', '--kill-after=10', '180', 'docker', 'run', '--rm', '--user',
               f'{os.getuid()}:{os.getgid()}', '--env', 'HOME=/tmp', '--env', f'GRANDLEON_PROBE_VIEW={view}']
    for name, address in values.items(): command += ['--env', f'GRANDLEON_{name}_ADDRESS=0x{address:08x}']
    command += ['-v', f'{build}:/disc:ro', '-v', f'{probe}:/probe:ro', '-v', f'{capture}:/out',
                '-w', '/tmp', image, 'stdbuf', '-oL', '-eL', 'pcsx-redux', '-no-ui', '-run', '-softgpu',
                '-bios', '/usr/local/share/pcsx-redux/openbios.bin', '-testmode', '-interpreter', '-debugger',
                '-memcard1', '/out/campaign.mcd', '-dofile', '/probe/combat_audio_probe.lua', '-iso', '/disc/game.cue']
    with (output / 'emulator.log').open('w') as log:
        subprocess.run(command, check=True, stdout=log, stderr=subprocess.STDOUT)
    text = (output / 'emulator.log').read_text()
    if opening_map_only:
        shot = capture / 'mipsync-opening-map.bin'
        native.require(shot.is_file() and shot.stat().st_size == 320 * 240 * 2,
                       'the real stage overview did not render')
        return
    for marker in ['MIPSYNC_PROJECT_COMBAT_STARTED ordinary_campaign=1',
                   'MIPSYNC_CAMPAIGN_READY card=1 continue=0',
                   'MIPSYNC_SIM_PROOF', 'p_attack=1 p_ability=1',
                   'MIPSYNC_COMBAT_AUDIO_PASS', 'MIPSYNC_PLAYER_CAMERA_PASS',
                   'MIPSYNC_PRESENTATION_CAPTURE frames=']:
        native.require(marker in text, f'actual campaign combat did not report {marker}')
    native.require('SCRIPT ERROR' not in text and 'Lua error' not in text and 'threw an exception' not in text, 'native probe raised an error')
    if multi_target:
        for marker in ('MIPSYNC_MULTI_PREVIEW_PASS', 'MIPSYNC_MULTI_RESULT_PASS targets=6'):
            native.require(marker in text, f'multi-target fixture did not report {marker}')
    if camera_beats:
        native.require('MIPSYNC_CAMERA_BEATS_PASS' in text, 'camera timing or mirrored tracking changed')
    if view in ('board', 'reduced') and not multi_target:
        native.require('MIPSYNC_SETTING name=close value=0 saved=1' in text, 'close view was not disabled')
    if view in ('reduced', 'reduced-close'):
        native.require('MIPSYNC_SETTING name=reduced_motion value=1 saved=1' in text, 'reduced motion was not enabled')
    if area_preview:
        native.require('MIPSYNC_AREA_PREVIEW_PASS boundary=4 targets=1 empty_centre=1' in text,
                       'the empty-centre fixture did not preview a cross and Rowan')
    if playback_controls:
        native.require('MIPSYNC_PLAYBACK_PASS fast=3 skip=1' in text,
                       'held acceleration and skip did not advance the real exchange')
    report = native.encode(capture, output / 'media')
    report['scope'] = 'Normal exported Steel and Cedar campaign: real title, 2P selection, authored story, personal hero equipment, ordinary combat/controller input and unchanged audio/camera assertions.'
    report['view'] = view
    (output / 'media/coverage.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: report[key] for key in ('observed_display_flip_fps', 'complete_frame_hold_histogram_vis')}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--view', choices=('close', 'board', 'reduced', 'reduced-close'), default='close')
    parser.add_argument('--camera-beats', action='store_true', help='check actual primary, counter and recovery camera transforms')
    parser.add_argument('--opening-map-only', action='store_true', help='capture the two-player opening map and finish before combat')
    parser.add_argument('--area-preview', action='store_true', help='expect a radius-one cross Field Mend in the loaded build')
    parser.add_argument('--playback-controls', action='store_true', help='hold R1 and skip the first exchange after its counter')
    parser.add_argument('--multi-target', action='store_true', help='expect authored board combat and six opponents inside a damage ability')
    args = parser.parse_args()
    try:
        record(args.build.resolve(), args.output.resolve(), args.view, args.area_preview, args.playback_controls, args.multi_target, args.camera_beats, args.opening_map_only)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        raise SystemExit(str(error)) from error
