#!/usr/bin/env python3
"""Build a Magisk 30.7 boot candidate for the stock unlocked Oculus Go. Never flash."""

import argparse
import hashlib
import io
import lzma
from pathlib import Path
import platform
import secrets
import struct
import subprocess
import tempfile
from typing import NamedTuple
import zipfile
import zlib


BOOT_SHA256 = "51ee71a6500caae05432e5d156a39db648ad7d4923634a8a6a8c879882690465"
APK_SHA256 = "e0d32d2123532860f97123d927b1bb86c4e08e6fd8a48bfc6b5bee0afae9ebd5"
BUILD = "20480400000200000"
PAGE = 4096
SKIP = b"skip_initramfs\0"
WANT = b"want_initramfs\0"

def require(condition, message):
    if not condition:
        raise ValueError(message)


def pinned(path, expected):
    data = path.read_bytes()
    actual = hashlib.sha256(data).hexdigest()
    require(actual == expected, f"{path} has SHA-256 {actual}, expected {expected}")
    return data


def runtime(apk):
    files = {}
    for name in ("boot_patch.sh", "util_functions.sh", "stub.apk"):
        files[name] = apk.read("assets/" + name)
    for name in ("magisk", "magiskinit", "magiskboot", "magiskpolicy", "init-ld", "busybox"):
        files[name] = apk.read(f"lib/arm64-v8a/lib{name}.so")
    files["magisk32"] = apk.read("lib/armeabi-v7a/libmagisk.so")
    return files


def unpack(blob):
    """Parse only pacific's v0 header, gzip Image plus appended DTBs, gzip ramdisk."""
    require(len(blob) >= PAGE and blob[:8] == b"ANDROID!", "Invalid boot header")
    ksize, _, rsize, _, second, _, _, page, version = struct.unpack_from("<9I", blob, 8)
    require((page, version, second) == (PAGE, 0, 0), "Unexpected boot layout")
    ram = PAGE + (ksize + PAGE - 1) // PAGE * PAGE
    require(ram + rsize <= len(blob), "Truncated boot image")
    kernel = blob[PAGE:PAGE + ksize]
    ramdisk = blob[ram:ram + rsize]
    checksum = hashlib.sha1()
    for section in (kernel, ramdisk, b""):
        checksum.update(section)
        checksum.update(struct.pack("<I", len(section)))
    require(checksum.digest() == blob[576:596], "Invalid v0 image checksum")
    stream = zlib.decompressobj(31)
    image = stream.decompress(kernel)
    require(stream.eof and stream.unused_data.startswith(b"\xd0\x0d\xfe\xed"),
            "Missing appended device tree")
    # Only lengths and boot ID may change in the header.
    fixed = blob[:8] + blob[12:16] + blob[20:576] + blob[596:PAGE]
    return fixed, image, stream.unused_data, zlib.decompress(ramdisk, 31)


class Entry(NamedTuple):
    mode: int
    uid: int
    gid: int
    data: bytes


def cpio(data):
    """Read newc records in memory without following or extracting any paths."""
    entries = {}
    offset = 0
    while True:
        header = data[offset:offset + 110]
        require(len(header) == 110 and header.startswith(b"070701"), "Invalid ramdisk")
        size = int(header[54:62], 16)
        namesize = int(header[94:102], 16)
        start = offset + 110
        end = start + namesize
        require(namesize > 1 and data[end-1:end] == b"\0", "Invalid cpio name")
        name = data[start:end-1].decode()
        start = (end + 3) & ~3
        require(start + size <= len(data) and name not in entries, "Invalid cpio entry")
        if name == "TRAILER!!!":
            require(not data[start:].strip(b"\0"), "Unexpected second ramdisk")
            return entries
        entries[name] = Entry(int(header[14:22], 16), int(header[22:30], 16),
                              int(header[30:38], 16), data[start:start + size])
        offset = (start + size + 3) & ~3


def verify(stock, candidate, files):
    expected, kernel, dtb, old = unpack(stock)
    fixed, patched, new_dtb, new = unpack(candidate)
    require(fixed == expected and dtb == new_dtb, "Header or device tree changed")
    require(kernel.count(SKIP) == 1 and kernel.replace(SKIP, WANT) == patched,
            "Expected exactly the Magisk legacy SAR kernel change")
    original = cpio(old)
    contents = cpio(new)
    for name, data in original.items():
        if name != "init":
            require(contents.get(name) == data, f"Stock ramdisk file changed: {name}")
    additions = {".backup", ".backup/.magisk", ".backup/.rmlist", ".backup/init.xz",
                 "overlay.d", "overlay.d/sbin"}
    require(contents["init"] == Entry(0o100750, 0, 0, files["magiskinit"]), "Wrong magiskinit")
    require(lzma.decompress(contents[".backup/init.xz"].data) == original["init"].data,
            "Missing recovery init backup")
    for name, source in (("magisk", "magisk"), ("init-ld", "init-ld"), ("stub", "stub.apk")):
        path = f"overlay.d/sbin/{name}.xz"
        additions.add(path)
        require(lzma.decompress(contents[path].data) == files[source],
                f"Wrong ramdisk payload: {name}")
    require(not (contents.keys() - original.keys() - additions), "Unexpected ramdisk additions")
    lines = contents[".backup/.magisk"].data.decode().splitlines()
    config = dict(line.split("=", 1) for line in lines)
    require(config == dict(KEEPVERITY="true", KEEPFORCEENCRYPT="true", RECOVERYMODE="false",
                           VENDORBOOT="false", PREINITDEVICE="userdata",
                           SHA1=hashlib.sha1(stock).hexdigest()), "Unexpected Magisk config")


def run_android(work, serial):
    """Use one explicitly selected Go as the ARM64 build machine."""
    adb = ["adb", "-s", serial]

    def shell(command):
        return subprocess.check_output(adb + ["shell", command], text=True).strip()

    require(shell("getprop ro.product.device") == "pacific" and
            shell("getprop ro.build.version.incremental") == BUILD, "Wrong device or build")
    require(shell("id -u") == "0", "Run adb root and wait for the device before patching")
    require("skip_initramfs" in shell("cat /proc/cmdline").split(), "Expected normal legacy SAR boot")
    remote = "/data/local/tmp/go-magisk-" + secrets.token_hex(12)
    shell(f"mkdir -m 700 {remote}")
    try:
        subprocess.run(adb + ["push", str(work) + "/.", remote + "/"], check=True)
        subprocess.run(adb + ["shell", f"cd {remote} && chmod 755 magiskboot && sh patch.sh"],
                       check=True)
        subprocess.run(adb + ["pull", remote + "/new-boot.img", str(work)], check=True)
    finally:
        shell(f"rm -r {remote}")


def prepare(boot, apk_path, output, serial):
    require(not output.exists(), "Choose a new output directory")
    stock = pinned(boot, BOOT_SHA256)
    apk = zipfile.ZipFile(io.BytesIO(pinned(apk_path, APK_SHA256)))
    files = runtime(apk)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for name in ("magiskinit", "magisk", "init-ld", "stub.apk", "boot_patch.sh", "magiskboot"):
            (work / name).write_bytes(files[name])
        (work / "stock.img").write_bytes(stock)
        (work / "patch.sh").write_bytes(Path(__file__).with_name("patch.sh").read_bytes())
        if serial:
            run_android(work, serial)
        else:
            shell_env = {"PATH": "/usr/bin:/bin"}
            if platform.system() != "Linux" or platform.machine() not in ("x86_64", "aarch64"):
                raise ValueError("Use Linux x86_64 or arm64, or pass --adb SERIAL")
            if platform.machine() == "x86_64":
                (work / "magiskboot").write_bytes(apk.read("lib/x86_64/libmagiskboot.so"))
            (work / "magiskboot").chmod(0o700)
            subprocess.run(["/bin/sh", "patch.sh"], cwd=work, check=True, env=shell_env)
        candidate = (work / "new-boot.img").read_bytes()
        verify(stock, candidate, files)

    output.mkdir(mode=0o700)
    env = output / "magisk"
    env.mkdir()
    for name, data in files.items():
        (env / name).write_bytes(data)
        (env / name).chmod(0o755)
    image = output / "boot-magisk.img"
    with image.open("xb") as out:
        out.write(candidate)
    print(f"Verified {image} ({len(candidate)} bytes) SHA-256 {hashlib.sha256(candidate).hexdigest()}")
    print("No partitions flashed. Check actual boot partition size and slot before use.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("boot", type=Path, help="boot.img from the official unlock OTA")
    parser.add_argument("apk", type=Path, help="Magisk-v30.7.apk")
    parser.add_argument("output", type=Path, help="new output directory outside the checkout")
    parser.add_argument("--adb", metavar="SERIAL", help="run the patcher on this Go with root ADB")
    args = parser.parse_args()
    try:
        prepare(args.boot, args.apk, args.output, args.adb)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError, zlib.error,
            lzma.LZMAError, zipfile.BadZipFile) as error:
        parser.exit(1, f"Preparation failed: {error}\n")


if __name__ == "__main__":
    main()
