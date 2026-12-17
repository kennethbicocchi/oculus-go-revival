# Chromium 119 OpenXR on Android 7.1

**The public ARM64 APK target can include OpenXR, but upstream M119 cannot
present immersive OpenXR frames on API 25.** The startup fixes and Activity handoff
leave that restriction in place. The patched Java Activity ran in a small test APK.
No Chromium browser APK was built or installed.

## Reproduce without syncing Chromium

From this directory use Python 3, curl and patch. For `--compile`, also set
`ANDROID_JAR` to the API 25 platform jar, set `ANDROID_NDK_HOME`, and put
JDK 17 on PATH. The checks ran with NDK r30.

```sh
python3 check.py --fetch --compile
# Or use an existing, unmodified M119 checkout with its OpenXR dependency.
python3 check.py --src /path/to/chromium/src --compile
```

The checker verifies [36 file hashes](pins.sha256) covering about 0.8 MB
of sources. It applies [startup.patch](startup.patch) followed by
[surface.patch](surface.patch) only to temporary copies. Omit `--compile` for the source and patch checks alone.

* Chromium [pins](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/DEPS#1784)
  OpenXR SDK 1.0.27 and [builds the loader from source](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/third_party/openxr/BUILD.gn#141).
  The [broker query](https://github.com/KhronosGroup/OpenXR-SDK/blob/58a00cf85c39ad5ec4dc43a769624e420c06179a/src/loader/android_utilities.cpp#L254)
  uses the ordinary overload, but the [JNI constructor](https://github.com/KhronosGroup/OpenXR-SDK/blob/58a00cf85c39ad5ec4dc43a769624e420c06179a/src/external/android-jni-wrappers/wrap/android.content.cpp#L45)
  also resolves the Android O Bundle overload eagerly. The patch defers
  that lookup until the Bundle overload is actually called. The checker
  compares both ARM64 objects against API 25's ContentResolver signatures.
* [XrHostActivity](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/components/webxr/android/java/src/org/chromium/components/webxr/XrHostActivity.java#53)
  puts the session callback inside a [Java assertion](https://docs.oracle.com/javase/specs/jls/se17/html/jls-14.html#jls-14.10).
  Disabled assertions skip the call. The patch always calls it and asserts
  the result. The checker compiles the original and patched activity with
  a stub coordinator and checks the call's position in the bytecode.

## Presentation surface

M119 [passes the host Activity to OpenXR](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/components/webxr/android/openxr_platform_helper_android.cc#46).
The second patch adds `public Surface goXrSurface()` for an opt-in runtime
such as PacificXR. M119's [method keep rule](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/build/android/chromium_annotations.flags#26)
protects the JNI entry point. The UI thread publishes the SurfaceView's
surface through a volatile field while resumed and clears it on pause,
surface loss or destruction. The XR thread can read the field without
walking the view tree. The view retains ownership.

The [host test](test/SurfaceCycle.java) runs the API 25 Activity bytecode
with fake Android views. It checks both callback orders, pause/resume,
surface replacement and teardown, with a separate thread reading each
result. It cannot verify a real window or VrApi. The runtime polls for
changes at `xrPollEvent`. This leaves a race with teardown during a frame
that requires device testing and coordination before general use.
This surface is for the headset compositor. Transporting WebGL frames
from Chromium's GPU process remains a separate task.

## Test the host and graphics path on the Go

Use the [SurfaceTexture probe](https://github.com/kennethbicocchi/oculus-go-revival/pull/6)
in openxr/host. Pass `--export-host /path/to/new/fixture` to the checker
to export only the patched XrHostActivity and its annotation. The test
coordinator provides a single GL context in place of the browser and
GPU processes. The API 25 loader discovers a separate VrApi runtime
through the broker.

On the Go, a full test produced 600 SurfaceTexture notifications and
latched frames, followed by 600 stereo submissions reported by the
runtime. The 2048×1024 image showed the expected marker in each half
after the external-texture blit. Two interrupted tests exited cleanly.
The coordinator explicitly stops the renderer when the Activity closes.
A real Chromium integration must also synchronize shutdown before
Android cleans up Activity-owned VrApi receivers.

## Build target for a separate Linux checkout

Use the [M119 checkout steps](../README.md#build-public-chromium-for-comparison)
through `gclient runhooks`, with tag `119.0.6045.193` at
`baf84c2d246a45577b7ddd2b8d8d2e2cf36e12e2`. The [build flags](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/buildflags/buildflags.gni#15)
include Android ARM64. [ChromePublic](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/chrome/android/BUILD.gn#2496)
inherits the [default minimum SDK 24](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/build/config/android/config.gni#70).
From the disposable Chromium `src` tree, point `PORT` to this directory.

```sh
python3 "$PORT/check.py" --src . &&
patch -f -F0 -p1 -i "$PORT/startup.patch" &&
patch -f -F0 -p1 -i "$PORT/surface.patch" &&
gn gen out/Go119 --args='target_os="android" target_cpu="arm64" is_debug=false is_component_build=false symbol_level=0 enable_vr=true enable_openxr=true' &&
autoninja -C out/Go119 chrome_public_apk
aapt dump badging out/Go119/apks/ChromePublic.apk | grep -E '^(package|sdkVersion|native-code)'
```

[OpenXR defaults off on Android](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/public/cpp/features.cc#58).
The [runtime switch](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/content/public/common/content_switches.cc#935)
`--force-webxr-runtime=openxr` selects the [provider ahead of Cardboard](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/chrome/browser/vr/chrome_xr_integration_client.cc#149).
Use isolated local test pages. Keep Carmel installed separately.

## Remaining work before enabling the provider on Nougat

1. [Registration](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/components/webxr/android/openxr_device_provider.cc#42)
   requires [shared buffers](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/android/xr_image_transport_base.cc#30)
   gated on [API 26](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/base/android/android_hardware_buffer_compat.cc#60).
   Removing that guard alone would still [drop each submitted mailbox](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/openxr/openxr_render_loop.cc#310).
   Keep the gate until a complete transport exists.
2. Adapt [Cardboard's mailbox path](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/android/cardboard/cardboard_render_loop.cc#453).
   Register a Surface backed by a SurfaceTexture on the XR GL thread.
   In the GPU process, [wait for the sync token](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/components/webxr/mailbox_to_surface_bridge_impl.cc#137),
   consume the mailbox and [draw and swap](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/components/webxr/mailbox_to_surface_bridge_impl.cc#288).
   Keep one frame in flight. On [frame availability](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/android/xr_image_transport_base.cc#142),
   update the external texture and pass its UV matrix into the
   [GLES copy](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/openxr/android/openxr_graphics_binding_open_gles.cc#311).
   Never pass a raw GL name across processes. Match frame IDs and preserve
   [transfer and render acknowledgments](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/windows/compositor_base.cc#657)
   exactly once, including on failure or context loss.
3. Verify the full browser pipeline on the headset with M119's
   [two rectangles in one wide swapchain](https://chromium.googlesource.com/chromium/src/+/119.0.6045.193/device/vr/openxr/openxr_api_wrapper.cc#905).
   The separate PacificXR packed test exercises subrect sampling in a native
   client. Check eye order, vertical orientation, tracking, input and
   pause/resume in the browser. Broker discovery alone cannot verify presentation.
