#!/bin/bash
# Build for one ARM64 API 25 application. No ADB or image changes.
set -euo pipefail
if [[ $# != 1 && $# != 3 ]]; then
    echo "usage: $0 NEW_DIR [PIXEL_VULKAN_HAL EXTRACTED_GO_SYSTEM]" >&2
    exit 2
fi
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME}"
umask 077
mkdir "$1"
out=$(cd "$1" && pwd)
here=$(cd "$(dirname "$0")" && pwd)
o=$out/arm64-v8a
mkdir "$o"
bin=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
[[ ${#bin[@]} == 1 ]]
cc="${bin[0]}/aarch64-linux-android25-clang"
args=(-mcpu=kryo -fPIC -shared -Wall -Wextra -Werror -O2 -std=c11 -Wl,-z,defs)
python3 "$here/entries.py" "${bin[0]}/../sysroot/usr/include/vulkan/vulkan_core.h" > "$out/entry.c"
"$cc" "${args[@]}" -DGO_APP_BUFFER "$here/../bridge.c" -lmediandk -llog \
    -Wl,--version-script="$here/../exports.map",-soname,libnativewindow.so -o "$o/libnativewindow.so"
"$cc" "${args[@]}" "$here/hardware.c" -Wl,-soname,libmarlinhw.so -o "$o/libmarlinhw.so"
"$cc" "${args[@]}" -I"$out" "$here/driver.c" -Wl,-Bsymbolic,-soname,libgo_vk.so \
    -lEGL -llog -ldl -o "$o/libgo_vk.so"
if [[ $# == 3 ]];then
    python3 "$here/stage.py" "$2" "$3" "$o"
fi
