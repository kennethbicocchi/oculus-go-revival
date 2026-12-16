# Click the Go's white dot with Volume Down

On the unlocked Go, VR Shell can show a white dot that follows head
direction. A virtual USB gamepad's A button activated a centered **Enter
VR** button in Oculus Browser in a device test. A shell Enter key did
nothing there. This experimental bridge lets you try the same gamepad
click with the headset's own Volume Down button.

Aim by moving your head. Tap Volume Down once to select. **The physical
button still lowers volume** because the bridge only listens. Holding the
button produces one click. Power, Volume Up and external keyboards do
not trigger clicks. No mouse or tracked controller is emulated. This
works only where VR Shell already offers gaze selection. Immersive apps
can handle input differently.

## Run one session

Build on macOS or Linux with an Android NDK in `ANDROID_NDK_HOME` or the
existing GoVR NDK. Use an unlocked Go with access to `/dev/uinput`,
`/dev/input` and `dumpsys`. From the repository root, run

```sh
input/gaze-click/build.sh --test
input/gaze-click/build.sh
adb root
adb wait-for-device
adb push input/gaze-click/build/gaze-click /data/local/tmp/gaze-click
adb shell chmod 755 /data/local/tmp/gaze-click
```

Open a VR Shell panel with a visible gaze target and keep the Go awake.
Check the window and device permissions without clicking.

```sh
adb shell 'dumpsys window windows | grep mCurrentFocus'
adb shell /data/local/tmp/gaze-click --check
```

Start one instance. Aim at a harmless control and press Volume Down.
Use Ctrl+C to quit.

```sh
adb shell /data/local/tmp/gaze-click --run
```

For use after unplugging USB, start with `--run --detach` instead. The
process exits on observed focus loss, button device loss or reboot. To
remove the tool after the session, run `adb shell rm /data/local/tmp/gaze-click`.

## Limits and checks

* The only accepted window is user 0, `com.oculus.vrshell/com.oculus.vrshell.MainActivity`.
  Focus is polled every half second and rechecked before each edge of
  the A pulse. If the check fails, the virtual device closes. A focus
  change can race a check. Different panels can share the same window.
* The bridge looks for the `qpnp_pon` node advertising `KEY_VOLUMEDOWN`.
  Check with `adb shell getevent -pl` on other builds. It never grabs
  the key device, alters the volume in software or sends startup clicks.
* The host tests cover focus parsing and press/repeat filtering.
  `--check` creates and closes a virtual gamepad without sending A.
  On one unlocked Go, this passed with the headset keys on event0.
  Verify the physical button and intended on-screen action separately.
