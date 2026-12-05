#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

if (( $# == 0 )); then
    echo "Usage: $0 command [argument ...]" >&2
    exit 2
fi

scratch_root=$(cd -- "${TMPDIR:-/var/tmp}" && pwd -P)
GRANDLEON_QA_SCRATCH=$(mktemp -d "$scratch_root/grandleon-qa.XXXXXXXX")
export GRANDLEON_QA_SCRATCH
export TMPDIR="$GRANDLEON_QA_SCRATCH"
child=

cleanup() {
    local result=$? cidfile cid remaining
    trap '' HUP INT TERM
    for cidfile in "$GRANDLEON_QA_SCRATCH/containers/"*.cid; do
        [[ -f $cidfile ]] || continue
        cid=$(<"$cidfile")
        [[ $cid =~ ^[0-9a-f]{64}$ ]] || continue
        # A container started with --rm may have already exited and disappeared.
        if remaining=$(docker container ls --all --quiet --no-trunc --filter "id=$cid") &&
            { [[ -z $remaining ]] || docker container rm --force "$cid" >/dev/null; }; then
            continue
        fi
        echo "Could not remove QA container $cid" >&2
        if (( result == 0 )); then result=1; fi
    done
    if ! find "$GRANDLEON_QA_SCRATCH" -xdev -depth -delete; then
        echo "Could not remove QA scratch $GRANDLEON_QA_SCRATCH" >&2
        if (( result == 0 )); then result=1; fi
    fi
    exit "$result"
}

interrupt() {
    if [[ -n $child ]]; then
        kill -TERM -- "-$child" 2>/dev/null || true
        wait "$child" 2>/dev/null || true
    fi
    exit "$1"
}

trap cleanup EXIT
trap 'interrupt 129' HUP
trap 'interrupt 130' INT
trap 'interrupt 143' TERM

mkdir -- "$GRANDLEON_QA_SCRATCH/containers"
set -m
"$@" <&0 &
child=$!
set +m
wait "$child"
