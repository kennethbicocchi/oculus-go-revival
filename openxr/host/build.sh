#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
: "${M119_SRC:?Path to the patched M119 source tree}"
: "${HYPERXR:?Set HYPERXR as for the direct demo}"
mkdir -p build/classes build/lib/arm64-v8a
cp ../loader/build/lib/arm64-v8a/libopenxr_loader.so build/lib/arm64-v8a/
activity="$M119_SRC/components/webxr/android/java/src/org/chromium/components/webxr/XrHostActivity.java"
grep -q 'Surface goXrSurface(' "$activity"
javac --release 8 -classpath "$ANDROID_JAR" -d build/classes FramePipe.java XrSessionCoordinator.java "$activity" \
    "$M119_SRC/build/android/java/src/org/chromium/build/annotations/UsedByReflection.java"
bt=$BUILD_TOOLS
"$bt/d8" --min-api 25 --lib "$ANDROID_JAR" --output build \
    build/classes/org/chromium/{components/webxr,build/annotations}/*.class
bin=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
"${bin[0]}/aarch64-linux-android25-clang++" -std=c++17 -O2 -mcpu=kryo -fPIC -shared -nostdlib++ \
    -fno-exceptions -fno-rtti -DPACIFIC_TEST_PACKED -DPACIFIC_JAVA_HOST \
    -I"$ANDROID_NDK_HOME/sources/android/native_app_glue" -I"$VRAPI_HOME/Include" -I"$HYPERXR/include" \
    ../test.cpp -Lbuild/lib/arm64-v8a -lopenxr_loader -lEGL -lGLESv3 -llog -landroid \
    -Wl,--no-undefined -o build/lib/arm64-v8a/libhostcheck.so
"$bt/aapt2" link -I "$ANDROID_JAR" --manifest AndroidManifest.xml -o build/base.apk
(cd build; zip -q base.apk classes.dex lib/arm64-v8a/*.so)
"$bt/zipalign" -f -p 4 build/base.apk build/aligned.apk
"$bt/apksigner" sign --ks ../loader/build/debug.keystore --ks-pass pass:android \
    --out build/hostcheck.apk build/aligned.apk
"$bt/apksigner" verify build/hostcheck.apk
