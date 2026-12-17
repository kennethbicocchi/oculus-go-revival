# An installable Go OpenXR runtime for GLES and Vulkan tests

Three APKs exercise the Android runtime discovery path on the stock Go
framework. The [broker](https://gitlab.freedesktop.org/monado/utilities/openxr-android-broker)
finds the runtime service, the [test client](../loader/) loads the selected
library in its own process, and the runtime passes images to the stock
VrApi compositor. There is no launcher icon for the runtime.

**Use the API 25 loader in this experiment.** The official Khronos 1.1.65
GLES APK aborts while querying the broker on Android 7.1.1, before it can
load a runtime. The test package retains its original ARM64
`libhello_xr.so` byte for byte. It has a rebuilt loader with a small
[JNI fix](../loader/query-api25.patch), a new manifest, package name and
local debug signature. Installing this runtime cannot repair an app's
bundled loader.

For Vulkan clients, see [OpenXR Vulkan on Oculus Go](VULKAN.md). That
guide covers the stock VrApi Vulkan path and an experimental private
Pixel XL driver with shared EGL images.

## Build and test

Use the [direct demo's toolchain and dependency setup](../README.md#local-build)
including HyperXR commit `f96071c921aa3a7baa212721297f18f16db4bb24` and
Oculus Mobile SDK 1.35.0. [HyperXR](https://github.com/mt-VR/HyperXR/blob/f96071c921aa3a7baa212721297f18f16db4bb24/LICENSE)
is GPLv3. VrApi is a separate proprietary SDK. Keep combined binaries
local. No SDK, compiled runtime, broker, client or signing key is included.

Use Python 3 and [the loader build prerequisites](../loader/README.md) too. From the
revival repository root run the following commands with a connected Go.
Keep both build directories' debug keystores to update these local builds.

```sh
openxr/runtime/build.sh
openxr/loader/build.sh
adb install -r openxr/loader/build/broker.apk
adb install -r openxr/runtime/build/pacificxr.apk
adb install -r openxr/loader/build/hello-api25.apk
adb shell content query \
  --uri content://org.khronos.openxr.runtime_broker/openxr/1/abi/arm64-v8a/runtimes/active \
  --projection package_name:native_lib_dir:so_filename:has_functions
adb shell am start -W -n org.gorevival.hello_xr.api25/android.app.NativeActivity
adb logcat -s OpenXR-Loader:I PacificXR:I hello_xr:V
```

Check the query for `org.gorevival.openxr` and `libpacificxr.so`. If you
have other runtimes installed, use the broker's runtime chooser first.
A runtime receives code execution inside clients that select it. Install
only trusted runtime packages.

Look for `Loader negotiation result 0`, `RuntimeName=Pacific XR (HyperXR)`,
`XR_SESSION_STATE_FOCUSED` and `First stereo SubmitFrame2 accepted`.
Inspect the cubes in both eyes and turn your head. Switch to another app
and return. Check for a VR mode exit followed by another entry before
interpreting the result as a successful resume.

To remove the experiment, uninstall the test client and runtime. Remove
the broker only if it was installed for this test alone.

```sh
adb uninstall org.gorevival.hello_xr.api25
adb uninstall org.gorevival.openxr
# Optional
adb uninstall org.khronos.openxr.runtime_broker
```

## How it works

* The [service declaration](AndroidManifest.xml) publishes the runtime's
  major version and library filename. The service implements no IPC.
  The loader calls `xrNegotiateLoaderRuntimeInterface`, the only exported
  entry point. ELF `$ORIGIN` resolves the packaged sibling `libvrapi.so`.
* [adapter.cpp](adapter.cpp) builds against HyperXR's pinned runtime source
  in one translation unit to coordinate event queues and session state.
  It limits extension enumeration to Android instance creation, GLES,
  Vulkan enable/enable2 and timespec conversion. HyperXR still provides the core API implementation.
* [pacific.cpp](../pacific.cpp) is shared with the direct demo. The
  [Khronos sample](https://github.com/KhronosGroup/OpenXR-SDK-Source/blob/release-1.1.65/src/tests/hello_xr/main.cpp)
  creates its session and swapchains before pumping Android window events.
  During event polling the runtime reads the API 25
  [NativeActivity holder](https://android.googlesource.com/platform/frameworks/base/+/android-7.1.1_r1/core/java/android/app/NativeActivity.java)
  and `Activity.mResumed` through JNI. It delays READY until there is a
  resumed window and leaves VR on pause or surface loss. These are private
  framework fields. Other activities and newer Android releases can differ.
* A regular Java Activity can opt in with a shrinker-preserved
  `public android.view.Surface goXrSurface()` method. It must return the
  current presentation surface while resumed and null on pause or loss.
  The XR thread calls this method without walking the view tree. On
  success the runtime logs `Acquired Activity with goXrSurface()`.
  The runtime checks validity and acquires its own native window reference.
  Changes are sampled at event polling. There is no synchronous guarantee
  that VrApi has stopped rendering when the UI thread destroys the surface.
  The [SurfaceTexture probe](../host/) exercises both normal and interrupted exits.
* HyperXR handles call ordering and pacing. The adapter reports VrApi's
  predicted display time in the monotonic clock domain. The single-thread
  frame loop reuses one prediction for view location and projection submission.

## Test scope

An ARM64 GLES run on Android 7.1.1 with broker 1.0.0 logged discovery,
negotiation, a focused session, 1024×1024 eyes, nominal 60 Hz, valid
orientation at frame 180 and a successful stereo submission. Switching to
a 2D app after 354 submissions left VR. Returning re-entered VR in the same
process, with valid orientation at frame 180 and cubes visible in both eyes
again. Logs cannot
establish motion quality, actual display cadence or OpenXR conformance.
The runtime also builds for ARMv7. That path has no device result here.

For GLES use one XR thread, one current EGL context, one session and
one opaque stereo projection with single-sample RGBA8 textures. The
[packed demo](../README.md#optional-packed-stereo) also tests two eye
rectangles sharing one wide image through the same VrApi backend.
A nominal 1.6 m eye height and modeled neck position stand in for an
unmeasured floor and translation. No texture arrays, quads,
passthrough, hand tracking, real controller bindings or haptics are
implemented. An application must keep pumping Android and XR events.
The sample can log VrApi's optional network-state permission check. The
test manifest deliberately omits that permission.
