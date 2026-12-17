#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tc=../toolchain
ndk=${ANDROID_NDK_HOME:-$tc/android-ndk-r28c}
sdk=${VRAPI_HOME:-$tc/ovr_sdk_mobile_1.35/VrApi}
bt=${BUILD_TOOLS:-$tc/build-tools/android-14}
jar=${ANDROID_JAR:-$tc/platforms/android-7.1.1/android.jar}
export JAVA_HOME=${JAVA_HOME:-$tc/jdk}
export PATH="$JAVA_HOME/bin:$PATH"
case "$(uname -s)" in
    Linux) host=linux-x86_64 ;;
    Darwin) host=darwin-x86_64 ;;
    *) echo "Use Linux or macOS" >&2; exit 1 ;;
esac
llvm="$ndk/toolchains/llvm/prebuilt/$host/bin"
glue="$ndk/sources/android/native_app_glue"
vr="$sdk/Libs/Android/arm64-v8a/Release"
out=../build/cinema
mkdir -p "$out" ../keystore
temp=$(mktemp -d "$out/work.XXXXXX")
trap 'rm -rf "$temp"' EXIT
lib="$temp/lib/arm64-v8a"
mkdir -p "$lib" "$temp/classes"
"$llvm/aarch64-linux-android25-clang" -mcpu=kryo -O2 -fPIC -c "$glue/android_native_app_glue.c" -o "$temp/glue.o"
"$llvm/aarch64-linux-android25-clang++" -mcpu=kryo -std=c++17 -O2 -Wall -fPIC -shared -static-libstdc++ \
    -I"$glue" -I"$sdk/Include" -I../src/client/jni cinema.cpp "$temp/glue.o" \
    -L"$vr" -lvrapi -lEGL -lGLESv3 -llog -landroid -Wl,--no-undefined -o "$lib/libcinema.so"
cp "$vr/libvrapi.so" "$lib/"
javac --release 8 -cp "$jar" -d "$temp/classes" CinemaActivity.java StereoLayout.java ../src/client/java/com/govr/client/PanelText.java
"$bt/d8" --min-api 25 --lib "$jar" --output "$temp" "$temp/classes/"*/*/*/*.class
"$bt/aapt2" link -I "$jar" --manifest AndroidManifest.xml -o "$temp/base.apk"
(cd "$temp"; zip -q base.apk classes.dex lib/arm64-v8a/*.so)
"$bt/zipalign" -f -p 4 "$temp/base.apk" "$temp/aligned.apk"
ks=../keystore/cinema.keystore
if [[ ! -f "$ks" ]]; then
    keytool -genkeypair -keystore "$ks" -alias cinema -storepass android -keypass android \
        -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=Go Cinema debug"
fi
"$bt/apksigner" sign --ks "$ks" --ks-pass pass:android --out "$temp/cinema.apk" "$temp/aligned.apk"
"$bt/apksigner" verify "$temp/cinema.apk"
mv "$temp/cinema.apk" "$out/"
echo "Built govr/build/cinema/cinema.apk"
