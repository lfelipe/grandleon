#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "${script_dir}/../../.." && pwd)"
build_dir="$(realpath -m -- "${1:-${repo_root}/build-godot}")"
output_dir="$(realpath -m -- "${2:-${repo_root}/docs/screenshots/showcase}")"
godot="${GRANDLEON_GODOT_BINARY:-}"
if [[ -z "${godot}" ]]; then
    godot="$("${script_dir}/setup-godot.sh" | tail -n 1)"
fi

cmake -S "${repo_root}" -B "${build_dir}" \
    -DGRANDLEON_BUILD_GODOT=ON -DGRANDLEON_GODOT_API_VERSION=4.7
cmake --build "${build_dir}" --parallel --target grandleon_content_compile grandleon_godot_project
stage="${build_dir}/platform/godot/project/app"
source_file="${repo_root}/games/steel_and_cedar/source/project.json"
scratch="$(mktemp -d "${build_dir}/showcase.XXXXXX")"
trap 'rm -rf -- "${scratch}"' EXIT
mkdir -p "${scratch}/state" "${scratch}/encoded" "${output_dir}"
export XDG_DATA_HOME="${scratch}/state/data"
export XDG_CONFIG_HOME="${scratch}/state/config"
export XDG_CACHE_HOME="${scratch}/state/cache"
"${build_dir}/grandleon_content_compile" "${source_file}" "${scratch}/game.gpk"
"${godot}" --headless --quiet --path "${stage}" --import

runner=(xvfb-run -a -s '-screen 0 1280x720x24' "${godot}" --resolution 1280x720 --path "${stage}")
tests="${repo_root}/platform/godot/tests"
"${runner[@]}" --write-movie "${scratch}/bell.avi" --fixed-fps 30 \
    --script "${tests}/matched_bell_gameplay_capture.gd" -- \
    "--package=${scratch}/game.gpk" --campaign=steel_and_cedar --players=1 \
    --game-language=en "--capture-dir=${scratch}"
# Start the ordinary campaign player directly at the village for the three-
# platform comparison. Only the starting node in this temporary copy changes.
jq '(.campaigns[] | select(.id == "steel_and_cedar").flow.entryNodeId) = "gate_village"' \
    "${source_file}" > "${scratch}/village.json"
"${build_dir}/grandleon_content_compile" "${scratch}/village.json" "${scratch}/village.gpk"
"${runner[@]}" --write-movie "${scratch}/village.avi" --fixed-fps 30 \
    --script "${tests}/stage_overview_player_test.gd" -- \
    "--package=${scratch}/village.gpk" --campaign=steel_and_cedar --players=1 \
    --game-language=en --board-preview "--capture-village=${scratch}/village-frames.json"
"${runner[@]}" res://main.tscn -- "--package=${scratch}/game.gpk" \
    --campaign=steel_and_cedar --players=2 --game-language=en --board-preview \
    "--screenshot=${scratch}/bell-coop.png" --screenshot-frames=20
"${runner[@]}" --script "${tests}/river_crossing_test.gd" -- \
    "--source=${source_file}" "--capture=${scratch}/cedar-deepwood.png"
"${runner[@]}" --script "${tests}/twin_gate_keep_test.gd" -- \
    "--source=${source_file}" "--exterior=${scratch}/keep-exterior.png" \
    "--interior=${scratch}/keep-interior.png"
"${runner[@]}" --script "${tests}/workshop_map_capture.gd" -- \
    "${scratch}/battle-guide.png" "${scratch}/workshop.png"

# Preserve the movie's game clock and audio. The capture marks the selected
# unit and the settled board so boot and scene changes never enter the clip.
start="$(jq -er '.first_movie_frame / 30' "${scratch}/evidence.json")"
duration="$(jq -er '(.last_movie_frame - .first_movie_frame) / 30' "${scratch}/evidence.json")"
ffmpeg -v error -y -ss "${start}" -i "${scratch}/bell.avi" -t "${duration}" \
    -vf scale=960:-2:flags=lanczos -c:v libx264 -preset medium -crf 24 -pix_fmt yuv420p \
    -c:a aac -b:a 112k -movflags +faststart "${scratch}/encoded/bell-orchard.mp4"
ffmpeg -v error -y -i "${scratch}/encoded/bell-orchard.mp4" \
    -vf 'fps=10,scale=640:-2:flags=lanczos' -an -c:v libwebp_anim \
    -quality 66 -compression_level 4 -loop 0 "${scratch}/encoded/bell-orchard.webp"
village_start="$(jq -er '.first / 30' "${scratch}/village-frames.json")"
village_duration="$(jq -er '(.last - .first) / 30' "${scratch}/village-frames.json")"
ffmpeg -v error -y -ss "${village_start}" -i "${scratch}/village.avi" -t "${village_duration}" \
    -vf scale=800:-2:flags=lanczos -an -c:v libx264 -preset medium -crf 24 \
    -pix_fmt yuv420p -movflags +faststart "${scratch}/encoded/gate-village-godot.mp4"
ffmpeg -v error -y -sseof -0.25 -i "${scratch}/encoded/gate-village-godot.mp4" -frames:v 1 \
    -c:v libwebp -quality 86 "${scratch}/encoded/gate-village-godot.webp"
for view in bell-coop cedar-deepwood keep-exterior keep-interior battle-guide workshop; do
    ffmpeg -v error -y -i "${scratch}/${view}.png" -frames:v 1 \
        -c:v libwebp -quality 86 "${scratch}/encoded/${view}.webp"
done
cp "${scratch}/encoded/"* "${output_dir}/"
printf 'Godot gameplay and editor captures: %s\n' "${output_dir}"
