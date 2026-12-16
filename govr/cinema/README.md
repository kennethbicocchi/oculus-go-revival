# Go Cinema

A standalone Android 7.1 player for local movies on Oculus Go. It uses Android
MediaPlayer for decoding, audio and timing, and gives the decoder a VrApi
surface for both eyes. It shares the [curved screen, sphere and menu](../src/client/jni/screen.h)
with GoVR. It requires no network, storage permission, streaming server or account.

**Experimental.** On one stock unlocked Go, VrApi entered 72 Hz mode, the
menu accepted D-pad and Enter events, and MediaPlayer opened
`OMX.qcom.video.decoder.hevc` for the six-second test below. A headset
capture confirmed red in the left view and green in the right. This is a
small synthetic file. Injected key events also exercised the volume-button
menu, and the film list returned automatically at the end. Sustained playback, audio sync and physical controller
delivery still need tests.
The Go's unlocked firmware lists a Qualcomm HEVC decoder in
`/system/etc/media_codecs.xml`. The advertised maximum size of 4096×2160
does not guarantee a particular codec profile, bitrate, audio track or frame
rate. Start with short 8-bit AVC or HEVC Main video and AAC in MP4.

## Build and load

Run from the repo root. If you already have the Linux GoVR toolchain, use
the defaults. Otherwise set these to absolute paths before running the script.

| Variable | Tested build dependency |
|---|---|
| JAVA_HOME | JDK 17 |
| BUILD_TOOLS | Android SDK Build Tools 34.0.0 directory |
| ANDROID_JAR | SDK Platform 25 android.jar |
| ANDROID_NDK_HOME | Android NDK r30 root |
| VRAPI_HOME | VrApi directory from Oculus Mobile SDK 1.35.0 |

The [GoVR setup script](../scripts/setup-toolchain.sh) includes Meta's SDK
download link. Only VrApi is needed from that archive. Use the SDK under its
license. The build uses Bash and zip on macOS or Linux, and generates a
local debug signing key. Keep the key to update the app.

```sh
govr/cinema/build.sh
adb install -r govr/build/cinema/cinema.apk
movies=/sdcard/Android/data/org.gorevival.cinema/files/Movies
adb shell mkdir -p "$movies"
adb push film.mp4 "$movies/"
adb shell am start -n org.gorevival.cinema/.CinemaActivity
```

Use a [launcher](../../README.md#an-actual-launcher-navigable-with-a-gamepad)
to open **Go Cinema** later without ADB. Copy files directly into the folder,
with no subfolders. The app lists MP4, M4V, MKV and WebM files. Return to
the film list and reopen the app to refresh it. **Uninstalling the app also
deletes its movie folder.** Keep the originals elsewhere.

## Controls

| Action | Keyboard or gamepad | Go remote |
|---|---|---|
| Select film | Up/down | Click touchpad to advance |
| Format before playback | Left/right | Change while playing |
| Play, pause, resume | Enter, Space or A | Trigger |
| Cycle format while playing | M or X | Click touchpad |
| Seek ten seconds | Left/right | — |
| Recenter | Up/down | — |
| Return to list or exit | Esc, B or Back | Back |

**With just the headset**, tap Volume Down to advance in the film list.
Hold it for at least 450 ms and release to change format. Tap Volume Up
to play. Volume buttons retain their normal function during playback.
The app returns to the list at the end of a movie. Pausing and resuming
mid-film still need another input.

**With a tracked Go remote**, the menu highlights the row under the
controller's forward ray. Aim at Next, Play or Format and pull the trigger.
A missing tracking pose restores the button-only controls in the table.
The pointer is specific to this player. The angular hit test is covered
by host tests. Physical alignment and pairing still need a working remote.

The screen starts centered on your view. Playback pauses when the app
leaves VR. Press play to resume. The default is mono. Half side-by-side
(SBS) and half top/bottom keep the encoded aspect ratio per eye. Full
SBS halves the display width and full top/bottom halves the display height.
Left goes first. Additional modes are 360°, 360° top/bottom and 180° SBS.

## Verify

```sh
c++ -std=c++17 govr/cinema/layout_test.cpp -o /tmp/layout-test && /tmp/layout-test
c++ -std=c++17 govr/cinema/point_test.cpp -o /tmp/point-test && /tmp/point-test
```

To create a six-second full SBS test file with ffmpeg and libx265, run

```sh
ffmpeg -hide_banner -loglevel error -f lavfi -i 'color=c=red:s=640x360:r=24:d=6' \
    -f lavfi -i 'color=c=green:s=640x360:r=24:d=6' -f lavfi -i 'sine=f=440:d=6' \
    -filter_complex '[0:v][1:v]hstack=inputs=2[v]' -map '[v]' -map 2:a -c:v libx265 \
    -pix_fmt yuv420p -x265-params log-level=error -tag:v hvc1 -c:a aac Stereo-FullSBS.mp4
```

Copy it to the movie directory, turn the volume down and select **Full SBS**.
Check that the left eye sees red, the right sees green, a tone plays, and
turning your head leaves the screen in place. Check pause and resume, then
return to the list and start a second film. For diagnostics use
`adb logcat -s GoVR GoCinema MediaPlayer ACodec`.
