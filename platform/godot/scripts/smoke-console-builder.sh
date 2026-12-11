#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

script_dir="$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(CDPATH= cd -- "${script_dir}/../../.." && pwd)"
build_dir="${1:-${repo_root}/build-godot}"
godot_binary="${GRANDLEON_GODOT_BINARY:-}"

case "${build_dir}" in
    /*) ;;
    *) build_dir="$(pwd -P)/${build_dir}" ;;
esac
if [[ -n "${godot_binary}" ]]; then
    case "${godot_binary}" in
        /*) ;;
        *) godot_binary="$(pwd -P)/${godot_binary}" ;;
    esac
else
    godot_binary="$(${script_dir}/setup-godot.sh | tail -n 1)"
fi
if [[ ! -x "${godot_binary}" ]]; then
    printf 'Godot executable not found: %s\n' "${godot_binary}" >&2
    exit 69
fi

cmake -S "${repo_root}" -B "${build_dir}" \
    -DGRANDLEON_BUILD_GODOT=ON \
    -DGRANDLEON_GODOT_API_VERSION=4.7 \
    -DGRANDLEON_WERROR=ON
cmake --build "${build_dir}" --parallel --target grandleon_godot_project

stage_dir="${build_dir}/platform/godot/project/app"
state_dir="$(mktemp -d "${build_dir}/console-builder-smoke-state.XXXXXX")"
cleanup() {
    cmake -E rm -rf "${state_dir}"
}
trap cleanup EXIT
mkdir -p "${state_dir}/data" "${state_dir}/config" "${state_dir}/cache"
XDG_DATA_HOME="${state_dir}/data" \
XDG_CONFIG_HOME="${state_dir}/config" \
XDG_CACHE_HOME="${state_dir}/cache" \
    timeout 180s "${godot_binary}" --headless --quiet --import \
    --path "${stage_dir}"
XDG_DATA_HOME="${state_dir}/data" \
XDG_CONFIG_HOME="${state_dir}/config" \
XDG_CACHE_HOME="${state_dir}/cache" \
    timeout 60s "${godot_binary}" --headless --path "${stage_dir}" \
    --script "${repo_root}/platform/godot/tests/console_builder_test.gd"

bridge_root="${state_dir}/Révision & l'atelier"
bridge_wrapper="${stage_dir}/scripts/creator/console-builder-wsl.sh"
mkdir -p "${bridge_root}/bin" "${bridge_root}/requête/output"
printf 'request\n' > "${bridge_root}/requête/request.json"
printf 'project\n' > "${bridge_root}/requête/project.json"
cat > "${bridge_root}/éditeur.sh" <<'SH'
#!/bin/sh
set -eu
[ "$1" = "--target" ]
[ "$2" = "test" ]
[ "$3" = "--request" ]
[ "$(cat "$4")" = "request" ]
[ "$5" = "--source" ]
[ "$(cat "$6")" = "project" ]
[ "$7" = "--output" ]
printf 'built\n' > "$8/artifact"
SH
cat > "${bridge_root}/bin/wslpath" <<'SH'
#!/bin/sh
set -eu
[ "$1" = "-a" ]
[ "$2" = "-u" ]
case "$3" in
    'C:\Révision & atelier\éditeur.sh') printf '%s\n' "$BRIDGE_ROOT/éditeur.sh" ;;
    'C:\Révision & atelier\requête') printf '%s\n' "$BRIDGE_ROOT/requête" ;;
    *) printf 'cannot translate %s\n' "$3" >&2; exit 1 ;;
esac
SH
chmod +x "${bridge_root}/bin/wslpath"
/bin/sh "${bridge_wrapper}" "${bridge_root}/éditeur.sh" "${bridge_root}/requête" --target test
test "$(cat "${bridge_root}/requête/output/artifact")" = built
rm "${bridge_root}/requête/output/artifact"
export BRIDGE_ROOT="${bridge_root}"
PATH="${bridge_root}/bin:${PATH}" /bin/sh "${bridge_wrapper}" --windows-paths \
    'C:\Révision & atelier\éditeur.sh' 'C:\Révision & atelier\requête' --target test
test "$(cat "${bridge_root}/requête/output/artifact")" = built
error_code=0
error_message="$(PATH="${bridge_root}/bin:${PATH}" /bin/sh "${bridge_wrapper}" --windows-paths \
    'C:\private path' 'C:\Révision & atelier\requête' 2>&1)" || error_code=$?
test "${error_code}" = 69
test "${error_message}" = 'WSL could not open the builder or the export directory.'
printf 'Console builder WSL path bridge passed\n'
