# Android 7.1 SurfaceTexture and OpenXR presentation check

This optional APK uses the patched Chromium 119 Java XrHostActivity and a
small [test coordinator](XrSessionCoordinator.java). It links the API 25
Khronos loader and uses the standard broker to load Pacific XR. The
client and VrApi are in different APKs. The browser and a WebGL renderer
are outside this test.

## Run

First build and install the [loader, broker and runtime](../runtime/README.md).
You will also need the [M119 patches](https://github.com/kennethbicocchi/oculus-go-revival/pull/2).
Set PORT to that branch's browser/m119 directory. Keep the same build
environment, including HYPERXR and VRAPI_HOME. The helper can prepare
just the patched Activity and annotation in a new directory.

```sh
work=$(mktemp -d)
export M119_SRC="$work/fixture"
python3 "$PORT/check.py" --fetch --compile --export-host "$M119_SRC"
openxr/host/build.sh
adb install -r openxr/host/build/hostcheck.apk
adb shell am start -W -n org.gorevival.hostcheck/org.chromium.components.webxr.XrHostActivity
adb logcat -s PacificTest PacificXR OpenXR-Loader
```

Run with the headset awake. The app requests the vr_only mode and runs
for 600 projected frames. It should close itself. Check for the red
marker above the left eye's ring, the green marker above the right
eye's ring and the grid below the horizon. Open a different app midway
through a second run and check for clean teardown. Uninstall with
`adb uninstall org.gorevival.hostcheck`.

## Frame path and results

* The Activity gives VrApi a resumed presentation Surface. A separate
  [SurfaceTexture](FramePipe.java) backed by an external texture provides
  the producer Surface. The GL thread draws two adjacent 1024² views and
  queues a single frame by swapping the producer EGL window.
* The callback runs on a HandlerThread. The GL thread waits up to 250 ms,
  latches with updateTexImage, reads the UV transform and
  [samples GL_TEXTURE_EXTERNAL_OES](pipe.h) into the acquired OpenXR
  image. Each eye gets a separate rectangle of the packed projection.
* On the Go the UV transform flipped the vertical axis. The capture had
  both markers in the expected positions and orientation. One full run
  latched 600 frames and the runtime reported 600 stereo submissions.
  Two interrupted runs stopped after 165 and 299 submissions, respectively.
* In an early test a late VrApi shutdown tried to unregister a receiver
  after Android had destroyed the Activity. The coordinator now signals
  the XR thread to stop and waits at most 750 ms during teardown.
  The XR thread also exits on STOPPING. Investigate any timeout in the log.

This exercises an extra GPU blit in one EGL context, with one outstanding
frame. Production Chromium still needs mailbox transfer, sync tokens,
frame acknowledgments, context loss and lifecycle coordination across
the GPU and browser processes. The test does not enable WebXR in Chrome.
