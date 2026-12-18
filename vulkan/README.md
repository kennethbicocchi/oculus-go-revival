# Comparing Vulkan drivers on Pacific

The Go needs working graphics in both ABIs. The stock browser uses ARMv7,
while GoVR uses ARM64. These tools check a local HAL against the stock shared
libraries, then test the public Vulkan loader or a specific HAL in **one
process**. They install no driver and change no persistent properties.

## What an app gains

The stock Go exposes Vulkan 1.0.87. A client that requires 1.1 can use
the Pixel XL driver inside its own process. The Go lacks buffer interfaces
the Pixel driver expects, so substituting the driver file alone fails.
The Pixel build date predates the Go binary. The gain is API coverage.
The measured headset submissions did not beat GLES. Use the opt-in
path only for applications that need its additional capabilities.

## Android 10 Pixel XL experiment

The [Marlin probe and bridge](marlin/README.md) run a separately supplied
Vulkan 1.1.87 driver on the Go in a single process. They test
[shared GLES buffers](marlin/SHARING.md), [two-pass SPIR-V specialization](marlin/VIEW.md)
and a [multiview clear workaround](layer/README.md). See the
[matched offscreen measurements](stereo/RESULTS.md) for results and limits.
The system compositor, display and sensor paths remain on the original stack.

The [private ARM64 app build](marlin/app/README.md) uses the same storage
in a normal API 25 activity. It supplies the Vulkan dispatch library and
shared image interface for the [OpenXR experiment](https://github.com/kennethbicocchi/oculus-go-revival/pull/6).
The test client can render directly into the gralloc allocations sampled
by VrApi. Follow the private build instructions to reproduce it locally.
No proprietary libraries are included here.

## Stock baseline

Meta's unlocked build `20480400000200000` for Android 7.1.1 ships both HALs
under `/system/vendor`. Both contain build string `b8c103d, I8a36212832`,
date `05/17/19`, and SONAME `vulkan.msm8998.so` despite their filenames.
A filename or a version string alone cannot settle compatibility.

| Path under vendor | SHA-256 |
|---|---|
| lib/hw/vulkan.msm8996.so | `9fd8a5d2899bc86a059b127559884615f1588ba8f2ba01a3a21a255fc00b1ac6` |
| lib64/hw/vulkan.msm8996.so | `a06e9551f798c8e62221800c2fd9c8a9a72f8b2c81c56930d803b715dc6d878f` |

The HALs depend on `libgsl.so`, `libadreno_utils.so` and `libllvm-glnext.so`,
among others. The binaries contain the strings `VK_KHR_multiview` and
`VK_EXT_fragment_density_map`. Only runtime queries can show what is
exposed on the Adreno 530. Both tested drivers advertised multiview.
Neither exposed a Vulkan fragment density map on this hardware.
[Mesa's documentation](https://docs.mesa3d.org/drivers/freedreno.html)
distinguishes Freedreno GL support from Turnip's Vulkan hardware support.
Turnip doesn't target A5xx.

### Measurements on one stock unlocked Go

All four paths below ran as the unprivileged ADB shell on build
`20480400000200000`, with SELinux enforcing. The stock Adreno 530 reported
device ID `0x5030004`, driver version `0x80189000` and Vulkan **1.0.87**.
The NDK r30 builds emitted a linker warning about `DT_FLAGS_1` and continued.

| Path | Properties2 | Multiview feature | Render pass | EXT fragment density map |
|---|---|---|---|---|
| ARMv7 loader | yes | true | two-view | absent |
| ARMv7 direct HAL | yes | true | two-view | absent |
| ARM64 loader | yes | true | two-view | absent |
| ARM64 direct HAL | yes | true | two-view | absent |

The density-map string in the file is a false lead on this device. The
[offscreen GLES test](gles/README.md) found a working alternative on both
ABIs. A single multiview draw with fixed QCOM texture foveation preserved
one-pixel bars at the center of both eyes while reducing detail in the
corners. Repeat that test alongside the Vulkan probes before changing
drivers. A replacement must also preserve existing GLES apps and tracking.

## Check files without loading them

Use a stock extracted system directory or pull the libraries from the Go.
Keep the files outside the checkout. The latter takes several hundred MB.

```sh
mkdir -p stock/system/vendor
for lib in lib lib64; do
    adb pull /system/$lib stock/system/
    adb pull /system/vendor/$lib stock/system/vendor/
done
python3 vulkan/check.py stock/system
python3 vulkan/check.py stock/system --arm /path/to/32-bit.so --arm64 /path/to/64-bit.so
```

Use Python 3.9+ and GNU readelf or llvm-readelf. You can also supply
`--readelf /path/to/ndk/toolchains/llvm/prebuilt/HOST/bin/llvm-readelf`.
The check expects the original system libraries. It rejects the wrong ABI,
a missing HMI export, missing or ambiguous dependencies and unmatched
strong symbols. Stock results were 12 dependencies per ABI and 598 distinct
strong imports on ARMv7, 579 on ARM64. This is a first filter. It does not
model linker namespaces, search order, runtime lookups, kernel ioctls or
structure layouts. Don't solve missing symbols by replacing shared system
libraries.

### Static comparisons with other devices

These are **offline comparisons** of pairs of `vulkan.msm8996.so` files
against the original Go system. Dates are embedded driver build dates.
Both ABIs had the same verdict for each pair. This import check does
not load the files. The separate Marlin tests above supply a compatibility
bridge before loading the Pixel driver.

| Reference tree | Date | First issue |
|---|---|---|
| [OnePlus 3](https://github.com/TheMuppets/proprietary_vendor_oneplus/tree/8b8001669f7597b794fc0d2ac42e0ba22b497fe0/oneplus3/proprietary/vendor) | 2017-01-10 | Passes the import check, older than stock, no multiview string |
| [OnePlus 3](https://github.com/TheMuppets/proprietary_vendor_oneplus/tree/95228cec82014769d7147d3b23f29753f98eee1c/oneplus3/proprietary/vendor) | 2017-09-18 | Missing `atrace_end_body` |
| [Pixel XL (marlin)](https://github.com/TheMuppets/proprietary_vendor_google_marlin/tree/1a4c79647a199313420d551b178ce4214361e96f/proprietary/vendor) | 2019-04-09 | Missing `libnativewindow.so` |
| [Daisy blobs packaged for LG msm8996](https://github.com/TheMuppets/proprietary_vendor_lge_msm8996-common/tree/a8e1553026265d1a2a58eee4fa77a7022ed522df/proprietary/system) | 2019-11-13 | Missing `libnativewindow.so` |

The Pixel and Daisy pairs import Android hardware buffer functions from
that missing library. The [LineageOS file list](https://github.com/LineageOS/android_device_lge_msm8996-common/blob/45e3845fa4a663ee2ad9548fc590876a864ed3df/proprietary-files.txt)
maps the latter pair from `vulkan.msm8953.so`. Matching the destination
filename does not establish GPU support. The OnePlus control needs the
Go's `libllvm-qgl.so`, so a partial library tree copied only from stock
Vulkan dependencies can give a false failure. None of these comparisons
establishes a usable upgrade.

## Run on the headset

Set `ANDROID_NDK_HOME` to the NDK root. The scripts build on Linux or macOS
with an API 25 target. The host test also needs a C compiler.

```sh
vulkan/test/run.sh    # builds both ABIs and exercises a mock driver
vulkan/build.sh
adb unroot
adb wait-for-device
adb shell id         # check for uid 2000 (shell)
adb push vulkan/build/vk-armv7a vulkan/build/vk-aarch64 /data/local/tmp/
adb shell 'chmod 755 /data/local/tmp/vk-armv7a /data/local/tmp/vk-aarch64'
adb shell /data/local/tmp/vk-armv7a
adb shell /data/local/tmp/vk-aarch64
adb shell /data/local/tmp/vk-armv7a /system/vendor/lib/hw/vulkan.msm8996.so
adb shell /data/local/tmp/vk-aarch64 /system/vendor/lib64/hw/vulkan.msm8996.so
```

Run the loader first, then the stock HAL directly. The direct path uses the
[Android 7.1.1 HAL ABI](https://android.googlesource.com/platform/frameworks/native/+/android-7.1.1_r1/vulkan/include/hardware/hwvulkan.h)
to open `vk0`. It can expose features unavailable through Android's loader.
Direct mode refuses root. The stock HAL must work this way before a
candidate comparison is meaningful.

Only test a trusted, appropriately licensed HAL with known provenance.
Loading it executes native code and can hang the GPU even without a flash.
Keep the headset off your face during the test. If static checks passed,
push each file under a new name in /data/local/tmp, pass the absolute path
to the matching probe and remove the files afterward. No driver libraries
are bundled. The candidate uses the existing dependencies.

## Reading the output

* The probe requests Vulkan 1.0 for the Nougat loader. Compare the reported
  GPU, driver, device API and all advertised extensions. A raw driver API
  version doesn't upgrade the [platform loader](https://source.android.com/docs/core/graphics/implement-vulkan).
* `feature.query=unavailable` means no applicable extension query was made.
  The probe requires `VK_KHR_get_physical_device_properties2` and a relevant
  device extension. When available it reads the multiview and fragment
  density map feature bits.
* `render_pass.created=two-view` means the driver accepted a graphics queue,
  logical device with multiview enabled and an attachment-free render pass
  with view mask 3. It doesn't draw or present frames. A fragment density
  map bit alone cannot demonstrate fixed foveation.

Before recommending any update, verify two-eye rendering and density maps
with real attachments, swapchain presentation and sustained frame times
in both ABIs. Test the stock browser and a VrApi app for prediction, head
tracking, recentering, compositor timing, black frames, video overlays and
sleep/wake. Compare against the original driver. Preserve the Go's tracker,
gralloc, hwcomposer and display panel stack. A passing probe cannot certify
these components or an OpenXR runtime.
