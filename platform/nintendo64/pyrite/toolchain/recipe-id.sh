#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu

CDPATH= cd "$(dirname -- "$0")"
inputs=$(sha256sum Containerfile n64sym-deterministic-workers.patch)
recipe=$(printf '%s\n' "$inputs" | sha256sum)
printf '%.12s\n' "$recipe"
