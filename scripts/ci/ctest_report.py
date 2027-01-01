#!/usr/bin/env python3
"""Run a CTest suite so that it depends on no earlier run, and report it (audit F-017, F-018, F-108, F-110).

Run the suite (scripts/build.ps1 -Test and the viewer jobs of .github/workflows/build.yml):

    python scripts/ci/ctest_report.py run --build-dir build [--config Release] [--jobs 3]
        [--retry-failed] [--opt-in auto|require] -- --output-on-failure [other ctest arguments]

- Up to --jobs tests run at a time, the long ones first. The tests that measure time run alone, one by one, after all
  others. cmake/TestLabels.cmake sets that order, and the locks that keep some tests apart.
- TEMP, TMP and TMPDIR name a new folder outside the checkout. This run creates it and deletes it afterwards;
  nothing else in the temporary folder is ever deleted.
- The selected tests' old result files and their folders under <build>/test-home (cmake/TestLabels.cmake) are cleared.
  A folder is deleted only if it has the marker file that this script or cmake/TestLabels.cmake wrote, and only if no
  link or junction lies between it and the build directory. Otherwise the run fails.
  This protects against links, mix-ups and parallel runs, not against a program that attacks the PC on purpose.
  On Linux, a file system mounted inside such a folder is emptied too; nothing in this project mounts one there.
- --retry-failed: failed tests run once more, one at a time, in a second ctest. The first attempt's result files and logs are kept in
  <build>/Testing/run/attempt-1, so the report can name the function that failed first.
- Every selected test must have started in the first attempt, and every test that passed must have a complete QTest
  result file that agrees, or be in NO_QTEST. Otherwise, or if no test is selected, the run fails.
- --opt-in: a test in REQUIRED_OPT_IN that skipped fails the run if the variable it needs is set. With auto (the
  default) it is only named when the variable isn't set; with require (the hosted Windows viewer job) that fails too.
- The exit code is ctest's (of the retry, if there was one), or 1 when only one of these checks failed.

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
import contextlib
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
from collections import Counter, namedtuple
from pathlib import Path

ATTEMPT = re.compile(r"^\d+/\d+ Testing: (?P<name>\S+)\s*$")
OUTCOME = re.compile(r"^Test (?P<result>Passed|Failed)\.\s*$")
BUDGET = re.compile(r"BUDGET-ADVISORY (?P<detail>.+)$")
QTEST_FAIL = re.compile(r"^FAIL!\s*:\s*(?P<function>[^\s(]+\([^)]*\)|\S+)")
QTEST_SKIP = re.compile(r"^SKIP\s*:\s*(?P<function>[^\s(]+\([^)]*\))\s*(?P<reason>.*)$")
QTEST_TOTALS = re.compile(r"^Totals: \d+ passed, (\d+) failed, ", re.M)  # the last thing a QTest program writes
SUFFIX = "-results.txt"
NOT_RUN = "Not run"
MARKER = ".glancelot-test-run"  # cmake/TestLabels.cmake writes it too
TESTS_FAILED = 8  # ctest's exit code when it ran to the end and tests failed
JOBS = 3  # tests at a time on a gate machine, which has 8 threads; the hosted jobs in build.yml name their own number

# Tests without a QTest result file: only their exit code counts. Every other test needs `-o <build>/<name>-results.txt,txt`.
NO_QTEST = {"build_hardening", "build_hardening_tool", "contract_headers", "directory_listing", "docker_build_args",
            "docker_start", "file_operations", "image_plugin_list", "navigation", "packaging_checks", "perf_trace",
            "provenance_configure", "qt_sources", "recovery_process", "selection_export"}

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
        registered = item.test in state["registered"]  # a core-only build doesn't have these tests
        expected = state["opt_in"] == "require" or (registered and item.variable in state["variables"])
        relative = state["results"].get(item.test)
        lines = [line for line in (read(Path(build_dir) / relative) if relative else "").splitlines()
                 if re.match(r"^(PASS|FAIL!|SKIP)\s*:\s*" + re.escape(item.function) + r"\(", line)]
        skip = next((QTEST_SKIP.match(line) for line in lines if line.startswith("SKIP")), None)
        if registered and item.test not in state["selected"]:
            rows.append((item, NOT_SELECTED, "the ctest arguments leave it out"))
        elif lines and not skip:
            rows.append((item, RAN, ""))
        elif expected:
            reason = (skip.group("reason").strip() if skip else "no result was recorded" if registered
                      else f"{item.test} is not in this build")
            is_set = "set" if item.variable in state["variables"] else "not set"
            rows.append((item, SKIPPED, f"{reason} [{item.variable} is {is_set}]"))
        else:
            why = f"{item.variable} is not set" if registered else f"{item.test} is not in this build"
            rows.append((item, NOT_HERE, f"covered by the hosted viewer job; {why}"))
    return rows


def opt_in_line(rows):
    count = {status: sum(row[1] == status for row in rows) for status in (RAN, SKIPPED, NOT_HERE, NOT_SELECTED)}
    line = f"required opt-in tests: {count[RAN]} ran, {count[SKIPPED]} skipped"
    return line + "".join(f", {count[status]} {status}" for status in (NOT_HERE, NOT_SELECTED) if count[status])


def run_problems(build_dir, state):
    """Reasons why a run proves less than its exit code says: tests that never started, or passed without proof."""
    build_dir = Path(build_dir)
    last_dir, first_dir = build_dir / "Testing" / "Temporary", run_folder(build_dir) / "attempt-1"
    last = folder_attempts(last_dir)
    first = folder_attempts(first_dir) if first_dir.is_dir() else last
    if not state["expected"]:
        return ["no tests were found"]
    problems = []
    for name, count in sorted(state["expected"].items()):
        if sum(outcome != NOT_RUN for outcome in first.get(name, [])) < count:
            problems.append(f"{name} was selected but never started" + (" in the first attempt" if first is not last else ""))
        elif (last.get(name) or first[name])[-1] == "Passed" and name not in NO_QTEST:
            file = state["results"].get(name)
            totals = QTEST_TOTALS.findall(read(build_dir / file)) if file else []
            if not file:
                problems.append(f"{name} has no QTest result file and is not in NO_QTEST in scripts/ci/ctest_report.py")
            elif not totals:
                problems.append(f"{name} passed but {file} has no Totals line, so it did not run to its end")
            elif (int(totals[-1]) > 0) != (name in state["will_fail"]):
                problems.append(f"{name} passed but {file} counts {totals[-1]} failed")
    return problems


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
    for name in state.get("disabled", []):
        runs.pop(name, None)
    by_stem = {} if state else failed_functions(build_dir)

    def last_functions(name):
        return failures_in(read(known[name])) if name in known else functions_for(name, by_stem)

    def first_functions(name):
        return failures_in(read(first_dir / known[name].name)) if name in known and name in first_runs else []

    failed = sorted(name for name, outcomes in runs.items() if not outcomes or outcomes[-1] != "Passed")
    retried = sorted(name for name, outcomes in runs.items() if len(outcomes) > 1 and outcomes[-1] == "Passed")
    skips = skipped_functions(files)
    lines = [f"## {title}", "",
             f"{len(runs)} tests, {len(failed)} failed, {len(retried)} passed only on a retry, {len(skips)} skips.", ""]
    annotations = []
    problems = run_problems(build_dir, state) if state else []
    if "jobs" in state:
        left_out = len(state["registered"]) - len(state["selected"])
        lines += [f"Up to {state['jobs']} at a time, then {len(state['alone'])} alone."
                  + (f" The ctest arguments leave out {left_out} of {len(state['registered'])} registered tests." if left_out
                     else ""), ""]
    if problems:
        lines += ["### Not proven by this run", ""] + [f"- {problem}" for problem in problems] + [""]
        annotations += [f"::error title=Test not run::{problem}" for problem in problems]
    if state.get("disabled"):
        lines += [f"Disabled in CMake: {', '.join(state['disabled'])}.", ""]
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
    if skips:
        lines += [f"<details><summary>{len(skips)} test functions or data rows skipped</summary>", ""]
        lines += [f"- `{name}` {function}: {reason}" for name, function, reason in skips]
        lines += ["", "</details>", ""]
    return lines, annotations


# ---- Run

def extended(path):
    """On Windows, an absolute path that may be longer than 260 characters. Elsewhere the path itself."""
    if os.name != "nt":
        return path
    path = os.path.abspath(path)
    return path if path.startswith("\\\\") else "\\\\?\\" + path


def is_link(info):
    """True for a symbolic link, a junction and any other reparse point."""
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, "st_file_attributes", 0) & 0x400)


class Refused(Exception):
    """Something that this run may not delete. The run fails."""


@contextlib.contextmanager
def working_in(build_dir):
    """Delete by paths relative to the build directory. As the working directory, neither it nor a folder above it can be
    renamed on Windows; elsewhere the relative paths stay in this folder even if its name goes to another one."""
    with contextlib.chdir(build_dir):
        if os.path.normcase(os.path.realpath(".")) != os.path.normcase(build_dir):
            raise Refused(f"{build_dir} was replaced")
        yield


def check_inside(path):
    """Refuse a path that leaves the working directory, or that has a link or junction anywhere below it."""
    if path.anchor or ".." in path.parts:
        raise Refused(f"{path} is not inside the build directory")
    for step in [*reversed(path.parents), path][1:]:
        try:
            info = os.lstat(extended(step))
        except FileNotFoundError:
            break
        if is_link(info):
            raise Refused(f"{step} is a link or junction")


def check_owned(folder):
    """Refuse a folder that this script or cmake/TestLabels.cmake didn't make. A missing folder is fine."""
    check_inside(folder)
    if os.path.lexists(folder) and not (folder / MARKER).is_file():
        raise Refused(f"{folder} has no {MARKER} file, so it may not be from a test run. Look at it, delete it by hand "
                      "and run CMake again")


def make_owned(folder):
    folder.mkdir(parents=True)
    (folder / MARKER).write_text("Made for a test run. The next run deletes this folder.\n", encoding="utf-8")


def remove_tree(path):
    """Delete a folder, read-only files included. shutil.rmtree refuses a link or junction, and removes one inside the
    folder without following it."""
    def forced(action, target, problem):
        if action not in (os.unlink, os.rmdir) or not isinstance(problem, PermissionError):
            raise problem
        if os.name == "nt":
            if is_link(os.lstat(target)):
                raise problem
            os.chmod(target, stat.S_IRWXU)
        elif os.path.normpath(target) == os.path.normpath(path):
            raise problem  # its parent isn't ours
        else:
            os.chmod(os.path.dirname(target), stat.S_IRWXU)
        action(target)

    shutil.rmtree(extended(path), onexc=forced)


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
    """[(name, command, {property: value} where it is set)] for the tests that these ctest arguments select."""
    output = subprocess.run([*ctest, *arguments, "--show-only=json-v1"], check=True, stdout=subprocess.PIPE).stdout
    return [(test["name"], test.get("command", []),
             {item["name"]: item["value"] for item in test.get("properties", []) if item["value"]})
            for test in json.loads(output.decode("utf-8", errors="replace"))["tests"]]


def result_file(command, *build_dirs):
    """The file in `-o <file>,txt`, relative to the build directory (given in one or more spellings), or None."""
    for option, value in zip(command, command[1:]):
        name, comma, kind = value.rpartition(",")
        if option == "-o" and comma and kind == "txt" and name != "-":
            # As written first: resolving it would hide a link on the way, which check_inside must see.
            for path in (Path(os.path.abspath(name)), Path(os.path.realpath(name))):
                for build_dir in build_dirs:
                    try:
                        return path.relative_to(build_dir).as_posix()
                    except ValueError:
                        pass
            raise Refused(f"the result file {name} is outside the build directory")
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


def test_homes(build_dir, tests):
    """The tests' settings and cache folders that exist (cmake/TestLabels.cmake creates one per test)."""
    return [Path("test-home", test) for test in tests if os.path.lexists(build_dir / "test-home" / test)]


def rename(old, new, seconds=5):
    """Rename a folder. On Windows that fails while a program has something in it open, so it gets a few seconds."""
    deadline = time.monotonic() + seconds
    while True:
        try:
            return os.rename(old, new)
        except OSError as problem:
            if time.monotonic() > deadline:
                raise Refused(f"{old} could not be renamed to {new}: {problem}") from problem
        time.sleep(0.25)


def set_aside(folder):
    """Give a folder of the build directory a new name that nobody else knows, and return it. A link is renamed itself."""
    aside = folder.with_name(f"{folder.name}.deleting-{secrets.token_hex(8)}")
    rename(folder, aside)
    return aside


def clear(build_dir, homes, files, folders=()):
    """Empty the test homes and delete the files and folders, all given relative to the build directory.

    Everything is checked first. A folder could still be swapped for a link after that, so `test-home` and `Testing` are
    renamed, checked again under the new name, and only then is anything in them deleted.
    """
    with working_in(build_dir):
        for folder in [*homes, *folders]:
            check_owned(folder)
        for path in files:
            check_inside(path)
            if len(path.parts) > 1 and path.parts[0] != "Testing":
                raise Refused(f"the result file {path} is not directly in the build directory")
        for top in (Path("test-home"), Path("Testing")):
            groups = [[path.relative_to(top) for path in group if top in path.parents] for group in (homes, folders, files)]
            if not any(groups) or not os.path.lexists(top):
                continue
            aside = set_aside(top)
            homes_in, folders_in, files_in = ([aside / path for path in group] for group in groups)
            for folder in homes_in + folders_in:
                check_owned(folder)
            for path in files_in:
                check_inside(path)
            for folder in homes_in + folders_in:
                if folder.exists():
                    remove_tree(folder)
            for folder in homes_in:
                make_owned(folder)
                (folder / "config").mkdir()
            for path in files_in:
                path.unlink(missing_ok=True)
            rename(aside, top)
        for path in files:
            if len(path.parts) == 1:  # unlink removes a link itself
                path.unlink(missing_ok=True)


def at_least_one(text):
    if int(text) < 1:
        raise ValueError
    return int(text)


def run(options, arguments):
    if any(argument.startswith(("-j", "--parallel")) for argument in arguments):
        raise SystemExit("Give the number of tests at a time with --jobs, before the --.")
    build_dir = Path(options.build_dir).resolve()
    program = shutil.which("ctest")
    if not program:
        raise SystemExit("ctest is not on the PATH.")
    ctest = [program, "--test-dir", str(build_dir)] + (["-C", options.config] if options.config else [])
    arguments, junit = split_junit(arguments)
    # Before the first ctest, because even listing the tests rewrites LastTest.log.
    logs, state_dir = build_dir / "Testing" / "Temporary", run_folder(build_dir)
    log_files = [Path("Testing", "Temporary", name) for name in ("LastTest.log", "LastTestsFailed.log")]
    costs = Path("Testing", "Temporary", "CTestCostData.txt")  # lets ctest start the last run's failures first
    with working_in(build_dir):
        for path in (*log_files, costs, run_folder("."), Path("test-home")):
            check_inside(path)
    registered = [name for name, _, _ in listed_tests(ctest, [])]
    selection = listed_tests(ctest, arguments)
    selected = sorted({name for name, _, _ in selection})
    results = {name: result_file(command, build_dir, Path(os.path.abspath(options.build_dir))) for name, command, _ in selection}
    results = {name: path for name, path in results.items() if path}
    alone = {name for name, _, properties in selection if "RUN_SERIAL" in properties}
    beside = {name for name, _, properties in selection if "budget" in properties.get("LABELS", [])} - alone
    if beside:
        raise SystemExit(f"These tests measure time but may run beside others: {', '.join(sorted(beside))}. "
                         "Run CMake again: cmake/TestLabels.cmake sets RUN_SERIAL for the label budget.")

    # Nothing of an earlier run may count for this one.
    stale = [Path(path) for path in results.values()] + log_files[: 1 if "--rerun-failed" in arguments else 2] + [costs]
    clear(build_dir, test_homes(build_dir, selected), stale, [run_folder(".")])
    make_owned(state_dir)
    state = {"opt_in": options.opt_in, "registered": sorted(set(registered)), "selected": selected, "results": results,
             "jobs": options.jobs, "alone": sorted(alone),
             "expected": Counter(name for name, _, properties in selection if "DISABLED" not in properties),
             "disabled": sorted({name for name, _, properties in selection if "DISABLED" in properties}),
             "will_fail": sorted({name for name, _, properties in selection if "WILL_FAIL" in properties}),
             "variables": sorted({item.variable for item in REQUIRED_OPT_IN if os.environ.get(item.variable)})}
    (state_dir / "run.json").write_text(json.dumps(state, indent=1), encoding="utf-8")

    temporary = TemporaryFolder(Path(__file__).parents[2])
    print(f"Temporary folder of this run: {temporary.path}", flush=True)
    environment = {**os.environ, **dict.fromkeys(("TEMP", "TMP", "TMPDIR"), temporary.path)}

    def start(jobs, extra, junit_file):
        output = ["--output-junit", junit_file] if junit_file else []
        return subprocess.run([*ctest, *arguments, f"-j{jobs}", *extra, *output], env=environment).returncode

    try:
        code = start(options.jobs, [], junit)
        failed = failed_list(logs)
        if code == TESTS_FAILED and failed and options.retry_failed:  # any other code: ctest itself went wrong
            first = state_dir / "attempt-1"
            first.mkdir()
            old = sorted({Path(results[test]) for test in failed if test in results})
            for path in log_files + old:
                if (build_dir / path).exists():
                    shutil.copy2(build_dir / path, first / path.name)
            # The copies stay; the originals go, so a retry that writes nothing can't show these results as its own.
            clear(build_dir, test_homes(build_dir, failed), old)
            print(f"\nRetrying {len(failed)} failed: {', '.join(failed)}", flush=True)
            name, extension = os.path.splitext(junit or "")
            code = start(1, [] if "--rerun-failed" in arguments else ["--rerun-failed"],
                         junit and f"{name}-retry{extension}")
    finally:
        temporary.delete()

    print("\n" + "\n".join(report(build_dir, options.title)[0]), flush=True)
    if any(name in state["expected"] and outcomes[-1:] != ["Passed"] for name, outcomes in folder_attempts(logs).items()):
        code = code or 1  # whatever ctest says, the report counts a failed test
    problems = run_problems(build_dir, state)
    if problems:
        print("ERROR: this run does not prove what it should:", *problems, sep="\n  ", flush=True)
        code = code or 1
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
        parser.add_argument("--jobs", type=at_least_one, default=JOBS, help="tests at a time (default: %(default)s)")
        parser.add_argument("--retry-failed", action="store_true")
        parser.add_argument("--opt-in", choices=("auto", "require"), default="auto")
        at = argv.index("--") if "--" in argv else len(argv)
        options = parser.parse_args(argv[1:at])
        try:
            return run(options, argv[at + 1:])
        except Refused as reason:
            print(f"ERROR: refused to delete old test files in {options.build_dir}: {reason}.", flush=True)
            return 1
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
