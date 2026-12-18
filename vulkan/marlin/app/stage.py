#!/usr/bin/env python3
"""Stage only known, user-supplied ARM64 inputs in an APK build directory."""
import hashlib
from pathlib import Path
import sys

def checked(source, digest):
    data = Path(source).read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise SystemExit("Unrecognized build: " + str(source))
    return data

pixel, stock, out = map(Path, sys.argv[1:])
driver = checked(pixel, 'f6458b294b40e0d60cb89b831207969896e7082d074b357b9705543526997075')
old, new = b'libhardware.so\x00', b'libmarlinhw.so\x00'
if driver.count(old) != 1 or len(new) != len(old):
    raise SystemExit("Unexpected hardware module dependency")
(out / "libmarlin.so").write_bytes(driver.replace(old, new))
for name, digest in [
        ('lib64/libcutils.so', '5df23c6cd93e8241fbaa6a4af1335792aa224a203e25180e4455aec5fdae91c9'),
        ('lib64/libc++.so', 'd75c8f6ce3d52978a751c2afadeb06bb0ba071afe6a5c7166cf3715797eabe6a'),
        ('lib64/libsync.so', 'cf4ae32dea08c27cf908bc0b892edc8a0c61fa148d91eb2b68113760ca8ac634'),
        ('vendor/lib64/libllvm-glnext.so', 'db68f0202dcc07831124bc8b3db040331fd6203cde3baef564a72af2ede78440'),
        ('vendor/lib64/libadreno_utils.so', '90e13fec4325d1fd5381c053000ebc6729c0cf718b91fc0299d52d9af4c00790'),
        ('vendor/lib64/libgsl.so', '8ac63c83e5ba36872db36170e8a1dc83e292f6a7e9ff53f236cb555dcb6d9f39')]:
    (out / Path(name).name).write_bytes(checked(stock / name, digest))
