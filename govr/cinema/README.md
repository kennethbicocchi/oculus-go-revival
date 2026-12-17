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

## Automatic stereo

Select a movie and press Play. **Auto** is the default and returns when
you choose a different film. There is no need to cycle formats first.
For flat movies the player checks the following signals in order.

1. [MP4 st3d](https://github.com/google/spatial-media/blob/master/docs/spherical-video-v2-rfc.md#stereoscopic-3d-video-box-st3d)
   and [Matroska/WebM StereoMode](https://www.matroska.org/technical/elements.html)
   specify the split and eye order. The reader follows box boundaries,
   skips media payloads and inspects at most 512 headers.
2. Delimited, case-insensitive filename tags include `HalfSBS`, `HSBS`,
   `FullSBS`, `FSBS`, `HalfTB`, `FullTB`, `H-OU` and `F-OU`. They can
   specify half or full packing when consistent with the container.
   Both example trailers use `HalfSBS`. The Bunny files use `FullTB`.
3. Without a usable tag, the player tries up to two keyframes on a background
   thread. It looks for matching edges in the two halves, allowing a small
   horizontal shift. Playback waits at most 1.5 seconds for this check.
   If a frame cannot be read or the comparison is inconclusive, the player
   uses mono. Repeated patterns may look stereo, and dark scenes or large
   disparities may hide a stereo pair.

A bare SBS or TB tag or an image match gives only the split. A width/height
ratio above 2.7 suggests full SBS and one below 1.3 suggests full TB.
Otherwise assume half packing. Dimensions alone never split an untagged
movie. Eye order defaults to left first. Use an explicit half or full
filename tag to avoid preview decoding. Choose a manual layout to override
detection, force left first, or watch 180° or 360° video. From Auto, one
Left forces mono and one Right forces half SBS.

## Film cadence

Cinema asks VrApi for 72 Hz for 24 or 23.976 fps material, and 60 Hz for
30 or 29.97 fps. It reads the first video track's frame rate or estimates
it from up to 25 sorted presentation timestamps when metadata is absent.
For other rates it minimizes the distance to an integer number of display
ticks per source frame. Unknown rates and ties select 60 Hz. A resume
reapplies the request. Playback speed and audio stay under MediaPlayer
control, so fractional or variable rates can still have uneven repeats.

These short playback checks on an unlocked Go agreed in both VrApi's
reported refresh rate and `/sys/class/graphics/fb0/dynamic_fps`.

| Test film | Layout and video | fps | Hz |
|---|---|---:|---:|
| [Big Buck Bunny 3D](https://bbb3d.renderfarming.net/download.html), Blender Foundation | 1920×2160 full top/bottom, AVC and a 75 s HEVC excerpt | 30 | 60 |
| [Moana, trailer 2](https://thedigitaltheater.com/moana-2026/) | 1920×804 half SBS, HEVC | 24 | 72 |
| [The Mandalorian and Grogu, trailer 4](https://thedigitaltheater.com/the-mandalorian-and-grogu-2026/) | 1920×804 half SBS, HEVC | 24 | 72 |

The trailer tests used local 8-bit HEVC Main transcodes with stereo AAC.
No films are bundled. For a local 24 fps SBS trailer with a supported
audio track, preserve its original frame rate and stereo packing with

```sh
ffmpeg -i trailer.mkv -map 0:v:0 -map 0:a:0 -vf setsar=1 -c:v libx265 \
  -pix_fmt yuv420p -crf 20 -tag:v hvc1 -c:a aac -ac 2 -b:a 192k trailer-HalfSBS.mp4
```

Leave the format on Auto. Search `adb logcat -s GoVR` for
`Cinema started` and `Cinema observed refresh`. A matching panel rate
alone does not establish that every decoded frame arrived on time.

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
leaves VR. Press play to resume. Half side-by-side
(SBS) and half top/bottom keep the encoded aspect ratio per eye. Full
SBS halves the display width and full top/bottom halves the display height.
Additional modes are 360°, 360° top/bottom and 180° SBS.

## Verify

```sh
tests=$(mktemp -d)
javac --release 8 -d "$tests" govr/cinema/StereoLayout.java govr/cinema/StereoLayoutTest.java
java -cp "$tests" org.gorevival.cinema.StereoLayoutTest
c++ -std=c++17 govr/cinema/cadence_test.cpp -o /tmp/cadence-test && /tmp/cadence-test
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

Copy it to the movie directory, turn the volume down and play it in **Auto**.
Look for `layout=Full SBS auto=1` in the `Cinema started` log line.
Check that the left eye sees red, the right sees green, a tone plays, and
turning your head leaves the screen in place. Check pause and resume, then
return to the list and start a second film. For a half-SBS movie check that
each eye sees a single scene instead of both copies. Seek past any title
card and compare the two views. For diagnostics use
`adb logcat -s GoVR GoCinema MediaPlayer ACodec`.

On an unlocked Go, starting Grogu trailer 4 with only film selection and
Enter logged `1920x804 fps=24.000 layout=Half SBS auto=1 rightFirst=0`.
A scene beyond the rating card showed a single unsqueezed picture per eye,
and both VrApi and the panel reported 72 Hz. The local encode had no stereo
container flag. Its HalfSBS filename supplied the layout.
