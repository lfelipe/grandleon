#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu

usage() {
    echo "usage: PSN00BSDK_ROOT=/path/to/sdk MIPSYNC_SOURCE=/path/to/mipsync $0 project.json empty-output-directory" >&2
    exit 2
}

test "$#" -eq 2 || usage
project=$1
output=$2
test -f "$project" || { echo "project source is not readable: $project" >&2; exit 1; }
test -n "${PSN00BSDK_ROOT:-}" || { echo "PSN00BSDK_ROOT is required" >&2; exit 1; }
test -d "$PSN00BSDK_ROOT/include/libpsn00b" \
        && test -f "$PSN00BSDK_ROOT/lib/libpsn00b/release/libpsxgpu_exe_nogprel.a" || {
    echo "PSN00BSDK_ROOT is not a PSn00bSDK installation: $PSN00BSDK_ROOT" >&2
    exit 1
}
if test -e "$output"; then
    test -d "$output" || { echo "output is not a directory: $output" >&2; exit 1; }
    test -z "$(find "$output" -mindepth 1 -maxdepth 1 -print -quit)" || {
        echo "output directory must be empty: $output" >&2
        exit 1
    }
else
    mkdir -p "$output"
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mipsync_dir=$(CDPATH= cd -- "$script_dir/.." && pwd)
repo_root=$(CDPATH= cd -- "$mipsync_dir/../../.." && pwd)
patch_dir=$repo_root/tools/upstream_patches/engines/mipsync
# shellcheck disable=SC1090
. "$patch_dir/upstream.env"
source=${MIPSYNC_SOURCE:-$UPSTREAM_URL}
output=$(CDPATH= cd -- "$output" && pwd)
project=$(CDPATH= cd -- "$(dirname -- "$project")" && pwd)/$(basename -- "$project")
host=$output/host
package=$output/game.gpk
plan=$output/campaign-plan.tsv
upstream=$output/upstream
normalized=$output/dependencies/psn00b
stages=$output/stages
disc=$output/disc

cmake -S "$repo_root" -B "$host" \
    -DGRANDLEON_BUILD_TESTS=OFF -DGRANDLEON_DESKTOP_SDL=OFF \
    -DGRANDLEON_CCACHE=OFF
cmake --build "$host" --parallel \
    --target grandleon_content_compile grandleon_ps1_mipsync_scene_export
"$host/grandleon_content_compile" "$project" "$package"
python3 "$mipsync_dir/tools/plan_project.py" "$project" > "$plan"
mode=$(awk -F '\t' '$1 == "campaign" { print $3 }' "$plan")
case "$mode" in one|two|choice) ;; *) echo "invalid campaign plan" >&2; exit 1 ;; esac

git clone --quiet --no-checkout "$source" "$upstream"
git -C "$upstream" checkout --quiet --detach "$UPSTREAM_REVISION"
patched_tree=$("$repo_root/tools/upstream_patches/manage.sh" stage mipsync "$upstream")

mkdir -p "$normalized" "$stages" "$disc"
psn_ar=$(command -v "${GRANDLEON_PSN00B_AR:-mipsel-linux-gnu-ar}")
psn_size=$(command -v "${GRANDLEON_PSN00B_SIZE:-mipsel-linux-gnu-size}")
psn_nm=$(command -v "${GRANDLEON_PSN00B_NM:-mipsel-linux-gnu-nm}")
disc_builder=$(command -v "${GRANDLEON_MKPSXISO:-mkpsxiso}")
for library in psxgpu psxetc psxspu psxcd psxapi; do
    python3 "$mipsync_dir/tools/normalize_psn00b_archive.py" \
        --ar "$psn_ar" \
        "$PSN00BSDK_ROOT/lib/libpsn00b/release/lib${library}_exe_nogprel.a" \
        "$normalized/lib${library}_exe_nogprel.a"
done

standard_scroll_ground() {
    python3 "$mipsync_dir/tools/generate_scene.py" "$1" "$repo_root" "$2" ${5:+--standard-camera-budget}
    python3 - "$2/scene-metrics.json" "$3" "${4:-}" <<'PY'
import json
from pathlib import Path
import sys

scene_path = Path(sys.argv[1])
scene = json.loads(scene_path.read_text())
ground = {"mode": "standard", "reason": sys.argv[2]}
if sys.argv[3]:
    budget = json.loads(Path(sys.argv[3]).read_text())
    ground["over_budget_bytes"] = budget["playable_slice_committed_bytes"] - budget["main_ram_bytes"]
scene["scroll_ground"] = ground
scene_path.write_text(json.dumps(scene, indent=2) + "\n")
PY
}

stage_runtime() {
    stage=$1
    primary=$2
    one_player=${3:-}
    source_dir=$stage/source
    mkdir -p "$source_dir"
    cp -R "$upstream/templates/ps1/starter/." "$source_dir/"
    cp "$mipsync_dir/runtime/CMakeLists.txt" "$source_dir/CMakeLists.txt"
    cp "$mipsync_dir/runtime/main.c" "$source_dir/main.c"
    cp "$mipsync_dir/runtime/scene_adapter.c" "$source_dir/scene_adapter.c"
    cp "$mipsync_dir/runtime/game_bridge.cpp" "$source_dir/game_bridge.cpp"
    cp "$mipsync_dir/runtime/game_bridge.h" "$source_dir/game_bridge.h"
    cp "$mipsync_dir/runtime/text_paging.h" "$source_dir/text_paging.h"
    cp "$mipsync_dir/runtime/packet_relocation.h" "$source_dir/packet_relocation.h"
    cp "$mipsync_dir/runtime/exact_snapshot.h" "$source_dir/exact_snapshot.h"
    cp "$mipsync_dir/runtime/terrain_motion.h" "$source_dir/terrain_motion.h"
    cp "$mipsync_dir/runtime/grandleon_audio.c" "$source_dir/grandleon_audio.c"
    cp "$mipsync_dir/runtime/grandleon_audio.h" "$source_dir/grandleon_audio.h"
    cp "$mipsync_dir/runtime/iso.xml" "$source_dir/iso.xml"
    cp "$mipsync_dir/runtime/system.cnf" "$source_dir/system.cnf"
    mkdir -p "$source_dir/generated"
    python3 "$mipsync_dir/tools/generate_audio.py" "$repo_root" "$source_dir/generated"
    generation_status=0
    python3 "$mipsync_dir/tools/generate_scene.py" \
        "$primary" "$repo_root" "$source_dir/generated" --baked-scroll || generation_status=$?
    case "$generation_status" in
        0) ;;
        3) standard_scroll_ground "$primary" "$source_dir/generated" geometry ;;
        *) return "$generation_status" ;;
    esac
    if test -n "$one_player"; then
        python3 "$mipsync_dir/tools/generate_simulation.py" \
            "$primary" "$source_dir/generated" \
            --one-player-manifest "$one_player"
    else
        python3 "$mipsync_dir/tools/generate_simulation.py" \
            "$primary" "$source_dir/generated"
    fi
}

tab=$(printf '\t')
while IFS="$tab" read -r kind index encounter; do
    test "$kind" = stage || continue
    stage=$stages/$index
    mkdir -p "$stage"
    case "$mode" in
        one)
            "$host/grandleon_ps1_mipsync_scene_export" \
                "$package" "$encounter" 1 "$stage/one.json"
            stage_runtime "$stage" "$stage/one.json"
            ;;
        two)
            "$host/grandleon_ps1_mipsync_scene_export" \
                "$package" "$encounter" 2 "$stage/two.json"
            stage_runtime "$stage" "$stage/two.json"
            ;;
        choice)
            "$host/grandleon_ps1_mipsync_scene_export" \
                "$package" "$encounter" 1 "$stage/one.json"
            "$host/grandleon_ps1_mipsync_scene_export" \
                "$package" "$encounter" 2 "$stage/two.json"
            stage_runtime "$stage" "$stage/two.json" "$stage/one.json"
            ;;
    esac
done < "$plan"

nugget=${PLAYSTATION_NUGGET:-/nugget}
libstdcxx=${GRANDLEON_LIBSTDCXX_TREE:-/libstdcxx/tree.cc}
test -d "$nugget" || { echo "Nugget source is not available: $nugget" >&2; exit 1; }
test -f "$libstdcxx" || { echo "libstdc++ compatibility source is not available: $libstdcxx" >&2; exit 1; }
compile_stage() {
    cmake -S "$stage/source" -B "$stage/build" \
        -DCMAKE_TOOLCHAIN_FILE="$repo_root/cmake/toolchains/PlayStation.cmake" \
        -DPLAYSTATION_NUGGET="$nugget" \
        -DGRANDLEON_SOURCE_ROOT="$repo_root" \
        -DGRANDLEON_LIBSTDCXX_TREE="$libstdcxx" \
        -DPSN00BSDK_ROOT="$PSN00BSDK_ROOT" \
        -DGRANDLEON_PSN00B_ARCHIVE_ROOT="$normalized" \
        -DGRANDLEON_MIPSYNC_HISTORY_TRIAL="${GRANDLEON_MIPSYNC_HISTORY_TRIAL:-OFF}" \
        -DGRANDLEON_MIPSYNC_FLOOR_PROJECTION_SHARING="$floor_projections" \
        -DGRANDLEON_MIPSYNC_VISIBILITY_ENTRIES="${1:-32}" \
        -DGRANDLEON_MIPSYNC_FAST_WORLD_VISIBILITY="${2:-OFF}" \
        -DGRANDLEON_MIPSYNC_FAST_CACHED_FLAT_MESH="${3:-OFF}" \
        -DGRANDLEON_MIPSYNC_PACKED_CACHED_FACES="${4:-OFF}" \
        -DGRANDLEON_MIPSYNC_CAMPAIGN=ON
    cmake --build "$stage/build" --target grandleon_mipsync --parallel
}
measure_stage_budget() {
    python3 "$mipsync_dir/tools/write_build_manifest.py" --budget-only \
        --elf "$stage/build/grandleon_mipsync.elf" \
        --size-tool "$psn_size" --nm-tool "$psn_nm" --output "$1"
}
compile_baked_ground() {
    set -- --baked-scroll --scroll-texels-per-cell "$1"
    if test -n "$standard_camera"; then set -- "$@" --standard-camera-budget; fi
    if test -n "$surface_reason"; then set -- "$@" --surface-budget-reason "$surface_reason"; fi
    python3 "$mipsync_dir/tools/generate_scene.py" "$primary" "$repo_root" "$generated" "$@"
    compile_stage
}
scroll_render_options() {
    python3 - "$metrics" "$1" "$generated/mesh_data.c" "$floor_projections" <<'PY'
import json
from pathlib import Path
import sys

scene, memory = (json.loads(Path(path).read_text()) for path in sys.argv[1:3])
headroom = memory["main_ram_bytes"] - memory["playable_slice_committed_bytes"]
large_scroll = scene["scroll_ground"]["mode"] == "baked" and scene["entities"] > 64
shared_floor = sys.argv[4] == "ON" and ".position_refs=k_board_" in Path(sys.argv[3]).read_text()
# Each extra entry takes an 8-byte record and 29 bytes of batch storage.
extra_cache = 16 * (8 + 29)
entries = 32
if large_scroll and headroom >= extra_cache:
    entries = 48
    headroom -= extra_cache
# The speed options used 4 KiB more for visibility and 2 KiB for cached drawing.
can_optimize = entries == 48 or shared_floor
fast_visibility = can_optimize and headroom >= 4096
if fast_visibility:
    headroom -= 4096
fast_flat_mesh = can_optimize and headroom >= 2048
print(f"{'large' if large_scroll else 'standard'}:{entries}:{'ON' if fast_visibility else 'OFF'}:{'ON' if fast_flat_mesh else 'OFF'}")
PY
}
while IFS="$tab" read -r kind index encounter; do
    test "$kind" = stage || continue
    stage=$stages/$index
    floor_projections=ON
    compile_stage
    generated=$stage/source/generated
    metrics=$generated/scene-metrics.json
    primary=$stage/two.json
    if test "$mode" = one; then primary=$stage/one.json; fi
    if grep -q '\.position_refs=k_board_' "$generated/mesh_data.c"; then
        budget_status=0
        measure_stage_budget "$stage/floor-projection-budget.json" || budget_status=$?
        case "$budget_status" in
            0) ;;
            3)
                floor_projections=OFF
                compile_stage
                ;;
            *) exit "$budget_status" ;;
        esac
    fi
    scroll_mode=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["scroll_ground"]["mode"])' "$metrics")
    standard_camera=$(python3 -c 'import json,sys; print("" if json.load(open(sys.argv[1]))["camera"]["wide_available"] else "yes")' "$metrics")
    if test -z "$standard_camera"; then
        budget_status=0
        measure_stage_budget "$stage/wide-camera-budget.json" || budget_status=$?
        case "$budget_status" in
            0) ;;
            3)
                standard_camera=yes
                set --
                if test "$scroll_mode" = baked; then set -- --baked-scroll; fi
                surface_reason=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["surface_bake"]["reason"] or "")' "$metrics")
                if test -n "$surface_reason"; then set -- "$@" --surface-budget-reason "$surface_reason"; fi
                python3 "$mipsync_dir/tools/generate_scene.py" "$primary" "$repo_root" "$generated" \
                    --standard-camera-budget "$@"
                compile_stage
                ;;
            *) exit "$budget_status" ;;
        esac
    fi
    compact=no
    if test "$scroll_mode" = baked; then
        scroll_budget=$stage/baked-scroll-budget.json
        budget_status=0
        measure_stage_budget "$scroll_budget" || budget_status=$?
        baked_texels=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["scroll_ground"]["texels_per_cell"])' "$metrics")
        if test "$baked_texels" -gt 4; then
            case "$budget_status" in
                3) compact=required ;;
                0)
                    current_options=$(scroll_render_options "$scroll_budget")
                    case "$current_options" in
                        large:*:OFF:OFF) compact=for_speed ;;
                    esac
                    ;;
                *) exit "$budget_status" ;;
            esac
        fi
        if test "$compact" != no; then
            # Smaller scrolling pages leave the settled view's materials intact.
            surface_reason=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["surface_bake"]["reason"] or "")' "$metrics")
            compile_baked_ground 4
            scroll_budget=$stage/compact-scroll-budget.json
            budget_status=0
            measure_stage_budget "$scroll_budget" || budget_status=$?
            if test "$compact" = for_speed; then
                case "$budget_status" in
                    0) compact_options=$(scroll_render_options "$scroll_budget") ;;
                    3) compact_options=over_budget ;;
                    *) exit "$budget_status" ;;
                esac
                case "$compact_options" in
                    *:OFF:OFF|over_budget)
                        compile_baked_ground "$baked_texels"
                        compact=no
                        scroll_budget=$stage/baked-scroll-budget.json
                        budget_status=0
                        measure_stage_budget "$scroll_budget" || budget_status=$?
                        ;;
                esac
            fi
        fi
        case "$budget_status" in
            0) ;;
            3)
                standard_scroll_ground "$primary" "$generated" ram "$scroll_budget" "$standard_camera"
                compile_stage
                ;;
            *) exit "$budget_status" ;;
        esac
    fi
    surface_in_use=$(python3 -c 'import json,sys; s=json.load(open(sys.argv[1]))["surface_bake"]; print(int(bool(s["pages"] or s["river_current"])))' "$metrics")
    if test "$surface_in_use" = 1; then
        budget_status=0
        measure_stage_budget "$stage/surface-budget.json" || budget_status=$?
        case "$budget_status" in
            0) ;;
            3)
                cp "$metrics" "$stage/scene-with-surface.json"
                set --
                if test -n "$standard_camera"; then set -- --standard-camera-budget; fi
                scroll_texels=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["scroll_ground"].get("texels_per_cell", ""))' "$metrics")
                if test -n "$scroll_texels"; then
                    set -- "$@" --baked-scroll --scroll-texels-per-cell "$scroll_texels"
                fi
                python3 "$mipsync_dir/tools/generate_scene.py" "$primary" "$repo_root" "$generated" \
                    --surface-budget-reason ram "$@"
                python3 - "$stage/scene-with-surface.json" "$metrics" <<'PY'
import json
from pathlib import Path
import sys

previous, current = map(Path, sys.argv[1:])
ground = json.loads(previous.read_text())["scroll_ground"]
if ground.get("reason"):
    scene = json.loads(current.read_text())
    scene["scroll_ground"] = ground
    current.write_text(json.dumps(scene, indent=2) + "\n")
PY
                compile_stage
                ;;
            *) exit "$budget_status" ;;
        esac
    fi
    budget_status=0
    measure_stage_budget "$stage/final-linked-budget.json" || budget_status=$?
    case "$budget_status" in
        0) ;;
        3)
            python3 - "$primary" "$stage/final-linked-budget.json" <<'PY'
import json
from pathlib import Path
import sys

scene, memory = (json.loads(Path(path).read_text()) for path in sys.argv[1:])
campaign = scene["campaign"]
node = next(node for node in campaign["nodes"] if node["id"] == campaign["current_node_id"])
name = " ".join(node["name"].split())[:70]
message = (
    f"{name} needs {memory['playable_slice_committed_bytes']:,} bytes of PlayStation RAM "
    f"with a limit of {memory['main_ram_bytes']:,}. "
    "Reuse unit appearances, shorten long dialogue or trim unused map edges, then rebuild."
)
print("GRANDLEON_CONSOLE_DIAGNOSTIC " + json.dumps(message), file=sys.stderr)
raise SystemExit(message)
PY
            ;;
        *) exit "$budget_status" ;;
    esac
    # Spend remaining linked RAM on the appropriate renderer speed options.
    render_options=$(scroll_render_options "$stage/final-linked-budget.json")
    render_options=${render_options#*:}
    IFS=: read -r visibility_entries fast_visibility fast_flat_mesh <<EOF
$render_options
EOF
    if test "$visibility_entries" -eq 48 || test "$fast_visibility" = ON || test "$fast_flat_mesh" = ON; then
        compile_stage "$visibility_entries" "$fast_visibility" "$fast_flat_mesh" "$fast_flat_mesh"
        budget_status=0
        measure_stage_budget "$stage/expanded-visibility-budget.json" || budget_status=$?
        if test "$budget_status" = 3 && test "$fast_flat_mesh" = ON; then
            # Keep the original speed options when packed faces exceed RAM.
            compile_stage "$visibility_entries" "$fast_visibility" "$fast_flat_mesh"
            budget_status=0
            measure_stage_budget "$stage/expanded-visibility-budget.json" || budget_status=$?
        fi
        if test "$budget_status" = 3 && test "$fast_flat_mesh" = ON; then
            fast_flat_mesh=OFF
            compile_stage "$visibility_entries" "$fast_visibility"
            budget_status=0
            measure_stage_budget "$stage/expanded-visibility-budget.json" || budget_status=$?
        fi
        if test "$budget_status" = 3 && test "$fast_visibility" = ON; then
            fast_visibility=OFF
            compile_stage "$visibility_entries"
            budget_status=0
            measure_stage_budget "$stage/expanded-visibility-budget.json" || budget_status=$?
        fi
        case "$budget_status" in
            0) cp "$stage/expanded-visibility-budget.json" "$stage/final-linked-budget.json" ;;
            3)
                compile_stage
                measure_stage_budget "$stage/final-linked-budget.json"
                ;;
            *) exit "$budget_status" ;;
        esac
    fi
    if test "$compact" = for_speed && test "$fast_visibility" = OFF && test "$fast_flat_mesh" = OFF; then
        compile_baked_ground "$baked_texels"
        measure_stage_budget "$stage/final-linked-budget.json"
    fi
done < "$plan"

boot_file=
stage_files=$output/stage-files.tsv
: > "$stage_files"
while IFS="$tab" read -r kind index encounter; do
    test "$kind" = stage || continue
    stage=$stages/$index
    filename=$(tr -d '\r\n' < "$stage/source/generated/stage-filename.txt")
    case "$filename" in STG[0-9][0-9].EXE) ;; *) echo "invalid stage filename: $filename" >&2; exit 1 ;; esac
    test ! -e "$disc/$filename" || { echo "duplicate stage filename: $filename" >&2; exit 1; }
    cp "$stage/build/grandleon_mipsync.exe" "$disc/$filename"
    printf '%s\t%s\t%s\n' "$index" "$filename" "$encounter" >> "$stage_files"
    if test "$(tr -d '\r\n' < "$stage/source/generated/stage-is-boot.txt")" = 1; then
        test -z "$boot_file" || { echo "campaign has more than one boot stage" >&2; exit 1; }
        boot_file=$filename
    fi
done < "$plan"
test -n "$boot_file" || { echo "campaign has no boot stage" >&2; exit 1; }

printf 'BOOT = cdrom:\\%s;1\nTCB = 4\nEVENT = 16\nSTACK = 801FFFF0\n' \
    "$boot_file" > "$disc/system.cnf"
install -m 0644 "$repo_root/assets/fonts/spleen/LICENSE" "$disc/SPLEEN.TXT"
# Use a fixed UTC timestamp for the volume and all files so mastering is reproducible.
disc_date=2000010100000000+0
{
    printf '%s\n' '<?xml version="1.0" encoding="utf-8"?>' \
        '<iso_project><track type="data">'
    printf '<identifiers system="PLAYSTATION" volume="GRANDLEON" volume_set="GRANDLEON" publisher="GRANDLEON" data_preparer="GRANDLEON" application="PLAYSTATION" copyright="SYSTEM.CNF;1" creation_date="%s" />\n' \
        "$disc_date"
    printf '%s\n' '<directory_tree>'
    printf '<file name="SYSTEM.CNF" type="data" source="system.cnf" date="%s" />\n' "$disc_date"
    printf '<file name="SFX.VAG" type="data" source="SFX.VAG" date="%s" />\n' "$disc_date"
    printf '<file name="SPLEEN.TXT" type="data" source="SPLEEN.TXT" date="%s" />\n' "$disc_date"
    while IFS="$tab" read -r index filename encounter; do
        printf '<file name="%s" type="data" source="%s" date="%s" />\n' \
            "$filename" "$filename" "$disc_date"
    done < "$stage_files"
    printf '%s\n' '<dummy sectors="1024" />' '</directory_tree></track>'
    for theme in cedar_overture banners_afar willow_village stone_and_shadow drums_at_the_gate first_light; do
        printf '<track type="audio" source="music/%s.wav"><pregap duration="00:02:00" /></track>\n' "$theme"
    done
    printf '%s\n' '</iso_project>'
} > "$disc/disc.xml"
python3 "$mipsync_dir/tools/generate_audio.py" "$repo_root" "$output/audio" --music "$disc/music"
cp "$output/audio/SFX.VAG" "$disc/SFX.VAG"
(cd "$disc" && "$disc_builder" -y \
    -o "$output/game.bin" -c "$output/game.cue" disc.xml)

while IFS="$tab" read -r kind index encounter; do
    test "$kind" = stage || continue
    stage=$stages/$index
    python3 "$mipsync_dir/tools/write_build_manifest.py" \
        --elf "$stage/build/grandleon_mipsync.elf" \
        --exe "$stage/build/grandleon_mipsync.exe" \
        --cue "$output/game.cue" --bin "$output/game.bin" \
        --scene-metrics "$stage/source/generated/scene-metrics.json" \
        --size-tool "$psn_size" \
        --nm-tool "$psn_nm" \
        --upstream-base "$UPSTREAM_REVISION" \
        --upstream-patched-tree "$patched_tree" \
        --output "$stage/build-manifest.json"
done < "$plan"

python3 - "$stages" "$stage_files" "$project" "$output/warnings.json" <<'PY'
import json
from pathlib import Path
import sys

stages, stage_files, project_path, warnings_path = map(Path, sys.argv[1:])
project = json.loads(project_path.read_text())
names = {node["id"]: node.get("name") or node["id"]
         for node in project["campaigns"][0]["flow"]["nodes"]
         if isinstance(node, dict) and node.get("kind") == "encounter"}
warnings = []
def refuse(message):
    print("GRANDLEON_CONSOLE_DIAGNOSTIC " + json.dumps(message), file=sys.stderr)
    raise SystemExit(message)

for line in stage_files.read_text().splitlines():
    index, _, encounter = line.split("\t")
    path = stages / index / "build-manifest.json"
    document = json.loads(path.read_text(encoding="utf-8"))
    memory = document["main_ram"]
    vram = document["scene"]["vram"]
    name = " ".join(names[encounter.split("/", 1)[1]].split())[:70]
    if document.get("identity") != "GRANDLEON_PS1_RENDERER=MIPSYNC":
        raise SystemExit(f"{path}: wrong renderer identity")
    if not memory.get("passes_playable_slice_budget"):
        refuse(
            f"{name} needs {memory['playable_slice_committed_bytes']:,} bytes of PlayStation RAM "
            f"with a limit of {memory['main_ram_bytes']:,}. "
            "Reuse unit appearances or trim unused map edges, then rebuild."
        )
    if memory["platform_audio_reserve_bytes"] < 65536:
        raise SystemExit(f"{path}: audio reserve is below 64 KiB")
    if vram["texture_bytes"] + vram["vram_reserved_bytes"] != 704 * 512 * 2:
        raise SystemExit(f"{path}: invalid PlayStation VRAM accounting")
    print(
        f"MIPSYNC_PROJECT_BUDGET {path.parent.name} "
        f"ram={memory['playable_slice_committed_bytes']}/{memory['main_ram_bytes']} "
        f"vram={vram['texture_bytes']}/{704 * 512 * 2}"
    )
    ground = document["scene"]["scroll_ground"]
    surface_reason = document["scene"]["surface_bake"].get("reason")
    if surface_reason:
        limit = {"ram": "main RAM", "vram": "texture memory", "geometry": "the geometry budget"}[surface_reason]
        material = "baked scrolling ground" if ground["mode"] == "baked" else "standard ground materials"
        message = f"{name} uses {material} because the full lighting bake exceeds {limit}."
        warnings.append(message)
        print(f"PlayStation export warning. {message}")
    reason = ground.get("reason")
    if reason:
        message = f"{name} uses standard PlayStation scrolling. "
        if reason == "ram":
            amount = (ground["over_budget_bytes"] + 1023) // 1024
            message += (f"Smoother scrolling needs {amount} KiB more RAM. "
                        "Reuse some unit appearances or trim unused map edges.")
        elif reason == "vram":
            message += "The baked ground cannot fit in texture memory. Reuse unit appearances or trim unused map edges."
        elif reason == "geometry":
            message += "The ground bake exceeds the geometry limit. Simplify dense terrain or trim unused map edges."
        elif reason == "water":
            message += "The stage keeps its water and bridges live. Shorten long camera pans if scrolling feels slow."
        else:
            raise SystemExit(f"{path}: unrecognized scroll ground result")
        warnings.append(message)
        print(f"PlayStation export warning. {message}")
warnings_path.write_text(json.dumps(warnings, ensure_ascii=False) + "\n", encoding="utf-8")
PY

# The manifests above already verify every executable against the packed disc.
# Audit the contiguous boot executable so CD sector headers cannot split its marker.
"$repo_root/tools/upstream_patches/cutover-audit.sh" \
    "$mipsync_dir/cutover-contract.tsv" "$repo_root" "$disc/$boot_file"
sha256sum "$output/game.cue" "$output/game.bin" > "$output/SHA256SUMS"
printf 'GRANDLEON_PS1_RENDERER=MIPSYNC fallback=none stages=%s mode=%s\n' \
    "$(wc -l < "$stage_files")" "$mode"
printf 'CUE=%s\nBIN=%s\nHASHES=%s\n' \
    "$output/game.cue" "$output/game.bin" "$output/SHA256SUMS"
