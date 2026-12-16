#!/usr/bin/env bash
# Builds a debug APK from only the checked-in sources. No Gradle or network.
set -euo pipefail
cd "$(dirname "$0")"
if [[ -n "${JAVA_HOME:-}" ]]; then export PATH="$JAVA_HOME/bin:$PATH"; fi
jar="${ANDROID_JAR:-${ANDROID_HOME:-}/platforms/android-25/android.jar}"
tools="${BUILD_TOOLS:-${ANDROID_HOME:-}/build-tools/34.0.0}"
if [[ ! -f "$jar" || ! -x "$tools/d8" ]]; then
    echo "Set ANDROID_HOME, or ANDROID_JAR and BUILD_TOOLS (see browser/README.md)." >&2
    exit 1
fi

mkdir -p build
temp=$(mktemp -d build/tmp.XXXXXX)
trap 'rm -rf "$temp"' EXIT
mkdir "$temp/classes" "$temp/assets"
cp probe/{app.js,controls.js,renderer.js,index.html} "$temp/assets/"
javac --release 8 -cp "$jar" -d "$temp/classes" android/*.java
"$tools/d8" --min-api 25 --lib "$jar" --output "$temp" "$temp"/classes/org/oculusgorevival/webxr/*.class
"$tools/aapt2" link -o "$temp/base.apk" -I "$jar" --manifest android/AndroidManifest.xml -A "$temp/assets"
zip -q -j "$temp/base.apk" "$temp/classes.dex"
"$tools/zipalign" -f 4 "$temp/base.apk" "$temp/aligned.apk"

key=build/debug.keystore
if [[ ! -e "$key" ]]; then
    keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias debug \
        -keyalg RSA -keysize 2048 -validity 3650 -dname 'CN=Go WebXR debug'
fi
"$tools/apksigner" sign --ks "$key" --ks-pass pass:android --out "$temp/signed.apk" "$temp/aligned.apk"
"$tools/apksigner" verify "$temp/signed.apk"
mv "$temp/signed.apk" build/go-webxr.apk
echo "Built browser/build/go-webxr.apk"
