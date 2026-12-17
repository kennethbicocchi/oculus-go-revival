# VK_LAYER_GO_multiview_clear

This opt-in **loader interface v1** test layer fixes a reproducible failure
on a Pixel XL Vulkan 1.1.87 HAL running on a stock Go. The hardware can
render two views in one draw. In the same test, changing the attachment
load operation to CLEAR leaves layer zero at the clear color while layer
one renders correctly.

The layer recognizes Qualcomm device 0x5030004, driver 0x80180000 and
Vulkan 1.1.87. It creates an additional [compatible render pass](https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html#renderpass-compatibility)
with a DONT_CARE load. On a matching inline begin it substitutes the
second pass and calls [vkCmdClearAttachments](https://registry.khronos.org/vulkan/specs/latest/man/html/vkCmdClearAttachments.html)
with the original render area and color. The view mask selects both
layers. This preserves the application's draw count, shader binaries,
framebuffer and original pass for paths that do not take the workaround.

## Scope

Use one instance and one device in a dedicated test process. The layer
rejects a second simultaneous instance or device. It handles only the
legacy render pass API, one inline graphics subpass, view mask 3, one
single-sample RGBA8 UNORM color output, no dependencies or auxiliary
attachments, and no extra creation or begin structures. Other pass
shapes, secondary command buffers, other drivers and allocation failures
use the original path. Those cases may still exhibit the driver bug.
No extensions are added. For devices without native multiview, see the
[separate SPIR-V specialization experiment](../marlin/VIEW.md).

## Test

From the repo root with the NDK configured run

```sh
vulkan/layer/test.sh
vulkan/layer/build.sh
```

The host test checks rejection, allocation fallback, dispatch, original
handle preservation and teardown. Follow the [private driver setup](../marlin/README.md)
to test `clear`, `layer-clear` and `layer-border` in different Go shell
processes. The diagnostic passes real instance and device link structures
to the layer above the private driver, without installing or modifying
the system Vulkan loader. This does not establish Android-wide layer
discovery, compositor compatibility, or correctness for other applications.

On the Go, the unmodified clear failed 409,600 left-eye pixels per run.
Both layer tests passed on ARM64 and ARMv7. The inset scissor test also
checks the clear value across the untouched 17-pixel border in both eyes.
