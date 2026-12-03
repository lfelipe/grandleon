#!/usr/bin/env bash
# SPDX-License-Identifier: MIT

# The local CI runner, in place of the disabled GitHub workflow.
#
#   scripts/local-ci.sh                    verify HEAD in a clean clone, consoles
#                                          included when their runtime is here
#   scripts/local-ci.sh --no-consoles      skip both consoles deliberately
#   scripts/local-ci.sh --n64              only the Nintendo 64 of the two
#   scripts/local-ci.sh --playstation      only the PlayStation of the two
#   scripts/local-ci.sh --consoles         both, and insist on them
#   scripts/local-ci.sh --godot            require the Godot source player lane
#
# **The consoles are on by default, and that is a change.** They were behind a
# flag, and the comment beside them argued against the flag without removing it:
# "A console reachable only by somebody remembering to type a CMake target is a
# console whose claims nothing verifies." Nobody remembered. The PlayStation
# port stopped building on 2026-08-17 and nothing said so for fifty commits;
# the weapon triangle shipped four days into that silence and left both
# consoles' scripts asserting numbers the rules had stopped producing. Every one
# of those was found by hand, late, by somebody going to look.
#
# So the default is to run them, and the opt-out is a flag somebody types on
# purpose. Where the container runtime is absent they are skipped rather than
# failed -- not everybody has one, and a gate that cannot run at all teaches
# people to stop running it -- but the skip is reported at the end, by name, so
# that a run which proved nothing about either console never looks like one that
# did.
#
# The point of the clean clone is honesty: it catches work that only passes
# because of untracked files, stale generated output, or state accumulated in
# the working tree. Everything runs against the commit, not the checkout.
#
# Requirements are CODING.md's prerequisites table; scripts/setup.sh puts them
# in place. The placeholder-art venv is borrowed rather than reinstalled per
# run. From a worktree that has not been set up, it is borrowed from the primary
# checkout directly, so this runner works there whether or not setup.sh has
# been.

set -euo pipefail

repository_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# Unset rather than 0 or 1: a flag has to be able to say "only this one", which
# means telling "nobody chose" apart from "chose no".
run_n64=""
run_playstation=""
run_godot=""
while [ "$#" -gt 0 ]; do
    case "$1" in
        --n64)
            run_n64=1
            [ -n "${run_playstation}" ] || run_playstation=0
            shift
            ;;
        --playstation)
            run_playstation=1
            [ -n "${run_n64}" ] || run_n64=0
            shift
            ;;
        --consoles)
            run_n64=1
            run_playstation=1
            shift
            ;;
        --no-consoles)
            run_n64=0
            run_playstation=0
            shift
            ;;
        --godot)
            run_godot=1
            shift
            ;;
        --no-godot)
            run_godot=0
            shift
            ;;
        *)
            echo "usage: $(basename "$0") [--n64] [--playstation] [--consoles]" >&2
            echo "                        [--no-consoles] [--godot | --no-godot]" >&2
            exit 2
            ;;
    esac
done
if [ -z "${run_godot}" ]; then
    if [ -n "${GRANDLEON_GODOT_BINARY:-}" ]; then
        run_godot=1
    else
        run_godot=0
    fi
fi
# What nobody chose, decided here rather than defaulted to nothing.
#
# Both consoles build inside a pinned container, so the one thing that decides
# whether they *can* run is whether a container runtime answers. Asked once,
# recorded once, and reported at the end: a skip that is never mentioned again
# is how fifty commits of a port that would not build went unnoticed.
consoles_skipped=""
container_runtime="${GRANDLEON_DOCKER:-docker}"
if [ -z "${run_n64}" ] || [ -z "${run_playstation}" ]; then
    if command -v "${container_runtime}" >/dev/null 2>&1 &&
       "${container_runtime}" info >/dev/null 2>&1; then
        [ -n "${run_n64}" ] || run_n64=1
        [ -n "${run_playstation}" ] || run_playstation=1
    else
        [ -n "${run_n64}" ] || run_n64=0
        [ -n "${run_playstation}" ] || run_playstation=0
        consoles_skipped="no container runtime: '${container_runtime}' did not answer"
    fi
fi
if [ "${run_n64}" -eq 0 ] && [ "${run_playstation}" -eq 0 ] &&
   [ -z "${consoles_skipped}" ]; then
    consoles_skipped="asked for with --no-consoles"
fi

# Prefer this checkout's copy of a borrowed artefact, fall back to the primary
# checkout's, and say plainly where to get one when neither exists.
primary_checkout="${repository_root}"
if common_dir="$(git -C "${repository_root}" \
    rev-parse --path-format=absolute --git-common-dir 2>/dev/null)"; then
    primary_checkout="$(cd "$(dirname "${common_dir}")" && pwd)"
fi
borrowed() {
    local relative="$1"
    if [ -e "${repository_root}/${relative}" ]; then
        printf '%s\n' "${repository_root}/${relative}"
    elif [ -e "${primary_checkout}/${relative}" ]; then
        printf '%s\n' "${primary_checkout}/${relative}"
    else
        echo "missing ${relative}; run scripts/setup.sh" >&2
        return 1
    fi
}
art_python="$(borrowed tools/placeholder_art/.venv)/bin/python"

workspace="$(mktemp -d "${TMPDIR:-/tmp}/grandleon-ci.XXXXXX")"
trap 'rm -rf "${workspace}"' EXIT
clone="${workspace}/repo"

# ccache, if the configure finds one, over a clone whose path is different on
# every run.
#
# That last part is what would otherwise make the cache useless rather than
# merely absent: the compilations carry absolute paths into a directory that
# `mktemp` will never make again, so every lookup would miss and the run would
# be slower than with no cache at all. `CCACHE_BASEDIR` rewrites absolute paths
# under the clone into relative ones and `CCACHE_NOHASHDIR` stops the working
# directory itself being hashed into the result, which together make two runs
# of two different clones look like the same compilation.
#
# Both are safe here for reasons worth writing down rather than assuming: this
# project compiles with no `-g` and uses `__FILE__` nowhere, so there is no
# absolute path inside an object file for a rewritten one to contradict. A
# change to either of those has to revisit this.
#
# Measured over two runs of one commit in two clones: **128 of 148
# compilations served from cache, 86.5%**. It does not shorten this script,
# whose whole host build is ten seconds. The thirteen per cent that cannot hit
# are the translation units whose inputs the configure step regenerates.
#
# Exported rather than passed, because it is the compiler invocations several
# steps below that have to see it. Harmless with no ccache installed.
export CCACHE_BASEDIR="${clone}"
export CCACHE_NOHASHDIR=true

# This is a CI run, and JavaScript tooling may change behaviour based on it.
export CI=1

step() { printf '\n== %s\n' "$1"; }

build_quietly() {
    if cmake --build "$@" >"${workspace}/build.log" 2>&1; then
        return 0
    else
        local status=$?
        cat "${workspace}/build.log" >&2
        return "${status}"
    fi
}

# Read once, here, and reused for the verdict at the bottom. Reading it again
# down there would let a run whose HEAD moved underneath it print a verdict
# crediting a commit that had never been tested: the one failure mode a clean
# clone exists to rule out, reintroduced by the line announcing it.
head_sha="$(git -C "${repository_root}" rev-parse HEAD)"
head_label="$(git -C "${repository_root}" rev-parse --short=12 HEAD)"
step "clone HEAD (${head_label})"
git clone -q --no-local "${repository_root}" "${clone}"
# The clone is what everything below runs against, so it is the clone that has
# to match: a commit landing between the read above and the clone itself would
# go unnoticed in precisely the same way.
cloned_sha="$(git -C "${clone}" rev-parse HEAD)"
if [ "${cloned_sha}" != "${head_sha}" ]; then
    printf 'HEAD moved during the clone: announced %s, cloned %s\n' \
        "${head_sha}" "${cloned_sha}" >&2
    exit 1
fi

step "npm ci"
npm ci --prefix "${clone}/tools/source_schema" >/dev/null

# `--no-tests=error` on both, because `ctest` finding nothing to run is a pass
# by default: an empty suite, a build that produced no test executables, or a
# `-R` filter matching nothing all print "No tests were found!!!" and exit 0.
# That is the shape of green this whole script exists to rule out.
step "native gate, GCC -Werror"
cmake -S "${clone}" -B "${clone}/build" \
    -DGRANDLEON_BUILD_TESTS=ON -DGRANDLEON_WERROR=ON >/dev/null
build_quietly "${clone}/build" --parallel
ctest --test-dir "${clone}/build" --output-on-failure --no-tests=error

step "native gate, Clang -Werror"
CXX=clang++ cmake -S "${clone}" -B "${clone}/build-clang" \
    -DGRANDLEON_BUILD_TESTS=ON -DGRANDLEON_WERROR=ON >/dev/null
build_quietly "${clone}/build-clang" --parallel
ctest --test-dir "${clone}/build-clang" --output-on-failure --no-tests=error

# The terminal-only desktop client, which CODING.md offers as a supported
# configuration and nothing else here compiles. A symbol used only under
# `#ifdef GRANDLEON_DESKTOP_SDL` breaks this build and no other, so it breaks
# for a newcomer without libsdl2-dev before it breaks for anyone here.
# Exercise it through the terminal client integration fixture.
step "desktop client without SDL2"
cmake -S "${clone}" -B "${clone}/build-nosdl" \
    -DGRANDLEON_BUILD_TESTS=ON -DGRANDLEON_DESKTOP_SDL=OFF \
    -DGRANDLEON_WERROR=ON >/dev/null
build_quietly "${clone}/build-nosdl" --target grandleon_play grandleon_content_compile --parallel
ctest --test-dir "${clone}/build-nosdl" -R '^grandleon[.]desktop_client$' \
    --output-on-failure --no-tests=error

if [ "${run_godot}" -eq 1 ]; then
    step "Godot: clean source player"
    bash "${clone}/platform/godot/scripts/check-source-player.sh" "${clone}/build-godot"
fi

step "generated art is not stale"
"${art_python}" "${clone}/tools/placeholder_art/generate.py" --check

# Both halves, and the expensive one is the point. The first is every rule a
# replacement must satisfy, provoked by its own code, and costs ten seconds.
# `--end-to-end` adds three whole builds and reads the provided pixels and the
# provided part integers back out of the bytes each client compiles, which
# costs 5m46s of this script's run.
#
# Those minutes buy the one thing nothing else here does: it is the only check
# that stands a submission into a real build, so it is the only one that can
# catch a check written for generated art being asked about provided art,
# which the fast half structurally cannot, because nothing in it builds. A mode
# documented as working and run by nothing is broken from the day it breaks
# until the day somebody types it.
step "provided art: every rule refuses, and a submission reaches every client"
"${art_python}" "${clone}/tools/placeholder_art/check_provided.py" --end-to-end

# The consoles, each behind its own flag because each builds a cross toolchain
# and an emulator from source the first time it is asked to.
#
# One target per console, not one per check. Every single-check target routes
# through its console's check script, which builds every artifact before it runs
# its one check, so naming several of them makes the gate pay for that build
# several times over. `grandleon_n64_check_all` builds the shared ROMs once,
# builds Emberbound's co-op ROM separately, and runs all five checks, including
# the two-controller and persistent-campaign checks.
if [ "${run_n64}" -eq 1 ]; then
    step "Nintendo 64: every supported check"
    (cd "${clone}" && cmake --build build --target grandleon_n64_check_all)
fi

# The PlayStation gate builds the demo and Steel and Cedar through the sole
# Mipsync project exporter, then boots both ordinary disc images. This keeps the
# optional CI lane on the same route a creator uses instead of a test-only
# executable.
if [ "${run_playstation}" -eq 1 ]; then
    step "PlayStation: export and boot the demo and Steel and Cedar"
    (cd "${clone}" && cmake --build build --target grandleon_playstation_check)
fi

step "every documented path and anchor resolves"
# The prose in this repository names files, headings and anchors constantly, and
# a renamed one is invisible until somebody follows it. The checker existed and
# nothing ran it; the first thing it caught once wired in was a path a wave had
# just written.
python3 "${clone}/scripts/check_links.py"

step "whitespace"
git -C "${clone}" diff --check

# What this run did not prove, said last, where it is read.
#
# A gate that quietly covers less than usual is worse than one that fails: the
# green line at the bottom is what people remember, and it should not be able to
# mean two different things. Named consoles rather than a count, because "1 of 2
# skipped" is a sentence somebody has to decode.
if [ -n "${consoles_skipped}" ]; then
    skipped_names=""
    [ "${run_n64}" -eq 0 ] && skipped_names="Nintendo 64"
    if [ "${run_playstation}" -eq 0 ]; then
        [ -n "${skipped_names}" ] && skipped_names="${skipped_names} and "
        skipped_names="${skipped_names}PlayStation"
    fi
    printf '\n  NOT VERIFIED: %s (%s)\n' \
        "${skipped_names}" "${consoles_skipped}"
    printf '  Nothing in this run played either ROM or executable. Run\n'
    printf '  %s --consoles once a container runtime is available.\n' \
        "$(basename "$0")"
fi
if [ "${run_godot}" -eq 0 ]; then
    printf '\n  NOT VERIFIED: Godot source player. Select --godot to include this lane.\n'
fi

printf '\nLocal CI passed for %s\n' "${head_sha}"
