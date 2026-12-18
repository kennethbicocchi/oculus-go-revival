#!/bin/sh
# Build Android probes and test the same source against a host-only fake loader.
# Requires a host C compiler and Android NDK. Never calls adb or opens a real GPU.
set -eu
: "${ANDROID_NDK_HOME:?Point ANDROID_NDK_HOME to an Android NDK}"
ANDROID_NDK_HOME=$(cd "$ANDROID_NDK_HOME" && pwd)
export ANDROID_NDK_HOME
cd "$(dirname "$0")"
set -- "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/sysroot/usr/include
[ "$#" = 1 ] && [ -f "$1/vulkan/vulkan.h" ] || { echo 'Missing NDK Vulkan headers' >&2; exit 1; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
tmp=$(cd "$tmp" && pwd)
cp ../build.sh ../probe.c ../hal.h "$tmp"
sh "$tmp/build.sh"
test -s "$tmp/build/vk-aarch64" && test -s "$tmp/build/vk-armv7a" || exit 1

# Include just the Vulkan headers. Using the entire Android sysroot breaks
# host libc and dlfcn declarations.
ln -s "$1/vulkan" "$tmp/vulkan"
if [ -d "$1/vk_video" ]; then ln -s "$1/vk_video" "$tmp/vk_video"; fi
case "$(uname -s)" in
    Darwin) shared=-dynamiclib ;;
    Linux) shared=-shared ;;
    *) echo 'Use Linux or macOS' >&2; exit 1 ;;
esac
compile() { "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -I"$tmp" "$@"; }
compile "$shared" -fPIC mock.c -o "$tmp/libvulkan.so"
compile ../probe.c -ldl -o "$tmp/probe"

run() {
    scenario=$1
    expected=$2
    shift 2
    status=0
    PROBE_TEST="$scenario" LD_LIBRARY_PATH="$tmp" DYLD_LIBRARY_PATH="$tmp" \
        "$tmp/probe" "$@" >"$tmp/output" 2>&1 || status=$?
    if [ "$status" != "$expected" ]; then
        echo "$scenario: expected exit $expected, got $status" >&2
        cat "$tmp/output" >&2
        exit 1
    fi
}
expect() {
    if ! grep -Fq "$1" "$tmp/output"; then
        echo "$scenario: missing $1" >&2
        cat "$tmp/output" >&2
        exit 1
    fi
}
success() {
    run "$1" 0
    expect 'gpu=Mock GPU'
    expect "advertised.multiview=$2 advertised.density_map=$3"
    expect "$4"
    expect "render_pass.created=$5"
}
failure() {
    name=$1
    message=$2
    shift 2
    run "$name" 1 "$@"
    expect "$message"
    if grep -Fq 'render_pass.created=' "$tmp/output"; then exit 1; fi
}

success none 0 0 'feature.query=unavailable' single-view
success no-properties2 1 1 'feature.query=unavailable' single-view
expect 'instance.VK_KHR_get_physical_device_properties2=0'
success disabled 1 1 'feature.multiview=0 feature.fragmentDensityMap=0' single-view
success density-only 0 1 'feature.multiview=0 feature.fragmentDensityMap=1' single-view
success multiview-only 1 0 'feature.multiview=1 feature.fragmentDensityMap=0' two-view
success both 1 1 'feature.multiview=1 feature.fragmentDensityMap=1' two-view
expect 'instance.VK_KHR_get_physical_device_properties2=1'
failure no-gpu 'Expected one GPU'
failure no-graphics 'No graphics queue'
failure missing-symbol 'Missing vkGetPhysicalDeviceFeatures2KHR'
failure pass-error 'VkResult -3'
failure relative 'usage:' ./libvulkan.so
if [ "$(id -u)" = 0 ]; then
    failure root 'Run direct HAL tests as adb shell' "$tmp/libvulkan.so"
else
    run direct 0 "$tmp/libvulkan.so"
    expect 'gpu=Mock GPU'
    expect 'render_pass.created=two-view'
    failure open-error 'HAL failed to open vk0' "$tmp/libvulkan.so"
fi
echo 'ARMv7 and ARM64 builds, mock Vulkan capability checks and failure paths passed.'
