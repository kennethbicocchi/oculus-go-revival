#!/usr/bin/env python3
"""Offline validation of the exact Marlin driver pair. Never opens an ELF as code."""
import argparse
import hashlib
import os
from pathlib import Path
import runpy
import subprocess
import sys

TARGETS = (
    ("armv7a", 32, "ARM", "lib", "8062d079e3d7a76ec08c0784cbc7a8eeb2ee8730f660f07a8fc2af1699a173cd"),
    ("aarch64", 64, "AArch64", "lib64", "f6458b294b40e0d60cb89b831207969896e7082d074b357b9705543526997075"),
)


def validate(read_elf, tool, system, build, target, hal):
    arch, bits, machine, lib, expected = target
    roots = (system / lib, system / "vendor" / lib)
    digest = hashlib.sha256(hal.read_bytes()).hexdigest()
    if digest != expected:
        raise ValueError(f"{arch}: unknown candidate SHA256={digest}")
    shim = build / arch / "libnativewindow.so"
    _, _, executable = read_elf(tool, build / arch / "test", bits, machine)
    if "hw_get_module" not in executable:
        raise ValueError(f"{arch}: executable lacks gralloc query adapter")
    pending = [hal]
    seen, imports, exports = set(), set(), set()
    log_export = False
    while pending:
        path = pending.pop()
        if path in seen:
            continue
        seen.add(path)
        deps, needs, provides = read_elf(tool, path, bits, machine)
        if path == hal and "HMI" not in provides:
            raise ValueError(f"{arch}: no Android HAL")
        if path.name == "liblog.so":
            log_export = "__android_log_print" in provides
        imports.update(needs)
        exports.update(provides)
        for name in deps:
            if Path(name).name != name or not name.endswith(".so"):
                raise ValueError(f"{arch}: unexpected dependency {name!r}")
            matches = [root / name for root in roots if (root / name).is_file()]
            if name == "libnativewindow.so":
                matches.append(shim)
            if len(matches) != 1:
                raise ValueError(f"{arch}: missing or ambiguous dependency {name}")
            pending.append(matches[0])
    missing = imports - exports
    # Keep this difference visible. Bionic 7.1.1 considers global definitions
    # if there is no matching version definition. Only dlopen can confirm it.
    if missing == {"__android_log_print@LIBLOG"} and log_export:
        print(f"{arch}: stock liblog exports unversioned __android_log_print only, check at runtime")
    elif missing:
        raise ValueError(f"{arch}: unresolved imports: {sorted(missing)}")
    if shim not in seen:
        raise ValueError(f"{arch}: bridge unused")
    print(f"{arch}: {len(seen)-1} dependencies, {len(imports)} strong imports, SHA256={digest}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("system", type=Path, help="extracted stock system containing lib, lib64, vendor")
    p.add_argument("build", type=Path, help="output of build.sh")
    p.add_argument("arm", type=Path)
    p.add_argument("arm64", type=Path)
    p.add_argument("--stage", type=Path, help="optionally copy verified files to a NEW private staging directory")
    args = p.parse_args()
    scripts = Path(os.environ.get("VULKAN_DIR", Path(__file__).resolve().parent.parent))
    read_elf = runpy.run_path(str(scripts / "check.py"))["read_elf"]
    tools = list(Path(os.environ["ANDROID_NDK_HOME"]).glob("toolchains/llvm/prebuilt/*/bin/llvm-readelf"))
    if len(tools) != 1:
        raise ValueError("Expected one NDK llvm-readelf")
    for target, hal in zip(TARGETS, (args.arm, args.arm64)):
        validate(read_elf, str(tools[0]), args.system, args.build, target, hal)
    if args.stage:
        args.stage.mkdir(mode=0o700)
        for (arch, _, _, _, expected), hal in zip(TARGETS, (args.arm, args.arm64)):
            data = hal.read_bytes()
            if hashlib.sha256(data).hexdigest() != expected:
                raise ValueError(f"{arch}: candidate changed since validation")
            dest = args.stage / arch
            dest.mkdir(mode=0o700)
            for name in ("libnativewindow.so", "test"):
                (dest / name).write_bytes((args.build / arch / name).read_bytes())
            (dest / "test").chmod(0o700)
            (dest / "marlin.so").write_bytes(data)
        print(f"Private staging only, do not redistribute: {args.stage}")


if __name__ == "__main__":
    try:
        main()
    except (KeyError, OSError, ValueError, subprocess.CalledProcessError) as err:
        sys.exit(str(err))
