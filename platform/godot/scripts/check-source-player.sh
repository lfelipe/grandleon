#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "${script_dir}/../../.." && pwd)"
build_dir="$(realpath -m "${1:-${repo_root}/build-godot}")"
godot_binary="${GRANDLEON_GODOT_BINARY:-}"
if [[ -z "${godot_binary}" ]]; then
    godot_binary="$("${script_dir}/setup-godot.sh" | tail -n 1)"
fi
godot_binary="$(realpath "${godot_binary}")"
if [[ "$("${godot_binary}" --version)" != 4.7.2.stable.* ]]; then
    echo "The source player gate requires Godot 4.7.2 stable." >&2
    exit 2
fi
export GRANDLEON_GODOT_BINARY="${godot_binary}"

# The author acceptance builds the extension, stages a fresh project, then
# creates, exports and launches a game through the installed player shell.
echo "Godot source lane — create, export and play"
"${script_dir}/smoke-editor-acceptance.sh" "${build_dir}"
stage_dir="${build_dir}/platform/godot/project/app"
state_dir="$(mktemp -d "${build_dir}/source-player.XXXXXX")"
trap 'cmake -E rm -rf "${state_dir}"' EXIT
export XDG_DATA_HOME="${state_dir}/data"
export XDG_CONFIG_HOME="${state_dir}/config"
export XDG_CACHE_HOME="${state_dir}/cache"
mkdir -p "${XDG_DATA_HOME}" "${XDG_CONFIG_HOME}" "${XDG_CACHE_HOME}" "${stage_dir}/content/included"
cmake --build "${build_dir}" --target grandleon_content_compile grandleon_play
"${build_dir}/grandleon_content_compile" "${repo_root}/games/steel_and_cedar/source/project.json" \
    "${stage_dir}/content/included/steel_and_cedar.gpk"

run() {
    local name="$1" marker="$2"
    shift 2
    local log="${state_dir}/${name}.log"
    if ! timeout 120s "$@" >"${log}" 2>&1; then
        cat "${log}" >&2
        return 1
    fi
    cat "${log}"
    grep -Fq "${marker}" "${log}"
    ! grep -Eq 'SCRIPT ERROR:|Parse Error:' "${log}"
}

echo "Godot source lane — startup and local battle recovery"
run startup "home menu selection smoke passed" \
    "${godot_binary}" --headless --path "${stage_dir}" -- --home-smoke
run recovery "LOCAL_RECOVERY_PLAYER_PASS" \
    "${godot_binary}" --headless --path "${stage_dir}" \
    --script "${repo_root}/platform/godot/tests/local_recovery_player_test.gd"
run automation-timing "Automation timing preserved the stalled frame using process" \
    "${godot_binary}" --headless --path "${stage_dir}" \
    --script "${repo_root}/platform/godot/tests/automation_timing_test.gd" -- \
    "--automation-dir=${state_dir}/automation"
run route "PASS terminal/Godot campaign route=camp" \
    python3 "${repo_root}/platform/godot/tests/run_campaign_route_comparison.py" \
    --godot "${godot_binary}" --stage "${stage_dir}" \
    --content-compiler "${build_dir}/grandleon_content_compile" --play "${build_dir}/grandleon_play"

echo "Godot source lane — local co-op and renderer switching"
display=()
if [[ -z "${DISPLAY:-}" ]]; then
    display=(xvfb-run -a)
fi
run co-op "ENTRY_AREAS_PASS" \
    "${display[@]}" "${godot_binary}" --path "${stage_dir}" --rendering-method gl_compatibility \
    --script "${repo_root}/platform/godot/tests/entry_areas_test.gd"
run motion "PIXEL_REDUCED_MOTION_PASS" \
    "${display[@]}" "${godot_binary}" --path "${stage_dir}" --rendering-method gl_compatibility \
    --script "${repo_root}/platform/godot/tests/pixel_reduced_motion_test.gd"
echo "Godot source player gate passed"
