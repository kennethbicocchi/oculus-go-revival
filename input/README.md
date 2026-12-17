# Keyboard and mouse in full-screen Android apps

The Go has separate paths for Android mouse input, drawing the cursor and
aiming the tracked Oculus remote. This experiment covers the first two in
**full-screen 2D apps**. It does not provide a ray to VrApi, WebXR or VR Shell
panels. The project has seen VR Shell restart on mouse input. Keep scrcpy
mouse forwarding disabled and stop pointer tests before entering VR.

* **Go Input Check** is an optional, permission-free Android 7.1 app. It
  draws a ring at the last mouse position, counts movement, clicks and
  vertical scroll, and focuses a text field for a hardware keyboard.
* **padmouse** runs on the headset. It reads Sony touchpad reports from
  `hidraw` and creates an Android mouse through `uinput`. Slide one finger
  to move, physically press the pad to click or drag, slide two fingers
  vertically to scroll. Mouse mode leaves other controls to the existing driver.
* **[Sony gamepad mode](GAMEPAD.md)** separately exposes buttons, analog
  sticks, triggers and a rotation-only pointer to Android apps. It includes
  a separate direct HID motor test. Keep kernel force feedback disabled.
  Go Pad Check tests this path with a synthetic joystick or a real controller.

On one stock unlocked Go with SELinux enforcing, root ADB could set the
cursor property, create the mouse and register it with Android. The exercise
reported `moves=4 clicks=1 scroll=1 pressed=false`, and a separate
`adb shell input text Test` produced `typed=4` in the test app.

A second test used Magisk 30.7 to set the cursor property at boot.
A capture of the exercise showed the Android arrow over the app's green
ring. Removing the test module and rebooting restored the stock value.

The host tests use synthetic HID frames. Real Bluetooth pairing and report
delivery need separate checks with each peripheral.
Sony's supported Android versions for [DualShock 4](https://www.playstation.com/en-gb/support/hardware/ps4-pair-dualshock-4-wireless-with-pc-or-mac/)
and [DualSense](https://www.playstation.com/en-us/support/hardware/pair-dualsense-controller-bluetooth/)
start above the Go's Android 7.1.

## Selecting a panel control without a remote

When VR Shell displays a white gaze dot, a gamepad A press can select the
control underneath it. In Oculus Browser this reached the WebXR permission
prompt using a virtual gamepad. A separate [Volume Down bridge](gaze-click/README.md)
lets you try that button with the headset alone. Unlike padmouse it creates
no mouse and is restricted to the shell's main activity.

## Try a Bluetooth keyboard or mouse first

Use an unlocked Go with working ADB. A normal HID keyboard or mouse needs
neither the Sony bridge nor Magisk. Before connecting a mouse, check the
cursor property and try setting it for this boot.

```sh
adb root
adb wait-for-device
adb shell getprop debug.sf.show_pointer
adb shell setprop debug.sf.show_pointer 1
adb shell getprop debug.sf.show_pointer
adb shell monkey -p com.android.settings -c android.intent.category.LAUNCHER 1
```

Open **Bluetooth** in Android Settings and select the device in pairing
mode. If prompted, type the displayed pairing code on the keyboard and press
Enter. The Go can also initiate pairing from **Experimental Features →
Bluetooth pairing**. Avoid pairing with the Meta Horizon phone app. A gamepad
or scrcpy with `--mouse=disabled` can help navigate Settings.

The stock `20480400000200000` build sets `debug.sf.show_pointer=0` in
`/system/build.prop`. In its ARM64 `libinputservice.so`, the
`PointerController` constructor reads that property and selects a fade-in
alpha limit of zero or one. This explains how mouse reports can arrive
without a visible cursor. The value is cached at construction. If a pointer
already exists, try disconnecting all mice and reconnecting after setting the
property. An app can still hide the pointer. Restore the original value with
`setprop` and reconnect, or reboot to restore the stock default. No image
edits are required.

Check each layer independently.

```sh
adb shell getevent -pl
adb shell 'dumpsys input | grep -E "Device [0-9]+:|Sources:|Cursor Input Mapper"'
adb shell 'dumpsys window windows | grep mCurrentFocus'
```

Look for a new device and `REL_X`, `REL_Y`, `BTN_LEFT` for a mouse, or
keyboard keys for a keyboard. To check live events from a specific node, use
`adb shell getevent -lt /dev/input/eventN` with the actual number. Press a
test key only and stop with Ctrl+C before typing anything private. A connected
Bluetooth profile alone does not demonstrate input. A device recognized by
Android can still be routed to another window.

## Optional cursor setting at boot

For an existing Magisk installation only, [cursor](cursor/) contains
a minimal module with the tested property. There are no scripts or
binaries in the module. This affects Android pointer visibility across
apps. It does not prevent VR Shell from receiving mouse input. Disconnect
mice before entering VR. To install on a Go with root ADB from the project
root, first verify that Magisk is running and the module ID is unused.

```sh
adb root
adb wait-for-device
adb shell 'magisk -v && test -d /data/adb/modules && mkdir /data/adb/modules/go_cursor' &&
    adb push input/cursor/module.prop input/cursor/system.prop /data/adb/modules/go_cursor/ &&
    adb reboot
```

After the reboot, `adb shell getprop debug.sf.show_pointer` should say
`1`. To undo the change, remove **Oculus Go Android cursor** in Magisk and
reboot, or run

```sh
adb root
adb wait-for-device
adb shell touch /data/adb/modules/go_cursor/remove && adb reboot
```

## Build and test the 2D app

From the repository root, the scripts default to an existing
[`govr/toolchain`](../govr/scripts/setup-toolchain.sh) on Linux. On macOS
or Linux you can instead use an ordinary JDK 17, SDK Platform 25, Build Tools
34 and NDK. Set absolute paths as needed.

```sh
export ANDROID_JAR="$ANDROID_HOME/platforms/android-25/android.jar"
export BUILD_TOOLS="$ANDROID_HOME/build-tools/34.0.0"
# Set JAVA_HOME and ANDROID_NDK_HOME if not using the GoVR defaults.
input/check/build.sh
adb install -r input/build/check/InputCheck.apk
adb shell am start -W -n org.gorevival.inputcheck/.MainActivity
adb shell 'dumpsys window windows | grep mCurrentFocus'
```

Keep the display awake. Confirm that `org.gorevival.inputcheck` owns focus.
Type a few letters and move the mouse. The app draws its **own green ring**
on mouse input even if Android hides its arrow. The ring turns white while
pressed. The text field is cleared on pause. To see counts, including the
length of the typed text, run

```sh
adb shell 'dumpsys activity top | grep "InputCheck moves="'
```

## Check the mouse bridge without a controller

The unlocked image's kernel configuration includes `CONFIG_HIDRAW=y`,
`CONFIG_HID_GENERIC=y`, `CONFIG_INPUT_UINPUT=y`, and no `CONFIG_HID_SONY`.
Reading raw packets avoids depending on a separate touchpad event node.
The bridge requires access to the chosen HID node, `/dev/uinput` and
`dumpsys`. An SELinux denial can still block root. Check device permissions
and policy logs if you get `Permission denied`.

```sh
input/build.sh --test     # host C compiler and zlib development headers
input/build.sh            # NDK, arm64-v8a, Android API 25
adb push input/build/padmouse /data/local/tmp/padmouse
adb shell chmod 755 /data/local/tmp/padmouse
adb shell /data/local/tmp/padmouse --check
```

`--check` creates a temporary mouse, checks for `SOURCE_MOUSE` in
`dumpsys input` and closes it without sending events. With **Go Input Check**
still focused, the following optional test sends two small movements, one
wheel step and a left click. It checks for the test package before each
step. Keep the app in front until the command exits.

```sh
adb shell /data/local/tmp/padmouse --exercise
adb shell 'dumpsys activity top | grep "InputCheck moves="'
```

Expect movement, one extra click, a scroll increment and `pressed=false`.
This checks the virtual mouse through Android dispatch. It does not exercise
the Bluetooth transport or Sony report parser.

## Use a Sony touchpad

Start with the controller off and unplugged. Hold PS + Share on a DualShock
4 or PS + Create on a DualSense until the light flashes, then pair it as
above. Look for a new `/dev/hidrawN` and substitute its number throughout.

```sh
adb shell 'ls -lZ /dev/hidraw* /dev/uinput'
adb shell /data/local/tmp/padmouse --probe /dev/hidraw0
```

The default probe only reads. It checks Sony vendor ID `054c` and product
IDs `05c4`, `09cc` (DS4) or `0ce6` (DualSense), then prints changes until
Ctrl+C. Look for 64-byte USB report `01`, or 78-byte Bluetooth report
`11` (DS4) or `31` (DualSense) with valid CRC. Short Bluetooth reports lack
touch data. USB requires a working host connection and may occupy the ADB
port.

**Optional Bluetooth mode change.** If you get only short reports, append
`--enhanced`. This sends one output report asking for full reports. It may
interrupt normal gamepad buttons on the generic HID driver until you power
cycle the controller and reconnect. Android's Bluetooth stack might reject
the request. Verify actual movement in the probe before creating a mouse.

```sh
adb shell /data/local/tmp/padmouse --probe /dev/hidraw0 --enhanced
# After stopping the probe, bring Go Input Check to the foreground again.
adb shell am start -W -n org.gorevival.inputcheck/.MainActivity
adb shell /data/local/tmp/padmouse --mouse org.gorevival.inputcheck /dev/hidraw0
```

After testing, replace the package name with another **full-screen 2D**
package that has focus. To unplug the PC, add `--detach` as the last
argument. The bridge waits for a valid report before detaching. It runs
only for this session. Disconnect the controller to stop it.

The bridge rejects `com.oculus.*` targets. It checks the exact package in
`mCurrentFocus` at startup, on both button edges and about every 150 ms
during motion or dragging. A failed check closes the device. Focus is polled,
so a window change can race a report and idle focus changes are detected at
the next gesture. A package name alone cannot distinguish 2D and immersive
activities within one app. Run one mouse bridge at a time. Recheck the device
number after reconnecting.

To remove the test tools after stopping the bridge, run
`adb uninstall org.gorevival.inputcheck` and
`adb shell rm /data/local/tmp/padmouse`.

### Implementation references

See the [Go kernel configuration](https://github.com/facebookincubator/oculus-linux-kernel/blob/oculus-go-kernel-master/arch/arm64/configs/pacific_defconfig),
[Linux Sony report layouts](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-playstation.c),
[SDL DS4](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_ps4.c)
and [DualSense](https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_ps5.c)
Bluetooth output formats, and Android 7.1's
[EventHub](https://android.googlesource.com/platform/frameworks/native/+/android-7.1.1_r1/services/inputflinger/EventHub.cpp)
and [InputReader](https://android.googlesource.com/platform/frameworks/native/+/android-7.1.1_r1/services/inputflinger/InputReader.cpp).
