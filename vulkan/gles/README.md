# Stereo and fixed foveation on the stock GLES driver

Build this offscreen test with an Android NDK and run it as the ordinary
ADB shell user. It creates an EGL pbuffer and a GLES 3 context. It does
not touch the display, switch drivers, install an app or require root.

```sh
# From this directory, with ANDROID_NDK_HOME set
./build.sh
adb push build/gles-aarch64 build/gles-armv7a /data/local/tmp/
for arch in aarch64 armv7a; do
    adb shell chmod 755 "/data/local/tmp/gles-$arch"
    adb shell "/data/local/tmp/gles-$arch" --multiview-only
    adb shell "/data/local/tmp/gles-$arch"
    adb shell "/data/local/tmp/gles-$arch" --multiview-only --msaa
    adb shell "/data/local/tmp/gles-$arch" --msaa
done
adb shell rm -f /data/local/tmp/gles-aarch64 /data/local/tmp/gles-armv7a
```

The baseline draws both eyes in one call into a two-layer RGBA8 texture.
The [multiview2](https://registry.khronos.org/OpenGL/extensions/OVR/OVR_multiview2.txt)
vertex shader sets a view-dependent color, red for layer 0 and green for
layer 1. [Multiview](https://registry.khronos.org/OpenGL/extensions/OVR/OVR_multiview.txt)
disallows reading pixels from a multiview framebuffer, so each layer is
attached to a separate single-view read target in turn.

The foveated run requests [QCOM texture foveation](https://registry.khronos.org/OpenGL/extensions/QCOM/QCOM_texture_foveated.txt)
on that same kind of array. Every focal point on each layer is fixed at
the center. An unused default focal point would demand full density across
the texture. The test requests scaled bins when supported, sets a minimum
density of 1/16, uses gains of 4 and fovea area 2, and clears the whole target
before drawing. Repeat the pair with [4× MSAA](https://registry.khronos.org/OpenGL/extensions/OVR/OVR_multiview_multisampled_render_to_texture.txt)
to compare a different render path.

`center_edges`, `peripheral_edges` and `corner_edges` count high-contrast transitions in
64 blue-channel samples across alternating one-pixel bars. A sharp row
has 63 transitions. Compare each eye against the baseline. Fewer transitions
near the edge with a sharp center are evidence of a change in image detail.
A driver may render above the requested minimum quality. The pass criterion
is correct stereo readback with the requested state enabled. This test
does not measure frame time, verify compositor behavior or exercise Vulkan.

## Stock Go result

On one unlocked Go with Adreno 530 driver V@393.0, both eyes in both
ABIs produced the following edge counts. Layer 0 was red and layer 1 green
at the center in all four runs.

| Mode | Center | Left edge | Corner |
|---|---:|---:|---:|
| Baseline | 63 | 63 | 63 |
| Fixed foveation | 63 | 63 | 0 |
| Baseline, 4× MSAA | 63 | 63 | 63 |
| Fixed foveation, 4× MSAA | 63 | 0 | 0 |

Testing only the center row without MSAA would have missed the corner
detail reduction. These results support a change in rendering resolution
outside the fovea for this specific test.

The driver reported a feature mask of `0x7`. It accepted the scaled-bin
request `0x3`. The separate [subsampled layout](https://registry.khronos.org/OpenGL/extensions/QCOM/QCOM_texture_foveated_subsampled_layout.txt)
extension was absent, so `--subsampled` is unavailable here. A device
advertising that extension can test `0x5` with this flag. The two methods
are mutually exclusive and requesting `0x7` would be invalid.

## Exit codes

| Exit | Meaning |
|---|---|
| 0 | Both eyes returned their expected colors |
| 1 | EGL initialization or context failure |
| 2 | Multiview2 or requested MSAA unavailable, or fewer than two views |
| 3 | Texture foveation unavailable or requested bits missing |
| 4 | GL error or incomplete framebuffer |
| 5 | Shader compilation or linking failed |
| 6 | Unexpected eye colors |
| 64 | Invalid arguments |
