#!/usr/bin/env bash
# Build a local debug APK without Gradle. Reuse the GoVR tools when present.
set -euo pipefail
cd "$(dirname "$0")/.."
tc="$PWD/../govr/toolchain"
if [[ -z ${JAVA_HOME:-} && -d "$tc/jdk" ]]; then export JAVA_HOME="$tc/jdk"; fi
export PATH="${JAVA_HOME:+$JAVA_HOME/bin:}$PATH"
bt=${BUILD_TOOLS:-"$tc/build-tools/android-14"}
android=${ANDROID_JAR:-"$tc/platforms/android-7.1.1/android.jar"}
out="$PWD/build/check"
mkdir -p "$out"
work=$(mktemp -d "$out/tmp.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir "$work/classes"
javac --release 8 -cp "$android" -d "$work/classes" check/MainActivity.java
"$bt/d8" --min-api 25 --lib "$android" --output "$work" \
    "$work/classes/org/gorevival/inputcheck/"*.class
"$bt/aapt2" link -I "$android" --manifest check/AndroidManifest.xml -o "$work/base.apk"
jar uf "$work/base.apk" -C "$work" classes.dex
"$bt/zipalign" 4 "$work/base.apk" "$work/aligned.apk"
if [[ ! -f "$out/debug.keystore" ]]; then
    keytool -genkeypair -keystore "$out/debug.keystore" -storepass android -keypass android \
        -alias debug -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=Input Check debug"
fi
"$bt/apksigner" sign --ks "$out/debug.keystore" --ks-pass pass:android \
    --out "$out/InputCheck.apk" "$work/aligned.apk"
"$bt/apksigner" verify "$out/InputCheck.apk"
echo "$out/InputCheck.apk"
