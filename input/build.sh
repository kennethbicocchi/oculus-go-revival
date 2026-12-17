#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
flags=(-std=c11 -Wall -Wextra -Werror -O2)
if [[ ${1:-} == --test ]]; then
    "${CC:-cc}" "${flags[@]}" pad.c gamepad.c test.c -lm -lz -o build/test
    exec ./build/test
fi
case $(uname -s) in
    Darwin) host=darwin-x86_64 ;;
    Linux) host=linux-x86_64 ;;
    *) echo 'Use macOS or Linux to build padmouse.' >&2; exit 1 ;;
esac
ndk=${ANDROID_NDK_HOME:-../govr/toolchain/android-ndk-r28c}
cc="$ndk/toolchains/llvm/prebuilt/$host/bin/aarch64-linux-android25-clang"
"$cc" "${flags[@]}" -mcpu=kryo pad.c gamepad.c padmouse.c -lm -lz -o build/padmouse
