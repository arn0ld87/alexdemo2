#!/bin/sh
set -eu
app="${APP:-build/alexdemo-debug}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
expect() {
    want=$1
    shift
    result=0
    "$@" >"$tmp/stdout" 2>"$tmp/stderr" || result=$?
    if [ "$result" != "$want" ]; then
        echo "exit $result, expected $want for $*" >&2
        cat "$tmp/stderr" >&2
        exit 1
    fi
}
for t in NaN -inf Inf -1 1e300 62.5; do expect 2 "$app" --from "$t" --hidden --mute; done
for size in "0 100" "-5 100" "99999 99999" "abc 100" "3.5 100"; do
    # shellcheck disable=SC2086
    expect 2 "$app" --size $size --bench 1
done
for t in -1 63 1:0:1 0:1:0 0:1:inf 0:1:1e-20; do expect 2 "$app" --bench "$t"; done
expect 2 "$app" --loop --from 2 --to 1
expect 2 "$app" --from 1 --to 1
expect 2 "$app" --from 0 --to 0.000001
expect 2 "$app" --raw 24 1 1
expect 2 "$app" --raw 24 2 1
expect 2 "$app" --raw 1e100 0 1
expect 2 "$app" --frames "$tmp/empty"
expect 2 "$app" --frames "$tmp/empty" 3 --from nan
test ! -e "$tmp/empty"
expect 1 env ALEX_AUDIO_FAULT=thread "$app" --wav "$tmp"
grep -q synchronous "$tmp/stderr"
echo "CLI: invalid sizes, ranges, job lists and WAV destinations rejected"

if [ "${1:-}" = render ]; then
    expect 0 "$app" --size 64 64 --frames "$tmp/one" 1
    test -s "$tmp/one/001.000.png"
    expect 1 "$app" --size 64 64 --frames "$tmp/stdout" 1
    mkdir "$tmp/one/002.000.png"
    expect 1 "$app" --size 64 64 --frames "$tmp/one" 2
    for step in weave depth front halo; do
        expect 1 env ALEX_VIDEO_FAULT="$step" "$app" --size 64 64 --frames "$tmp/fault" 3
    done
    expect 1 env ALEX_GPU_ERROR=1 "$app" --size 64 64 --frames "$tmp/fault" 3
    test ! -e "$tmp/fault/003.000.png"
    expect 0 "$app" --size 64 64 --raw 2 0 1
    test "$(wc -c < "$tmp/stdout")" -eq 32768
    result=0
    "$app" --size 64 64 --raw 2 0 1 >&- 2>"$tmp/stderr" || result=$?
    test "$result" = 1
    grep -q RAW "$tmp/stderr"
    echo "Metal: injected allocation, GPU, PNG and RAW errors detected"
fi
if [ "${1:-}" = live ]; then
    for step in device format start; do
        expect 1 env ALEX_AUDIO_FAULT="$step" "$app" --hidden --mute --to .2
        grep -q 'running silent' "$tmp/stderr"
    done
    expect 1 env ALEX_NO_DRAWABLE=1 "$app" --hidden --mute --to 4
    grep -q 'no drawable for' "$tmp/stderr"
    expect 0 env ALEX_ESCAPE=1 "$app" --loop --hidden --mute --from 20 --to 21
    expect 1 "$app" --hidden --mute --to .2 --log "$tmp"
    echo "Live: silent fallback, startup, drawable timeout, Escape and log failures"
fi
