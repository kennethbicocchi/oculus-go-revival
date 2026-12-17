#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
inc=("$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/sysroot/usr/include)
mkdir -p build
# Expose only Vulkan headers to the host compiler.
mkdir -p build/headers
for sub in vulkan vk_video; do
    ln -sfn "${inc[0]}/$sub" "build/headers/$sub"
done
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Ibuild/headers -pthread host-test.c -o build/host-test
build/host-test
