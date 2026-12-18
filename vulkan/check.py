#!/usr/bin/env python3
"""Screen a Qualcomm HAL against a local copy of Pacific's libraries. No adb or execution."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


def read_elf(tool, path, bits, machine):
    raw = subprocess.check_output([tool, "-Whd", "--dyn-syms", str(path)], text=True,
                                  env=dict(os.environ, LC_ALL="C"))
    if not (re.search(rf"Class:\s+ELF{bits}\s", raw) and
            re.search(rf"Machine:\s+{machine}\s", raw) and
            re.search(r"Type:\s+DYN\s", raw)):
        raise ValueError(f"{path}: expected ELF{bits} {machine} shared object")
    imports, exports = set(), set()
    for line in raw.splitlines():
        fields = line.split()
        if len(fields) < 8 or fields[4] not in ("GLOBAL", "WEAK"):
            continue
        name = fields[7]
        if fields[6] == "UND":
            if fields[4] == "GLOBAL":
                imports.add(name)
        elif fields[5] in ("DEFAULT", "PROTECTED"):
            exports.add(name.replace("@@", "@"))
            if "@@" in name:
                exports.add(name.split("@")[0])
    return re.findall(r"\(NEEDED\).*?\[(.*?)\]", raw), imports, exports


def check(tool, system, hal, bits, machine):
    lib = "lib64" if bits == 64 else "lib"
    paths = [system/lib, system/"vendor"/lib]
    todo, seen = [hal], set()
    imports, exports = set(), set()
    print(f"ELF{bits} {hal} SHA256={hashlib.sha256(hal.read_bytes()).hexdigest()}", flush=True)
    while todo:
        path = todo.pop()
        if path in seen:
            continue
        seen.add(path)
        deps, needs, provides = read_elf(tool, path, bits, machine)
        if path == hal and "HMI" not in provides:
            raise ValueError(f"{path}: missing Android HMI export")
        imports.update(needs)
        exports.update(provides)
        for name in deps:
            if not re.fullmatch(r"[a-zA-Z0-9_.+-]+\.so", name):
                raise ValueError(f"{path}: unexpected dependency {name!r}")
            found = [p/name for p in paths if (p/name).is_file()]
            if len(found) != 1:
                raise ValueError(f"{path}: missing or ambiguous {name}")
            todo.append(found[0])
    missing = sorted(imports - exports)
    if missing:
        raise ValueError(f"{len(missing)} unmatched imports, first 12: {missing[:12]}")
    print(f"{len(seen)-1} dependencies, {len(imports)} distinct strong imports matched")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("system", type=Path, help="stock tree containing lib, lib64 and vendor")
    parser.add_argument("--arm", type=Path)
    parser.add_argument("--arm64", type=Path)
    parser.add_argument("--readelf", default=shutil.which("llvm-readelf") or "readelf")
    args = parser.parse_args()
    if bool(args.arm) != bool(args.arm64):
        parser.error("provide both --arm and --arm64 or neither")
    failed = False
    for bits, machine, path, lib in [(32, "ARM", args.arm, "lib"), (64, "AArch64", args.arm64, "lib64")]:
        hal = path or args.system/"vendor"/lib/"hw/vulkan.msm8996.so"
        try:
            check(args.readelf, args.system, hal.resolve(), bits, machine)
        except (OSError, ValueError, subprocess.CalledProcessError) as error:
            print(f"ELF{bits}: {error}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
