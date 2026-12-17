# Offscreen Vulkan to GLES sharing on the Go

These two modes exercise a single gralloc allocation in a disposable
Android 7.1.1 shell process. The Pixel XL Vulkan HAL imports its backing
memory and the stock Go GLES driver opens an EGLImage of the same
allocation. No surface, compositor, display driver or system library is
replaced.

Follow the [private driver test](README.md) first, including the build,
ABI selection, driver screening and shell setup. Before cleaning up that
temporary directory, run both modes with the matching test binary,
`libnativewindow.so` and `marlin.so`.

```sh
adb shell "'$dir/test' '$dir' share"
adb shell "'$dir/test' '$dir' share-large"
```

Each invocation must exit successfully, print `share.vulkan_to_gles=PASS`
and report zero mismatches for every pixel in all three checks.

| Mode | Visible RGBA8 extent | Allocated extent | Pixel checks per pass |
| --- | --- | --- | ---: |
| `share` | 64×64 | 64×64 | 4,096 |
| `share-large` | 1001×733 | 1280×736 | 733,733 |

On the tested Go, both ARMv7 and ARM64 returned Vulkan format 37
(`VK_FORMAT_R8G8B8A8_UNORM`) and reported zero mismatches on all three
passes of both modes. The large layout required a 1280-pixel stride.
The initial assumption of a 1024-pixel stride was rejected before import.

## What the checks establish

1. The bridge allocates one unprotected RGBA8 gralloc0 texture and render
   target with usage `0x300`. Android's
   [Nougat native window buffer](https://android.googlesource.com/platform/system/core/+/android-7.1.1_r1/include/system/window.h#89)
   for EGL retains the original allocation through a reference-counted
   wrapper. The bridge keeps ownership of both file descriptors.
2. [layout.h](layout.h) checks the private
   [msm8996 gralloc0](https://android.googlesource.com/platform/hardware/qcom/display/+/android-7.1.2_r33/msm8996/libgralloc/gralloc_priv.h#184)
   handle header, dimensions, flags, format, offsets and allocation size.
   It prepares a second [gralloc1 metadata layout](https://android.googlesource.com/platform/hardware/qcom/display/+/android-10.0.0_r17/msm8996/libgralloc1/gr_priv_handle.h#39)
   for the Pixel driver using the same file descriptors. Only these two
   observed layouts are enabled. The unadapted 64×64 test returned
   undefined Vulkan format and allocation size zero.
3. [share.h](share.h) queries
   `VK_ANDROID_external_memory_android_hardware_buffer`, imports dedicated
   image memory, and binds the stock GLES image to a framebuffer. A blue
   GL clear and readback check this path before Vulkan writes anything.
4. Vulkan acquires ownership from the foreign queue family, discards the
   previous color, writes the image, and releases ownership in GENERAL
   layout. The small test clears red, then green. The larger test uses a
   render pass with red and green regions split at x=500, then reverses
   them. A repeated color or bad row stride fails the comparison.
5. GLES reads the same framebuffer after each Vulkan submission.
   `glReadPixels` copies results to the CPU solely for verification.
   `glFinish` and `vkQueueWaitIdle` serialize the two APIs.

The application supplies no staging image or pixel copy between the APIs.
This demonstrates shared allocation across the drivers. It cannot rule
out internal copies or resolves, establish performance, validate fence
handoff, or demonstrate VR presentation. No Binder, arbitrary imported
handles, protected buffers, arrays or compressed formats are supported.
Use the host fixture to exercise the layout checks independently of a GPU.
Expected rejection cases print `unsupported_layout` or `unsupported_gralloc`.

```sh
cc -std=c11 -Wall -Wextra -Werror -pthread vulkan/marlin/host-layout.c -o "$work/host-layout"
"$work/host-layout"
```
