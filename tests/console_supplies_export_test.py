#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check which campaign supply and shop rules the console exporters can carry."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parents[1]
N64_PREPARE = REPO / 'platform/nintendo64/pyrite/scripts/prepare-project.py'

def run(*args):
    return subprocess.run(list(map(str, args)), capture_output=True, text=True, check=False)

def check_battle_merchant_target_support(args, work):
    source = REPO / 'tests/fixtures/campaign_projects/market_ford.json'
    package = work / 'market-ford.gpk'
    result = run(args.content_compiler, source, package)
    assert result.returncode == 0, result.stderr
    fingerprint = 14695981039346656037
    for byte in package.read_bytes():
        fingerprint = ((fingerprint ^ byte) * 1099511628211) & ((1 << 64) - 1)
    manifest_paths = []
    merchant_offer = None
    for players in (1, 2):
        scene = work / f'market-ford-{players}.json'
        result = run(args.scene_export, package, 'market_ford/market', players, scene)
        assert result.returncode == 0, result.stderr
        document = json.loads(scene.read_text())
        simulation = document['simulation']
        merchant = simulation['battle_merchant']
        assert (merchant['x'], merchant['y'], merchant['price'], merchant['stock']) == (2, 1, 6, 1)
        assert document['passability'] == [0] * 15, 'the battle installs the merchant tile from the offer'
        assert int(merchant['package_fingerprint']) == fingerprint
        assert any(item['id'] == merchant['item'] and item['power'] == 4 for item in simulation['items'])
        if merchant_offer is not None:
            assert merchant == merchant_offer
        merchant_offer = merchant
        manifest_paths.append(scene)
    generator = REPO / 'platform/playstation/mipsync/tools/generate_simulation.py'
    packed = work / 'market-ford-generated'
    result = run(sys.executable, generator, manifest_paths[1], packed, '--one-player-manifest', manifest_paths[0])
    assert result.returncode == 0, result.stderr
    assert (packed / 'simulation_data.cpp').read_text().count('definition.battle_merchant=') == 2
    assert f'{fingerprint}ULL' in (packed / 'grandleon_simulation.hpp').read_text()

    toll = work / 'toll.json'
    result = run(args.scene_export, package, 'market_ford/collect_toll', 1, toll)
    assert result.returncode == 0, result.stderr
    assert 'battle_merchant' not in json.loads(toll.read_text())['simulation']

    result = run(sys.executable, N64_PREPARE, '--project', source, '--check-features')
    assert result.returncode == 0, result.stderr
    invalid_source = work / 'invalid-project.json'
    invalid_source.write_text('[]', encoding='utf-8')
    result = run(sys.executable, N64_PREPARE, '--project', invalid_source, '--check-features')
    assert result.returncode == 2 and 'GRANDLEON_CONSOLE_DIAGNOSTIC' in result.stderr, result.stderr
    assert 'Traceback' not in result.stderr, result.stderr
    print('PASS console supplies: PlayStation preserves the complete merchant offer in both packed variants')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--content-compiler', type=Path, required=True)
    parser.add_argument('--scene-export', type=Path, required=True)
    args = parser.parse_args()
    base = json.loads((REPO / 'platform/playstation/mipsync/tests/fixtures/personal-character-campaign.json').read_text())
    with tempfile.TemporaryDirectory(prefix='grandleon-console-supplies-') as temporary:
        work = Path(temporary)
        source, package, output = (work / name for name in ['project.json', 'game.gpk', 'scene.json'])
        source.write_text(json.dumps(base))
        art = work / 'art'
        made = run(sys.executable, REPO / 'platform/console_art/generate-character-art.py', '--project', source,
                   '--platform', 'n64', '--output', art)
        assert made.returncode == 0, made.stderr
        manifest = art / 'manifest.json'
        for case in ['baseline', 'empty', 'starting_weapon', 'stage_weapon', 'starting_item', 'stage_item']:
            project = copy.deepcopy(base)
            campaign = project['campaigns'][0]
            if case == 'empty':
                campaign['startingStore'] = []
                for node in campaign['flow']['nodes']: node['grants'] = []
            elif case not in ['baseline', 'empty']:
                project['items'].append({'id': 'supply', 'name': 'Supply', 'stackLimit': 3})
                grant = {'quantity': 1, **({'weaponId': 'raider_blade'} if case.endswith('weapon') else {'itemId': 'supply'})}
                if case.startswith('starting'): campaign['startingStore'] = [grant]
                else: campaign['flow']['nodes'][0]['grants'] = [grant]
            source.write_text(json.dumps(project))
            source_bytes = source.read_bytes()
            compiled = run(args.content_compiler, source, package)
            assert compiled.returncode == 0, compiled.stderr
            for players in [1, 2]:
                exported = run(args.scene_export, package, 'personal_rules/casualties', players, output)
                assert exported.returncode == 0, exported.stderr
                manifest_data = json.loads(output.read_text())
                grants = manifest_data['campaign']['grants']
                if case in ['baseline', 'empty']:
                    assert not grants
                else:
                    grant, = grants
                    assert grant['quantity'] == 1
                    assert bool(int(grant['node_id'])) == case.startswith('stage')
                    category = 'weapon' if case.endswith('weapon') else 'item'
                    assert int(grant[category + '_id'])
                    assert any(grant[category + '_id'] == definition['id']
                               for definition in manifest_data['simulation'][category + 's'])
            target = work / ('n64-' + case)
            for directory in ['assets', 'generated', 'src/user']: (target / directory).mkdir(parents=True, exist_ok=True)
            exported = run(sys.executable, N64_PREPARE, '--project', source, '--art-manifest', manifest, '--project-root', target)
            assert exported.returncode == 0, exported.stderr
            assert (target / 'src/user/GeneratedProject.hpp').is_file()
            assert source.read_bytes() == source_bytes, 'Export changed author source'
            print('PASS console supplies:', case)
        check_battle_merchant_target_support(args, work)

if __name__ == '__main__': main()
