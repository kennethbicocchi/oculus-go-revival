# Android 7.1 loader fix for the Khronos GLES sample

The Android [Khronos loader](https://github.com/KhronosGroup/OpenXR-SDK-Source/tree/release-1.1.65/src/loader)
uses a selection-based `ContentResolver.query` to discover the runtime.
The [JNI wrapper](https://github.com/KhronosGroup/OpenXR-SDK-Source/blob/release-1.1.65/src/external/android-jni-wrappers/wrap/android.content.cpp#L35)
eagerly resolves all overloads, including the Bundle form introduced in
API 26. On the Go, the official 1.1.65 APK logs an exception querying the
broker and ART aborts before negotiation. The original Android loader in
[1.0.20](https://github.com/KhronosGroup/OpenXR-SDK-Source/blob/release-1.0.20/src/external/android-jni-wrappers/wrap/android.content.cpp#L45)
also contains that eager lookup.

[query-api25.patch](query-api25.patch) moves the Bundle method lookup into
the overload that needs it. The existing broker query and runtime selection
remain unchanged. The Bundle overload still requires API 26 when called.
See [NOTICE.txt](NOTICE.txt) for the wrapper license.

## Local build

Set `ANDROID_NDK_HOME`, `BUILD_TOOLS`, `ANDROID_JAR` and `JAVA_HOME` as in
[the direct demo](../README.md#local-build). The loader build also uses
Python 3, CMake, Ninja, curl, tar, patch, shasum, zip and unzip. The test
machine used Python 3.9, CMake 3.31.6 and Ninja 1.11.1. If needed, use a
Python virtual environment outside the repository.

```sh
python3 -m venv ../go-xr-tools
. ../go-xr-tools/bin/activate
python -m pip install cmake==3.31.6 ninja==1.11.1.4 jinja2 packaging
openxr/loader/build.sh
```

The script checks SHA-256 for the SDK source archive, signed upstream GLES
sample and Android runtime broker. It builds just the ARM64 loader, copies
the original sample library to a new local test package, signs it, and
compares the repackaged libraries with the inputs. The upstream ARM64
`libhello_xr.so` has SHA-256
`1e414a3081381b4c3e6088f195a754079b457b52edcd5209a745daa1f0381ab0`.

See [the runtime test](../runtime/README.md#build-and-test) for all three
install steps. The test uses `build/hello-api25.apk`. The unmodified
`build/official.apk` remains available as a separate negative control.

## ARM64 Vulkan samples

Run [vulkan.sh](vulkan.sh) after the GLES build. It verifies the signed
Khronos 1.1.65 Vulkan release and the extracted sample library by SHA-256.
The stock package keeps the original ARM64 Vulkan sample library intact.
The private Pixel test package redirects its one Vulkan ELF dependency
from `libvulkan.so` to `libgo_vk.so`. This changes a string in the pinned
binary. The sample code and shaders stay the same. Both packages include
the API 25 loader patch and use new application IDs and a local test
signature. Neither is the original signed release APK.

See [Vulkan setup](../runtime/VULKAN.md) for install commands and the
private driver requirements. Keep the Pixel test build local.
