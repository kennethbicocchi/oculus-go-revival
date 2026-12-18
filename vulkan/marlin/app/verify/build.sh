#!/bin/bash
set -euo pipefail
test "$#" = 3 || { echo "usage: $0 NEW_DIR PIXEL_VULKAN_HAL EXTRACTED_GO_SYSTEM" >&2; exit 1; }
umask 077
here=$(cd "$(dirname "$0")" && pwd)
export PATH="$JAVA_HOME/bin:$BUILD_TOOLS:$PATH"
"$here/../build.sh" "$1" "$2" "$3"
cd "$1"
mkdir -p lib/arm64-v8a classes
cp arm64-v8a/*.so lib/arm64-v8a/
bins=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
"${bins[0]}/aarch64-linux-android25-clang" -fPIC -shared -std=c11 -O2 -mcpu=kryo -Wall -Wextra -Werror \
    -Wl,-z,defs,-soname,libcheck.so -I"$here/../../.." -I"$here/../.." "$here/verify.c" \
    -lEGL -lGLESv3 -llog -ldl -o lib/arm64-v8a/libcheck.so
javac --release 8 -cp "$ANDROID_JAR" -d classes "$here/Main.java"
d8 --lib "$ANDROID_JAR" --min-api 25 --output . classes/org/gorevival/marlin/*.class
aapt2 link -I "$ANDROID_JAR" --manifest "$here/AndroidManifest.xml" -o base.apk
zip -0 -q base.apk classes.dex lib/arm64-v8a/*.so
zipalign -fp 4 base.apk aligned.apk
keytool -genkeypair -keystore test.keystore -storepass android -keypass android \
    -alias test -keyalg RSA -keysize 2048 -validity 3650 -dname 'CN=Local test'
apksigner sign --ks test.keystore --ks-pass pass:android --out verify.apk aligned.apk
apksigner verify verify.apk
