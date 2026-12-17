#!/usr/bin/env python3
"""Measure successful stereo submissions and verify the physical Go panel rate."""
import argparse
import json
import shlex
from pathlib import Path
import re
import statistics
import subprocess
import time

CLIENTS = {
    "gles": "org.gorevival.hello_xr.api25",
    "pixel": "org.gorevival.hello_xr.pixel",
    "stock": "org.gorevival.hello_xr.stock",
}


def shell(*args):
    return subprocess.check_output(["adb", "shell", *args], text=True, timeout=12).strip()


def verify_binding(proof, package, rate):
    def require(mark, count=1):
        if sum(mark in line for line in proof) != count:
            raise ValueError(f"Expected {count} startup log entries for {mark}")

    require(f"request={rate} result=0")
    require("First stereo SubmitFrame2 accepted")
    for eye in (0, 1):
        require(f"eye={eye} texture=1024x1024 rect=(0.0000 0.0000 1.0000 1.0000)")
    if package == CLIENTS["pixel"]:
        require("client Marlin + shared EGL images")
        require("Vulkan 1.1.87 Adreno")
        require("Vulkan swapchain 1024x1024 x3 shared", 2)
        names = {
            m.group(1)
            for line in proof
            for m in [
                re.search(r"Marlin bound VrApi texture=([1-9][0-9]*) immutable=[01] GL=0$", line)
            ]
            if m
        }
        if len(names) != 6:
            raise ValueError("Expected six distinct shared images")
    elif package == CLIENTS["stock"]:
        require("native VrApi + system Vulkan")
        require("Vulkan 1.0.87 Adreno")
        require("Vulkan swapchain 1024x1024 x3 native", 2)
    else:
        require("Vulkan binding:", 0)


def collect(package, rate, dest, seconds):
    pid = shell("pidof", package)
    if not pid.isdecimal():
        raise RuntimeError("No unique client process")
    proof = shell("logcat -v threadtime -d -s PacificXR:I GoMarlin:I GoPace:I")
    proof = [
        line
        for line in proof.splitlines()
        if re.search(r"\s" + pid + r"\s+\d+ I ", line) and " us=" not in line
    ]
    (dest / "startup.log").write_text("\n".join(proof) + "\n")
    verify_binding(proof, package, rate)
    rows = {}
    deadline = time.monotonic() + seconds + 70
    monitor = []
    began = time.monotonic()
    while time.monotonic() < deadline:
        log = shell("logcat -v threadtime -d -s GoPace:I")
        for line in log.splitlines():
            if not re.search(r"\s" + pid + r"\s+\d+ I GoPace\s*: n=", line):
                continue
            payload = line.partition(": n=")[2]
            r = dict(field.split("=", 1) for field in ("n=" + payload).split())
            n = int(r["n"])
            if n in rows:
                if rows[n] != r:
                    raise ValueError("Client restarted pacing")
                continue
            if len(r["us"].split(",")) != 60:
                raise ValueError("Truncated interval batch")
            rows[n] = r
            with (dest / "frames.log").open("a") as out:
                print("n=" + payload, file=out)
        if shell("pidof", package) != pid:
            raise RuntimeError("Client exited or restarted")
        stats = shell(
            "cat /sys/class/graphics/fb0/dynamic_fps; cat /sys/class/kgsl/kgsl-3d0/gpuclk; "
            "cat /sys/class/kgsl/kgsl-3d0/gpu_busy_percentage; dumpsys battery|grep temperature"
        )
        fields = stats.splitlines()
        if len(fields) < 4:
            raise RuntimeError(
                "Incomplete panel/GPU monitoring. Check the proximity sensor. " + stats
            )
        n = max(rows, default=1)
        t = (int(rows[n]["ns"]) - int(rows[min(rows)]["ns"])) / 1e9 if rows else 0
        monitor.append(
            dict(
                n=n,
                seconds=t,
                hz=int(fields[0]),
                gpu_hz=int(fields[1]),
                gpu_busy=fields[2],
                battery_c=int(fields[3].split()[-1]) / 10,
            )
        )
        (dest / "monitor.json").write_text(json.dumps(monitor, indent=2) + "\n")
        print(package, rate, n, round(t, 1), monitor[-1], flush=True)
        if monitor[-1]["battery_c"] >= 44:
            raise RuntimeError("Battery warming, ending test")
        if t >= 10 and (int(fields[0]) != rate or not rows):
            raise RuntimeError("Display mode did not settle")
        if t >= seconds + 11:
            return
        if time.monotonic() - began > 20 and not rows:
            raise RuntimeError("Missing telemetry")
        time.sleep(7)
    raise RuntimeError("Timed out")


def analyze(path, hz, seconds):
    data = [
        dict(item.split("=", 1) for item in line.split())
        for line in (path / "frames.log").read_text().splitlines()
    ]
    if not data:
        raise ValueError("No frame batches")
    if seconds < 1 or len(data) < 2:
        raise ValueError("Incomplete capture")
    # Validate each pair of batch timestamps. Offsetting errors in different
    # batches can otherwise cancel out over an entire capture.
    for i, row in enumerate(data):
        us = [int(value) for value in row["us"].split(",")]
        if len(us) != 60 or min(us) <= 0:
            raise ValueError("Bad interval batch")
        if not i:
            continue
        prev = data[i - 1]
        if int(row["n"]) - int(prev["n"]) != 60:
            raise ValueError("Missing or duplicated frame batches")
        elapsed = int(row["ns"]) - int(prev["ns"])
        if abs(sum(us) * 1000 - elapsed) > 500 * len(us):
            raise ValueError("Inconsistent monotonic duration")

    def boundary(first, duration):
        start = int(data[first]["ns"])
        for i in range(first + 1, len(data)):
            if int(data[i]["ns"]) - start >= duration * 10**9:
                return i
        raise ValueError("Incomplete capture")

    first = boundary(0, 10)
    end = boundary(first, seconds)
    sample = data[first + 1 : end + 1]
    ns = int(sample[-1]["ns"]) - int(data[first]["ns"])
    periods = [int(us) / 1000 for row in sample for us in row["us"].split(",")]
    if not all(float(row["hz"]) == hz for row in sample):
        raise ValueError("Display rate changed")
    p = sorted(periods)
    tick = 1000 / hz
    readings = json.loads((path / "monitor.json").read_text())
    selected = [x for x in readings if int(data[first]["n"]) <= x["n"] <= int(data[end]["n"])]
    if len(selected) < 1 or any(x["hz"] != hz for x in selected):
        raise ValueError("Panel mode mismatch or no readings")
    values = dict(
        hz=hz,
        frames=len(p),
        seconds=round(ns / 1e9, 3),
        fps=round(len(p) * 1e9 / ns, 3),
        median_ms=statistics.median(p),
        p95_ms=p[(95 * len(p) - 1) // 100],
        p99_ms=p[(99 * len(p) - 1) // 100],
        max_ms=max(p),
        over_1_5_periods=sum(dt > tick * 1.5 for dt in periods),
        over_2_5_periods=sum(dt > tick * 2.5 for dt in periods),
        stale_per_s=round(statistics.mean(float(row["stale"]) for row in sample), 3),
        early_per_s=round(statistics.mean(float(row["early"]) for row in sample), 3),
        tears_per_s=round(statistics.mean(float(row["tears"]) for row in sample), 3),
        panel_samples=len(selected),
        battery_range_c=[
            min(x["battery_c"] for x in selected),
            max(x["battery_c"] for x in selected),
        ],
        max_throttled=max(int(row["throttled"]) for row in sample),
    )
    (path / "result.json").write_text(json.dumps(values, indent=2) + "\n")
    return values


def main():
    p = argparse.ArgumentParser()
    p.add_argument("client", choices=CLIENTS)
    p.add_argument("hz", type=int, choices=(60, 72))
    p.add_argument("output", type=Path)
    p.add_argument("--seconds", type=int, default=120)
    p.add_argument(
        "--resume", action="store_true", help="collect a running client and stop it on exit"
    )
    p.add_argument("--analyze", action="store_true")
    a = p.parse_args()
    if a.seconds < 30:
        p.error("Use at least 30 measured seconds")
    if not a.analyze:
        if shell("getprop ro.product.device") != "pacific":
            raise RuntimeError("Select a Go with ANDROID_SERIAL")
        if shell("getprop sys.hmt.mounted") != "1":
            raise RuntimeError("Wake the headset and keep it mounted for the entire test")
        a.output.mkdir(parents=True, exist_ok=False)
        pkg = CLIENTS[a.client]
        previous = [shell("getprop", key) for key in ("debug.go.hz", "debug.xr.graphicsPlugin")]
        try:
            if not a.resume:
                shell("am force-stop " + pkg)
                shell("setprop debug.go.hz " + str(a.hz))
                shell(
                    "setprop debug.xr.graphicsPlugin "
                    + ("OpenGLES" if a.client == "gles" else "Vulkan2")
                )
                shell("am start -W -n " + pkg + "/android.app.NativeActivity")
                time.sleep(4)
            collect(pkg, a.hz, a.output, a.seconds)
        finally:
            shell("am force-stop " + pkg)
            for key, v in zip(("debug.go.hz", "debug.xr.graphicsPlugin"), previous):
                shell("setprop " + key + " " + shlex.quote(v))
    if a.analyze:
        proof = (a.output / "startup.log").read_text().splitlines()
        verify_binding(proof, CLIENTS[a.client], a.hz)
    print(analyze(a.output, a.hz, a.seconds))


if __name__ == "__main__":
    main()
