# Sony gamepad, orientation pointer and rumble

This optional `padmouse` mode exposes a DualShock 4 or DualSense as an
Android joystick. It can run without a mouse, cursor setting, background
service or modified system image. An app that reads the extra joystick
axes can use them as a **rotation-only pointer**. This provides no measured
position, Oculus remote emulation, or automatic WebXR or OpenXR integration.

## Build and check Android dispatch

Use the SDK, NDK and root ADB setup in [README.md](README.md). The helper
targets Android API 25 and the Go's 64-bit Kryo cores with Advanced SIMD
(NEON). Run these from the project root.

```sh
input/build.sh --test
input/build.sh
input/padcheck/build.sh
adb push input/build/padmouse /data/local/tmp/padmouse
adb shell chmod 755 /data/local/tmp/padmouse
adb install -r input/build/padcheck/PadCheck.apk
adb shell am start -W -n org.gorevival.padcheck/.MainActivity
adb shell /data/local/tmp/padmouse --exercise-gamepad
adb shell 'dumpsys activity top | grep PadCheck'
```

The exercise checks for **Go Pad Check** focus at startup. Keep it in front
for five seconds. A temporary `Go Sony test` joystick sends three quaternion
samples, with an A press on the middle sample and release on the last. The middle quaternion
`(0.5, −0.5, 0.5, 0.5)` should set `fixture=true`. Expect `vibrator=false` and
`requests=0` on the Go. For a 30-second idle device to inspect with
`dumpsys input`, use `--check-gamepad`.

Host tests cover synthetic extended USB and Bluetooth frames, CRC errors,
button and stick mapping, wrapped sensor clocks, a 90° yaw rotation,
recenter and the exact USB and Bluetooth motor packets.
These checks cannot establish radio pairing, physical aim or vibration.

On our Android 7.1.1 Go the synthetic exercise delivered the middle
quaternion and returned to identity, then removed the test joystick
cleanly. Both Bluetooth controllers appeared in Android's bonded list.
Only the DualSense registered a HID descriptor and delivered a short
simple report. It disconnected before a full sensor stream was verified.
Bonding alone does not guarantee a usable HID connection.

## Connect one controller

Use the [Sony pairing and probe instructions](README.md#use-a-sony-touchpad).
Substitute the current `hidraw` number. The plain probe is read-only.

```sh
adb shell /data/local/tmp/padmouse --probe /dev/hidraw0
# Stop the probe with Ctrl+C once you see changing gyro and q values.
adb shell /data/local/tmp/padmouse --gamepad /dev/hidraw0
```

Only if Bluetooth is returning short reports, add `--enhanced` after the
device path. This sends one full-report request that may interrupt the
generic gamepad driver until reconnection. USB already uses full reports.
Only the supported Sony IDs and correct full USB or CRC-checked Bluetooth
frames enable the bridge. If there is no hidraw node, neither mode can
start. Gamepad mode requires HID read access and write access to
`/dev/uinput`. Enhanced mode also requires HID write access.

Hold the pad still pointing straight ahead for one second. Aim the dot in
Go Pad Check. Press the touchpad and hold still again to reset all three
angles. Cross should show button A. The use of
`InputDevice.getVibrator()` is conditional on hardware support.

The gamepad is system-wide. The physical HID driver can deliver duplicate
input to some games. The helper does not grab, disable, or unpair the
controller. Use only one gamepad bridge per pad. A separate focused
`--mouse` bridge may read the same full reports for a 2D app. Request
enhanced mode only once. The touchpad button then also clicks the mouse.
Keep mice disconnected in VR Shell.

Ctrl+C stops a foreground bridge. Add `--detach` last to continue without
the PC after the first valid report. Disconnect to stop. Loss of valid
reports for one second also stops a running bridge.
Remove Go Pad Check with `adb uninstall org.gorevival.padcheck`.

## App interface

Filter by `InputDevice.SOURCE_JOYSTICK` and by the device name
`Go Sony DS4` or `Go Sony DualSense`. Only these devices assign the
following meaning to the four extra axes. Ignore zero-length quaternions
before the first orientation sample and normalize after reading.

| Physical control | Linux input | Android 7.1 Generic.kl |
|---|---|---|
| Left stick | ABS_X, ABS_Y | AXIS_X, AXIS_Y |
| Right stick | ABS_Z, ABS_RZ | AXIS_Z, AXIS_RZ |
| L2, R2 analog | ABS_BRAKE, ABS_GAS | AXIS_BRAKE, AXIS_GAS |
| D-pad | ABS_HAT0X, ABS_HAT0Y | AXIS_HAT_X, AXIS_HAT_Y |
| Quaternion x, y | ABS_RX, ABS_RY | AXIS_RX, AXIS_RY |
| Quaternion z, w | ABS_RUDDER, ABS_WHEEL | AXIS_RUDDER, AXIS_WHEEL |
| Cross, Circle, Square, Triangle | BTN_A, BTN_B, BTN_X, BTN_Y | A, B, X, Y |
| L1, R1, L2, R2 digital | BTN_TL, BTN_TR, BTN_TL2, BTN_TR2 | L1, R1, L2, R2 |
| Share/Create, Options, PS | BTN_SELECT, BTN_START, BTN_MODE | SELECT, START, MODE |
| L3, R3, pad click, DualSense mute | BTN_THUMBL, BTN_THUMBR, BTN_0, BTN_1 | THUMBL, THUMBR, 1, 2 |

Quaternion components use signed Linux values ±32767 and Android values
±1. The right-handed frame uses +X right, +Y up, −Z forward, relative to
the neutral pad pose. [Go Pad Check](padcheck/MainActivity.java) projects
the rotated forward ray. The filter integrates Sony sensor timestamps and
angular rates at nominal sensitivity, estimates stationary bias and uses
gravity to correct tilt. It ignores integration intervals over 50 ms.
It does not read factory calibration. Yaw drifts, and acceleration during
motion can disturb tilt. Recenter when needed.

### Haptic diagnostic

**Keep uinput force feedback disabled on the stock Go kernel.** On
3.18.31-perf-g694b1b122ee4-dirty, Android delivered a test vibration and stop
through InputDevice, but the kernel panicked in `uinput_dev_erase_effect`
on device removal. This build never registers EV_FF. Standard gamepad
vibration needs a kernel fix or a different transport.

For a separate manual diagnostic, stop the bridge and run
`adb shell /data/local/tmp/padmouse --rumble /dev/hidraw0` with the
correct Sony device number. This writes a low 90 ms pulse and stop over
HID directly. It needs write access, and has no Android API integration.
Power off the pad if the link drops before the stop packet. No physical
motor response has been verified.

See [Linux Sony report layouts](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-playstation.c),
[SDL sensor axes](https://wiki.libsdl.org/SDL3/SDL_SensorType),
[Go uinput force feedback](https://github.com/facebookincubator/oculus-linux-kernel/blob/oculus-go-kernel-master/drivers/input/misc/uinput.c),
[Generic.kl](https://android.googlesource.com/platform/frameworks/base/+/android-7.1.1_r1/data/keyboards/Generic.kl),
[InputReader](https://android.googlesource.com/platform/frameworks/native/+/android-7.1.1_r1/services/inputflinger/InputReader.cpp)
and [EventHub](https://android.googlesource.com/platform/frameworks/native/+/android-7.1.1_r1/services/inputflinger/EventHub.cpp).
