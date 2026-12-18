# Offscreen OpenGL ES 3 stereo checkerboard

Run this on a Go to compare the stock OpenGL ES path with the Vulkan
multiview checkerboard on the same headset. It uses a 1×1 EGL pbuffer
for the context. The benchmark itself draws into a separate two-layer
texture. It needs no root, vendor blobs, window, VrApi or system edits.

## Run

From this directory, set `ANDROID_NDK_HOME` to the Android NDK (tested
with r30) and `ANDROID_SERIAL` to the intended headset. The optional
host test uses a C++11 compiler to verify the image checker and hashes.

```sh
./build.sh --test
./build.sh
arch=aarch64
dir=/data/local/tmp/go-gles.$(python3 -c 'import secrets; print(secrets.token_hex(8))')
adb shell "umask 077 && mkdir '$dir'" &&
adb push "build/gles-checker-$arch" "$dir/test" &&
adb shell "chmod 700 '$dir/test' && '$dir/test'"
adb shell "rm '$dir/test' && rmdir '$dir'"
```

Use `arch=armv7a` for the 32-bit comparison. The API 25 binaries target
64-bit Kryo and 32-bit NEON respectively. Compare results within one ABI.
Expect zero mismatched pixels and these FNV-1a hashes in RGBA readback
order. The checker uses each API's native fragment and row coordinates,
so the different screen origins do not require a vertical flip.

```text
eye.0 fnv1a=f6e1ddc5 mismatches=0
eye.1 fnv1a=c7ceddc5 mismatches=0
stereo_readback=pass
```

Exit codes are 1 for EGL setup, 2 for missing multiview, 3 for a GL or
framebuffer error, 4 for shader compile or link failure, 5 for incorrect
readback, and 6 for a clock error. There is no sequential-eye fallback.

## What is timed

Each frame clears a 640×640×2 RGBA8 array, draws one oversized triangle
with [OVR_multiview2](https://registry.khronos.org/OpenGL/extensions/OVR/OVR_multiview2.txt)
and waits for completion with `glFinish`. Eye zero is red, eye one is
blue, and bit 5 of `x XOR y` selects the green component. Both layers
are opaque. No depth, MSAA, foveation, textures sampled or presentation
are involved. After six warmups the program measures 24 serialized
frames using `CLOCK_MONOTONIC`, including submission and the wait. It
reports mean, minimum, median, nearest-rank p95, maximum and total wall
time in milliseconds, plus both eyes' combined megapixels per second.

[OVR_multiview](https://registry.khronos.org/OpenGL/extensions/OVR/OVR_multiview.txt)
leaves timer query results undefined for a multiview framebuffer and
disallows direct pixel readback from it. After timing, the program
attaches one layer at a time to a second framebuffer, reads all pixels
and checks every channel. Timing is printed only on a successful check.

This is a small workload with a forced wait every frame. Vulkan can
resubmit recorded commands and waits for its queue, while GLES submits
a clear and draw on every iteration. CPU, driver, scheduling and GPU
costs all contribute. Repeat in alternating order under similar load,
temperature and power conditions. Do not infer headset refresh rate,
sustained VR frame rate or compositor compatibility from these numbers.
