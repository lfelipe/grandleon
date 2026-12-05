#!/bin/sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
tool=$script_dir/../manage.sh
scratch=$(mktemp -d "${TMPDIR:-/tmp}/grandleon-upstream-test.XXXXXX")
trap 'rm -rf -- "$scratch"' EXIT HUP INT TERM

upstream=$scratch/upstream
topic=$scratch/topic
patch_root=$scratch/patch-root
engine_dir=$patch_root/engines/example
mkdir -p "$upstream" "$engine_dir"

git -C "$upstream" init --quiet
git -C "$upstream" config user.name 'Patch Test'
git -C "$upstream" config user.email 'patch-test@example.invalid'
printf 'base\n' >"$upstream/value.txt"
git -C "$upstream" add value.txt
git -C "$upstream" commit --quiet -m 'Base'
base=$(git -C "$upstream" rev-parse HEAD)

git clone --quiet "$upstream" "$topic"
git -C "$topic" config user.name 'Patch Author'
git -C "$topic" config user.email 'patch-author@example.invalid'
printf 'first\n' >>"$topic/value.txt"
git -C "$topic" commit --quiet -am 'Add first line'
printf 'second\n' >>"$topic/value.txt"
git -C "$topic" commit --quiet -am 'Add second line'

cat >"$engine_dir/upstream.env" <<EOF
UPSTREAM_NAME=example
UPSTREAM_URL=$upstream
UPSTREAM_REVISION=$base
EOF
git -C "$topic" format-patch --quiet --no-stat --full-index \
    --output-directory "$engine_dir" "$base..HEAD"
find "$engine_dir" -maxdepth 1 -name '*.patch' -printf '%f\n' | sort >"$engine_dir/series"

GRANDLEON_UPSTREAM_PATCH_ROOT=$patch_root "$tool" verify example >/dev/null
git clone --quiet "$upstream" "$scratch/apply"
git -C "$scratch/apply" config user.name 'Patch Reviewer'
git -C "$scratch/apply" config user.email 'patch-reviewer@example.invalid'
GRANDLEON_UPSTREAM_PATCH_ROOT=$patch_root "$tool" apply example "$scratch/apply" >/dev/null
test "$(git -C "$scratch/apply" log --format='%an <%ae> | %cn <%ce>' "$base..HEAD" | sort -u)" = \
    'Patch Author <patch-author@example.invalid> | Patch Reviewer <patch-reviewer@example.invalid>'
expected='base
first
second'
actual=$(cat "$scratch/apply/value.txt")
test "$actual" = "$expected"

expected_tree=$(git -C "$topic" rev-parse 'HEAD^{tree}')
(
    unset GIT_AUTHOR_NAME GIT_AUTHOR_EMAIL GIT_COMMITTER_NAME GIT_COMMITTER_EMAIL
    export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
    export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=user.useConfigOnly GIT_CONFIG_VALUE_0=true
    git clone --quiet "$upstream" "$scratch/stage"
    tree=$(GRANDLEON_UPSTREAM_PATCH_ROOT=$patch_root "$tool" stage example "$scratch/stage")
    test "$tree" = "$expected_tree"
    test "$(git -C "$scratch/stage" rev-parse HEAD)" = "$base"
    test "$(cat "$scratch/stage/value.txt")" = "$expected"
    git -C "$scratch/stage" diff --quiet
    GRANDLEON_UPSTREAM_PATCH_ROOT=$patch_root "$tool" check example "$upstream" >/dev/null
)

git clone --quiet "$upstream" "$scratch/refused"
last_patch=$engine_dir/$(tail -n 1 "$engine_dir/series")
cp "$last_patch" "$scratch/valid.patch"
sed 's/^ first$/ wrong-context/' "$scratch/valid.patch" >"$last_patch"
if GRANDLEON_UPSTREAM_PATCH_ROOT=$patch_root "$tool" stage example "$scratch/refused" >/dev/null 2>&1; then
    printf '%s\n' 'stage accepted a patch series with a mismatched prerequisite' >&2
    exit 1
fi
test -z "$(git -C "$scratch/refused" status --porcelain)"
test "$(git -C "$scratch/refused" rev-parse HEAD)" = "$base"
mv "$scratch/valid.patch" "$last_patch"

GRANDLEON_UPSTREAM_PATCH_ROOT=$patch_root "$tool" export example "$topic" "$scratch/export" >/dev/null
test "$(sed -e '/^[[:space:]]*$/d' "$scratch/export/series" | wc -l)" -eq 2
grep -q "UPSTREAM_BASE_REVISION=$base" "$scratch/export/export-metadata.env"
grep -q 'PATCH_COUNT=2' "$scratch/export/export-metadata.env"

cutover_root=$scratch/cutover-root
mkdir -p "$cutover_root/new-engine" "$cutover_root/exports"
printf 'new renderer only\n' >"$cutover_root/exports/build.sh"
printf 'header GRANDLEON_RENDERER=example trailer\n' >"$scratch/game.bin"
printf 'engine\texample\nrequired-path\tnew-engine\nforbidden-path\tlegacy-engine\nforbidden-text\texports\told_renderer|legacy_renderer\nartifact-text\tGRANDLEON_RENDERER=example\n' \
    >"$scratch/cutover.tsv"
"$script_dir/../cutover-audit.sh" \
    "$scratch/cutover.tsv" "$cutover_root" "$scratch/game.bin" >/dev/null
mkdir "$cutover_root/legacy-engine"
if "$script_dir/../cutover-audit.sh" \
    "$scratch/cutover.tsv" "$cutover_root" "$scratch/game.bin" >/dev/null 2>&1; then
    printf '%s\n' 'cutover audit accepted a legacy renderer path' >&2
    exit 1
fi

printf '%s\n' 'upstream patch workflow tests passed'
