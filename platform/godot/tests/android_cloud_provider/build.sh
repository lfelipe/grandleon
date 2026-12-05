#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

if [[ $# != 2 ]]; then
    echo "Usage: $0 ANDROID_SDK OUTPUT_DIRECTORY" >&2
    exit 2
fi

source_dir=$(cd -- "$(dirname -- "$0")" && pwd)
sdk=$(cd -- "$1" && pwd)
tools="$sdk/build-tools/36.1.0"
android_jar="$sdk/platforms/android-36/android.jar"
mkdir -p -- "$2"
output=$(cd -- "$2" && pwd)
scratch=$(mktemp -d "$output/build.XXXXXX")
trap 'rm -r -- "$scratch"' EXIT

mkdir "$scratch/classes" "$scratch/dex"
javac --release 17 -cp "$android_jar" -d "$scratch/classes" "$source_dir/CloudArchiveProvider.java"
"$tools/d8" --min-api 35 --lib "$android_jar" --output "$scratch/dex" \
    "$scratch/classes/org/grandleon/review/cloud/CloudArchiveProvider.class"
"$tools/aapt" package -f -M "$source_dir/AndroidManifest.xml" -I "$android_jar" -F "$scratch/unsigned.apk"
(cd "$scratch/dex" && "$tools/aapt" add "$scratch/unsigned.apk" classes.dex)
"$tools/zipalign" -f 4 "$scratch/unsigned.apk" "$scratch/aligned.apk"

key="$output/provider-debug.p12"
if [[ ! -f "$key" ]]; then
    keytool -genkeypair -keystore "$key" -storetype PKCS12 -storepass android -keypass android \
        -alias androiddebugkey -dname 'CN=Grandleon Cloud Fixture' -keyalg RSA -keysize 2048 -validity 10000
fi
"$tools/apksigner" sign --ks "$key" --ks-pass pass:android --v4-signing-enabled false \
    --out "$scratch/provider.apk" "$scratch/aligned.apk"
"$tools/apksigner" verify "$scratch/provider.apk"
mv -- "$scratch/provider.apk" "$output/provider.apk"
printf '%s\n' "$output/provider.apk"
