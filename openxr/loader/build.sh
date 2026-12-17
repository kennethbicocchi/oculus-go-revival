#!/bin/bash
# Patch and build a pinned, local copy of the loader. Never modify the upstream APK.
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$JAVA_HOME/bin:$PATH"
mkdir -p build

fetch() {
    local path=$1 url=$2 digest=$3
    if [[ ! -f "$path" ]]; then
        curl -fsSL --retry 3 "$url" -o "$path.part"
        mv "$path.part" "$path"
    fi
    printf '%s  %s\n' "$digest" "$path" | shasum -a 256 -c -
}
fetch build/sdk.tar.gz \
    https://codeload.github.com/KhronosGroup/OpenXR-SDK-Source/tar.gz/a9f14c416e383d05c142f5a2539a91fe3931b52a \
    4830598768eb67153be550aa153b41227d0e1e56efa46d30f98ada50f7a9bcbc
fetch build/official.apk \
    https://github.com/KhronosGroup/OpenXR-SDK-Source/releases/download/release-1.1.65/hello_xr-OpenGLES-release-1.1.65.apk \
    29ae01ef6a4fea41d67816f7051698f2694ab08ced4c16c02bdd978e62975962
fetch build/broker.apk \
    https://gitlab.freedesktop.org/monado/utilities/openxr-android-broker/-/package_files/1886/download \
    010e67bdd196ab156e0d4a689c9ba5a65b927526a5f1f57319548e64ff495330
"$BUILD_TOOLS/apksigner" verify build/broker.apk
"$BUILD_TOOLS/apksigner" verify build/official.apk

mkdir -p build/src
tar -xzf build/sdk.tar.gz --strip-components=1 -C build/src
(cd build/src && patch -f -p1 < ../../query-api25.patch)
cmake -G Ninja -S build/src -B build/cmake \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-25 -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_LOADER=ON -DDYNAMIC_LOADER=ON \
  -DBUILD_API_LAYERS=OFF -DBUILD_TESTS=OFF -DBUILD_CONFORMANCE_TESTS=OFF -DBUILD_SDK_TESTS=OFF
cmake --build build/cmake --target openxr_loader --parallel 5
abi=arm64-v8a
mkdir -p build/lib/$abi
unzip -p build/official.apk "lib/$abi/libhello_xr.so" > "build/lib/$abi/libhello_xr.so"
cp build/cmake/src/loader/libopenxr_loader.so "build/lib/$abi/"
"$BUILD_TOOLS/aapt2" link --manifest AndroidManifest.xml -I "$ANDROID_JAR" -o build/base.apk
(cd build && zip -q base.apk lib/arm64-v8a/{libhello_xr,libopenxr_loader}.so)
"$BUILD_TOOLS/zipalign" -f -p 4 build/base.apk build/aligned.apk
if [[ ! -e build/debug.keystore ]]; then
    keytool -genkeypair -keystore build/debug.keystore -alias hello -storepass android -keypass android \
        -keyalg RSA -keysize 2048 -validity 3650 -dname 'CN=Local Hello XR API 25 test'
fi
"$BUILD_TOOLS/apksigner" sign --ks build/debug.keystore --ks-pass pass:android --out build/hello-api25.apk build/aligned.apk
"$BUILD_TOOLS/apksigner" verify build/hello-api25.apk
for f in libhello_xr.so libopenxr_loader.so; do
    unzip -p build/hello-api25.apk "lib/$abi/$f" | cmp - "build/lib/$abi/$f"
done
printf '%s  %s\n' 1e414a3081381b4c3e6088f195a754079b457b52edcd5209a745daa1f0381ab0 \
    "build/lib/$abi/libhello_xr.so" | shasum -a 256 -c -
