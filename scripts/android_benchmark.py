#!/usr/bin/env python3
"""Measure LabelQt's presented SurfaceView frames on a physical Android device."""

import argparse
from collections import Counter
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time


ROOT = Path(__file__).resolve().parents[1]
PACKAGE = "org.labelqt.mobile"
MODE_FILE = "cache/labelqt-system-refresh"
TIMESTATS = ("shell", "dumpsys", "SurfaceFlinger", "--timestats")
SURFACE = re.compile(r"^SurfaceView\b.*(?<![\w.])" + re.escape(PACKAGE) + r"(?=[/\s\]#@:]|$)")
HISTOGRAM = re.compile(
    r"present(?:2|To)present histogram(?: is as below)?:\s*((?:\d+ms=\d+\s*)+)", re.I
)


def frame_stats(dump: str) -> dict:
    # Android can split one surface into several records when the display rate changes.
    buckets = Counter()
    layers = re.split(r"(?m)^[ \t]*layerName\s*=\s*", dump)
    for layer in layers[1:]:
        name, _, data = layer.partition("\n")
        if not SURFACE.search(name):
            continue
        histogram = HISTOGRAM.search(data)
        if histogram:
            for ms, count in re.findall(r"(\d+)ms=(\d+)", histogram[1]):
                if int(count):
                    buckets[int(ms)] += int(count)

    samples = sum(buckets.values())
    duration = sum(ms * count for ms, count in buckets.items())
    if not duration:
        raise ValueError("No LabelQt SurfaceView frame intervals. Keep moving the image during "
                         "capture and check whether this ROM exposes SurfaceFlinger timestats.")

    def percentile(p):
        seen = 0
        for ms, count in sorted(buckets.items()):
            seen += count
            if seen * 100 >= p * samples:
                return ms

    return {
        "intervals": samples,
        "sampled_ms": duration,
        "estimated_fps": round(1000 * samples / duration, 1),
        "p50_ms": percentile(50),
        "p95_ms": percentile(95),
        "p99_ms": percentile(99),
        "histogram_ms": dict(sorted(buckets.items())),
    }


def find_adb() -> str:
    sdk = Path(os.environ.get("ANDROID_SDK_ROOT") or ROOT / "build/android-tools/sdk")
    binary = sdk / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb")
    return str(binary) if binary.is_file() else shutil.which("adb") or "adb"


def run_adb(command, *args):
    result = subprocess.run([*command, *args], timeout=20, capture_output=True,
                            encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or "ADB command failed: " + " ".join(args))
    return result.stdout.strip()


def refresh_hint(adb, pid):
    try:
        log = adb("logcat", "-d", "--pid=" + pid, "-s", "LabelQtRefresh:I")
    except (RuntimeError, subprocess.TimeoutExpired):
        return None
    hints = re.findall(r"policy=(auto|system) requestedHz=([\d.]+) reportedHz=([\d.]+)", log)
    if not hints:
        return None
    policy, requested, reported = hints[-1]
    return {"policy": policy, "requested_hz": float(requested), "reported_hz": float(reported)}


def capture(adb, seconds: int) -> dict:
    pid = adb("shell", "pidof", PACKAGE)
    if not pid.isdecimal():
        raise RuntimeError("Open LabelQt on the device first.")
    print("Start moving in 3 seconds. Keep moving until STOP.", flush=True)
    time.sleep(3)
    try:
        adb(*TIMESTATS, "-clear", "-enable")
        print(f"GO: {seconds} s", flush=True)
        time.sleep(seconds)
        dump = adb(*TIMESTATS, "-dump")
    finally:
        adb(*TIMESTATS, "-disable")
    print("STOP", flush=True)
    if adb("shell", "pidof", PACKAGE) != pid:
        raise RuntimeError("LabelQt restarted during capture. Please repeat the run.")
    stats = frame_stats(dump)
    # A short burst followed by idle time is not a continuous gesture benchmark.
    if stats["intervals"] < 10 or stats["sampled_ms"] < seconds * 1000 * 0.8:
        raise ValueError("Too little continuous movement. Keep moving throughout capture.")
    return {
        "model": adb("shell", "getprop", "ro.product.model"),
        "android_api": adb("shell", "getprop", "ro.build.version.sdk"),
        "seconds": seconds,
        "last_refresh_hint": refresh_hint(adb, pid),
        **stats,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", default=find_adb())
    parser.add_argument("--serial", help="ADB device serial when more than one device is connected")
    commands = parser.add_subparsers(dest="action", required=True)
    mode = commands.add_parser("mode", help="Change refresh policy on next resume (debug APK only)")
    mode.add_argument("policy", choices=("system", "auto"))
    measure = commands.add_parser("capture", help="Clear and temporarily enable device-wide timestats")
    measure.add_argument("scene", choices=("pan", "pinch", "review", "scroll"))
    measure.add_argument("--seconds", type=int, default=15)
    args = parser.parse_args()
    command = [args.adb]
    if args.serial:
        command += ["-s", args.serial]

    def adb(*params):
        return run_adb(command, *params)

    try:
        if args.action == "mode":
            operation = ("touch",) if args.policy == "system" else ("rm", "-f")
            adb("shell", "run-as", PACKAGE, *operation, MODE_FILE)
            print(f"{args.policy}: send LabelQt to the background and return to activate.")
            return 0
        if not 5 <= args.seconds <= 120:
            parser.error("--seconds must be between 5 and 120")
        stats = capture(adb, args.seconds)
        timestamp = datetime.now(timezone.utc)
        report = {"utc": timestamp.isoformat(), "scene": args.scene, **stats}
        out = ROOT / "build/android/benchmarks" / f"{timestamp:%Y%m%dT%H%M%SZ}-{args.scene}.json"
        out.parent.mkdir(parents=True, exist_ok=True)
        with out.open("x", encoding="utf-8") as file:
            json.dump(report, file, indent=2)
            file.write("\n")
        print(json.dumps({k: v for k, v in report.items() if k != "histogram_ms"}, indent=2))
        print(out)
        return 0
    except KeyboardInterrupt:
        print("Benchmark cancelled.", file=sys.stderr)
        return 130
    except (OSError, RuntimeError, subprocess.TimeoutExpired, ValueError) as error:
        print(f"Benchmark failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
