#!/usr/bin/env python3
"""Measurement only, never merged: run the whole suite several times with one build, and keep each run's results.

    python scripts/ci/measure_runs.py --build-dir build --out measure [--runs 5] [--ctest-report scripts/ci/ctest_report.py]

Each run is `ctest_report.py run`, exactly as the gate starts it. <out>/<n>/ gets tests.log, LastTest.log, ctest-junit.xml,
the QTest result files, memory.txt (free MB every 5 s) and run.json. The first red run ends the measurement: its failed
tests run once more, one at a time (<out>/<n>-alone/), which says whether the other tests were the cause. <out>/result.txt
is written last: GREEN or RED, with the reason. The exit code is 0 only for GREEN.
"""
import argparse
import ctypes
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

SHOWN = re.compile(r"Test +#\d+: |tests passed|tests failed|Total Test time|^ERROR|^FAIL!|^Retrying|at a time, then|passed only on a retry")


def free_megabytes():
    if os.name != "nt":
        text = Path("/proc/meminfo").read_text(encoding="ascii")
        return int(re.search(r"^MemAvailable:\s+(\d+)", text, re.M)[1]) // 1024

    class Status(ctypes.Structure):
        _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [(f"value{i}", ctypes.c_ulonglong) for i in range(7)]
    status = Status(length=ctypes.sizeof(Status))
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
        raise ctypes.WinError()
    return status.value1 >> 20  # ullAvailPhys


def suite(options, folder, extra):
    """Run ctest_report.py once, keep what it leaves, and return its exit code."""
    folder.mkdir(parents=True)
    build, samples, done = Path(options.build_dir), [], threading.Event()

    def sample():
        while True:
            samples.append((time.strftime("%H:%M:%S"), free_megabytes()))
            if done.wait(5):
                return
    sampler = threading.Thread(target=sample, daemon=True)
    sampler.start()
    start = time.monotonic()
    command = [sys.executable, options.ctest_report, "run", "--build-dir", options.build_dir, *extra]
    with open(folder / "tests.log", "w", encoding="utf-8", newline="\n") as log:
        process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        for raw in process.stdout:
            line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            log.write(line + "\n")
            if SHOWN.search(line):
                print(line, flush=True)
        code = process.wait()
    seconds = round(time.monotonic() - start, 1)
    done.set()
    sampler.join()
    logs = build / "Testing" / "Temporary"
    for path in [logs / "LastTest.log", logs / "LastTestsFailed.log", build / "ctest-junit.xml", *build.glob("*-results.txt")]:
        if path.exists():
            shutil.copy2(path, folder / path.name)
    (folder / "memory.txt").write_text("".join(f"{at} {free}\n" for at, free in samples), encoding="ascii")
    (folder / "run.json").write_text(json.dumps({"exit": code, "seconds": seconds, "least_free_mb": min(free for _, free in samples)}),
                                     encoding="ascii")
    return code


def main():
    for stream in (sys.stdout, sys.stderr):  # a test's text may not fit the console's code page
        stream.reconfigure(errors="backslashreplace")
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--ctest-report", default=str(Path(__file__).with_name("ctest_report.py")))
    options = parser.parse_args()
    out, result = Path(options.out), f"GREEN: {options.runs} runs"
    ctest = ["--", "--output-on-failure", "--output-junit", "ctest-junit.xml"]
    for number in range(1, options.runs + 1):
        print(f"\n===== Measurement, run {number} of {options.runs} (not a gate) =====", flush=True)
        code = suite(options, out / str(number), ctest)
        if code == 0:
            continue
        failed = out / str(number) / "LastTestsFailed.log"
        names = sorted({line.partition(":")[2].strip() for line in failed.read_text(encoding="utf-8").splitlines()} - {""}) if failed.exists() else []
        result = f"RED: run {number}, exit code {code}, failed: {', '.join(names) or 'no test (see tests.log)'}"
        if names:
            print("\n===== The failed tests once more, one at a time =====", flush=True)
            alone = suite(options, out / f"{number}-alone", ["--jobs", "1", *ctest, "-R", f"^({'|'.join(map(re.escape, names))})$"])
            result += f". Alone: {'they pass' if alone == 0 else 'red again'}"
        break
    (out / "result.txt").write_text(result + "\n", encoding="utf-8")
    print(f"\n===== Measurement {result} =====", flush=True)
    return 0 if result.startswith("GREEN") else 1


if __name__ == "__main__":
    sys.exit(main())
