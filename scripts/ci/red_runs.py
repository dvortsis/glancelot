#!/usr/bin/env python3
"""Sort red test runs by cause, and say what is new (docs/RED-RUNS.yaml is the list of known causes and their lessons).

Reads the logs of failed GitHub runs through `gh`, and any log files given with --log (runs of the test machines).
Cancelled runs and earlier attempts count too: a job can fail before its run is cancelled, or pass when it is repeated.
Each failed test, compiler error or rule error becomes one line "<kind> <where>: <message>" and is compared with the
list. A cause that isn't listed is NEW: trace it in the log, fix it, and add it with its lesson. A listed cause whose
fix was already in the tested code CAME BACK, so the fix or the lesson wasn't enough, or the test now fails for another
reason. UNCLEAR means that git couldn't tell whether the fix was in the tested code.

Leave out the logs of runs that must fail, such as a test with its fix taken away.

Usage: python scripts/ci/red_runs.py [--days 2] [--all] [--log FILE ...]
       python scripts/ci/red_runs.py --lessons      prints the lessons, for the brief of a packet
Use more --days after a longer pause. Runs whose causes are all listed are remembered in the git folder and not shown again; --all shows them too.
Exit code: 0 nothing new, 3 something new or something that came back, 1 an error.
"""
import argparse
import datetime
import functools
import json
import re
import subprocess
import sys
import time
from collections import OrderedDict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import yaml

REPO = "dvortsis/glancelot"
LIST = Path(__file__).resolve().parents[2] / "docs" / "RED-RUNS.yaml"
OTHERS = ("skills-sync/",)     # branches of other automation in this repository
FIELDS = {"id", "match", "example", "cause", "lesson", "fix"}
OPTIONAL = {"fixed_in", "expected"}

PREFIX = re.compile(r"^(?:\ufeff)?(?:\d{4}-\d\d-\d\dT[\d:.]+Z )?(?:#\d+ [\d.]+ )?")
ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")
NUMBER = re.compile(r"^(\d+): ")        # ctest -V puts the test's number in front of its output
START = re.compile(r"^\s*Start\s+(\d+): (\S+)$")
FAIL = re.compile(r"^(?:FAIL!|XPASS)\s*:\s*(\w+)::(\w+)\((.*?)\)\s*(.*)$")
RECOVERY = re.compile(r"^(Recovery process verification FAILED: .*?)(?:; evidence: .*)?$")    # scripts/verify-recovery.py
NAMED = re.compile(r"\b([A-Z]\w*)::(\w+)\(")
REPORTED = re.compile(r"^##\[error\](\w+)(?:$|: (?=(?:first attempt: )?[A-Z]\w*::\w+\())")
CTEST = re.compile(r"Test\s+#\d+: (\S+) \.*\s*(?:Passed|.*?\*\*\*(Failed|Timeout|Exception|Not Run))")
MERGED = re.compile(r"Merge [0-9a-f]{40} into ([0-9a-f]{40})")
GCC = re.compile(r"^(\S+?):\d+:\d+: (?:fatal )?error: (.*)$")
MSVC = re.compile(r"^\s*(\S+?)\(\d+(?:,\d+)?\): (?:fatal )?error (C\d+: .*)$")
LINK = re.compile(r"(error LNK\d+: .*|undefined reference to .*)$")
CMAKE = re.compile(r"^CMake Error(?: at (\S+?):\d+)?(.*)$")
MACHINE = re.compile(r"received a shutdown signal|lost communication|No space left|context canceled|"
                     r"Resource temporarily unavailable|exceeded the maximum execution time|Out of memory|Killed signal")
QML = re.compile(r"\b(?:Reference|Type|Syntax)Error: .{1,80}")
NOISE = re.compile(r"Process completed with exit code|The operation was canceled|does not prove what it should")


def clean(text):
    return [PREFIX.sub("", line).rstrip() for line in ANSI.sub("", text).splitlines()]


def failures(text):
    """The failures in one log, each once: "<kind> <where>: <message>"."""
    found = OrderedDict()   # normalised failure -> failure
    named = OrderedDict()   # "test Suite::function" that only the report's summary names
    programs, explained = OrderedDict(), set()
    current = None          # CTest prints a program's line, then its output
    started, held = {}, {}  # with -V the output comes first, so it waits for the line that says how the program ended

    def add(kind, where, message=""):
        message = re.sub(r"\s+", " ", message).strip()
        found.setdefault((kind, where, re.sub(r"\d+", "N", message)), f"{kind} {where}: {message}".rstrip())

    def add_test(program, where, message):
        add("test", where, message)
        explained.add(program)

    for line in clean(text):
        number = NUMBER.match(line)
        said = line[number.end():] if number else line
        if (fail := FAIL.match(said)) or (match := RECOVERY.match(said)):
            if fail:
                suite, function, row, message = fail.groups()
                what = (f"{suite}::{function}", (f"({row}) " if row else "") + message)
            else:
                what = ("recovery_process", match[1])
            if number and number[1] in started:
                held.setdefault(started[number[1]], []).append(what)
            else:
                add_test(current if fail else "recovery_process", *what)
        elif match := START.match(line):
            started[match[1]] = match[2]
        elif match := CTEST.search(line):
            current = match[1]
            for what in held.pop(current, []):
                if match[2]:    # a program that passed may print a failure on purpose
                    add_test(current, *what)
            if match[2] and programs.get(current, "Failed") == "Failed":    # a repeat doesn't undo a crash
                programs[current] = match[2]
        elif match := REPORTED.match(line):
            programs.setdefault(match[1], "Failed")
            for suite, function in NAMED.findall(line):
                named[f"test {suite}::{function}:"] = None
                explained.add(match[1])
        elif match := GCC.match(line) or MSVC.match(line):
            add("compile", re.split(r"[\\/]", match[1])[-1], match[2])
        elif match := LINK.search(line):
            add("link", "program", match[1])
        elif match := CMAKE.match(line):
            add("cmake", match[1] or "configure", match[2])
        elif MACHINE.search(line):
            add("machine", "runner", line.replace("##[error]", ""))
        elif line.startswith("##[error]") and not NOISE.search(line):
            add("rule", "check", line[len("##[error]"):])
    for program, kept in held.items():    # the log ends before the program does
        for what in kept:
            add_test(program, *what)
    for name in named:
        if not any(failure.startswith(name) for failure in found.values()):
            add("test", name[len("test "):-1])
    for program, how in programs.items():
        # A program that ran out of time or crashed, or that failed without naming a function, is a failure of its own.
        if how != "Failed" or program not in explained:
            add("test", program, how)
    return list(found.values())


def same(failure):
    """What failures of one new cause have in common, so that one cause isn't shown fifty times."""
    if match := QML.search(failure):
        return "qml " + match[0]
    where, _, message = failure.partition(": ")
    if where.startswith("test ") and "::" in where:
        return where.rstrip(":")
    message = re.sub(r"'[^']*'", "'...'", re.sub(r"\b(row of|commit) \S+|claude/\S+", r"\1 X", message))
    if where == "rule check":
        message = re.sub(r"^\S+[./]\S+: ", "FILE: ", message)
    return where + ": " + re.sub(r"\b[0-9a-f]{7,40}\b|\d+", "N", message)[:120]


def load(path=LIST):
    entries = yaml.safe_load(path.read_text(encoding="utf-8"))["causes"]
    ids = set()
    for entry in entries:
        name = entry.get("id")
        missing, extra = FIELDS - set(entry), set(entry) - FIELDS - OPTIONAL
        if missing or extra or name in ids:
            raise ValueError(f"{path.name}: {name}: missing {sorted(missing)}, unknown {sorted(extra)}, or the id is there twice")
        if not re.search(entry["match"], entry["example"]):
            raise ValueError(f"{path.name}: {name}: match doesn't fit its own example")
        ids.add(name)
    return entries


def known(failure, entries):
    return next((entry for entry in entries if re.search(entry["match"], failure)), None)


def run(*command, check=True):
    result = subprocess.run(command, capture_output=True, encoding="utf-8", errors="replace")
    if check and result.returncode:
        raise RuntimeError(f"{' '.join(command[:4])}: {result.stderr.strip()[:300]}")
    return result


@functools.lru_cache(None)
def has(commit, fix):
    code = run("git", "merge-base", "--is-ancestor", fix, commit, check=False).returncode
    if code not in (0, 1) and len(commit) == 40:
        run("git", "fetch", "-q", "origin", commit, check=False)    # a branch that is gone by now
        code = run("git", "merge-base", "--is-ancestor", fix, commit, check=False).returncode
    return {0: True, 1: False}.get(code)


def contains(commits, fix):
    """Whether the tested code already had the fix: True, False, or None if git doesn't know a commit."""
    answers = [has(commit, fix) for commit in commits]
    return True if True in answers else None if None in answers or not answers else False


def minutes(job):
    try:
        start, end = (datetime.datetime.fromisoformat(job[name].replace("Z", "+00:00")) for name in ("started_at", "completed_at"))
    except (KeyError, AttributeError, ValueError):
        return 0
    return (end - start).total_seconds() / 60


def red_jobs(attempt):
    r = attempt["run"]
    data = json.loads(run("gh", "api", f"repos/{REPO}/actions/runs/{r['databaseId']}/attempts/{attempt['number']}/jobs?per_page=100").stdout)
    jobs = [job for job in data["jobs"] if job["conclusion"] in ("failure", "timed_out")]
    # ci-ok only repeats what other jobs say. Alone it counts, unless the run was cancelled.
    others = [job for job in jobs if job["name"] != "ci-ok"]
    # A job that was cancelled after minutes may have failed tests in its log.
    cut = [{**job, "cut": True} for job in data["jobs"] if job["conclusion"] == "cancelled" and minutes(job) > 5]
    stopped = any(job["conclusion"] == "cancelled" for job in data["jobs"]) or attempt["conclusion"] == "cancelled"
    return (others or ([] if stopped else jobs)) + cut


def job_log(job):
    result = run("gh", "api", "--allow-escape-sequences", f"repos/{REPO}/actions/jobs/{job['id']}/logs", check=False)
    return result.stdout, result.returncode == 0


def attempts(listed, seen):
    """Every finished attempt that may have a red job and wasn't sorted before."""
    found = []
    for r in listed:
        if r["headBranch"].startswith(OTHERS):
            continue
        for number in range(1, r["attempt"] + 1):
            last = number == r["attempt"]
            # Only the last attempt's result is listed; an earlier one was repeated for a reason.
            conclusion = r["conclusion"] if last else None
            if last and conclusion not in ("failure", "timed_out", "startup_failure", "cancelled"):
                continue
            key = f"{r['databaseId']}:{number}"
            if key not in seen:
                found.append({"key": key, "run": r, "number": number, "conclusion": conclusion})
    return found


def read_attempt(attempt):
    r, found, tested = attempt["run"], [], [attempt["run"]["headSha"]]
    jobs = red_jobs(attempt)
    for job in jobs:
        log, complete = job_log(job)
        reasons = failures(log) + ([] if complete else ["unexplained log: the download failed"])
        if job.get("cut"):
            reasons = [reason for reason in reasons if reason.startswith(("test ", "compile ", "link ", "cmake "))]
        if reasons or not job.get("cut"):
            found.append((job["name"], reasons))
        tested += MERGED.findall(log)[:1]   # GitHub tests the head merged into main
    if not found and attempt["conclusion"] in ("failure", "timed_out", "startup_failure"):
        found.append(("run", []))
    return {"key": attempt["key"], "name": f"{r['headBranch']} ({r['workflowName']})", "tested": tested, "at": r["createdAt"],
            "where": f"{r['url']}/attempts/{attempt['number']}", "jobs": found}


def github_runs(days, seen):
    since = (datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(days=days)).strftime("%Y-%m-%dT%H:%M:%SZ")
    fields = "databaseId,attempt,conclusion,workflowName,headBranch,headSha,createdAt,url"
    listed = json.loads(run("gh", "run", "list", "--repo", REPO, "--limit", "1000", "--created", f">={since}", "--json", fields).stdout)
    if len(listed) == 1000:
        print("Only the last 1000 runs were listed; use fewer --days.")
    with ThreadPoolExecutor(16) as pool:
        yield from pool.map(read_attempt, attempts(listed, seen))


def file_runs(paths, seen):
    for path in map(Path, paths):
        name = f"{path.name}:{path.stat().st_mtime_ns}"
        text = path.read_text(encoding="utf-8", errors="replace")
        ended = re.findall(r"EXIT (\d+)", text)
        found = failures(text)
        # Without a failure, a run is red if it ended with an error of its own (130 and 255: someone stopped it), or if it
        # has said nothing for three hours.
        # A run that only compiles selects no test, and tt.sh then ends with 93, as it also does when the image isn't built.
        built = ended[-1:] == ["93"] and re.search(r"^built in \d+ s$", text, re.M) and re.search(r"^no test matches$", text, re.M)
        passed = bool(built) or ended[-1] in ("0", "130", "255") if ended else "100% tests passed" in text or not text.strip()
        silent = not ended and time.time() - path.stat().st_mtime > 3 * 3600
        if name in seen or not found and (passed or not ended and not silent):
            continue
        head = re.search(r"\b[0-9a-f]{40}\b", text)
        yield {"key": name, "name": path.stem, "tested": [head[0]] if head else [], "at": "", "where": str(path), "jobs": [("test machine", found)]}


OPEN = ("NEW", "CAME BACK", "UNCLEAR")


def sort_runs(runs, entries):
    """Groups the failures: {(state, id or cause): [(run, job, failure)]}, and the runs with nothing left to trace."""
    groups, settled = OrderedDict(), []
    for r in runs:
        open_causes = False
        for job, found in r["jobs"]:
            for failure in found or ["unexplained log: no failure found, read it"]:
                entry = known(failure, entries)
                if not entry:
                    state, cause = "NEW", same(failure)
                else:
                    had_fix = contains(r["tested"], entry["fixed_in"]) if entry.get("fixed_in") else False
                    state = "expected" if entry.get("expected") else {True: "CAME BACK", None: "UNCLEAR", False: "known"}[had_fix]
                    cause = entry["id"]
                open_causes |= state in OPEN
                groups.setdefault((state, cause), []).append((r, job, failure))
        if not open_causes:
            settled.append(r["key"])
    return groups, settled


def report(groups, entries):
    by_id = {entry["id"]: entry for entry in entries}
    order = [*OPEN, "known", "expected"]
    for (state, cause), hits in sorted(groups.items(), key=lambda item: (order.index(item[0][0]), -len(item[1]))):
        runs = OrderedDict((r["key"], r) for r, _, _ in hits)
        print(f"\n{state}: {cause}  ({len(runs)} run{'s' if len(runs) != 1 else ''})")
        if state in OPEN:
            print(f"  {hits[0][2][:300]}")
            for r in list(runs.values())[:4]:
                jobs = sorted({job for hit, job, _ in hits if hit is r})
                print(f"  {r['at']} {r['name']}, {', '.join(jobs)}: {r['where']}")
        if state != "NEW":
            print(f"  cause: {by_id[cause]['cause']}")
        if state == "CAME BACK":
            print(f"  the fix {by_id[cause]['fixed_in']} was in the tested code: is it the same cause? lesson so far: {by_id[cause]['lesson']}")


def main(argv=None):
    parser = argparse.ArgumentParser(description="Sort red test runs by cause.")
    parser.add_argument("--days", type=float, default=2)
    parser.add_argument("--all", action="store_true", help="also show runs that were sorted before")
    parser.add_argument("--log", nargs="*", default=[], help="log files of the test machines")
    parser.add_argument("--no-github", action="store_true")
    parser.add_argument("--lessons", action="store_true")
    args = parser.parse_args(argv)
    entries = load()
    if args.lessons:
        for entry in entries:
            if not entry.get("expected"):
                print(f"- {entry['lesson']} ({entry['id']})")
        return 0
    run("git", "fetch", "-q", "origin", check=False)    # to know the fixes and the tested commits
    memory = Path(run("git", "rev-parse", "--path-format=absolute", "--git-common-dir").stdout.strip()) / "glancelot-red-runs.json"
    seen = json.loads(memory.read_text(encoding="utf-8")) if memory.exists() else []
    skip = set() if args.all else set(seen)
    runs = [] if args.no_github else list(github_runs(args.days, skip))
    runs += file_runs(args.log, skip)
    groups, settled = sort_runs(runs, entries)
    report(groups, entries)
    memory.write_text(json.dumps((seen + [k for k in settled if k not in seen])[-2000:]), encoding="utf-8")
    fresh = sum(1 for state, _ in groups if state in OPEN)
    print(f"\n{sum(1 for r in runs if r['jobs'])} red runs looked at, {fresh} causes to trace")
    return 3 if fresh else 0


if __name__ == "__main__":
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    try:
        sys.exit(main())
    except (OSError, RuntimeError, ValueError, KeyError, yaml.YAMLError) as error:
        print(f"red_runs: {error}", file=sys.stderr)
        sys.exit(1)
