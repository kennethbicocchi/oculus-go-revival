# A stereo OpenXR experiment on the Go

For **Android runtime discovery**, follow the [broker and runtime guide](runtime/README.md).
It includes a [loader fix for Android 7.1](loader/README.md) and a test
using the upstream GLES `libhello_xr.so`. The official APK aborts with
its bundled loader on API 25. Use the separately signed test APK here.

The [Vulkan guide](runtime/VULKAN.md) covers the broker runtime's native
VrApi Vulkan swapchains and private Pixel XL driver experiment.
The [pacing comparison](pacing/README.md) includes a repeatable on-device
test, an offline report generator and 60 and 72 Hz measurements.

The optional [Java host test](host/) uses a patched Chromium 119
XrHostActivity, a SurfaceTexture producer and the Android XR broker.

## Direct demo

The standalone application below exercises the same tracking and stereo
backend without requiring an installed broker or runtime. It needs no
network permission or background service.

* [test.cpp](test.cpp) is a native OpenXR 1.0 client. It asks for
  `XR_KHR_android_create_instance` and `XR_KHR_opengl_es_enable`, enters
  a stereo session, locates views in LOCAL space and renders a grid and
  target to two separate RGBA8 swapchains.
* The [HyperXR runtime](https://github.com/mt-VR/HyperXR/tree/f96071c921aa3a7baa212721297f18f16db4bb24/native/openxr-runtime)
  handles API dispatch, session state, spaces, image ownership and frame
  calls. The client calls its in-process `hxGetInstanceProcAddr` directly.
  This bypasses the Android broker and loader.
* [pacific.cpp](pacific.cpp) implements the platform interface in place
  of HyperXR's phone implementation. The client passes its NativeActivity
  window and Java context to the backend. VrApi supplies orientation,
  eye parameters, texture handles, predicted display time and final
  presentation. The Go compositor applies lens correction once.

## Local build

The dependencies stay outside this checkout. Use [HyperXR](https://github.com/mt-VR/HyperXR/blob/f96071c921aa3a7baa212721297f18f16db4bb24/LICENSE)
and Oculus Mobile SDK 1.35.0 under their respective licenses. HyperXR is
GPLv3. VrApi is a separate proprietary SDK. Keep this experiment local.
This repository contains neither dependency nor a combined APK.

On macOS or Linux set absolute paths. The hardware test used JDK 17,
NDK r30, SDK Platform 25, Build Tools 34.0.0, Bash and zip. See the
[GoVR toolchain](../govr/scripts/setup-toolchain.sh) for the Mobile SDK.

```sh
export JAVA_HOME=/path/to/jdk
export ANDROID_NDK_HOME=/path/to/ndk
export ANDROID_JAR=/path/to/android-25/android.jar
export BUILD_TOOLS=/path/to/build-tools/34.0.0
export VRAPI_HOME=/path/to/ovr_sdk_mobile_1.35/VrApi

# From the revival repository root, using an empty sibling directory
git init ../go-hyperxr
git -C ../go-hyperxr remote add origin https://github.com/mt-VR/HyperXR.git
git -C ../go-hyperxr sparse-checkout set native/openxr-runtime
git -C ../go-hyperxr fetch --filter=blob:none --depth=1 origin f96071c921aa3a7baa212721297f18f16db4bb24
git -C ../go-hyperxr checkout --detach FETCH_HEAD
export HYPERXR="$PWD/../go-hyperxr/native/openxr-runtime"
openxr/build.sh
adb install -r openxr/build/xrtest.apk
adb shell am start -W -n org.gorevival.xrtest/android.app.NativeActivity
adb logcat -s PacificTest:I PacificXR:I
```

Keep the local signing key in the ignored build directory to update the
app. Use Back to exit and `adb uninstall org.gorevival.xrtest` to remove it.

### Optional packed stereo

A second build exercises the [double-wide layout used by Chromium 119](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/openxr/openxr_api_wrapper.cc#905).
It installs alongside the original demo. With the same environment, run

```sh
openxr/build.sh --test
openxr/build.sh --packed
adb install -r openxr/build/xrpacked.apk
adb shell am start -W -n org.gorevival.xrpacked/android.app.NativeActivity
adb logcat -s PacificTest:I PacificXR:I
```

The host test needs a C++17 compiler, HyperXR and VrApi headers. It
checks asymmetric fields of view, full-image identity for GLES, the
Vulkan Y flip, cropped, stacked and side-by-side projections, clipping
and invalid rectangle bounds.
The packed client acquires, renders and releases **one** swapchain image
per frame. Each eye specifies a different pixel rectangle. On a 2048×1024
texture, expect normalized rectangles `(0,0,0.5,1)` and `(0.5,0,0.5,1)`.
On the test Go the packed run passed, and a capture showed the red marker
on the left and green marker on the right as in the separate-eye test.
Remove this build with
`adb uninstall org.gorevival.xrpacked`.

[OpenXR GLES](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/khr/khr_opengl_es_enable.adoc)
and VrApi both use a bottom-left origin. [subrect.h](subrect.h) adjusts
projective texture coordinates before the perspective divide and clips
to each eye's normalized VrApi TextureRect. Full-eye views retain the
original matrix and flags. The compositor can still sample nearby edge
texels when filtering. Check for seams during motion. This direct test
does not exercise Chromium, a broker or cross-process frame delivery.

## Expected results

Look for a turquoise ring and amber dot above a grid. The short line
above the ring should be red on the left and green on the right. Check
that the scene stays put when turning your head. Switch apps, come back
and verify a new session starts.

On an unlocked Go running build `20480400000200000` the ARM64 APK logged
two 1024×1024 eyes with three images each, a nominal refresh rate of
60 Hz, valid VrApi orientation and a focused XR session. A capture showed
both eyes with distinct markers. The first teardown logged
`projection=555 submitted=555`. Returning from another VrApi app recreated
the session and the next teardown logged `projection=4038 submitted=4038`.
The counts compare application projections with successful VrApi submissions.
They cannot detect dropped display frames, verify perceived motion latency
or establish conformance. No physical headset motion was measured.

## Boundaries

The direct demo uses one thread, one opaque projection, single-sample
images and one session at a time. Other layers, arrays,
actions, controllers, passthrough, Vulkan and application-specific view
offsets are outside this experiment. HyperXR can enumerate capabilities
its phone backend provides that this backend lacks. Do not point other
clients at it. Some unsupported compositions submit a black frame.

The Go has orientation tracking and a modeled neck position. It cannot
measure translation or a floor. HyperXR still paces xrWaitFrame with
its own clock. The backend latches one VrApi prediction per frame for
tracking and submission, ignoring arbitrary time requests. A general
runtime needs a shared timing model, accurate capability reporting,
a portable Android surface lifecycle, broader loader
integration and conformance tests.
