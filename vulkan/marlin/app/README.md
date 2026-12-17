# A private ARM64 Vulkan driver for the Go test client

This experiment brings the [Marlin shell tests](../README.md) into a
normal API 25 app process. The app loads a separately supplied, pinned
Pixel XL Vulkan HAL and local copies of the Go's matching dependencies.
It calls neither the system Vulkan loader nor a privileged graphics
service of its own. Go EGL and VrApi stay on the stock stack.

Use only with the test APK on a dedicated Go running the original
Android 7.1.1 graphics stack. The tests ran under an application UID
on a development headset. They do not establish SELinux compatibility
in enforcing mode or safety for other devices.

## Build privately

Use an Android NDK with API 25 headers, Python 3, Bash and a 64-bit host
C compiler. We used NDK r30, Clang and `-mcpu=kryo` on ARM64. Start at
the repository root.

```sh
work=$(mktemp -d)
export work
vulkan/marlin/app/host-tests.sh
vulkan/marlin/app/build.sh "$work/open"
```

The host tests exercise six live image lifetimes, error cleanup, fence
handoff, gralloc validation, the metadata query and all 55 entry points
imported by Khronos hello_xr 1.1.65. For a sanitizer run add
`-fsanitize=address,undefined` to the host test command.

For the private application build, set PIXEL_HAL to the authorized ARM64
[Pixel XL driver](../README.md#identify-the-candidate) and GO_SYSTEM to
the extracted stock Go `system` directory with `lib64` and `vendor/lib64`.
The output directory must be new. Keep it outside version control.

```sh
vulkan/marlin/app/build.sh "$work/private" "$PIXEL_HAL" "$GO_SYSTEM"
```

[stage.py](stage.py) checks SHA-256 for each input. Only in the private
copy of this exact HAL, its unique `libhardware.so` dependency becomes
`libmarlinhw.so`. Both names have the same length. The small [adapter](hardware.c)
satisfies the Qualcomm private gralloc function lookup and rejects
unsupported operations. All real allocations use the framework.

The resulting `$work/private/arm64-v8a` directory contains ten libraries.
Use them together in a dedicated APK with native library extraction
enabled. Leave the original files, system and vendor partitions alone.
Do not distribute the private build, its APK or proprietary inputs.

## Optional in-app pixel verification

Set ANDROID_JAR to the Android 25 SDK jar, JAVA_HOME to a JDK and
BUILD_TOOLS to the SDK build tools directory. This minimal activity
requests no permissions and targets SDK 25. It uses the same private
HAL and allocation path as the XR client. The verifier uses direct HAL
dispatch, independent of the broker and the client's forwarding table.
The build generates a local test key inside the output directory. Retain
the key to sign updates, or remove a previous test installation first.

```sh
vulkan/marlin/app/verify/build.sh "$work/proof" "$PIXEL_HAL" "$GO_SYSTEM"
adb install "$work/proof/verify.apk"
adb shell am start -W -n org.gorevival.marlin/.Main
adb logcat -s GoMarlin
# When finished
adb uninstall org.gorevival.marlin
```

The diagnostic showed Vulkan 1.1.87 and an RGBA8 allocation at 1024×1024
with 1280-pixel stride. The solid blue GLES control and two Vulkan writes with
different colors in the left and right halves, produced zero mismatches
out of 1,048,576 pixels per readback. Only this validation stage reads
pixels back to the CPU.

## Allocation and lifetime

* [queue.h](queue.h) acquires a fresh gralloc buffer through the API 24
  image-reader interface and Android 7.1.1's
  [native window ABI](https://android.googlesource.com/platform/system/core/+/android-7.1.1_r1/include/system/window.h).
  The [Nougat reader](https://android.googlesource.com/platform/frameworks/av/+/android-7.1.1_r1/media/ndk/NdkImageReader.cpp#42)
  rejects RGBA at construction. Its queue is initialized with a supported
  YUV format, then the producer requests RGBA8 **before the first dequeue**.
  No frame is ever queued to the YUV reader, acquired by a CPU consumer,
  locked or converted. Each swapchain image has a separate live queue.
* Only a fresh allocation with no pending fence is accepted. The producer
  requests usage 0x300 and this reader adds 0x3. The code checks window
  and buffer versions and the observed stride, size, flags and handle ABI.
  On failure it cancels any dequeued buffer with its fence and releases
  the queue. A mismatched private ABI can still crash an app.
* The stock EGL driver receives the original handle. For Vulkan,
  [layout.h](../layout.h) translates the metadata while retaining the same
  two file descriptors. The Vulkan image uses a dedicated imported
  allocation. The EGL image and Vulkan memory alias one allocation.
  There is no app-side upload, blit or staging buffer on this path.
  Driver-internal transfers and compositor sampling remain outside the test.
* [go_marlin.h](go_marlin.h) requires a live EGL display, matching private
  VkInstance and VkDevice, and exactly one single-sample 1024² RGBA8
  attachment per call. Client code must return ownership to the foreign
  queue family and synchronize access. Stop compositor use and release
  textures and Vulkan views before calling go_marlin_destroy. Destroy all
  imported images before device teardown. Only the final reference
  returns the original handle to its queue.

## Dispatch limits

[driver.c](driver.c) implements the narrow single-instance, single-device
surface of the ARM64 Khronos 1.1.65 Vulkan sample. Its forwarding exports
are generated from the local NDK and [client.txt](client.txt). The
test requests at least Vulkan 1.1 for AHB dependencies and ensures both
VK_ANDROID_external_memory_android_hardware_buffer and
VK_EXT_queue_family_foreign are enabled. The loader and image handles
belong to the same app process. Never mix private and stock Vk handles.
Use the OpenXR player's own package build to select the appropriate
dispatch library. General loader behavior, window-system presentation,
arbitrary formats, app layers, device loss and multi-device or concurrent
instance creation are outside this experiment.
