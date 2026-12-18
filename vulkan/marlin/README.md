# Pixel XL Vulkan HAL experiment on the Oculus Go

This is an offscreen diagnostic for the unlocked Go running Android 7.1.1.
It leaves the system Vulkan loader and the headset graphics stack untouched.
One shell process loads a small buffer bridge, then optionally opens a
separately supplied HAL by its absolute path. The bridge alone can be tested
without a Pixel driver.

On the tested Go, the direct driver reports **Vulkan 1.1.87** on both ABIs.
A real multiview draw produces correct images in both layers with
`loadOp=DONT_CARE`. Using `loadOp=CLEAR` left one eye black. The tests
below include a workaround and a separate reproduction of the failure.

## Identify the candidate

The last [Google Pixel XL driver release](https://developers.google.com/android/drivers#marlinqp1a.191005.007.a3)
targets [Android 10 build QP1A.191005.007.A3](https://source.android.com/docs/setup/reference/build-numbers).
The reference files are `vendor/lib{,64}/hw/vulkan.msm8996.so` from a
[community extraction of that build](https://github.com/TheMuppets/proprietary_vendor_google/commit/b59c35d2d2462fe319272adf65113d1f5c370249).
Both Git blob IDs match the [earlier Android 10 extraction](https://github.com/TheMuppets/proprietary_vendor_google/commit/f2794f01e99dde11d8f746fdbe849bc49af084cd).

| ABI | Git blob | SHA-256 |
| --- | --- | --- |
| ARM | `7a9fef1164bfdab961eec7d2e954ff987a839710` | `8062d079e3d7a76ec08c0784cbc7a8eeb2ee8730f660f07a8fc2af1699a173cd` |
| ARM64 | `777d6e95e5eb4019680eeac500adbf1995bc68b1` | `f6458b294b40e0d60cb89b831207969896e7082d074b357b9705543526997075` |

Embedded Qualcomm build strings date the Pixel HAL (`4a00b69`, `I4e7e888065`,
`EV031.26.06.00`) to April 9, 2019 and the Go HAL (`b8c103d`, `I8a36212832`,
`EV031.26.12.00`) to May 17, 2019. The Go build is newer by this measure.
Check Vulkan support through the driver at runtime.

A digest checks identity with the reference. It cannot establish authenticity,
safety or permission to run proprietary code. Google's driver downloads have
device-specific terms. No vendor binaries are included or downloaded here.
Only use trusted files you have permission to use on the test hardware.
Even an unprivileged driver can access the GPU and crash the device.

## Build and check the bridge

Use Python 3, a C compiler and an Android NDK. Set `ANDROID_NDK_HOME`.
The build targets API 25 for ARMv7 and AArch64, uses `-mcpu=kryo`
for AArch64, and converts two small GLSL shaders to validated SPIR-V 1.3. On our Intel Mac, NDK r30 shader tools crashed even
on a trivial vertex shader. We built C with NDK r30 and set
`SHADER_TOOLS` to the `shader-tools/darwin-x86_64` directory of NDK r27d
for `glslc` and `spirv-val`. By default both come from `ANDROID_NDK_HOME`.

From the repository root use a private temporary directory outside the checkout.

```sh
work=$(mktemp -d)
vulkan/marlin/host-tests.sh
vulkan/marlin/test-view.sh
vulkan/marlin/build.sh "$work/bin"
```

The host fixtures check buffer lifetimes, concurrent references, stride,
private handle layouts, pixel verification and [ViewIndex rewriting](VIEW.md). Intentional rejection cases
print unsupported buffers and pixel mismatch diagnostics. The timing fixture
uses synthetic inputs.

For a real gralloc check, use `ANDROID_SERIAL` to select one Go. Run the
following in a shell with error checking enabled. Repeat with `arch=armv7a`
after cleanup.

```sh
set -eu
arch=aarch64
adb unroot
adb wait-for-device
test "$(adb shell getprop ro.product.device | tr -d '\r')" = pacific
test "$(adb shell id -u | tr -d '\r')" = 2000
dir=/data/local/tmp/go-vk.$(python3 -c 'import secrets; print(secrets.token_hex(10))')
adb shell "umask 077 && mkdir '$dir'"
printf '%s\n' "$dir"
adb push "$work/bin/$arch/test" "$work/bin/$arch/libnativewindow.so" "$dir/"
adb shell "chmod 700 '$dir/test' && '$dir/test' '$dir' check"
```

Expect `gralloc.rgba8.allocate_ref_release=0`. Stop on any error. The bridge
opens [gralloc 0.1](https://android.googlesource.com/platform/hardware/libhardware/+/android-7.1.1_r1/include/hardware/gralloc.h#326)
on `gpu0` and uses its native handle and stride. The check allocates a 64×64
RGBA8 texture/render target, retains it, verifies it survives one release,
then frees it on final release. Only one layer, RGB(A) formats 1–4, dimensions
up to 4096 and GPU texture/render usage bits are accepted. Foreign buffers
terminate the test. There is no support for shared GraphicBuffers, window
surfaces, fences or Binder. The bridge also implements the
[Nougat inline trace end](https://android.googlesource.com/platform/system/core/+/android-7.1.1_r1/include/cutils/trace.h#189)
using the existing trace descriptor.

## Optional private driver test

First screen **both** trusted, separately authorized files offline with
Python 3 and the extracted stock Go system tree. Omit `--stage` to inspect
only. Staging requires a new directory and writes only local files.

```sh
python3 -B vulkan/marlin/screen.py /path/to/go/system "$work/bin" \
    /path/to/arm/vulkan.msm8996.so /path/to/arm64/vulkan.msm8996.so \
    --stage "$work/private"
```

Stock lacks `libnativewindow.so`. The bridge supplies five versioned
`AHardwareBuffer_*` functions plus `atrace_end_body`. One warning remains
for `__android_log_print@LIBLOG`. Stock liblog exports the unversioned symbol.
[Nougat's linker](https://android.googlesource.com/platform/bionic/+/android-7.1.1_r1/linker/linker.cpp#795)
can accept a global definition when the version is absent. The static scan
cannot check actual linker scope, kernel compatibility or memory layout.

The Pixel HAL looks up the [gralloc1 private perform function](https://android.googlesource.com/platform/hardware/qcom/display/+/android-10.0.0_r17/msm8996/libgralloc1/gr_priv_handle.h)
at initialization. Opening the Go gralloc0 module as gralloc1 led to
`VkResult -1` at instance version query and creation. The probe executable
exports `hw_get_module` for this process only. [adapter.c](adapter.c)
recognizes requests for `gralloc` from `marlin.so` and provides the private
function lookup. Only simple stride queries delegate to the existing
[Go gralloc0 operation](https://android.googlesource.com/platform/hardware/qcom/display/+/android-7.1.2_r33/msm8996/libgralloc/mapper.cpp).
Other private operations return unsupported. Other callers use the system
module. The probe keeps stock libgsl, libadreno_utils and libllvm-glnext.

Only after the bridge check passes and the inputs meet the conditions above,
use the same private device directory and ABI for the separate runs.

```sh
adb push "$work/private/$arch/marlin.so" "$dir/"
adb shell "'$dir/test' '$dir' v10"
adb shell "'$dir/test' '$dir' v11"
```

`v10` requests Vulkan 1.0 and runs the repository probe. `v11` requests 1.1
and also checks the GPU API version, core features2/properties2 calls,
multiview feature and view count. Missing core queries or an API below 1.1
fail this second run. The render-pass check follows the separate KHR path.
Neither query mode submits GPU work. On the tested Go both ABIs reported
Vulkan 1.1.87, Adreno 530, driver `0x80180000`, up to six multiview views,
and successful two-view render-pass creation. `VK_EXT_fragment_density_map`
was absent. Nougat logged an unsupported `DT_FLAGS_1` flag but loaded the
test program.

## Verify two rendered layers

Run these independent modes after the instance checks. Each renders a
640×640×2 RGBA8 image. The left eye is red and the right eye blue, with
32-pixel green checkerboard squares. The CPU checks all four channels of
every pixel in both layers after the final frame.

```sh
for mode in draw explicit border pair rewrite; do
    adb shell "timeout 30 '$dir/test' '$dir' $mode"
done
```

| Mode | Draw and clear behavior |
| --- | --- |
| `draw` | Native multiview. Discard old contents with `DONT_CARE` and draw a full-screen triangle with view mask 3. |
| `explicit` | Use the same multiview pass, then call `vkCmdClearAttachments` before the triangle. |
| `border` | Use the explicit clear, then inset the scissor by 17 pixels on every side. Both layers must retain the magenta border. |
| `pair` | Use two ordinary passes over separate 2D views of the array. The mono vertex shader selects its eye via `gl_InstanceIndex` and the draw's `firstInstance`. |
| `rewrite` | Specialize the original multiview vertex SPIR-V for [each eye](VIEW.md). Use two ordinary passes with different pipelines and identical draw arguments. |

The expected full-screen hashes are `f6e1ddc5` for layer 0 and `c7ceddc5`
for layer 1. The border case expects `bc2c4511` and `271bf781` respectively.
A successful run prints zero mismatches on each line. All five modes
passed these checks on the tested Go in both ARMv7 and AArch64. The
`rewrite` run generated two 960-byte vertex modules per ABI.

### Reproduce the clear failure

The following diagnostic intentionally exercises a failing path. Run it
separately so its nonzero exit status leaves other checks unaffected.

```sh
if adb shell "timeout 30 '$dir/test' '$dir' clear"; then
    echo 'Both eyes passed with loadOp=CLEAR'
else
    echo 'Check the output for the exact failure below'
fi
```

This mode changes the native multiview color attachment to
`VK_ATTACHMENT_LOAD_OP_CLEAR`. On this Go **all 409,600 pixels of layer
0 remained at the black clear color** on both ABIs. Layer 1 matched.

```text
eye.0 fnv1a=16269dc5 mismatches=409600
eye.1 fnv1a=c7ceddc5 mismatches=0
```

Separate reverse-order layer copies, explicit KHR enablement, removing the
correlation hint and using `gl_ViewIndex` in the fragment shader did not fix
this failure on ARM64. Changing the clear color changed the first layer to
that color. Switching to `DONT_CARE` fixed the fully covered case. Use the
explicit in-pass clear if any pixels must preserve a defined background.
These results concern one color attachment and one subpass.

### Exercise the optional workaround layer

Build the [Go multiview layer](../layer/) and stage the matching-ABI
`libVkLayer_go_mv.so` in the same private directory. [chain.h](chain.h) supplies v1 Vulkan layer instance
and device links for this test process. Device commands use the layer's
`vkGetDeviceProcAddr`. These modes request a real attachment load clear.
The application issues no explicit clear in either mode.

```sh
adb push "vulkan/layer/build/$arch/libVkLayer_go_mv.so" "$dir/"
adb shell "timeout 30 '$dir/test' '$dir' layer-clear"
adb shell "timeout 30 '$dir/test' '$dir' layer-border"
```

Both layer modes passed on ARMv7 and AArch64 with zero mismatches.
`layer-clear` recovered all 409,600 previously black left-eye pixels.
`layer-border` matched both expected border hashes, including all untouched
pixels in the 17-pixel band. Both reported the following dispatch checks.

```text
layer.interface=1 instance_link_consumed=1
layer.device_link_consumed=1 render_pass_hook=1 begin_hook=1
```

There is no system-wide layer registration or Vulkan loader configuration.

### Read timings

Successful modes report wall time for a prerecorded command buffer submitted
once per frame and waited to completion with `vkQueueWaitIdle`. Six warm-up
frames precede 24 measured frames. The median averages samples 12 and 13,
and p95 uses the nearest rank. Throughput counts both full layers, including
the border when present. Readback and verification are outside the timed loop. CPU and synchronization costs are included. These numbers cannot
predict headset frame rate, GPU-only time or sustained thermal performance.

See [SHARING.md](SHARING.md) for separate `share` and `share-large` tests
of a single gralloc allocation used by Vulkan and stock GLES. All these
experiments bypass the system Vulkan loader. They do not establish ordinary
app access, foveation, presentation, tracking or compositor compatibility.
Never install these test libraries globally.

## Clean up

Remove only the files created for this ABI. If the shell
stopped on an error, use the exact directory printed above for cleanup.

```sh
adb shell "rm -f '$dir/test' '$dir/libnativewindow.so' '$dir/marlin.so' '$dir/libVkLayer_go_mv.so' && rmdir '$dir'"
```
