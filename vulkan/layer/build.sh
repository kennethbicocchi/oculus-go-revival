#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
bins=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
for arch in aarch64 armv7a; do
    cpu=-mcpu=kryo
    target=aarch64-linux-android
    if [[ "$arch" == armv7a ]]; then
        cpu=-mfpu=neon
        target=armv7a-linux-androideabi
    fi
    mkdir -p "build/$arch"
    "${bins[0]}/${target}25-clang" "$cpu" -O2 -std=c11 -Wall -Wextra -Werror \
        -fPIC -shared -fvisibility=hidden -Wl,-Bsymbolic,-z,defs,-soname,libVkLayer_go_mv.so \
        layer.c -o "build/$arch/libVkLayer_go_mv.so"
done
