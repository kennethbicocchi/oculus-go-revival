#!/bin/bash
# Repackage the upstream Vulkan client with the API 25 loader. The optional
# private build includes separately sourced libraries. Never redistribute it.
set -euo pipefail
cd "$(dirname "$0")"
variant=${1:-stock}
case "$variant" in
    stock|pixel) ;;
    *) echo "usage: $0 stock|pixel" >&2; exit 2;;
esac
apk=build/official-vulkan.apk
if [[ ! -f "$apk" ]];then
    curl -fLSs --retry 2 https://github.com/KhronosGroup/OpenXR-SDK-Source/releases/download/release-1.1.65/hello_xr-Vulkan-release-1.1.65.apk -o "$apk"
fi
printf '%s  %s\n' 80eaa7105fdefda2936fc74622ac91fec7cf60a9940090b6bb58d92e0a73c2ab "$apk" | shasum -a 256 -c -
bt=$BUILD_TOOLS
"$bt/apksigner" verify "$apk"
dir=$(mktemp -d build/client.XXXXXXXX)
trap 'rm -rf "$dir"' EXIT
abi=lib/arm64-v8a
mkdir -p "$dir/$abi"
cp "build/$abi/libopenxr_loader.so" "$dir/$abi/"
unzip -p "$apk" "$abi/libhello_xr.so" > "$dir/$abi/libhello_xr.so"
printf '%s  %s\n' 3d57463cc62cdc4c20394c5ea59ab85dae74b974763fad98094b826c80fb30ee "$dir/$abi/libhello_xr.so" | shasum -a 256 -c -
if [[ "$variant" == pixel ]];then
    : "${MARLIN_LIBS:?supply the private ARM64 app library directory}"
    for name in adreno_utils c++ cutils go_vk gsl llvm-glnext marlin marlinhw nativewindow sync;do
        cp "$MARLIN_LIBS/lib$name.so" "$dir/$abi/"
    done
    # This exact ELF has one occurrence, the DT_NEEDED string. Leave code,
    # SPIR-V, and all section offsets intact. Only the app sees the new driver.
    python3 - "$dir/$abi/libhello_xr.so" <<'PY'
from pathlib import Path
import sys
f = Path(sys.argv[1])
data = f.read_bytes()
old, new = b'libvulkan.so\0', b'libgo_vk.so\0\0'
if data.count(old) != 1 or len(old) != len(new):
    raise SystemExit("Unsupported Vulkan client")
f.write_bytes(data.replace(old, new))
PY
fi
sed -e "s/hello_xr.api25/hello_xr.$variant/g" -e "s/Hello XR (API 25 loader)/Hello XR (VK $variant)/" AndroidManifest.xml >"$dir/AndroidManifest.xml"
"$bt/aapt2" link -I "$ANDROID_JAR" --manifest "$dir/AndroidManifest.xml" -o "$dir/base.apk"
(cd "$dir"; zip -q base.apk "$abi"/*.so)
"$bt/zipalign" -f -p 4 "$dir/base.apk" "$dir/aligned.apk"
out="build/hello-$variant.apk"
"$bt/apksigner" sign --ks build/debug.keystore --ks-pass pass:android --out "$out" "$dir/aligned.apk"
"$bt/apksigner" verify "$out"
unzip -p "$out" "$abi/libhello_xr.so" | cmp - "$dir/$abi/libhello_xr.so"
