# WebXR on the Oculus Go

**Go WebXR check** opens a small offline experience in the stock Oculus Browser.
It tests stereo rendering, pointing, selection and local side-by-side video.
It leaves the browser, firmware and defaults alone. The [Chromium notes](#chromium-baselines)
below explain what a browser replacement still needs.

## Install once

The build was tested with JDK 17, `zip`, Android SDK Platform 25 and Build Tools 34.0.0. From the
repository root with `ANDROID_HOME` set, run

```sh
browser/build.sh
adb install -r browser/build/go-webxr.apk
adb shell am start -n org.oculusgorevival.webxr/.MainActivity
```

For the Linux [GoVR toolchain](../govr/scripts/setup-toolchain.sh), override the paths
before building if those directories are already present.

```sh
export JAVA_HOME="$PWD/govr/toolchain/jdk"
export ANDROID_JAR="$PWD/govr/toolchain/platforms/android-7.1.1/android.jar"
export BUILD_TOOLS="$PWD/govr/toolchain/build-tools/android-14"
```

The debug signing key stays under `browser/build/`. Keep it to update the app.
Add **Go WebXR check** to a [2D launcher](../README.md#an-actual-launcher-navigable-with-a-gamepad)
and disconnect USB. Open it from there whenever you want a fresh test. Remove
the helper with `adb uninstall org.oculusgorevival.webxr`.

The helper needs the Android Internet permission for a loopback socket.
It binds only to `127.0.0.1` on a random port, starts the browser panel
and waits 3.5 seconds for it to initialize. It then opens the exported
`com.oculus.os.vrbrowserlauncher/.MainActivity`, serves four packaged assets, then stops.
No storage permission, external server, persistent service or wake lock is
needed. **To reload, reopen the helper**. The URL expires after the transfer
or 30 seconds. Browser history may retain the expired URL.
A restored tab can briefly show a connection error. If only the home page
appears on a slow cold start, reopen the helper once the panel is visible.

## Try it

1. Confirm the page reports a secure context and immersive VR support.
   Activate **Enter VR** with a click or Enter. The browser requires a real
   user action and may ask for permission.
2. Look for a grid at eye level. Close one eye at a time. A small turquoise
   dot should appear at the upper left for the left eye, upper right for
   the right eye. Turn your head gently. The grid should stay in place.
3. Hit all four orange targets. The page reports the view names, pose frame
   count, XR source profiles, selection count and how each hit was made.
   Repeat with each input you have.

| Input exposed by the browser | Point | Select |
| --- | --- | --- |
| Go controller | Aim its tracked ray | Trigger |
| No tracked ray | Look at the target | Hold for one second |
| Standard gamepad, e.g. a mapped DualShock 4 or DualSense | Left stick | Bottom face button |
| Keyboard | Arrows | Enter or Space |

Move the stick or press an arrow to take over from gaze. Esc or the right
face button exits if delivered to the page. [WebXR controller inputs](https://www.w3.org/TR/webxr-gamepads-module-1/)
and ordinary gamepads use different APIs. This page can only use inputs
the browser reports. It cannot pair a controller or add a pointer to other
sites or the shell.

For a film, choose a **local** file before entering VR. Pick mono or the
correct eye order for side-by-side video. Each eye fills a flat 16∶9 screen.
Select to pause or resume. Start with a short, low-resolution AVC MP4 and
then try HEVC. The file picker, codec support and WebGL texture uploads all
have to work. `canPlayType` is only a hint. The Go firmware lists
`OMX.qcom.video.decoder.hevc` up to 4096×2160 in `/system/etc/media_codecs.xml`.
That limit says nothing about browser codec support or sustained stereo
playback. There is no DRM, 180° or 360° path here.

On the stock unlock image, the helper launched the page offline and the
browser reported immersive VR support. The dedicated launcher routes
the URL to the browser panel. Starting WebVRActivity directly from an
external app opened the browser home page and dropped the URL. Sending
Enter with ADB alone did not activate the button in the panel. With no
tracked remote connected, a virtual gamepad A press at the gaze dot on
**Enter VR** reached the immersive-session permission prompt. Aim at
**Allow** and select it if you want to start the session. Reopening the
helper can prompt again because a new port changes the origin.

### Host checks

```sh
browser/test.sh     # Node 18+ and JDK 17
```

The tests cover ray intersection, stick motion, gamepad filtering, stereo
texture selection and a real loopback transfer including retries, rejected
paths and timeout. To compare browsers without installing the helper, run

```sh
python3 -m http.server 8123 --bind 127.0.0.1 --directory browser/probe
```

From a second terminal, forward just that port and open the page.

```sh
adb reverse tcp:8123 tcp:8123
adb shell am start -a android.intent.action.VIEW -d http://127.0.0.1:8123/ \
    -n com.oculus.os.vrbrowserlauncher/.MainActivity
# After the test
adb reverse --remove tcp:8123
```

## Chromium baselines

The [M119 OpenXR experiment](m119/README.md) adds a small pinned source
check, API 25 loader fix and presentation surface handoff. It includes an
ARM64 build recipe and results from a separate SurfaceTexture test app.
The stock browser remains the browser used by this offline demo.

The official unlocked Android 7.1.1 image (build `20480400000200000`) includes the following browser.

| Stock component | Observed value |
| --- | --- |
| System APK | `/system/app/Carmel/Carmel.apk` |
| SHA-256 | `65e03c41a5c27b83b16d747c0b4c09d950751f573b18314a4e88c3e916fc025e` |
| Package | `com.oculus.browser` version `9.1.0.5.84.216932281`, min SDK 25, target 29 |
| Native ABI | `armeabi-v7a`, including `libchrome.so` and `libpanelappsdk.so` |
| Chromium version in DEX and native library | `81.0.4044.117` |

Compare the installed package (`adb shell pm path com.oculus.browser`) with
the system copy. An update can take precedence. Several user-agent strings
coexist in the library, so cross-check the version against the DEX.

```sh
adb pull /system/app/Carmel/Carmel.apk /tmp/Carmel.apk
shasum -a 256 /tmp/Carmel.apk
aapt dump badging /tmp/Carmel.apk | grep -E '^(package|sdkVersion|targetSdkVersion|native-code)'
unzip -p /tmp/Carmel.apk classes.dex | strings | grep -E '^[0-9]+\.0\.[0-9]{4}\.[0-9]+$'
unzip -p /tmp/Carmel.apk lib/armeabi-v7a/libchrome.so | strings | \
    grep -E '^(81\.0\.4044\.117|vrapi_(EnterVrMode|GetPredictedTracking2|EnumerateInputDevices|SubmitFrame2))$'
```

### Build public Chromium for comparison

[Chrome 119 is the last upstream release for Nougat](https://groups.google.com/a/chromium.org/g/chromium-dev/c/B9AYI3WAvRo/m/lBeWzrBFBQAJ).
Use the [November Android release](https://chromereleases.googleblog.com/2023/11/chrome-for-android-update_0449462503.html)
as a second baseline. Both engines are years out of date. Use isolated
test pages and keep accounts and sensitive data off these builds.

These are source pins for a Linux x86-64 build host with 100+ GB free.
The public APK lacks the Oculus panel integration, vendor patches and signing
key. An exact reconstruction of Carmel remains open. Historical depot_tools,
CIPD packages or build dependencies may also be needed. These Chromium
builds have not been compiled here.

| Upstream build guide | Tag | Source commit |
| --- | --- | --- |
| [M81](https://chromium.googlesource.com/chromium/src/+/refs/tags/81.0.4044.117/docs/android_build_instructions.md) | `81.0.4044.117` | `a0cd9f0b4178b9e28f613135f21a0e8b10734adf` |
| [M119](https://chromium.googlesource.com/chromium/src/+/refs/tags/119.0.6045.193/docs/android_build_instructions.md) | `119.0.6045.193` | `baf84c2d246a45577b7ddd2b8d8d2e2cf36e12e2` |

With depot_tools on PATH, use a fresh checkout for each tag. Use `arm`
to match Carmel. The M119 `chrome_public_apk` target supports SDK 24.

```sh
tag=119.0.6045.193     # or 81.0.4044.117
mkdir "chromium-$tag" && cd "chromium-$tag"
fetch --nohooks --no-history android
cd src
git fetch --depth=1 origin "refs/tags/$tag"
git checkout --detach FETCH_HEAD
git rev-parse HEAD      # compare to the table
gclient sync --nohooks --revision "src@$(git rev-parse HEAD)"
case "$tag" in
    81.*) build/install-build-deps-android.sh ;;
    119.*) build/install-build-deps.sh --android ;;
esac
gclient runhooks
gn gen out/Pacific --args='target_os="android" target_cpu="arm" is_debug=false is_component_build=false symbol_level=0 enable_vr=true'
autoninja -C out/Pacific chrome_public_apk
aapt dump badging out/Pacific/apks/ChromePublic.apk | head
```

Keep Carmel installed. Use the generated Chromium package separately.
With the host server and reverse port above, compare the stock page with
`out/Pacific/bin/chrome_public_apk launch http://127.0.0.1:8123/`.

### Why an immersive build needs more work

* [M81's Oculus switch](https://chromium.googlesource.com/chromium/src/+/refs/tags/81.0.4044.117/device/vr/buildflags/buildflags.gni)
  targets Windows. The Go APK contains VrApi entry points and a panel service.
* [M119 selects OpenXR, Cardboard or Google VR for Android VR](https://chromium.googlesource.com/chromium/src/+/refs/tags/119.0.6045.193/chrome/browser/vr/chrome_xr_integration_client.cc).
  There is no Go VrApi provider. Even with OpenXR enabled,
  [provider initialization](https://chromium.googlesource.com/chromium/src/+/refs/tags/119.0.6045.193/components/webxr/android/openxr_device_provider.cc#42)
  requires [shared buffers](https://chromium.googlesource.com/chromium/src/+/refs/tags/119.0.6045.193/device/vr/android/xr_image_transport_base.cc#30).
  The [hardware buffer check](https://chromium.googlesource.com/chromium/src/+/refs/tags/119.0.6045.193/base/android/android_hardware_buffer_compat.cc#60)
  requires API 26 or later. A command-line flag cannot provide this on API 25.
* A candidate API 25 port could adapt the existing non-shared SurfaceTexture
  path and use [GoVR's VrApi integration](../govr/src/client/jni/main.cpp)
  for predicted poses and frame submission. Verify both eyes, head tracking,
  controller input and pause/resume on hardware before treating it as a
  replacement. An Android 10+ port would separately need a working OpenXR
  runtime and shared image transport.
