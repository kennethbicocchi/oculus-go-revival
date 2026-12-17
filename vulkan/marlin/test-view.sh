#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
tools=${SHADER_TOOLS:-}
if test -z "$tools"; then
    set -- "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME or SHADER_TOOLS}"/shader-tools/*
    test "$#" -eq 1
    tools=$1
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror "$here/host-view.c" -o "$tmp/check"
for version in 1.0 1.1; do
    for shader in "${CHECKER_VERT:-$here/stereo.vert}" "$here/view.frag"; do
        for opt in -O0 -O; do
            base="$tmp/$(basename "$shader")-$version-$opt"
            "$tools/glslc" --target-env=vulkan$version "$opt" "$shader" -o "$base.spv"
            "$tools/spirv-val" --target-env vulkan$version "$base.spv"
            "$tmp/check" "$base.spv" "$base.0.spv" "$base.1.spv"
            "$tools/spirv-val" --target-env vulkan$version "$base.0.spv"
            "$tools/spirv-val" --target-env vulkan$version "$base.1.spv"
        done
    done
done
