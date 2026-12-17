#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
: "${HYPERXR:?set to native/openxr-runtime from HyperXR f96071c}"
llvm=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin)
lib=build/lib/arm64-v8a
"$llvm/aarch64-linux-android25-clang" -std=c11 -Wall -Wextra -Werror -I"$HYPERXR/include" \
    extension-test.c -L"$lib" -lpacificxr -Wl,-rpath,'$ORIGIN' -o build/extension-test
if [[ ${1:-} == --build-only ]]; then exit 0; fi
dir=/data/local/tmp/goextensions.$$.$RANDOM
adb shell "mkdir $dir"
trap 'adb shell "rm -f $dir/extension-test $dir/libpacificxr.so $dir/libvrapi.so && rmdir $dir"' EXIT
adb push build/extension-test "$lib/libpacificxr.so" "$lib/libvrapi.so" "$dir/"
adb shell "cd $dir && chmod 700 extension-test && ./extension-test"
