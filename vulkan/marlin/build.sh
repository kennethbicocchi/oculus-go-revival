#!/bin/sh
set -eu
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME}"
here=$(cd "$(dirname "$0")" && pwd)
probe=${VULKAN_DIR:-"$here/.."}
out=${1:-"$here/build"}
test -r "$probe/probe.c"
mkdir -p "$out"
set -- "$ANDROID_NDK_HOME"/shader-tools/*
test "$#" -eq 1
tools=${SHADER_TOOLS:-"$1"}
for stage in vert frag; do
    "$tools/glslc" --target-env=vulkan1.1 -O "$here/stereo.$stage" -o "$out/$stage.spv"
    "$tools/spirv-val" --target-env vulkan1.1 "$out/$stage.spv"
done
"$tools/glslc" --target-env=vulkan1.1 -O -DDUAL_PASS "$here/stereo.vert" -o "$out/pair.spv"
"$tools/spirv-val" --target-env vulkan1.1 "$out/pair.spv"
python3 - "$out" <<'PY'
from pathlib import Path
import struct
import sys
out = Path(sys.argv[1])
with (out / "shaders.h").open("w") as f:
    for stage in ("vert", "frag", "pair"):
        words = struct.iter_unpack("<I", (out / (stage + ".spv")).read_bytes())
        print("static const uint32_t " + stage + "_spv[] = {", file=f)
        for (word,) in words:
            print(f"    0x{word:08x},", file=f)
        print("};", file=f)
PY
set -- "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin
test "$#" -eq 1
bin=$1
for arch in armv7a aarch64; do
    case "$arch" in
        armv7a) target=armv7a-linux-androideabi; set -- ;;
        aarch64) target=aarch64-linux-android; set -- -mcpu=kryo ;;
    esac
    cc="$bin/${target}25-clang"
    dir="$out/$arch"
    mkdir -p "$dir"
    "$cc" "$@" -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared "$here/bridge.c" \
        -Wl,-soname,libnativewindow.so -Wl,--version-script="$here/exports.map" \
        -Wl,-z,defs -ldl -o "$dir/libnativewindow.so"
    "$cc" "$@" -std=c11 -O2 -Wall -Wextra -Werror -I"$probe" -I"$out" "$here/test.c" \
        "$here/adapter.c" -Wl,--export-dynamic-symbol=hw_get_module -ldl -lEGL -lGLESv3 -o "$dir/test"
done
