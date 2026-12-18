# Lowering a direct SPIR-V ViewIndex input

[view_index.h](view_index.h) specializes a validated vertex or fragment
module for one eye. The two variants can be bound in independent single-view
draws. This changes the compiled shader directly and does not use instance
indices, additional uniforms, push constants or descriptor slots.

Call `go_view_index(src, words, eye, out, &capacity)` once for each
eye (0 and 1). All counts are 32-bit words. Use separate input and output
buffers and initialize `capacity` to at least `words` for each call. Zero
indicates success and `capacity` becomes the output length. A rejected
module returns a nonzero status and zero length. Keep the original input
and skip the fallback if any required stage fails.

The matcher locates one input variable decorated directly with
`BuiltIn ViewIndex`, its pointer type, and the 32-bit integer type loaded
from it. Each direct four-word `OpLoad` becomes a four-word module-scope
`OpConstant` with the same result ID and type. The numeric value is the
eye. All downstream users keep their operands. It removes the input
variable, its name and decorations, its entry-point interface operand,
the MultiView capability and the multiview extension declaration.

## Reproduce the host tests

From the repository root run the commands below. The runtime header has
no external dependency. The tests need a host C11 compiler and working
`glslc` and `spirv-val` binaries. The test run used the NDK r27 shader
tools with the runtime cross-compiled separately using NDK r30.

```sh
export SHADER_TOOLS=/path/to/ndk/shader-tools/host-directory
vulkan/marlin/test-view.sh
```

The script compiles the real checkerboard [vertex shader](stereo.vert)
and a [fragment variant](view.frag) that reads the builtin twice.
It checks optimized and unoptimized builds for Vulkan 1.0 and 1.1.
All eight inputs and sixteen specialized outputs passed `spirv-val`.
The [host fixture](host-view.c) verifies the literal and result IDs,
source preservation, bounded writes, rejection of truncated input,
wrong storage class, indirect uses, malformed instruction lengths and
invalid eye indices. The fragment variant is a standalone module test.
For a pipeline using that variant, the companion vertex shader need
only write position.

## Test on the headset

After the [private driver setup](README.md), run the following before
removing the temporary device directory.

```sh
adb shell "timeout 30 '$dir/test' '$dir' rewrite"
```

This mode specializes the checkerboard vertex shader, creates two pipelines
and targets individual array layers in separate non-multiview passes. The
two draws use identical arguments. The tested ARMv7 and AArch64 runs each
reported two 960-byte modules and zero pixel mismatches across both eyes.
The expected hashes are `f6e1ddc5` and `c7ceddc5`. The multiview clear
workaround is independent of this experiment.

## Limits for a future Vulkan layer

* Supply already valid Vulkan SPIR-V. This matcher only checks the
  pattern it changes. It preserves the module version. Vulkan 1.0
  drivers still require compatible source modules.
* The supported subset is little-endian SPIR-V 1.0 or 1.3, a single
  entry point and function, Shader and MultiView capabilities, and at
  most 32 direct loads. It rejects member or group decorations of the
  builtin, extra pointer uses and optional memory operands. An unrelated
  literal equal to the variable ID can also cause a conservative rejection.
* A layer still needs to cache module variants and pipelines by eye,
  build compatible single-layer framebuffers and render passes, and
  preserve attachment loads, clears, layouts and synchronization.
  It must handle or reject secondary command buffers, queries, per-view
  dependencies, side effects and additional stages. Replaying arbitrary
  draws twice can change observable results.
* No Vulkan feature bit is synthesized. Shader specialization alone
  establishes neither full multiview emulation nor conformance.
