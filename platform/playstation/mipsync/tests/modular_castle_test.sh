#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
[[ $# == 3 ]] || { echo "usage: $0 scene.json renderer-build empty-output" >&2; exit 2; }
scene=$(realpath "$1")
build=$(realpath "$2")
mkdir -p "$3"
output=$(realpath "$3")
[[ -z $(find "$output" -mindepth 1 -maxdepth 1 -print -quit) ]] || { echo "output must be empty" >&2; exit 2; }
script_dir=$(cd "$(dirname "$0")" && pwd)
if [[ -f "$build/game.cue" ]]; then
    python3 "$script_dir/verify-campaign-disc.py" "$build" > "$output/disc-verification.txt"
    elf="$build/stages/01/build/grandleon_mipsync.elf"
    cue=game.cue
else
    python3 "$script_dir/verify-probe-disc.py" "$build" > "$output/disc-verification.txt"
    elf="$build/grandleon_mipsync.elf"
    cue=grandleon-mipsync.cue
fi
players=$(python3 -c 'import json,sys; s=json.load(open(sys.argv[1])); assert (s["width"],s["height"])==(32,24); print(s["local_players"])' "$scene")
baseline=${GRANDLEON_PS1_CASTLE_BASELINE:-}
target_phase=${GRANDLEON_PS1_CASTLE_TARGET_PHASE:-}
target_args=()
if [[ -n $target_phase ]]; then
    if [[ -z $baseline || ! $target_phase =~ ^(room|horizontal|vertical)$ ]]; then
        echo "the castle cadence target needs a baseline and a room, horizontal or vertical phase" >&2
        exit 2
    fi
    target_args=(--target-phase "$target_phase")
fi
if [[ -n $baseline && $cue != game.cue ]]; then
    echo "the castle regression comparison requires a campaign export" >&2
    exit 2
fi
if [[ -n $baseline && ! -r $baseline ]]; then
    echo "the castle regression baseline is not readable: $baseline" >&2
    exit 2
fi
if [[ "$cue" == game.cue ]]; then
    variant=one
    if [[ "$players" == 2 ]]; then variant=two; fi
    cmp "$scene" "$build/stages/01/$variant.json"
    python3 - "$scene" "$build/stages/01/build-manifest.json" <<'PYCACHE'
import json, sys
with open(sys.argv[1]) as source, open(sys.argv[2]) as manifest:
    unit_count = len(json.load(source)["units"])
    reserved = json.load(manifest)["scene"]["visible"]["units"]
assert reserved >= unit_count, f"mobile actors can cluster: {unit_count} units, {reserved} reserved"
PYCACHE
fi
read -r initial_x initial_y < <(python3 - "$scene" <<'PYINITIAL'
import json,sys
scene=json.load(open(sys.argv[1]))
units=sorted((u for u in scene['simulation']['units'] if u['side']==0 and u.get('local_player',1)<=1 and not u.get('arrival_round',0)),key=lambda u:int(u['id']))
print(*units[0]['position'])
PYINITIAL
)
nm=${PSN00BSDK_ROOT:?}/bin/mipsel-none-elf-nm
"$nm" -n "$elf" > "$output/symbols.txt"
symbol() { awk -v p="$1" '$3 ~ p { print "0x" substr($1,length($1)-7); found=1; exit } END {if (!found) exit 1}' "$output/symbols.txt"; }
update_address=$(symbol '^grandleon_game_update$')
read -r update_opcode update_next_opcode < <(python3 - "${elf%.elf}.exe" "$update_address" <<'PYOPCODE'
from pathlib import Path
import struct
import sys

image = Path(sys.argv[1]).read_bytes()
load = struct.unpack_from('<I', image, 0x18)[0]
offset = 0x800 + int(sys.argv[2], 16) - load
print(*(hex(word) for word in struct.unpack_from('<II', image, offset)))
PYOPCODE
)
# LTO can fold the count and policy constants. The linked array gives the
# actual number of uint16_t cell indices, and the replay tests local reveals.
cover_bytes=$("$nm" -S "$elf" | awk '$4 == "g_grandleon_visibility_cell_indices" { print "0x" $2 }')
[[ -n $cover_bytes && $((cover_bytes % 2)) == 0 ]]
renderer_symbols=
entry_cycles=${GRANDLEON_MEASURE_PS1_ENTRY_CYCLES:-0}
if [[ ${GRANDLEON_MEASURE_PS1_RENDERER_CYCLES:-0} == 1 || $entry_cycles == 1 ]]; then
    renderer_symbols=$(awk -v entry="$entry_cycles" '
        $3 ~ /^(draw_entity|draw_entity_uncached|cache_world_visibility|visibility_topology_for|draw_cached_flat_mesh|draw_cached_flat_quad|draw_cached_flat_fog_triangle|camera_outcode|triangle_outside_screen|floor_surface_otz|add_world_primitive)([.].*)?$/ ||
        (entry == 1 && $3 ~ /^(capture_world_packets|capture_world_entity_keys|grandleon_snapshot_matches|ps1_ui_render)([.].*)?$/) {
            name = $3
            sub(/[.].*$/, "", name)
            printf "%s%s=0x%s", separator, name, substr($1, length($1)-7)
            separator = ","
        }
    ' "$output/symbols.txt")
    [[ -n $renderer_symbols ]] || { echo "no linked renderer functions to measure" >&2; exit 1; }
fi
display_address=
packet_types=${GRANDLEON_MEASURE_PS1_PACKET_TYPES:-0}
ordered_packets=${GRANDLEON_MEASURE_PS1_ORDERED_PACKETS:-0}
measure_args=()
if [[ $ordered_packets == 1 ]]; then
    measure_args+=(--ordered-packets)
fi
presented_frames=${GRANDLEON_MEASURE_PS1_PRESENTED_FRAMES:-0}
deadlines=${GRANDLEON_MEASURE_PS1_DEADLINES:-0}
deadline_env=()
if [[ $deadlines == 1 ]]; then
    [[ $cue == game.cue ]] || { echo "display deadlines require a campaign export" >&2; exit 2; }
    deadline_env=(
        --env "GRANDLEON_DEADLINE_CLEAR=$(symbol '^ClearOTagR$')"
        --env "GRANDLEON_DEADLINE_DRAW_SYNC=$(symbol '^DrawSync$')"
        --env "GRANDLEON_DEADLINE_RETRACE=$(symbol '^_vblank_counter$')"
        --env "GRANDLEON_DEADLINE_IMAGE_TICK=$(symbol '^s_image_tick([.]lto_priv[.][0-9]+)?$')"
    )
fi
draw_buffer_address=
if [[ $presented_frames == 1 ]]; then
    display_address=$(symbol '^grandleon_display_flip$')
    draw_buffer_address=$(symbol '^s_buffer([.]lto_priv[.][0-9]+)?$')
elif [[ $deadlines == 1 ]]; then
    display_address=$(symbol '^grandleon_display_flip$')
elif [[ ${GRANDLEON_MEASURE_PS1_SWAPS:-0} == 1 || $packet_types == 1 || $ordered_packets == 1 || -n $baseline || -n $renderer_symbols ]]; then
    display_address=$(symbol '^grandleon_display_flip$' || symbol '^PutDispEnv$')
fi
submit_address=
packet_arena=
packet_end_pointer=
packet_capacity=
if [[ ${GRANDLEON_MEASURE_PS1_PACKETS:-0} == 1 || $packet_types == 1 || $ordered_packets == 1 ||
      $presented_frames == 1 || $deadlines == 1 || -n $baseline || -n $renderer_symbols ]]; then
    submit_address=$(symbol '^DrawOTag$')
    packet_arena=$(symbol '^grandleon_packet_arena([.]lto_priv[.][0-9]+)?$')
    packet_end_pointer=$(symbol '^s_next_packet([.]lto_priv[.][0-9]+)?$')
    packet_capacity=$(awk '$4 ~ /^grandleon_packet_arena([.]lto_priv[.][0-9]+)?$/ { print "0x" $2 }' <<<"$("$nm" -S "$elf")")
    [[ -n $packet_capacity && $((packet_capacity)) -gt 0 ]]
fi
image=${GRANDLEON_PLAYSTATION_EMULATOR_IMAGE:-grandleon/playstation-emulator:a415a98e6c347b41ca5a1d3f23bbc4eb26059687}
image_id=
if [[ -n $display_address && -n $submit_address && $cue == game.cue ]]; then
    image_id=$(docker image inspect --format '{{.Id}}' "$image")
    image=$image_id
fi
timeout --kill-after=10 180 docker run --rm --user "$(id -u):$(id -g)" --env HOME=/tmp \
    "${deadline_env[@]}" \
    --env "GRANDLEON_DISPLAY_ADDRESS=$display_address" \
    --env "GRANDLEON_PRESENTED_DRAW_BUFFER=$draw_buffer_address" \
    --env "GRANDLEON_RENDERER_CYCLE_SYMBOLS=$renderer_symbols" \
    --env "GRANDLEON_MEASURE_PS1_ENTRY_CYCLES=$entry_cycles" \
    --env "GRANDLEON_MEASURE_PS1_PACKET_TYPES=$packet_types" \
    --env "GRANDLEON_MEASURE_PS1_ORDERED_PACKETS=$ordered_packets" \
    --env "GRANDLEON_DRAW_OT_ADDRESS=$submit_address" \
    --env "GRANDLEON_PACKET_ARENA=$packet_arena" \
    --env "GRANDLEON_PACKET_END_POINTER=$packet_end_pointer" \
    --env "GRANDLEON_PACKET_CAPACITY=$packet_capacity" \
    --env "GRANDLEON_UPDATE_ADDRESS=$update_address" \
    --env "GRANDLEON_UPDATE_OPCODE=$update_opcode" \
    --env "GRANDLEON_UPDATE_NEXT_OPCODE=$update_next_opcode" \
    --env "GRANDLEON_CAMPAIGN_MODE_ADDRESS=$(symbol 's_campaign_modeE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_MENU_ADDRESS=$(symbol 's_campaign_menu_indexE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_MOMENT_ADDRESS=$(symbol 's_battle_momentE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_CURSOR_ADDRESS=$(symbol 's_cursorE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_REVEALED_ADDRESS=$(symbol 's_visibility_revealedE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_COVER_CELLS_ADDRESS=$(symbol '^g_grandleon_visibility_cell_indices$')" \
    --env "GRANDLEON_COVER_COUNT=$((cover_bytes / 2))" \
    --env "GRANDLEON_CAMERA_MIN_X=$(symbol 's_camera_min_xE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_CAMERA_MAX_X=$(symbol 's_camera_max_xE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_CAMERA_MIN_Z=$(symbol 's_camera_min_zE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_CAMERA_MAX_Z=$(symbol 's_camera_max_zE([.]lto_priv[.][0-9]+)?$')" \
    --env "GRANDLEON_ROOM_PLAYERS=$players" \
    --env "GRANDLEON_INITIAL_X=$initial_x" --env "GRANDLEON_INITIAL_Y=$initial_y" \
    --volume "$build:/disc:ro" --volume "$script_dir:/probe:ro" --volume "$output:/out" \
    --workdir /tmp "$image" stdbuf -oL -eL pcsx-redux -no-ui -run -softgpu \
    -bios /usr/local/share/pcsx-redux/openbios.bin -testmode -interpreter -debugger \
    -dofile /probe/modular_castle_probe.lua -iso "/disc/$cue" > "$output/emulator.log" 2>&1
grep -Fq "MIPSYNC_MODULAR_CASTLE_PASS explored=9 total=170 players=$players" "$output/emulator.log"
[[ $(wc -c < "$output/castle-closed.bin") == 153600 ]]
[[ $(wc -c < "$output/castle-entry.bin") == 153600 ]]
python3 - "$scene" "$output/emulator.log" "$cue" <<'PYIDENTITY'
import json,sys
scene=json.load(open(sys.argv[1]));log=open(sys.argv[2]).read()
units = len(scene['simulation']['units'])
players = scene['local_players']
assert f"MIPSYNC_SIM_READY width=32 height=24 units={units} " in log
assert 'MIPSYNC_SIM_HASH_FAIL' not in log
if sys.argv[3] == 'game.cue':
    # The engine validates the authored hash before applying persistent kits.
    # The live hash includes those kits, so match mode and layout here after
    # verifying the disc and the selected build manifest above.
    assert any(f" players={players} hash=" in line
               for line in log.splitlines() if line.startswith('MIPSYNC_SIM_READY '))
else:
    assert f"players={players} hash={int(scene['canonical_hash']):016x}" in log
PYIDENTITY
grep -Fq "MIPSYNC_MODULAR_SCROLL_PASS cursor=31,23 explored=9 players=$players" "$output/emulator.log"
[[ $(wc -c < "$output/castle-far-corner.bin") == 153600 ]]
if [[ -n $display_address ]]; then
    for phase in room horizontal vertical; do
        [[ $(grep -Ec "^[0-9]+,$phase," "$output/scroll-swaps.csv") -ge 2 ]]
    done
fi
if [[ -n $submit_address ]]; then
    grep -E "MIPSYNC_PACKET_WATERMARK players=$players peak=[1-9][0-9]* capacity=[1-9][0-9]* draws=[1-9][0-9]*" "$output/emulator.log"
fi
if [[ -n $renderer_symbols ]]; then
    [[ -s "$output/renderer-cycles.csv" ]]
fi
if [[ $entry_cycles == 1 ]]; then
    grep -Eq '^[a-z_][a-z0-9_]*,[0-9]+,[1-9][0-9]*,[1-9][0-9]*$' "$output/renderer-entry-cycles.csv"
fi
if [[ $packet_types == 1 ]]; then
    [[ -s "$output/packet-types.csv" ]]
fi
if [[ $ordered_packets == 1 ]]; then
    compgen -G "$output/ot-*-*.bin" > /dev/null
fi
if [[ $presented_frames == 1 ]]; then
    compgen -G "$output/presented-*.bin" > /dev/null
fi
if [[ $deadlines == 1 ]]; then
    [[ -s "$output/display-deadlines.csv" ]]
fi
if [[ -n $image_id ]]; then
    python3 "$script_dir/castle_metrics.py" measure "$output" "$build" "$scene" "$image_id" \
        "${measure_args[@]}" > "$output/castle-metrics.json"
    if [[ -n $baseline ]]; then
        status=0
        python3 "$script_dir/castle_metrics.py" compare "$baseline" "$output/castle-metrics.json" \
            "${target_args[@]}" > "$output/castle-comparison.json" || status=$?
        cat "$output/castle-comparison.json"
        if [[ $status != 0 ]]; then exit "$status"; fi
    fi
fi
echo "Actual PS1 $players-player larger castle entry, local room reveal and both scrolling axes pass."
