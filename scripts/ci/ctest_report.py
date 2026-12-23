#!/usr/bin/env python3
"""Run a CTest suite so that it depends on no earlier run, and report it (audit F-017, F-018, F-108, F-110).

Run the suite (scripts/build.ps1 -Test and the viewer jobs of .github/workflows/build.yml):

    python scripts/ci/ctest_report.py run --build-dir build [--config Release] [--retry-failed]
        [--opt-in auto|require] -- --output-on-failure [other ctest arguments]

- TEMP, TMP and TMPDIR name a new folder outside the checkout. This run creates it and deletes it afterwards;
  nothing else in the temporary folder is ever deleted.
- The selected tests' old result files and their folders under <build>/test-home (cmake/TestLabels.cmake) are cleared.
- --retry-failed: failed tests run once more, in a second ctest. The first attempt's result files and logs are kept in
  <build>/Testing/run/attempt-1, so the report can name the function that failed first.
- --opt-in: a test in REQUIRED_OPT_IN that skipped fails the run if the variable it needs is set. With auto (the
  default) it is only named when the variable isn't set; with require (the hosted Windows viewer job) that fails too.
- The exit code is ctest's (of the retry, if there was one), or 1 when only a required opt-in test is missing.

Report the last run: python scripts/ci/ctest_report.py --build-dir build --title "Windows viewer". It reads LastTest.log,
which records every attempt (CTest's JUnit output keeps only the last one), and the QTest result files, and reports:

- failing tests, with the QTest functions that failed (FAIL! lines), as ::error:: annotations;
- tests ctest could not start;
- tests that passed only on a retry, with the function that failed first, as ::warning:: annotations;
- timing budgets missed under GLANCELOT_BUDGET_ADVISORY=1 (tests/budget_assert.hpp), as ::warning:: annotations;
- required opt-in tests, and every other function that skipped.

Markdown goes to $GITHUB_STEP_SUMMARY when set, otherwise to stdout. The report's exit code is always 0: the run's own
exit code decides the job.
"""
import argparse
import json
import os
import re
import secrets
import shutil
import stat
import subprocess
import sys
import tempfile
import time
from collections import namedtuple
from pathlib import Path

ATTEMPT = re.compile(r"^\d+/\d+ Testing: (?P<name>\S+)\s*$")
OUTCOME = re.compile(r"^Test (?P<result>Passed|Failed)\.\s*$")
BUDGET = re.compile(r"BUDGET-ADVISORY (?P<detail>.+)$")
QTEST_FAIL = re.compile(r"^FAIL!\s*:\s*(?P<function>[^\s(]+\([^)]*\)|\S+)")
QTEST_SKIP = re.compile(r"^SKIP\s*:\s*(?P<function>[^\s(]+\([^)]*\))\s*(?P<reason>.*)$")
SUFFIX = "-results.txt"
NOT_RUN = "Not run"

# Tests that run only where the machine is set up for them (docs/CI-GATE-RUNNER.md). The hosted Windows viewer job, which
# every code change needs, runs all of them.
OptIn = namedtuple("OptIn", "test function variable windows_only")
REQUIRED_OPT_IN = (
    OptIn("copy_move", "CopyMoveTests::testOverwriteMoveCrossVolume", "GLANCELOT_CROSS_VOLUME_DIR", False),
    OptIn("file_operation_service", "FileOperationServiceTests::realTrashSmoke", "GLANCELOT_TRASH_SMOKE", False),
    OptIn("file_operation_service", "FileOperationServiceTests::realTrashLockedFileStays", "GLANCELOT_TRASH_SMOKE", True),
)
RAN, SKIPPED, NOT_HERE, NOT_SELECTED = "ran", "skipped", "not run here", "not selected"


# ---- Reading a run

def read(path):
    try:
        return Path(path).read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def attempts(log_text):
    """Map test name -> list of outcomes in attempt order: Passed, Failed or Not run."""
    result, current, command = {}, None, None
    for line in log_text.splitlines():
        start = ATTEMPT.match(line)
        if start:
            current, command = start.group("name"), None
            result.setdefault(current, [])
            continue
        if current is not None and command is None and line.startswith("Command: "):
            command = line
            if line.rstrip() == 'Command: ""':  # the program is missing; CTest 4 still writes "Test Passed."
                result[current].append(NOT_RUN)
                current = None
                continue
        outcome = OUTCOME.match(line)
        if outcome and current is not None:
            result[current].append(outcome.group("result"))
            current = None
    return result


def result_files(build_dir):
    """The result files of the last attempt. Testing/ holds the copies of the first one."""
    root = Path(build_dir)
    return [path for path in sorted(root.rglob("*" + SUFFIX)) if path.relative_to(root).parts[0] != "Testing"]


def failures_in(text):
    return sorted({m.group("function") for m in map(QTEST_FAIL.match, text.splitlines()) if m})


def failed_functions(build_dir):
    """Map result-file stem -> failing QTest functions, from every *-results.txt under the build directory."""
    found = {path.name[: -len(SUFFIX)]: failures_in(read(path)) for path in result_files(build_dir)}
    return {stem: names for stem, names in found.items() if names}


def missed_budgets(files):
    """(result-file stem, detail) for every advisory budget miss."""
    return [(path.name[: -len(SUFFIX)], m.group("detail").strip())
            for path in files for m in map(BUDGET.search, read(path).splitlines()) if m]


def skipped_functions(files):
    """(result-file stem, function, reason) for every function or data row that skipped."""
    return [(path.name[: -len(SUFFIX)], m.group("function"), m.group("reason").strip())
            for path in files for m in map(QTEST_SKIP.match, read(path).splitlines()) if m]


def failed_list(folder):
    """Test names in ctest's LastTestsFailed.log, whose lines are '<number>:<name>'."""
    names = (line.partition(":")[2].strip() for line in read(Path(folder) / "LastTestsFailed.log").splitlines())
    return [name for name in names if name]


def folder_attempts(folder):
    """Outcomes per test from one ctest run's logs. Some tests that ctest could not start are only in the failed list."""
    runs = attempts(read(Path(folder) / "LastTest.log"))
    for name in failed_list(folder):
        runs.setdefault(name, [NOT_RUN])
    return runs


def functions_for(test, functions):
    # Result files are named after the test, with '_' or '-' between words.
    key = test.replace("_", "-")
    return next((v for k, v in functions.items() if k.replace("_", "-") == key), [])


def run_folder(build_dir):
    return Path(build_dir) / "Testing" / "run"


def load_state(build_dir):
    """What `run` recorded about the last run, or {} when ctest was started without it."""
    text = read(run_folder(build_dir) / "run.json")
    return json.loads(text) if text else {}


def opt_in_status(build_dir, state, windows=os.name == "nt"):
    """[(OptIn, status, reason)]. Only a PASS or FAIL! line proves that a function ran."""
    rows = []
    for item in REQUIRED_OPT_IN:
        if item.windows_only and not windows:
            continue
        expected = state["opt_in"] == "require" or item.variable in state["variables"]
        relative = state["results"].get(item.test)
        lines = [line for line in (read(Path(build_dir) / relative) if relative else "").splitlines()
                 if re.match(r"^(PASS|FAIL!|SKIP)\s*:\s*" + re.escape(item.function) + r"\(", line)]
        skip = next((QTEST_SKIP.match(line) for line in lines if line.startswith("SKIP")), None)
        if item.test in state["registered"] and item.test not in state["selected"]:
            rows.append((item, NOT_SELECTED, "the ctest arguments leave it out"))
        elif lines and not skip:
            rows.append((item, RAN, ""))
        elif expected:
            reason = (skip.group("reason").strip() if skip else "no result was recorded" if item.test in state["registered"]
                      else f"{item.test} is not in this build")
            is_set = "set" if item.variable in state["variables"] else "not set"
            rows.append((item, SKIPPED, f"{reason} [{item.variable} is {is_set}]"))
        else:
            rows.append((item, NOT_HERE, f"covered by the hosted viewer job; {item.variable} is not set"))
    return rows


def opt_in_line(rows):
    count = {status: sum(row[1] == status for row in rows) for status in (RAN, SKIPPED, NOT_HERE, NOT_SELECTED)}
    line = f"required opt-in tests: {count[RAN]} ran, {count[SKIPPED]} skipped"
    return line + "".join(f", {count[status]} {status}" for status in (NOT_HERE, NOT_SELECTED) if count[status])


# ---- Report

def report(build_dir, title):
    build_dir = Path(build_dir)
    log = build_dir / "Testing" / "Temporary" / "LastTest.log"
    if not log.exists():
        return [f"## {title}", "", f"No `{log.as_posix()}`: ctest did not run."], []
    state = load_state(build_dir)
    known = {test: build_dir / relative for test, relative in state.get("results", {}).items()}
    # Without a recorded run, every result file in the build directory counts, an old one included.
    files = sorted(set(known.values())) if state else result_files(build_dir)
    first_dir = run_folder(build_dir) / "attempt-1"
    runs, first_runs = folder_attempts(log.parent), folder_attempts(first_dir) if first_dir.is_dir() else {}
    runs = {name: first_runs.get(name, []) + runs.get(name, []) for name in {**first_runs, **runs}}
    by_stem = {} if state else failed_functions(build_dir)

    def last_functions(name):
        return failures_in(read(known[name])) if name in known else functions_for(name, by_stem)

    def first_functions(name):
        return failures_in(read(first_dir / known[name].name)) if name in known and name in first_runs else []

    failed = sorted(name for name, outcomes in runs.items() if not outcomes or outcomes[-1] != "Passed")
    retried = sorted(name for name, outcomes in runs.items() if len(outcomes) > 1 and outcomes[-1] == "Passed")
    lines = [f"## {title}", "", f"{len(runs)} tests, {len(failed)} failed, {len(retried)} passed only on a retry.", ""]
    annotations = []
    if failed:
        lines += ["### Failed", ""]
        for name in failed:
            names, first = last_functions(name), first_functions(name)
            detail = f": {', '.join(names)}" if names else ""
            if first and first != names:
                detail += f"; first attempt: {', '.join(first)}"
            lines.append(f"- `{name}` ({' then '.join(runs[name]) or 'no outcome'}){detail}")
            annotations.append(f"::error title=Test failed::{name}{detail}")
        lines.append("")
    if retried:
        lines += ["### Passed only on a retry (flaky)", ""]
        for name in retried:
            detail = " then ".join(runs[name])
            if name in first_runs:
                detail += f"; failed first: {', '.join(first_functions(name)) or 'no function recorded (crash or timeout?)'}"
            lines.append(f"- `{name}`: {detail}")
            annotations.append(f"::warning title=Passed on retry::{name} ({detail})")
        lines.append("")
    budgets = missed_budgets(files)
    if budgets:
        lines += ["### Timing budgets missed (advisory on this runner)", ""]
        for name, detail in budgets:
            lines.append(f"- `{name}`: {detail}")
            annotations.append(f"::warning title=Timing budget missed::{name}: {detail}")
        lines.append("")
    if state:
        rows = opt_in_status(build_dir, state)
        lines += ["### Required opt-in tests", "", opt_in_line(rows), ""]
        for item, status, reason in rows:
            detail = f"{status}{f' ({reason})' if reason else ''}"
            lines.append(f"- `{item.test}` {item.function}: {detail}")
            if status == SKIPPED:
                annotations.append(f"::error title=Required opt-in test skipped::{item.test} {item.function}: {detail}")
        lines.append("")
    skips = skipped_functions(files)
    if skips:
        lines += [f"<details><summary>{len(skips)} test functions or data rows skipped</summary>", ""]
        lines += [f"- `{name}` {function}: {reason}" for name, function, reason in skips]
        lines += ["", "</details>", ""]
    return lines, annotations


# ---- Run

def extended(path):
    """An absolute path that Windows accepts beyond 260 characters."""
    path = os.path.abspath(path)
    return "\\\\?\\" + path if os.name == "nt" and not path.startswith("\\\\") else path


def is_link(info):
    """True for a symbolic link, a junction and any other reparse point."""
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, "st_file_attributes", 0) & 0x400)


def remove_tree(path):
    """Delete a folder without following links or junctions, which are removed themselves. Read-only files go too."""
    def forced(action, target):
        try:
            action(target)
        except PermissionError:
            os.chmod(target, stat.S_IRWXU)
            action(target)

    def clear(folder):
        if os.name != "nt":
            os.chmod(folder, stat.S_IRWXU)
        for name in os.listdir(folder):
            child = os.path.join(folder, name)
            info = os.lstat(child)
            if is_link(info):  # never chmod here: that would change the target
                (os.rmdir if getattr(info, "st_file_attributes", 0) & 0x10 else os.unlink)(child)
            elif stat.S_ISDIR(info.st_mode):
                clear(child)
            else:
                forced(os.unlink, child)
        forced(os.rmdir, folder)

    path = extended(path)
    if is_link(os.lstat(path)):
        raise OSError(f"{path} is a link or junction, not a folder of this run")
    clear(path)


class TemporaryFolder:
    """A new folder for one run, outside the checkout. Only a folder that this object created is deleted."""

    def __init__(self, checkout):
        # Resolved, so that the path deleted later is the path created now even if a parent is a link.
        base, root = os.path.realpath(tempfile.gettempdir()), os.path.realpath(checkout)
        if os.path.normcase(os.path.join(base, "")).startswith(os.path.normcase(os.path.join(root, ""))):
            raise SystemExit(f"The temporary folder {base} is inside the checkout. Set TEMP to a folder outside it.")
        # Short, because tests nest deep folders in it. mkdir fails if the name exists, so an existing folder is never
        # taken over. tempfile.mkdtemp isn't used: it gives the folder special permissions on Windows.
        self.path = os.path.join(base, "glt-" + secrets.token_hex(4))
        os.mkdir(self.path, 0o777 if os.name == "nt" else 0o700)
        self.created = os.lstat(self.path)

    def delete(self, seconds=10):
        """Return True when it is gone. A program that still holds a file open gets a few seconds to end."""
        deadline = time.monotonic() + seconds
        while True:
            try:
                now = os.lstat(self.path)
            except FileNotFoundError:
                return True
            if (now.st_dev, now.st_ino) != (self.created.st_dev, self.created.st_ino):
                print(f"WARNING: {self.path} is no longer the folder this run created; it was left alone.", flush=True)
                return False
            try:
                remove_tree(self.path)
                return True
            except OSError as problem:
                if time.monotonic() > deadline:
                    print(f"WARNING: could not delete this run's temporary folder {self.path}: {problem}", flush=True)
                    return False
            time.sleep(0.25)


def listed_tests(ctest, arguments):
    """Map test name -> its command, for the tests that these ctest arguments select."""
    output = subprocess.run([*ctest, *arguments, "--show-only=json-v1"], check=True, stdout=subprocess.PIPE).stdout
    return {test["name"]: test.get("command", []) for test in json.loads(output.decode("utf-8", errors="replace"))["tests"]}


def result_file(command, build_dir):
    """The file in `-o <file>,txt`, relative to the build directory, or None."""
    for option, value in zip(command, command[1:]):
        name, comma, kind = value.rpartition(",")
        if option == "-o" and comma and kind == "txt" and name != "-":
            try:
                return Path(name).resolve().relative_to(build_dir).as_posix()
            except ValueError:
                return None
    return None


def split_junit(arguments):
    """(arguments without --output-junit, its file or None)."""
    rest, junit, index = [], None, 0
    while index < len(arguments):
        if arguments[index] == "--output-junit" and index + 1 < len(arguments):
            junit, index = arguments[index + 1], index + 1
        else:
            rest.append(arguments[index])
        index += 1
    return rest, junit


def clear_test_homes(build_dir, tests):
    """Empty the tests' settings and cache folders (cmake/TestLabels.cmake creates one per test)."""
    home = build_dir / "test-home"
    for test in tests:
        folder = home / test
        if folder.parent == home and folder.is_dir():
            remove_tree(folder)
            (folder / "config").mkdir(parents=True)


def run(options, arguments):
    build_dir = Path(options.build_dir).resolve()
    program = shutil.which("ctest")
    if not program:
        raise SystemExit("ctest is not on the PATH.")
    ctest = [program, "--test-dir", str(build_dir)] + (["-C", options.config] if options.config else [])
    arguments, junit = split_junit(arguments)
    registered, selected = listed_tests(ctest, []), listed_tests(ctest, arguments)
    results = {test: result_file(command, build_dir) for test, command in selected.items()}
    results = {test: path for test, path in results.items() if path}

    # Nothing of an earlier run may count for this one.
    logs, state_dir = build_dir / "Testing" / "Temporary", run_folder(build_dir)
    if state_dir.exists():
        remove_tree(state_dir)
    state_dir.mkdir(parents=True)
    stale = [build_dir / path for path in results.values()] + [logs / "LastTest.log"]
    if "--rerun-failed" not in arguments:
        stale.append(logs / "LastTestsFailed.log")
    for path in stale:
        if path.exists():
            path.unlink()
    clear_test_homes(build_dir, selected)
    state = {"opt_in": options.opt_in, "registered": sorted(registered), "selected": sorted(selected), "results": results,
             "variables": sorted({item.variable for item in REQUIRED_OPT_IN if os.environ.get(item.variable)})}
    (state_dir / "run.json").write_text(json.dumps(state, indent=1), encoding="utf-8")

    temporary = TemporaryFolder(Path(__file__).parents[2])
    print(f"Temporary folder of this run: {temporary.path}", flush=True)
    environment = {**os.environ, **dict.fromkeys(("TEMP", "TMP", "TMPDIR"), temporary.path)}

    def start(extra, junit_file):
        output = ["--output-junit", junit_file] if junit_file else []
        return subprocess.run([*ctest, *arguments, *extra, *output], env=environment).returncode

    try:
        code = start([], junit)
        failed = failed_list(logs)
        if code and failed and options.retry_failed:
            first = state_dir / "attempt-1"
            first.mkdir()
            for path in [logs / "LastTest.log", logs / "LastTestsFailed.log"]:
                if path.exists():
                    shutil.copy2(path, first / path.name)
            for path in {build_dir / results[test] for test in failed if test in results}:
                if path.exists():  # moved, so a retry that never starts can't show these results as its own
                    shutil.move(str(path), str(first / path.name))
            clear_test_homes(build_dir, failed)
            print(f"\nRetrying {len(failed)} failed: {', '.join(failed)}", flush=True)
            name, extension = os.path.splitext(junit or "")
            code = start([] if "--rerun-failed" in arguments else ["--rerun-failed"], junit and f"{name}-retry{extension}")
    finally:
        temporary.delete()

    print("\n" + "\n".join(report(build_dir, options.title)[0]), flush=True)
    missing = [row for row in opt_in_status(build_dir, state) if row[1] == SKIPPED]
    if missing:
        print("ERROR: a required opt-in test did not run:", flush=True)
        for item, _, reason in missing:
            print(f"  {item.test} {item.function}: {reason}", flush=True)
        code = code or 1
    return code


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    for stream in (sys.stdout, sys.stderr):  # a test name or message may not fit the console's code page
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="backslashreplace")
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--title", default="Tests")
    if argv[:1] == ["run"]:
        parser.add_argument("--config", help="ctest -C, for a multi-config build")
        parser.add_argument("--retry-failed", action="store_true")
        parser.add_argument("--opt-in", choices=("auto", "require"), default="auto")
        at = argv.index("--") if "--" in argv else len(argv)
        return run(parser.parse_args(argv[1:at]), argv[at + 1:])
    args = parser.parse_args(argv)
    lines, annotations = report(args.build_dir, args.title)
    for annotation in annotations:
        print(annotation)
    text = "\n".join(lines) + "\n"
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as handle:
            handle.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
