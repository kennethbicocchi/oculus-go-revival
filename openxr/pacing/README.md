# OpenXR frame pacing on Oculus Go

Compare ARM64 Khronos 1.1.65 hello_xr using the API 25 loader, the Android
runtime broker and the same Pacific XR runtime on each run. Use the
[GLES build](../loader/README.md) and [Vulkan build](../runtime/VULKAN.md).
For the private Pixel test, also follow the driver build in
[PR 4](https://github.com/kennethbicocchi/oculus-go-revival/pull/4).
The broker, headset runtime and selected client must already be installed.

## Reproduce

Use Python 3.9+ and ADB on the host. Select the Go with ANDROID_SERIAL.
Keep the proximity sensor active and leave the headset stationary. Check
battery charge before each run. The capture refuses a reported battery
temperature of 44 °C or higher. Keep using normal thermal management.
Each command launches a fresh sample process, stops it at the end and
restores the two previous debug properties. It refuses to overwrite a
capture directory. Use a new output path when repeating a measurement.

```sh
cd openxr/pacing
python3 -B test_bench.py
python3 bench.py pixel 60 runs/pixel60
python3 bench.py gles 60 runs/gles60
python3 bench.py gles 72 runs/gles72
python3 bench.py pixel 72 runs/pixel72
python3 report.py runs pacing.html
```

The optional `stock` client uses the native VrApi Vulkan path. For a
longer capture, supply `--seconds 300` and keep the display awake.
Use `--resume` only on a freshly started matching sample with the
properties already set. It still stops the client. To check an existing
capture without ADB use the same command and duration with `--analyze`.
The HTML report is self-contained. Open it locally to compare the charts,
move the shared time cursor or export per-second CSV.

## What is timed

[GoPace](../pacing.h) activates only with `debug.go.hz=60` or `72`. It
requests that rate through VrApi. Every 60 successful stereo submissions
it logs the monotonic timestamp, rounded microsecond intervals between
returns from `vrapi_SubmitFrame2` and VrApi status counters. Both paths
pay the logging cost. Each row represents both eyes.

* `startup.log` identifies the process, requested refresh and both eye
  rectangles. For Pixel it also confirms the Adreno 530 driver version,
  mode, two triple-buffered swapchains and six distinct texture imports.
* `frames.log` contains the raw batches. The analyzer discards through
  the first batch boundary at least ten seconds after the first timestamp.
  It includes complete batches until at least 120 seconds have elapsed.
  Missing or duplicate batches, inconsistent durations, changed rates
  and incomplete captures fail validation.
* `monitor.json` records the panel's reported mode in
  `/sys/class/graphics/fb0/dynamic_fps`, KGSL status and the battery
  temperature about every seven seconds. The analyzer checks the in-window
  panel observations against the requested mode and VrApi's rate.
* `result.json` uses elapsed nanoseconds for average FPS and nearest rank
  for P95 and P99. A long interval exceeds 1.5 nominal refresh periods,
  or 25 ms at 60 Hz and 20.833 ms at 72 Hz. The stale, early and tear
  rates are means of VrApi status samples. They are separate from the
  long-interval count.

## On-device results

One development Go running Android 7.1.1 with SELinux permissive,
the original compositor and the stock display stack. Each client used
two 1024×1024 eyes, with normal clock management. The Vulkan client
used the private Pixel XL 1.1.87 driver and the Vulkan2 plugin. The
test order was Pixel 60, GLES 60, GLES 72, Pixel 72. The four runs used
the same build. A later startup check restricts the private driver's
advertised dimensions to 1024×1024. The timed frame path is unchanged.

| Mode | API | Seconds | Intervals | FPS | Median ms | P95 ms | P99 ms | Max ms | Over 1.5× | Stale/s | Early/s | GPU busy |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 60 Hz | GLES | 120.285 | 7200 | 59.858 | 16.706 | 16.854 | 17.108 | 19.990 | 0 | 0.000 | 0.000 | 13% |
| 60 Hz | Pixel Vulkan | 120.285 | 7200 | 59.858 | 16.706 | 16.859 | 17.174 | 23.075 | 0 | 0.000 | 59.983 | 18% |
| 72 Hz | GLES | 120.300 | 8640 | 71.821 | 13.924 | 14.059 | 14.351 | 19.358 | 0 | 0.000 | 72.000 | 16% |
| 72 Hz | Pixel Vulkan | 120.299 | 8640 | 71.821 | 13.925 | 14.094 | 14.538 | 25.128 | 2 | 0.000 | 71.694 | 22% |

No measured window showed a nonzero VrApi tear, stale or throttle
sample. Early/s counts frames delivered a whole refresh early. The
difference in this counter at 60 Hz is a reason to measure latency
separately. GPU busy is the median of the in-window KGSL percentage
samples. The reported GPU clock was 315 MHz throughout those samples.
These counters cover the GPU as a whole.

Both paths kept up with this simple scene. GLES used less sampled GPU
time and had slightly shorter P99 intervals at both rates. The two long
Pixel intervals at 72 Hz did not coincide with a nonzero sampled stale
rate. This cannot establish optical frame drops. The Pixel path waits
for its queue before handing the shared buffers to GLES. A heavier
scene may expose the cost of that synchronization. The data do not
measure raw GPU throughput, motion-to-photon latency, hidden driver
transfers or long-term thermal behavior.
