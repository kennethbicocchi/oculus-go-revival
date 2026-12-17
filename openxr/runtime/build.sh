#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
: "${HYPERXR:?set to native/openxr-runtime from HyperXR f96071c}"
export PATH="$JAVA_HOME/bin:$PATH"
llvm=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
bt=$BUILD_TOOLS
# The adapter uses internal HyperXR session state. Detect source drift early.
printf '%s  %s\n' 000092268b35e00ea14bf16b469bf56f5e1f76b0bfa4615c9288a516baea315f \
    "$HYPERXR/src/runtime.cpp" | shasum -a 256 -c -
mkdir -p build
python3 hyperxr.py "$HYPERXR/src/runtime.cpp" build/runtime_go.cpp
for abi in arm64-v8a armeabi-v7a; do
    if [[ $abi == arm64-v8a ]]; then
        arch=aarch64-linux-android
        cpu=-mcpu=kryo
    else
        arch=armv7a-linux-androideabi
        cpu=-march=armv7-a
    fi
    vr="$VRAPI_HOME/Libs/Android/$abi/Release"
    out=build/lib/$abi
    mkdir -p "$out"
    "$llvm/${arch}25-clang++" -std=c++17 -O2 "$cpu" -fPIC -shared -nostdlib++ -fno-exceptions -fno-rtti \
        -fvisibility=hidden -I"$VRAPI_HOME/Include" -I"$HYPERXR/src" -I"$HYPERXR/include" \
        -DPACIFIC_VULKAN adapter.cpp vk.cpp ../pacific.cpp -L"$vr" -lvrapi -lEGL -lGLESv3 -llog -landroid -ldl \
        -Wl,--no-undefined -Wl,-rpath,'$ORIGIN' -Wl,-soname,libpacificxr.so \
        -Wl,--version-script,exports.map -o "$out/libpacificxr.so"
    "$llvm/llvm-readelf" -d --dyn-syms "$out/libpacificxr.so" > "build/$abi.elf"
    grep -F '[$ORIGIN]' "build/$abi.elf" >/dev/null
    grep -E 'GLOBAL +DEFAULT +[0-9]+ xrNegotiateLoaderRuntimeInterface$' "build/$abi.elf" >/dev/null
    cp "$vr/libvrapi.so" "$out/"
done
mkdir -p build/classes
javac --release 8 -cp "$ANDROID_JAR" -d build/classes RuntimeService.java
"$bt/d8" --min-api 25 --lib "$ANDROID_JAR" --output build build/classes/org/gorevival/openxr/RuntimeService.class
"$bt/aapt2" link -I "$ANDROID_JAR" --manifest AndroidManifest.xml -o build/base.apk
(cd build; zip -q base.apk classes.dex lib/{arm64-v8a,armeabi-v7a}/{libpacificxr,libvrapi}.so)
"$bt/zipalign" -f -p 4 build/base.apk build/aligned.apk
ks=build/debug.keystore
if [[ ! -f "$ks" ]]; then
    keytool -genkeypair -keystore "$ks" -alias pacific -storepass android -keypass android \
        -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=Pacific XR local debug"
fi
"$bt/apksigner" sign --ks "$ks" --ks-pass pass:android --out build/pacificxr.apk build/aligned.apk
"$bt/apksigner" verify build/pacificxr.apk
