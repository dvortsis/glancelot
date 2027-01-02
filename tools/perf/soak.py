#!/usr/bin/env python3
"""F4: a long run of the app as it ships, on Linux and Windows. It steps through photos, compares them, plays an animation and scrolls
grids, while a decoder is ended now and then, and judges the viewer's memory and the source files afterwards.

    python tools/perf/soak.py --exe BUILD/glancelot --driver BUILD/soak --fixtures-tool BUILD/glancelot-perf-fixtures

--trial takes a minute and proves nothing: it only shows that the run works. --fault leak has the app lose memory on purpose; that run
must fail. See tools/perf/README.md.
"""
import argparse
import ctypes
import hashlib
import json
import os
import random
import signal
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from verify_fixtures import verify

MIB = 1024 * 1024
DECODER = "glancelot-decoder"
MANIFEST = Path(__file__).with_name("fixtures-v1.json")
# The app's own rule for its photos (src/app/resource_ledger.cpp and resource_limit_probe.cpp): this share of the memory that is free, or
# what the container allows, without the reserve.
FREE_SHARE, RESERVE = 0.40, 64 * MIB
# No decoder is ended then: a photo is opened once more after that, but an animation that lost its decoder just stops.
SPARED = (None, "start", "end", "open the animation", "play", "pause", "frame step")
NEEDED = ("rounds", "steps", "scrolls", "compares", "compareSteps", "animationFrames", "frameSteps")


# ---- the verdict: no clock, no files, tested by test_soak.py ----
def slope(points):
    """Least squares over (seconds, bytes), in MiB a minute. None when a line can't be drawn."""
    if len(points) < 3:
        return None
    middle = sum(t for t, _ in points) / len(points)
    mean = sum(v for _, v in points) / len(points)
    spread = sum((t - middle) ** 2 for t, _ in points)
    return sum((t - middle) * (v - mean) for t, v in points) / spread * 60 / MIB if spread else None


def last_part(points, seconds):
    return [point for point in points if point[0] >= points[-1][0] - seconds] if points else []


def judge(run, slope_limit, judged_seconds):
    """Every reason why the run failed. `run` is what main() collects."""
    reasons = []
    rise = slope(last_part(run["viewer"], judged_seconds))
    if rise is None:
        reasons.append("samples: too few to draw a line")
    elif rise > slope_limit:
        reasons.append(f"slope: the viewer's memory rises by {rise:.3f} MiB a minute, at most {slope_limit:.3f} is allowed")
    if run["peak"] <= 0 or run["peak"] > run["limit"] + run["overhead"]:
        reasons.append(f"peak: {run['peak'] / MIB:.0f} MiB, at most {run['limit'] / MIB:.0f} + {run['overhead'] / MIB:.0f} MiB is allowed")
    reasons += [f"source files: {change}" for change in run["changes"]]
    counts = run["counts"]
    reasons += [f"coverage: no {name}" for name in NEEDED if counts.get(name, 0) < 1]
    if not counts.get("done"):
        reasons.append("coverage: the steps didn't come to their end")
    if run["ended"] < 1 or run["came_back"] < 1:
        reasons.append(f"coverage: {run['ended']} decoders ended, {run['came_back']} came after that")
    if counts.get("lost", 0) or counts.get("timeouts", 0) or counts.get("errors"):
        reasons.append(f"steps: {counts.get('lost', 0)} photos didn't come back, late: {counts.get('late')}, errors: {counts.get('errors')}")
    if counts.get("failed", 0) > 4 * run["ended"]:  # one decoder can take the photos of four panes with it
        reasons.append(f"steps: {counts['failed']} photos failed, more than the {run['ended']} ended decoders explain")
    if run["exit_code"] != 0:
        reasons.append(f"exit: the app ended with {run['exit_code']}")
    return reasons


# ---- the system ----
class Linux:
    def memory(self, pid):
        """(resident now, largest so far, without files) in bytes, or None when the process is gone."""
        try:
            lines = dict(line.split(":", 1) for line in Path(f"/proc/{pid}/status").read_text().splitlines() if ":" in line)
            return tuple(int(lines[name].split()[0]) * 1024 for name in ("VmRSS", "VmHWM", "RssAnon"))
        except (OSError, KeyError):
            return None

    def decoders(self, parent):
        found = []
        for entry in Path("/proc").iterdir():
            if not entry.name.isdigit():
                continue
            try:
                # The name is in brackets and can hold anything, so the fields are counted from the last one.
                owner = int((entry / "stat").read_text().rsplit(")", 1)[1].split()[1])
                if owner == parent and Path(os.readlink(entry / "exe")).name.startswith(DECODER):
                    found.append(int(entry.name))
            except (OSError, IndexError, ValueError):
                continue
        return found

    def limit(self):
        lines = dict(line.split(":", 1) for line in Path("/proc/meminfo").read_text().splitlines())
        bounds = [int(int(lines["MemAvailable"].split()[0]) * 1024 * FREE_SHARE)]
        for name in ("memory.max", "memory/memory.limit_in_bytes"):
            try:
                value = int((Path("/sys/fs/cgroup") / name).read_text())
            except (OSError, ValueError):  # "max" too
                continue
            if RESERVE <= value <= 1 << 50:
                bounds.append(value)
        return min(bounds) - RESERVE


class Windows:
    class Counters(ctypes.Structure):
        _fields_ = [("cb", ctypes.c_uint32), ("faults", ctypes.c_uint32)] + [(name, ctypes.c_size_t) for name in (
            "peak", "now", "paged_peak", "paged", "nonpaged_peak", "nonpaged", "pagefile", "pagefile_peak", "private")]

    class Entry(ctypes.Structure):
        _fields_ = [("size", ctypes.c_uint32), ("usage", ctypes.c_uint32), ("pid", ctypes.c_uint32), ("heap", ctypes.c_size_t),
                    ("module", ctypes.c_uint32), ("threads", ctypes.c_uint32), ("parent", ctypes.c_uint32), ("priority", ctypes.c_long),
                    ("flags", ctypes.c_uint32), ("name", ctypes.c_wchar * 260)]

    class Status(ctypes.Structure):
        _fields_ = [("size", ctypes.c_uint32), ("load", ctypes.c_uint32)] + [(name, ctypes.c_uint64) for name in (
            "total", "available", "page_total", "page_available", "virtual_total", "virtual_available", "extended")]

    def __init__(self):
        self.api = ctypes.WinDLL("kernel32", use_last_error=True)
        for name, result, arguments in (
                ("OpenProcess", ctypes.c_void_p, (ctypes.c_uint32, ctypes.c_int, ctypes.c_uint32)),
                ("CloseHandle", ctypes.c_int, (ctypes.c_void_p,)),
                ("K32GetProcessMemoryInfo", ctypes.c_int, (ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32)),
                ("CreateToolhelp32Snapshot", ctypes.c_void_p, (ctypes.c_uint32, ctypes.c_uint32)),
                ("Process32FirstW", ctypes.c_int, (ctypes.c_void_p, ctypes.c_void_p)),
                ("Process32NextW", ctypes.c_int, (ctypes.c_void_p, ctypes.c_void_p)),
                ("GlobalMemoryStatusEx", ctypes.c_int, (ctypes.c_void_p,))):
            function = getattr(self.api, name)
            function.restype, function.argtypes = result, arguments

    def memory(self, pid):
        handle = self.api.OpenProcess(0x1000, 0, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            return None
        counters = self.Counters(cb=ctypes.sizeof(self.Counters))
        known = self.api.K32GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.cb)
        self.api.CloseHandle(handle)
        return (counters.now, counters.peak, counters.private) if known and counters.now else None

    def decoders(self, parent):
        snapshot = self.api.CreateToolhelp32Snapshot(2, 0)  # TH32CS_SNAPPROCESS
        entry, found = self.Entry(size=ctypes.sizeof(self.Entry)), []
        more = self.api.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            if entry.parent == parent and entry.name.lower().startswith(DECODER):
                found.append(entry.pid)
            more = self.api.Process32NextW(snapshot, ctypes.byref(entry))
        self.api.CloseHandle(snapshot)
        return found

    def limit(self):
        status = self.Status(size=ctypes.sizeof(self.Status))
        if not self.api.GlobalMemoryStatusEx(ctypes.byref(status)):
            raise ctypes.WinError(ctypes.get_last_error())
        return int(status.available * FREE_SHARE) - RESERVE


# ---- the sources ----
def animated_gif(frames=100, width=320, height=240):
    """Bands that move down. With 7-bit colours and the table cleared every 80 pixels, each LZW code is one byte."""
    out = [b"GIF89a", struct.pack("<HHBBB", width, height, 0xF6, 0, 0), b"".join(bytes((i * 2, 255 - i * 2, i)) for i in range(128)),
           b"\x21\xff\x0bNETSCAPE2.0\x03\x01\0\0\0"]
    colours = bytes(range(128)) * (width // 128 + 2)
    for frame in range(frames):
        codes = bytearray()
        for y in range(height):
            row = colours[(y + frame) % 128:][:width]
            for x in range(0, width, 80):
                codes += b"\x80" + row[x:x + 80]
        codes += b"\x81"
        out.append(b"\x21\xf9\x04\x04" + struct.pack("<H", 5) + b"\0\0" + b"\x2c" + struct.pack("<HHHHB", 0, 0, width, height, 0) + b"\x07")
        out += [bytes((len(codes[at:at + 255]),)) + codes[at:at + 255] for at in range(0, len(codes), 255)]
        out.append(b"\0")
    return b"".join(out) + b"\x3b"


def hashes(roots):
    found = {}
    for root in roots:
        for path in sorted(root.rglob("*")):
            if path.is_file():
                with path.open("rb") as source:
                    found[f"{root.name}/{path.relative_to(root).as_posix()}"] = hashlib.file_digest(source, "sha256").hexdigest()
    return found


def changes(before, after):
    return ([f"{name} is gone" for name in before if name not in after] + [f"{name} is new" for name in after if name not in before]
            + [f"{name} changed" for name in before if name in after and before[name] != after[name]])


def first_photo(folder):
    return str(min(path for path in folder.iterdir() if path.suffix == ".png"))


# ---- the run ----
def read_progress(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):  # not there yet, or just being replaced
        return None


def start_xvfb():
    server = subprocess.Popen(["Xvfb", "-displayfd", "1", "-screen", "0", "1280x1024x24", "-nolisten", "tcp", "-noreset"],
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    return server, ":" + server.stdout.readline().strip()


def watch(args, system, plan, environment, work, seconds):
    """Runs the app once and collects what judge() needs."""
    progress_file, log = Path(plan["progress"]), work / "app.log"
    report_file = work / "report.json"
    run = {"viewer": [], "private": [], "decoders": [], "rests": [], "peak": 0, "decoder_peak": 0, "overhead": 0, "ended": 0, "came_back": 0,
           "counts": {}, "limit": system.limit()}
    command = [str(args.exe), "--no-resume", "--report", str(report_file), "--quit-after", str((seconds + 20) * 1000)]
    chance = random.Random(1)
    with log.open("wb") as output:
        app = subprocess.Popen(command, env=environment, stdout=output, stderr=output, cwd=work)
        began = time.monotonic()
        next_sample, next_end = 0.0, args.end_every
        rests, rest_at, known = 0, None, set()
        try:
            while app.poll() is None:
                now = time.monotonic() - began
                if now > seconds + 180:
                    break
                counts = read_progress(progress_file) or run["counts"]
                run["counts"] = counts
                if not run["overhead"] and counts.get("phase") == "start" and now > 2:
                    run["overhead"] = (system.memory(app.pid) or (0,))[0]  # the window without a photo
                if counts.get("rests", 0) > rests:
                    rests, rest_at = counts["rests"], now + 1
                if rest_at is not None and now >= rest_at:
                    at_rest = system.memory(app.pid)
                    if at_rest:
                        run["rests"].append((now, at_rest[0]))
                    rest_at = None
                alive = system.decoders(app.pid)
                run["came_back"] += sum(1 for pid in alive if pid not in known) if run["ended"] else 0
                known.update(alive)
                if now >= next_sample and not counts.get("done"):
                    next_sample += args.sample_every
                    viewer = system.memory(app.pid)
                    sizes = [size for size in map(system.memory, alive) if size]
                    if viewer:
                        run["viewer"].append((now, viewer[0]))
                        run["private"].append((now, viewer[2]))
                        run["decoders"].append((now, sum(size[0] for size in sizes)))
                        run["peak"] = max(run["peak"], viewer[1])
                        run["decoder_peak"] = max([run["decoder_peak"]] + [size[1] for size in sizes])
                        print(f"{now:7.1f} s  viewer {viewer[0] / MIB:7.1f} MiB  decoders {len(sizes)}: {run['decoders'][-1][1] / MIB:7.1f} MiB"
                              f"  {counts.get('phase', '')}", flush=True)
                if now >= next_end and alive and counts.get("phase") not in SPARED:
                    victim = chance.choice(alive)
                    if victim in system.decoders(app.pid):  # still a decoder of this very app
                        try:
                            os.kill(victim, signal.SIGTERM if os.name == "nt" else signal.SIGKILL)
                            run["ended"] += 1
                            print(f"{now:7.1f} s  ended decoder {victim} during: {counts['phase']}", flush=True)
                        except OSError:
                            pass  # it has just ended by itself
                    next_end = now + args.end_every
                time.sleep(0.2)
        finally:
            if app.poll() is None:
                app.kill()
                print("The app didn't close in time and was ended.", flush=True)
            run["exit_code"] = app.wait()
    run["counts"] = read_progress(progress_file) or run["counts"]
    run["report"] = read_progress(report_file) or {}
    run["log"] = log.read_text(encoding="utf-8", errors="replace")
    return run


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", type=Path, required=True, help="the app, with its decoder beside it")
    parser.add_argument("--driver", type=Path, required=True, help="the folder that holds generic/ with the soak driver")
    parser.add_argument("--fixtures-tool", type=Path, help="glancelot-perf-fixtures; makes the photos anew")
    parser.add_argument("--fixtures", type=Path, help="photos that the tool made before, instead of --fixtures-tool")
    parser.add_argument("--output", type=Path, help="a file for all numbers, as JSON")
    parser.add_argument("--minutes", type=float, default=30)
    parser.add_argument("--trial", action="store_true", help="a minute with tiny photos; proves nothing")
    parser.add_argument("--fault", choices=["leak"], help="lose memory on purpose, four times as fast as allowed; must fail")
    parser.add_argument("--slope-limit", type=float, help="MiB a minute; 0.1 (1 MiB in ten minutes), or 60 with --trial")
    parser.add_argument("--sample-every", type=float, help="seconds; 10, or 1 with --trial")
    parser.add_argument("--end-every", type=float, help="seconds between two ended decoders; 120, or 12 with --trial")
    parser.add_argument("--xvfb", action="store_true", help="Linux: draw through Mesa on an X server of its own instead of offscreen")
    args = parser.parse_args()
    if (args.fixtures is None) == (args.fixtures_tool is None):
        parser.error("name either --fixtures-tool or --fixtures")
    if not 0.5 <= args.minutes <= 55:
        parser.error("--minutes is between 0.5 and 55")  # the app closes by itself after an hour at most
    args.exe, args.driver = args.exe.resolve(strict=True), args.driver.resolve(strict=True)
    seconds = 60 if args.trial else int(args.minutes * 60)
    slope_limit = args.slope_limit if args.slope_limit is not None else 60 if args.trial else 0.1
    args.sample_every = args.sample_every or (1 if args.trial else 10)
    args.end_every = args.end_every or (12 if args.trial else 120)
    system = Windows() if os.name == "nt" else Linux()
    if args.trial:
        print("TRIAL: one minute with tiny photos. It shows that the run works and proves nothing about memory.")

    with tempfile.TemporaryDirectory(prefix="glancelot-soak-", ignore_cleanup_errors=True) as folder:
        work = Path(folder).resolve()
        if args.fixtures_tool:
            photos = work / "photos"
            subprocess.run([str(args.fixtures_tool.resolve()), str(MANIFEST), str(photos)] + (["--smoke"] if args.trial else []),
                           check=True, env=dict(os.environ, QT_QPA_PLATFORM="offscreen"))
        else:
            photos = args.fixtures.resolve(strict=True)
        index = verify(photos, MANIFEST)
        animation = work / "animation"
        animation.mkdir()
        (animation / "animation.gif").write_bytes(animated_gif())
        before = hashes([photos, animation])
        plan = {"seconds": seconds, "driver": str(Path(__file__).with_name("soak_driver.qml").resolve()), "progress": str(work / "progress.json"),
                "photos": str(min((photos / "images").iterdir())), "photoCount": len(list((photos / "images").iterdir())),
                "animation": str(animation / "animation.gif"),
                "folders": [{"photo": first_photo(photos / group["path"]), "count": group["actual_entries"]}
                            for group in index["mixed_folders"] if group["requested_entries"] <= 10000],
                "leakPerMinute": 4 * slope_limit if args.fault else 0}
        (work / "plan.json").write_text(json.dumps(plan), encoding="utf-8")
        # The app chooses how its QML engine runs, unless these are set. CTest and a shell can have them.
        environment = {name: value for name, value in os.environ.items() if not name.upper().startswith("QV4_")}
        environment.update(GLANCELOT_SOAK_PLAN=str(work / "plan.json"), GLANCELOT_CONFIG_DIR=str(work / "config"),
                           QT_QPA_GENERIC_PLUGINS="glancelot-soak", QT_PLUGIN_PATH=str(args.driver))
        server = None
        if os.name != "nt":
            environment.update(XDG_CACHE_HOME=str(work / "cache"), XDG_DATA_HOME=str(work / "data"), XDG_STATE_HOME=str(work / "state"))
            if args.xvfb:
                server, display = start_xvfb()
                environment.update(DISPLAY=display, QT_QPA_PLATFORM="xcb", LIBGL_ALWAYS_SOFTWARE="1")
            elif not environment.get("DISPLAY") and not environment.get("WAYLAND_DISPLAY"):
                environment.setdefault("QT_QPA_PLATFORM", "offscreen")
        try:
            run = watch(args, system, plan, environment, work, seconds)
        finally:
            if server:
                server.terminate()
                server.wait()
        run["changes"] = changes(before, hashes([photos, animation]))

    judged = seconds * 2 / 3  # the last 20 of 30 minutes
    reasons = judge(run, slope_limit, judged)
    counts, report = run["counts"], run["report"]
    show = lambda value: "not known" if value is None else f"{value:+.3f} MiB a minute"
    print("\nWhat was done: " + ", ".join(f"{name} {counts.get(name, 0)}" for name in NEEDED + ("failed", "recovered", "lost", "timeouts")))
    print(f"Decoders: {run['ended']} ended, {run['came_back']} came after the first of them, the largest had {run['decoder_peak'] / MIB:.0f} MiB")
    print(f"Viewer: {run['overhead'] / MIB:.0f} MiB before the first photo, {run['peak'] / MIB:.0f} MiB at most, "
          f"{run['limit'] / MIB:.0f} + {run['overhead'] / MIB:.0f} MiB allowed")
    print(f"Slope of the last {judged / 60:.1f} minutes: {show(slope(last_part(run['viewer'], judged)))}, allowed {slope_limit:+.3f}")
    print(f"  of its private memory: {show(slope(last_part(run['private'], judged)))}")
    print(f"  of its decoders: {show(slope(last_part(run['decoders'], judged)))}")
    print(f"  at the end of each round ({len(last_part(run['rests'], judged))} samples): {show(slope(last_part(run['rests'], judged)))}")
    print(f"Source files: {len(before)}, {len(run['changes'])} changes")
    print(f"Drawn with: {json.dumps(report.get('rhi'))}; QML engine: {json.dumps(report.get('qml_made_with'))}")
    if args.output:
        args.output.write_text(json.dumps({"trial": args.trial, "fault": args.fault, "seconds": seconds, "slope_limit": slope_limit,
                                           "reasons": reasons, **{name: value for name, value in run.items() if name != "log"}}, indent=1),
                               encoding="utf-8")
    for reason in reasons:
        print("FAILED " + reason)
    if reasons:
        print("The last lines of the app's own output:\n" + "\n".join(run["log"].splitlines()[-20:]))
    else:
        print("PASSED" + (", but a trial proves nothing" if args.trial else ""))
    return 1 if reasons else 0


if __name__ == "__main__":
    sys.exit(main())
