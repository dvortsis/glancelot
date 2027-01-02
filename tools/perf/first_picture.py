"""Compare how soon an opened photo is there in two builds of one commit: as it is, and without a change that a patch takes back.

One call builds both, generates the photos, measures in turns (without, with, without, ...) and prints one table. --build-only and
--measure-only do the two halves, for a machine where the build and the screen need different sessions. Generated photos only.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path
from replay import digest, provenance
from validate_report import validate
from verify_fixtures import verify

WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""
VARIANTS = ("without", "with")
VIEWS = (2048, 3840)
SIZES = ("24mp", "45mp")
SOURCES = ("app", "assets", "cmake", "include", "scripts", "src", "tests", "tools", "translations", "ui",
           "CMakeLists.txt", "LICENSE", "THIRD_PARTY_NOTICES.md")  # what the Dockerfile takes
MANIFEST = Path(__file__).with_name("fixtures-photos-v1.json")
MARKER = ".glancelot-first-picture"
UNUSABLE, HIT = 2 | 4 | 16, 1  # cancelled, failed or stale; from the cache


def percentile(values, percent):
    return sorted(values)[(len(values) * percent + 99) // 100 - 1]  # nearest rank, as in the reports


def run(command, log, **options):
    with log.open("wb") as out:
        code = subprocess.run([str(part) for part in command], stdout=out, stderr=subprocess.STDOUT, check=False, **options).returncode
    if code:
        print("\n".join(log.read_text(encoding="utf-8", errors="replace").splitlines()[-60:]), flush=True)
        raise RuntimeError("%s failed with %d" % (command[0], code))


def remove(work, name):
    path = work / name
    if not (work / MARKER).is_file() or path.parent != work or path.is_symlink():
        raise RuntimeError("will not remove anything outside of the work folder")
    if path.exists():
        shutil.rmtree(path)


def take_back(source, patch):
    """Applies the patch to a copied source, which is no Git repository. The container has no Git, and Windows no patch."""
    # A checkout on Windows can give the patch and the source other line ends, and neither tool would match them.
    plain = source.parent / "without.patch"
    plain.write_bytes(patch.read_bytes().replace(b"\r\n", b"\n"))
    for name in set(re.findall(r"^(?:---|\+\+\+) [ab]/(.+)$", plain.read_bytes().decode("utf-8"), re.M)):
        path = source / name
        if path.resolve().is_relative_to(source) and path.is_file():
            path.write_bytes(path.read_bytes().replace(b"\r\n", b"\n"))
    if shutil.which("git"):
        command = ["git", "apply", "--whitespace=nowarn", plain]
    else:
        command = ["patch", "-p1", "--batch", "--forward", "-i", plain]
    run(command, source.parent / "patch.txt", cwd=source, env=os.environ | {"GIT_CEILING_DIRECTORIES": source.parent.as_posix()})


def build(repo, work, patch, commit, cmake_args):
    begun = time.monotonic()
    for variant in VARIANTS:
        source, output = work / ("src-" + variant), work / ("build-" + variant)
        remove(work, source.name)
        source.mkdir()
        for name in SOURCES:
            (shutil.copytree if (repo / name).is_dir() else shutil.copy2)(repo / name, source / name)
        if variant == "without":
            before = (source / "src/app/viewer_controller.cpp").read_bytes()
            take_back(source, patch)
            if before.replace(b"\r\n", b"\n") == (source / "src/app/viewer_controller.cpp").read_bytes():
                raise RuntimeError("the patch changed nothing in the viewer")
        run(["cmake", "-S", source, "-B", output, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=ON",
             "-DGLANCELOT_GIT_SHA=" + commit, *cmake_args], work / "configure.txt")
        run(["cmake", "--build", output, "--parallel", "8", "--target", "glancelot", "glancelot-decoder"], work / "make.txt")
    run(["cmake", "-S", repo / "tools/perf", "-B", work / "build-tools", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", *cmake_args], work / "configure.txt")
    run(["cmake", "--build", work / "build-tools"], work / "make.txt")
    print("both builds of %s in %d s" % (commit, time.monotonic() - begun), flush=True)


def photos(work, steps, tiles):
    for name in ("fixtures", "media", "runs"):
        remove(work, name)
    environment = os.environ | {"QT_QPA_PLATFORM": "offscreen"}
    run([work / "build-tools" / ("glancelot-perf-fixtures" + EXE), MANIFEST, work / "fixtures"], work / "fixtures.txt", env=environment)
    verify(work / "fixtures", MANIFEST)
    images = {size: work / "fixtures/images" / (size + ".jpg") for size in (*SIZES, "67mp")}
    print("photos: " + ", ".join("%s %.1f MB" % (size, path.stat().st_size / 1e6) for size, path in images.items()), flush=True)
    media = work / "media"
    for folder in ("steps", "large", "tiles"):
        (media / folder).mkdir(parents=True)
    # The view changes with each step, the size with every second one, so each of the four comes equally often.
    for index, size in enumerate(["24mp"] + [SIZES[n // 2 % 2] for n in range(steps)]):
        shutil.copyfile(images[size], media / "steps" / ("p%02d-%s.jpg" % (index, size)))
    shutil.copyfile(images["24mp"], media / "large" / "p00-24mp.jpg")
    shutil.copyfile(images["67mp"], media / "large" / "p01-67mp.jpg")
    for index in range(tiles):
        shutil.copyfile(images["24mp"], media / "tiles" / ("t%02d.jpg" % index))
    for path in media.rglob("*.jpg"):
        digest(path)  # read once, so that the first build doesn't pay for the disk
    return media


class Viewer:
    """One run of the viewer with the paced-v1 driver (src/app/perf_replay.hpp)."""
    def __init__(self, work, variant, first, steps, pause, build_name, views=VIEWS, tiles=None):
        runs = work / "runs"
        runs.mkdir(exist_ok=True)
        self.folder = runs / ("%03d-%s" % (len(list(runs.iterdir())), variant))
        (self.folder / "config").mkdir(parents=True)
        self.steps = steps
        self.program = work / ("build-" + variant)
        environment = os.environ.copy()
        for name in ("QT_QPA_PLATFORM", "QT_QUICK_BACKEND", "QT_PLUGIN_PATH"):
            environment.pop(name, None)
        if not WINDOWS:  # no screen there: the decoder is the same, the drawing isn't
            environment.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
        environment.update(GLANCELOT_CONFIG_DIR=str(self.folder / "config"), QML_DISK_CACHE_PATH=str(work / ("qml-" + variant)),
                           GLANCELOT_PERF_REPLAY="paced-v1", GLANCELOT_PERF_REPLAY_STEPS=str(steps),
                           GLANCELOT_PERF_REPLAY_PAUSE_MS=str(pause), GLANCELOT_PERF_REPLAY_VIEWS=",".join(map(str, views)),
                           GLANCELOT_PERF_REPLAY_TILES=str(tiles or ""), GLANCELOT_PERF_REPLAY_RESULT=str(self.folder / "verdict.json"),
                           GLANCELOT_PERF_FIXTURE_ID="glancelot-perf-photos-v1", GLANCELOT_PERF_BUILD=build_name)
        self.log = (self.folder / "viewer.log").open("wb")
        self.process = subprocess.Popen([str(self.program / ("glancelot" + EXE)), "--no-resume", "--perf-report", str(self.folder / "perf.json"),
                                         "--theme", "slate-ice", "--theme-mode", "dark", "--window-size", "1180x780", str(first)],
                                        env=environment, stdout=self.log, stderr=subprocess.STDOUT)

    def rows(self, timeout):
        """The photos of this run: size, view, and in milliseconds the time to the picture, the start of the decoder and the pause."""
        try:
            code = self.process.wait(timeout)
        finally:
            if self.process.poll() is None:
                self.process.kill()
                self.process.wait()
            self.log.close()
        verdict = self.folder / "verdict.json"
        reason = json.loads(verdict.read_text(encoding="utf-8"))["reason"] if verdict.is_file() else "no verdict"
        if code or reason != "ok":
            print((self.folder / "viewer.log").read_text(encoding="utf-8", errors="replace")[-4000:], flush=True)
            raise RuntimeError("the viewer ended with %d: %s" % (code, reason))
        photos_seen = json.loads(verdict.read_text(encoding="utf-8"))["photos"]
        report = validate(json.loads((self.folder / "perf.json").read_text(encoding="utf-8")))
        if report["dropped"] or len(photos_seen) != self.steps:
            raise RuntimeError("the trace or the verdict is incomplete")
        return [measured(photo, later, report["spans"]) for photo, later in zip(photos_seen, photos_seen[1:] + [None])]


def measured(photo, later, spans):
    """From the start of the photo's first decode_queue to the end of its first decode that made a picture."""
    def mine(stage):
        return [s for s in spans if s["stage"] == stage and s["start_ns"] >= photo["asked_ns"] and (later is None or s["start_ns"] < later["asked_ns"])]
    queued, decoded = mine("decode_queue"), [s for s in mine("decode") if not s["flags"] & UNUSABLE]
    newest = max((s["generation"] for s in queued), default=0)  # not the last photo's full detail, which can still begin here
    queued, decoded = ([s for s in spans_of if s["generation"] == newest] for spans_of in (queued, decoded))
    if not queued or not decoded or any(s["flags"] & HIT for s in decoded):
        raise RuntimeError("%s has no decode of its own in the trace" % photo["name"])
    first = min(decoded, key=lambda s: s["start_ns"])
    waiting = min(queued, key=lambda s: s["start_ns"])
    return {"size": photo["name"].split("-")[1].split(".")[0], "view": photo["view"], "pause": photo["pause_ns"] / 1e6,
            "picture": (first["end_ns"] - waiting["start_ns"]) / 1e6, "start": (waiting["end_ns"] - waiting["start_ns"]) / 1e6,
            "tiles": [photo[key] for key in ("tiles_active", "tiles_pending", "tiles_left")]}


def waiting_decoders(program):
    """The processes `glancelot-decoder --ahead` of this build that run now, with their memory in MiB."""
    decoder = program / ("glancelot-decoder" + EXE)
    found = []
    if WINDOWS:
        query = ("Get-CimInstance Win32_Process -Filter \"Name='glancelot-decoder.exe'\" | Select-Object ProcessId,CommandLine,"
                 "ExecutablePath,PeakPageFileUsage,PeakWorkingSetSize,PrivatePageCount | ConvertTo-Json -Compress")
        answer = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", query], capture_output=True, text=True, check=True).stdout
        processes = json.loads(answer) if answer.strip() else []
        for process in processes if isinstance(processes, list) else [processes]:
            if process["ExecutablePath"] and Path(process["ExecutablePath"]) == decoder and re.search(r"--ahead\s*$", process["CommandLine"] or ""):
                found.append({"pid": process["ProcessId"], "private peak": process["PeakPageFileUsage"] / 1024,
                              "private now": process["PrivatePageCount"] / 1048576, "all peak": process["PeakWorkingSetSize"] / 1024})
        return found
    for entry in Path("/proc").iterdir():
        if not entry.name.isdigit():
            continue
        try:
            if (entry / "cmdline").read_bytes().split(b"\0")[:2] != [os.fsencode(decoder), b"--ahead"]:
                continue
            peak = int(re.search(r"VmHWM:\s+(\d+)", (entry / "status").read_text()).group(1))
            private = sum(int(n) for n in re.findall(r"^Private_\w+:\s+(\d+)", (entry / "smaps_rollup").read_text(), re.M))
            found.append({"pid": int(entry.name), "private now": private / 1024, "all peak": peak / 1024})
        except (OSError, AttributeError):
            continue  # it has just ended
    return found


def show_it_waits(work, first, build_name):
    """One photo stays open for a while. With the change one decoder waits for the next photo, without it none does."""
    for variant in reversed(VARIANTS):
        viewer = Viewer(work, variant, first, 0, 6000, build_name)
        looks, most, latest = 0, 0, {}
        while viewer.process.poll() is None:
            now = waiting_decoders(viewer.program)
            looks, most = looks + 1, max(most, len(now))
            latest = now[0] if now else latest
            time.sleep(0.2)
        viewer.rows(5)
        expected = int(variant == "with")
        print("%s the change: %d decoder(s) with --ahead at a time, in %d looks%s" % (variant, most, looks,
              "; MiB: " + ", ".join("%s %.1f" % (key, value) for key, value in latest.items() if key != "pid") if latest else ""), flush=True)
        if most != expected or not looks:
            raise RuntimeError("expected %d; nothing was measured" % expected)
        if latest:
            memory = latest
    return memory


def table(rows):
    lines = ["| photo | view | n without/with | picture without: median, p95 | with | gain, median | pause without: median, p95 | with | growth, median | start without, with |",
             "| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |"]
    gains, growths = [], []
    for size in SIZES:
        for view in VIEWS:
            cell = {variant: [row for row in rows[variant] if row["size"] == size and row["view"] == view] for variant in VARIANTS}
            def value(variant, key, percent):
                return percentile([row[key] for row in cell[variant]], percent)
            gains.append(value("without", "picture", 50) - value("with", "picture", 50))
            growths.append(value("with", "pause", 50) - value("without", "pause", 50))
            both = ["%.1f, %.1f" % (value(variant, key, 50), value(variant, key, 95)) for key in ("picture", "pause") for variant in VARIANTS]
            lines.append("| %s | %d | %d/%d | %s | %s | %+.1f | %s | %s | %+.1f | %.1f, %.1f |" % (
                size, view, len(cell["without"]), len(cell["with"]), both[0], both[1], gains[-1], both[2], both[3], growths[-1],
                value("without", "start", 50), value("with", "start", 50)))
    lines.append("")
    lines.append("All in ms. Gain of the four rows: smallest %.1f, mean %.1f. Growth of the longest pause: largest %.1f, mean %.1f." % (
        min(gains), sum(gains) / len(gains), max(growths), sum(growths) / len(growths)))
    return "\n".join(lines)


def measure(work, commit, rounds, per_cell, pause, tiles):
    begun = time.monotonic()
    steps = per_cell * len(VIEWS) * len(SIZES)
    names = {variant: variant + "-" + provenance(work / ("build-" + variant) / ("glancelot" + EXE), commit) for variant in VARIANTS}
    try:
        media = photos(work, steps, tiles)
        first = media / "steps" / "p00-24mp.jpg"
        memory = show_it_waits(work, first, names["with"])
        rows = {variant: [] for variant in VARIANTS}
        for index in range(rounds):
            for variant in VARIANTS:
                rows[variant] += Viewer(work, variant, first, steps, pause, names[variant]).rows(60 + steps * 20)
            print("round %d of %d" % (index + 1, rounds), flush=True)
        large = {"alone": [], "beside": []}
        for _ in range(rounds):
            for kind, folder in (("alone", None), ("beside", media / "tiles")):
                large[kind] += Viewer(work, "with", media / "large" / "p00-24mp.jpg", 1, pause, names["with"], VIEWS[:1], folder).rows(120)
    finally:
        for name in ("fixtures", "media"):
            remove(work, name)
    for active, _, left in (row["tiles"] for row in large["beside"]):
        if not active or not left:
            raise RuntimeError("the thumbnails weren't being made while the large photo was opened")
    (work / "first-picture.json").write_text(json.dumps({"commit": commit, "builds": names, "memory": memory, "rows": rows, "large": large}, indent=1) + "\n", encoding="utf-8")
    print("\n%s on %s, %d rounds, %d ms between photos, in turns\n" % (commit, sys.platform, rounds, pause))
    print(table(rows))
    alone, beside = (percentile([row["picture"] for row in large[kind]], 50) for kind in ("alone", "beside"))
    print("\n67 megapixels, view %d, n %d each, ms: alone %.1f (p95 %.1f), beside %d thumbnails %.1f (p95 %.1f), ratio of the medians %.2f (at most 1.25)" % (
        VIEWS[0], rounds, alone, percentile([row["picture"] for row in large["alone"]], 95), tiles, beside,
        percentile([row["picture"] for row in large["beside"]], 95), beside / alone))
    print("Memory of the waiting decoder, MiB: " + ", ".join("%s %.1f" % (key, value) for key, value in memory.items() if key != "pid"))
    print("measured in %d s" % (time.monotonic() - begun), flush=True)


def source_commit(repo, declared):
    if declared is None:
        head = repo / ".git" / "HEAD"  # a container can have the repository without having Git
        declared = (subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True) if shutil.which("git")
                    else head.read_text(encoding="ascii")).strip()
    if re.fullmatch(r"[0-9a-f]{40}", declared) is None:
        raise ValueError("name the source commit with --source-commit, 40 lowercase hexadecimal digits")
    return declared


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work", type=Path, required=True, help="a new folder, or the one of an earlier call")
    parser.add_argument("--without", type=Path, help="a patch in Git's format that takes the change back, relative to this source")
    parser.add_argument("--source-commit")
    parser.add_argument("--cmake-arg", action="append", default=[])
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--photos", type=int, default=4, help="for each size, view and round")
    parser.add_argument("--pause-ms", type=int, default=1500, help="from a picture to the next step, so that the waiting decoder has loaded")
    parser.add_argument("--tiles", type=int, default=60)
    half = parser.add_mutually_exclusive_group()
    half.add_argument("--build-only", action="store_true")
    half.add_argument("--measure-only", action="store_true")
    args = parser.parse_args()
    if not 1 <= args.rounds <= 20 or not 1 <= args.photos <= 20 or not 1000 <= args.pause_ms <= 60000 or not 5 <= args.tiles <= 200:
        parser.error("rounds, photos, pause or tiles out of bounds")
    repo, work = Path(__file__).resolve().parents[2], args.work.resolve()
    commit = source_commit(repo, args.source_commit)
    if work.exists() and any(work.iterdir()) and not (work / MARKER).is_file():
        parser.error("the work folder must be new, empty or one of this script")
    work.mkdir(parents=True, exist_ok=True)
    (work / MARKER).write_text("first-picture\n", encoding="utf-8")
    if not args.measure_only:
        if args.without is None:
            parser.error("--without names the patch that takes the change back")
        build(repo, work, args.without.resolve(), commit, args.cmake_arg)
    if not args.build_only:
        measure(work, commit, args.rounds, args.photos, args.pause_ms, args.tiles)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
