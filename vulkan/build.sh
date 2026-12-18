#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${ANDROID_NDK_HOME:?Point ANDROID_NDK_HOME to an Android NDK}"
set -- "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin
[ "$#" = 1 ] && [ -d "$1" ] || { echo 'Cannot locate NDK toolchain' >&2; exit 1; }
mkdir -p build
for arch in aarch64 armv7a; do
    case $arch in
        aarch64) target=aarch64-linux-android ;;
        armv7a) target=armv7a-linux-androideabi ;;
    esac
    "$1/${target}25-clang" -std=c11 -O2 -Wall -Wextra -Werror probe.c -ldl -o "build/vk-$arch"
done
