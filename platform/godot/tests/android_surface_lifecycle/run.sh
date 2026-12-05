#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

if [[ $# != 3 ]]; then
    printf 'Usage: bash %s GODOT_SOURCE ANDROID_SDK ADB_SERIAL\n' "$0" >&2
    exit 2
fi

test_dir=$(cd -- "$(dirname -- "$0")" && pwd)
renderer_dir="$1/platform/android/java/lib/src/main/java/org/godotengine/godot/gl"
sdk=$2
adb=("$sdk/platform-tools/adb" -s "$3")
android_jar="$sdk/platforms/android-36/android.jar"
workspace=$(mktemp -d)
device_dir=
cleanup() {
    if [[ -n "$device_dir" ]]; then
        "${adb[@]}" shell rm -r "$device_dir"
    fi
    rm -r -- "$workspace"
}
trap cleanup EXIT
mkdir "$workspace/classes" "$workspace/dex"

javac --release 11 -cp "$android_jar" -d "$workspace/classes" \
    "$renderer_dir/GLSurfaceView.java" "$renderer_dir/EGLLogWrapper.java" \
    "$test_dir/SurfaceLifecycleTest.java"
jar -cf "$workspace/test.jar" -C "$workspace/classes" .
"$sdk/build-tools/36.1.0/d8" --min-api 24 --lib "$android_jar" \
    --output "$workspace/dex" "$workspace/test.jar"

device_dir=$("${adb[@]}" shell -T mktemp -d /data/local/tmp/grandleon-surface.XXXXXX)
"${adb[@]}" push "$workspace/dex/classes.dex" "$device_dir/test.dex"
"${adb[@]}" shell dalvikvm -cp "$device_dir/test.dex" SurfaceLifecycleTest
