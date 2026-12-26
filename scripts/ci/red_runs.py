#!/usr/bin/env python3
"""Sort red test runs by cause, and say what is new (docs/RED-RUNS.yaml is the list of known causes and their lessons).

Reads the logs of failed GitHub runs through `gh`, and any log files given with --log (runs of the test machines).
Each failed test, compiler error or rule error becomes one line "<kind> <where>: <message>" and is compared with the
list. A cause that isn't listed is NEW: trace it in the log, fix it, and add it with its lesson. A listed cause whose
fix is already in the failed commit CAME BACK, so the fix or the lesson wasn't enough.

Leave out the logs of runs that must fail, such as a test with its fix taken away.

Usage: python scripts/ci/red_runs.py [--days 2] [--all] [--log FILE ...]
       python scripts/ci/red_runs.py --lessons      prints the lessons, for the brief of a packet
Runs whose causes are all listed are remembered in the git folder and not shown again; --all shows them too.
Exit code: 0 nothing new, 3 something new or something that came back, 1 an error.
"""
import argparse
import datetime
import json
import re
import subprocess
import sys
from collections import OrderedDict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import yaml

REPO = "dvortsis/glancelot"
LIST = Path(__file__).resolve().parents[2] / "docs" / "RED-RUNS.yaml"
FIELDS = {"id", "match", "example", "cause", "lesson", "fix"}
OPTIONAL = {"fixed_in", "expected"}

PREFIX = re.compile(r"^(?:\ufeff)?(?:\d{4}-\d\d-\d\dT[\d:.]+Z )?(?:#\d+ [\d.]+ )?")
ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")
FAIL = re.compile(r"^(?:FAIL!|XPASS)\s*:\s*(\w+)::(\w+)\((.*?)\)\s*(.*)$")
NAMED = re.compile(r"\b(\w+Tests)::(\w+)\(")
CTEST = re.compile(r"Test\s+#\d+: (\S+) \.*\s*\*\*\*(Failed|Timeout|Exception|Not Run)")
GCC = re.compile(r"^(\S+?):\d+:\d+: (?:fatal )?error: (.*)$")
MSVC = re.compile(r"^\s*(\S+?)\(\d+(?:,\d+)?\): (?:fatal )?error (C\d+: .*)$")
LINK = re.compile(r"(error LNK\d+: .*|undefined reference to .*)$")
CMAKE = re.compile(r"^CMake Error(?: at (\S+?):\d+)?(.*)$")
MACHINE = re.compile(r"received a shutdown signal|lost communication|No space left|context canceled|"
                     r"Resource temporarily unavailable|exceeded the maximum execution time|Out of memory|Killed signal")
NOISE = re.compile(r"Process completed with exit code|The operation was canceled|does not prove what it should")


def clean(text):
    return [PREFIX.sub("", line).rstrip() for line in ANSI.sub("", text).splitlines()]


def failures(text):
    """The failures in one log, each once: "<kind> <where>: <message>"."""
    found = OrderedDict()   # (kind, where) -> message
    programs = OrderedDict()
    functions = 0

    def add(kind, where, message=""):
        message = re.sub(r"\s+", " ", message).strip()
        if message or (kind, where) not in found:
            found.setdefault((kind, where), "")
            found[kind, where] = found[kind, where] or message

    for line in clean(text):
        if match := FAIL.match(line):
            suite, function, row, message = match.groups()
            add("test", f"{suite}::{function}", (f"({row}) " if row else "") + message)
            functions += 1
        elif match := CTEST.search(line):
            programs[match[1]] = match[2]
        elif match := GCC.match(line) or MSVC.match(line):
            add("compile", re.split(r"[\\/]", match[1])[-1], match[2])
        elif match := LINK.search(line):
            add("link", "program", match[1])
        elif match := CMAKE.match(line):
            add("cmake", match[1] or "configure", match[2])
        elif MACHINE.search(line):
            add("machine", "runner", line.replace("##[error]", ""))
        elif line.startswith("##[error]") and not NOISE.search(line):
            named = NAMED.findall(line)
            for suite, function in named:
                add("test", f"{suite}::{function}")
                functions += 1
            if not named:
                add("rule", "check", line[len("##[error]"):])
    for program, how in programs.items():
        # A program that ran out of time, or that failed without naming a function, is a failure of its own.
        if how != "Failed" or not functions:
            add("test", program, how)
    return [f"{kind} {where}: {message}".rstrip() for (kind, where), message in found.items()]


def same(failure):
    """What two failures of one cause have in common: no numbers and no data row."""
    where, _, message = failure.partition(": ")
    if where.startswith("test ") and "::" in where:
        return where.rstrip(":")
    return where + ": " + re.sub(r"\d+", "N", message)[:120]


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


def contains(head, fix):
    """Whether the failed commit already has the fix; None if git doesn't know one of them."""
    code = run("git", "merge-base", "--is-ancestor", fix, head, check=False).returncode
    return {0: True, 1: False}.get(code)


def red_jobs(red):
    data = json.loads(run("gh", "api", f"repos/{REPO}/actions/runs/{red['databaseId']}/jobs?per_page=100").stdout)
    jobs = [job for job in data["jobs"] if job["conclusion"] in ("failure", "timed_out")]
    # ci-ok only repeats what other jobs say, unless it is the only red one.
    return [job for job in jobs if job["name"] != "ci-ok"] or jobs


def job_log(job):
    result = run("gh", "api", "--allow-escape-sequences", f"repos/{REPO}/actions/jobs/{job['id']}/logs", check=False)
    return result.stdout


def github_runs(days, seen):
    since = (datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(days=days)).strftime("%Y-%m-%dT%H:%M:%SZ")
    fields = "databaseId,attempt,conclusion,workflowName,headBranch,headSha,createdAt,url"
    listed = json.loads(run("gh", "run", "list", "--repo", REPO, "--limit", "1000", "--created", f">={since}", "--json", fields).stdout)
    red = [r for r in listed if r["conclusion"] in ("failure", "timed_out", "startup_failure") and key(r) not in seen]
    with ThreadPoolExecutor(8) as pool:
        for r, jobs in zip(red, pool.map(red_jobs, red)):
            logs = pool.map(job_log, jobs)
            found = [(job["name"], failures(log)) for job, log in zip(jobs, logs)] or [("run", [])]
            yield {"key": key(r), "name": f"{r['headBranch']} ({r['workflowName']})", "head": r["headSha"], "at": r["createdAt"], "where": r["url"], "jobs": found}


def key(r):
    return f"{r['databaseId']}:{r['attempt']}"


def file_runs(paths, seen):
    for path in map(Path, paths):
        name = f"{path.name}:{path.stat().st_mtime_ns}"
        text = path.read_text(encoding="utf-8", errors="replace")
        ended = re.findall(r"EXIT (\d+)", text)
        found = failures(text)
        # Without a failure, only a run that ended with an error of its own is red (130 and 255: someone stopped it).
        if name in seen or not found and (not ended or ended[-1] in ("0", "130", "255")):
            continue
        head = re.search(r"\b[0-9a-f]{40}\b", text)
        yield {"key": name, "name": path.stem, "head": head[0] if head else "", "at": "", "where": str(path), "jobs": [("test machine", found)]}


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
                elif entry.get("fixed_in") and r["head"] and contains(r["head"], entry["fixed_in"]):
                    state, cause = "CAME BACK", entry["id"]
                else:
                    state, cause = ("expected" if entry.get("expected") else "known"), entry["id"]
                open_causes |= state in ("NEW", "CAME BACK")
                groups.setdefault((state, cause), []).append((r, job, failure))
        if not open_causes:
            settled.append(r["key"])
    return groups, settled


def report(groups, entries):
    by_id = {entry["id"]: entry for entry in entries}
    order = ["NEW", "CAME BACK", "known", "expected"]
    for (state, cause), hits in sorted(groups.items(), key=lambda item: (order.index(item[0][0]), -len(item[1]))):
        runs = OrderedDict((r["key"], r) for r, _, _ in hits)
        print(f"\n{state}: {cause}  ({len(runs)} run{'s' if len(runs) != 1 else ''})")
        if state in ("NEW", "CAME BACK"):
            print(f"  {hits[0][2][:300]}")
            for r in list(runs.values())[:4]:
                jobs = sorted({job for hit, job, _ in hits if hit is r})
                print(f"  {r['at']} {r['name']}, {', '.join(jobs)}: {r['where']}")
        if state != "NEW":
            print(f"  cause: {by_id[cause]['cause']}")
        if state == "CAME BACK":
            print(f"  the fix {by_id[cause]['fixed_in']} is in this commit; lesson so far: {by_id[cause]['lesson']}")


def main():
    parser = argparse.ArgumentParser(description="Sort red test runs by cause.")
    parser.add_argument("--days", type=float, default=2)
    parser.add_argument("--all", action="store_true", help="also show runs that were sorted before")
    parser.add_argument("--log", nargs="*", default=[], help="log files of the test machines")
    parser.add_argument("--no-github", action="store_true")
    parser.add_argument("--lessons", action="store_true")
    args = parser.parse_args()
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    entries = load()
    if args.lessons:
        for entry in entries:
            if not entry.get("expected"):
                print(f"- {entry['lesson']} ({entry['id']})")
        return 0
    memory = Path(run("git", "rev-parse", "--path-format=absolute", "--git-common-dir").stdout.strip()) / "glancelot-red-runs.json"
    seen = json.loads(memory.read_text(encoding="utf-8")) if memory.exists() else []
    skip = set() if args.all else set(seen)
    runs = [] if args.no_github else list(github_runs(args.days, skip))
    runs += file_runs(args.log, skip)
    groups, settled = sort_runs(runs, entries)
    report(groups, entries)
    memory.write_text(json.dumps((seen + [k for k in settled if k not in seen])[-2000:]), encoding="utf-8")
    fresh = sum(1 for state, _ in groups if state in ("NEW", "CAME BACK"))
    print(f"\n{len(runs)} red runs looked at, {fresh} causes to trace")
    return 3 if fresh else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, RuntimeError, ValueError, KeyError, yaml.YAMLError) as error:
        print(f"red_runs: {error}", file=sys.stderr)
        sys.exit(1)
