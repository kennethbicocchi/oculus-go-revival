#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for f in queue hardware; do
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -pthread "$@" "host-$f.c" -o "$tmp/test"
    "$tmp/test"
done
if [[ -n "${ANDROID_NDK_HOME:-}" ]]; then
    ./build.sh "$tmp/out"
    bin=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
    lib="$tmp/out/arm64-v8a/libgo_vk.so"
    "${bin[0]}/llvm-nm" -D --defined-only "$lib" | awk '{print $NF}' >"$tmp/exports"
    while read -r name; do grep -qx "$name" "$tmp/exports"; done <client.txt
    for name in go_marlin_get go_marlin_image go_marlin_destroy; do
        grep -qx "$name" "$tmp/exports"
    done
    "${bin[0]}/llvm-readelf" -d "$lib" > "$tmp/deps"
    if grep -Fq '[libvulkan.so]' "$tmp/deps"; then exit 1; fi
    echo "Private ARM64 dispatch exports complete."
fi
