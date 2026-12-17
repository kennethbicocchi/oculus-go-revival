# Go stereo microbenchmark

Median of 12 run medians, in milliseconds per pair of eyes. Smaller is
faster. One unlocked Go, API 25, stock GLES and a private Pixel XL Vulkan
1.1.87 HAL with the Go gralloc bridge. Neither path presents to the panel.

| Mode | ARM64 | ARMv7 |
|---|---:|---:|
| GLES OVR_multiview2 with clear | 1.233 | 1.283 |
| Vulkan multiview with layer fixing the clear | 0.975 | 1.014 |
| Vulkan multiview with explicit clear in app | 0.982 | 0.978 |
| Vulkan multiview with no initial clear | 0.912 | 0.918 |
| Two Vulkan passes with instance index | 0.928 | 0.948 |
| Two Vulkan passes with specialized view constants | 0.948 | 0.930 |

All 144 runs verified both 640×640 RGBA8 images. The native load-op clear
failed a separate negative control and is excluded from the comparison.
The closest comparison is the **first two rows**. The layer path took
about 21% less wall time per stereo pair on ARM64 in this test. The
full-screen triangle covers every pixel, so the no-clear and two-pass
tests omit a redundant operation.

Use the [GLES](README.md), [layer](../layer/README.md) and
[private HAL](../marlin/README.md) build and staging instructions. For
each ABI, run `gles`, `layer-clear`, `explicit`, `draw`, `pair` and
`rewrite` once each in a round. The first command is the standalone GLES
binary. The others are modes of the Marlin test program. Rotate the list
by one mode each round for six rounds, then repeat with the reversed list.
Each run warms up six frames and measures 24 serialized frames. Check
both hashes and collect the `median` from `draw.wall_ms` for each run.

GLES issues commands each frame and calls glFinish. Vulkan resubmits a
recorded buffer and waits for its queue. Both measurements include CPU
and driver time. Validation readback is outside the timer. GPU clocks and
thermal conditions were uncontrolled. The results cannot predict browser,
VR frame, asynchronous throughput, battery or sustained thermal performance.
