#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
: "${HYPERXR:?set to native/openxr-runtime directory of HyperXR f96071c}"
export PATH="$JAVA_HOME/bin:$PATH"
ndk=$ANDROID_NDK_HOME
llvm=("$ndk"/toolchains/llvm/prebuilt/*/bin)
if [[ ! -x "$llvm/aarch64-linux-android25-clang" ]]; then
    echo "API 25 clang toolchain missing under $ndk" >&2
    exit 1
fi
glue="$ndk/sources/android/native_app_glue"
vr="$VRAPI_HOME/Libs/Android/arm64-v8a/Release"
bt=$BUILD_TOOLS
mkdir -p build/lib/arm64-v8a
"$llvm/aarch64-linux-android25-clang" -O2 -mcpu=kryo -fPIC -c "$glue/android_native_app_glue.c" -o build/glue.o
"$llvm/aarch64-linux-android25-clang++" -std=c++17 -O2 -mcpu=kryo -fPIC -shared -nostdlib++ -fno-exceptions -fno-rtti \
    -I"$glue" -I"$VRAPI_HOME/Include" -I"$HYPERXR/src" -I"$HYPERXR/include" \
    "$HYPERXR/src/runtime.cpp" test.cpp pacific.cpp build/glue.o \
    -L"$vr" -lvrapi -lEGL -lGLESv3 -llog -landroid -ldl -Wl,--no-undefined -o build/lib/arm64-v8a/libxrtest.so
cp "$vr/libvrapi.so" build/lib/arm64-v8a/
"$bt/aapt2" link -I "$ANDROID_JAR" --manifest AndroidManifest.xml -o build/base.apk
(cd build; zip -q base.apk lib/arm64-v8a/*.so)
"$bt/zipalign" -f -p 4 build/base.apk build/aligned.apk
ks=build/debug.keystore
if [[ ! -f "$ks" ]]; then
    keytool -genkeypair -keystore "$ks" -alias xrtest -storepass android -keypass android \
        -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=Go XR lab debug"
fi
"$bt/apksigner" sign --ks "$ks" --ks-pass pass:android --out build/xrtest.apk build/aligned.apk
"$bt/apksigner" verify build/xrtest.apk
