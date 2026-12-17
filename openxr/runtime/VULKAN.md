# OpenXR Vulkan on Oculus Go

The broker runtime can give an ARM64 `hello_xr` client Vulkan eye images
and present them through the stock Go compositor. There are two paths.

| Client dependency | Driver on the test Go | Stereo handoff |
| --- | --- | --- |
| `libvulkan.so` | System Vulkan 1.0.87 | Native VrApi Vulkan swapchains |
| `libgo_vk.so` | Private Pixel XL (Marlin) Vulkan 1.1.87 | Shared Android buffers sampled by VrApi GLES |

The second path is an experiment for a dedicated test APK. Keep the
driver and its dependencies private to that APK. The runtime contains
neither the Pixel driver nor a driver installer. The system GLES driver,
display stack and VrApi keep handling presentation and tracking.

## Run on a development headset

1. Follow the [broker and runtime guide](README.md) for the dependencies
   and API 25 loader. Run `openxr/runtime/build.sh` with Python 3 on the
   path, install the runtime APK and verify broker selection.
2. Use a Vulkan build of the Khronos 1.1.65 ARM64 sample with the same
   API 25 loader fix. The stock test package keeps the sample's Vulkan
   library unchanged. The Pixel test package changes its Vulkan dependency
   and adds the [Marlin client libraries](https://github.com/kennethbicocchi/oculus-go-revival/pull/4).
   A GLES-only APK cannot select Vulkan by changing a property.

From the repository root, build the API 25 loader and package the stock
Vulkan sample. Install the broker and runtime as described in the guide.

```sh
openxr/loader/build.sh
openxr/loader/vulkan.sh stock
adb install -r openxr/loader/build/hello-stock.apk
```

For the optional Pixel package, first build and stage the Marlin app
libraries. Set the path below to the resulting private ABI directory.

```sh
MARLIN_LIBS=/absolute/path/to/arm64-v8a openxr/loader/vulkan.sh pixel
adb install -r openxr/loader/build/hello-pixel.apk
```

Choose one installed package. Start a fresh process after changing
either property. Keep the proximity sensor active during the run.

```sh
pkg=org.gorevival.hello_xr.stock
# For the private driver, use pkg=org.gorevival.hello_xr.pixel
adb shell am force-stop "$pkg"
adb shell setprop debug.xr.graphicsPlugin Vulkan2
adb shell setprop debug.go.hz 60
adb shell am start -W -n "$pkg/android.app.NativeActivity"
adb logcat -s OpenXR-Loader:I PacificXR:I GoMarlin:I GoPace:I VrApi:I hello_xr:V
```

Look for one of `native VrApi + system Vulkan` or
`client Marlin + shared EGL images`, the expected driver version,
two successful swapchain creations and `First stereo SubmitFrame2 accepted`.
The Pixel path logs a texture name and `GL=0` for each of six imports.
Check the cubes in both eyes against the GLES build. The Vulkan image's
top row should appear at the top of the view. Test pause and resume,
including whether the same process re-enters VR. A restart is a fresh run.

Use `Vulkan` for the older `XR_KHR_vulkan_enable` plugin and `Vulkan2`
for `XR_KHR_vulkan_enable2`. Repeat with `debug.go.hz` set to `72`.
Check the refresh request result and measured VrApi status. `GoPace`
records microseconds between successful stereo SubmitFrame2 returns
and reports a block of 60 intervals at a time. Display scanout and
input latency require separate measurement. Restore the original
property values after the test. If originally unset, use

```sh
adb shell am force-stop "$pkg"
adb shell 'setprop debug.xr.graphicsPlugin ""'
adb shell 'setprop debug.go.hz ""'
```

## Data flow

* The [adapter](adapter.cpp) advertises GLES and both Vulkan extensions.
  [hyperxr.py](hyperxr.py) extends the pinned build-local copy of HyperXR's
  extension table and binding checks. Each instance selects one graphics
  API before VrApi initialization. The [Vulkan entry points](vk_entries.h)
  implement extension queries and graphics device selection. For enable2,
  the runtime also combines application and runtime extension names before
  calling the client's Vulkan creation functions.
* With system Vulkan, [vk.cpp](vk.cpp) registers the instance, physical
  device and device using `vrapi_CreateSystemVulkan`. The app queue goes
  to VrApi at VR entry. Each image comes from
  `vrapi_GetTextureSwapChainBufferVulkan`. Released images transition
  to `VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL` for the compositor.
* When the process already has `libgo_vk.so` loaded, the runtime uses the
  [private client ABI](go_marlin.h). The client shim raises the Vulkan
  instance API to at least 1.1 and enables
  `VK_ANDROID_external_memory_android_hardware_buffer` and
  `VK_EXT_queue_family_foreign`. One gralloc allocation per image backs
  both a Vulkan image and an EGL image. The runtime binds the latter to
  a VrApi texture with `glEGLImageTargetTexture2DOES` in its own EGL
  context. Private Vulkan handles stay out of VrApi's system dispatch.
  There is no pixel transfer through the CPU or intervening application
  blit. The closed drivers' internal implementation remains unobserved.
* On [acquire and release](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/khr/khr_vulkan_enable.adoc),
  the runtime submits prerecorded image barriers on the graphics queue.
  The application receives an image in `COLOR_ATTACHMENT_OPTIMAL` and
  must return it in that layout on the same queue. Acquisition discards
  the old contents. In shared mode the barrier acquires ownership from
  `VK_QUEUE_FAMILY_FOREIGN_EXT` and releases back to it in `GENERAL`.
  A conservative `vkQueueWaitIdle` at frame end completes the writes
  before GLES samples either eye. This can limit performance on busier
  scenes. Both paths track submissions with per-image Vulkan fences for
  command reuse and teardown. These fences cover the app queue only.
* This test relies on VrApi's triple-buffered submission cadence. Use one
  acquisition, wait, render and release per eye per frame. Before destroying
  the last submitted textures the backend flushes a black frame or leaves
  VR. It drains Vulkan work before destroying the VrApi chain, then frees
  the imported aliases. Keep the client's device and instance alive until
  the OpenXR session is destroyed.
* [subrect.h](../subrect.h) flips the vertical projective coordinate for
  Vulkan before applying the eye rectangle. This keeps packed or cropped
  rectangle offsets in image coordinates. The flip leaves the original
  perspective denominator and depth conversion intact.

## Scope and tests

Use a single XR thread, a single graphics queue, one session and one
opaque stereo projection. This experiment uses independent, single-sample,
single-mip `VK_FORMAT_R8G8B8A8_UNORM` color images with color attachment
and sampled usage. The private allocator accepts **1024×1024** only.
The private path advertises this as the recommended and maximum extent.
It rejects other sizes before creating a VrApi chain.
Give the shared runtime a thread with
no current EGL context. Keep the dispatch libraries and their client paired.
The private shim exports a limited set of Vulkan functions for this sample.

There is no array multiview, depth swapchain, fixed foveation or OpenXR
conformance claim. Warnings about unavailable foveation resources on the
native Vulkan path can coexist with successful ordinary color submission.
The runtime has no explicit compositor release fence for arbitrary
patterns of swapchain reuse. The sample's simple frame sequence, app
queue completion and VrApi pacing are important assumptions.

Run the host projection tests and the optional ARM64 extension probe
after building the runtime.

```sh
openxr/build.sh --test
openxr/runtime/extension-test.sh
```

The probe pushes the test executable and the two locally built shared
libraries to a temporary directory on the connected Android device.
It checks negotiation, extension enumeration, malformed requests and
rejection of mixed GLES/Vulkan requests before starting VR. It then
removes those temporary files. Use `--build-only` to compile it offline.
