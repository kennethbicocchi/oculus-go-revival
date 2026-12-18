#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build
if [ "${1:-}" = --test ]; then
    "${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror test.cpp -o build/test
    exec ./build/test
fi
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to an Android NDK}"
set -- "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin
[ "$#" = 1 ] && [ -d "$1" ] || { echo 'NDK toolchain missing' >&2; exit 1; }
for arch in aarch64 armv7a; do
    case $arch in
        aarch64) target=aarch64-linux-android; cpu="-mcpu=kryo" ;;
        armv7a) target=armv7a-linux-androideabi; cpu="-mfpu=neon" ;;
    esac
    "$1/${target}25-clang++" -std=c++11 -O2 -Wall -Wextra -Werror "$cpu" \
        -fno-exceptions -fno-rtti -nostdlib++ benchmark.cpp -lEGL -lGLESv3 \
        -o "build/gles-checker-$arch"
done
