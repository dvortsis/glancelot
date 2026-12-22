#!/usr/bin/env python3
"""Summarise one CTest run for CI (audit F-017, F-018).

Reads <build>/Testing/Temporary/LastTest.log, which records every attempt of every test (CTest's JUnit output keeps
only the last one), and the QTest result files (*-results.txt) that the test commands write. Reports:

- failing tests, with the QTest functions that failed (FAIL! lines), as ::error:: annotations;
- tests ctest could not start, which appear only in LastTestsFailed.log;
- timing budgets missed under GLANCELOT_BUDGET_ADVISORY=1 (tests/budget_assert.hpp), as ::warning:: annotations;
- tests that passed only on a retry (--repeat until-pass), as ::warning:: annotations, so a flake is visible
  instead of hidden by the retry.

Markdown goes to $GITHUB_STEP_SUMMARY when set, otherwise to stdout. The exit code is always 0: ctest's own exit
code decides the job. Usage: python scripts/ci/ctest_report.py --build-dir build --title "Windows viewer"
"""
import argparse
import os
import re
import sys
from pathlib import Path

ATTEMPT = re.compile(r"^\d+/\d+ Testing: (?P<name>\S+)\s*$")
OUTCOME = re.compile(r"^Test (?P<result>Passed|Failed)\.\s*$")
BUDGET = re.compile(r"BUDGET-ADVISORY (?P<detail>.+)$")
QTEST_FAIL = re.compile(r"^FAIL!\s*:\s*(?P<function>\S+)")


def attempts(log_text):
    """Map test name -> list of outcomes ('Passed'/'Failed') in attempt order."""
    result, current = {}, None
    for line in log_text.splitlines():
        start = ATTEMPT.match(line)
        if start:
            current = start.group("name")
            result.setdefault(current, [])
            continue
        outcome = OUTCOME.match(line)
        if outcome and current is not None:
            result[current].append(outcome.group("result"))
            current = None
    return result


def failed_functions(build_dir):
    """Map result-file stem -> failing QTest functions, from every *-results.txt under the build directory."""
    found = {}
    for path in sorted(Path(build_dir).rglob("*-results.txt")):
        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        names = [m.group("function") for m in map(QTEST_FAIL.match, text.splitlines()) if m]
        if names:
            found[path.name[: -len("-results.txt")]] = sorted(set(names))
    return found


def missed_budgets(build_dir):
    """(result-file stem, detail) for every advisory budget miss."""
    found = []
    for path in sorted(Path(build_dir).rglob("*-results.txt")):
        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        found += [(path.name[: -len("-results.txt")], m.group("detail").strip())
                  for m in map(BUDGET.search, text.splitlines()) if m]
    return found


def not_started(build_dir, runs):
    """Failed tests with no attempt in LastTest.log, such as a missing executable. Lines are '<number>:<name>'."""
    path = Path(build_dir) / "Testing" / "Temporary" / "LastTestsFailed.log"
    if not path.exists():
        return []
    names = {line.partition(":")[2].strip() for line in path.read_text(encoding="utf-8", errors="replace").splitlines()}
    return sorted(name for name in names if name and name not in runs)


def functions_for(test, functions):
    # Result files are named after the test, with '_' or '-' between words.
    key = test.replace("_", "-")
    return next((v for k, v in functions.items() if k.replace("_", "-") == key), [])


def report(build_dir, title):
    log = Path(build_dir) / "Testing" / "Temporary" / "LastTest.log"
    if not log.exists():
        return [f"## {title}", "", f"No `{log.as_posix()}`: ctest did not run."], []
    runs = attempts(log.read_text(encoding="utf-8", errors="replace"))
    runs.update({name: [] for name in not_started(build_dir, runs)})
    functions = failed_functions(build_dir)
    failed = sorted(name for name, outcomes in runs.items() if not outcomes or outcomes[-1] != "Passed")
    retried = sorted(name for name, outcomes in runs.items()
                     if len(outcomes) > 1 and outcomes[-1] == "Passed")
    lines = [f"## {title}", "", f"{len(runs)} tests, {len(failed)} failed, {len(retried)} passed only on a retry.", ""]
    annotations = []
    if failed:
        lines += ["### Failed", ""]
        for name in failed:
            names = functions_for(name, functions)
            detail = f": {', '.join(names)}" if names else ""
            lines.append(f"- `{name}` ({len(runs[name])} attempts){detail}")
            annotations.append(f"::error title=Test failed::{name}{detail}")
        lines.append("")
    if retried:
        lines += ["### Passed only on a retry (flaky)", ""]
        for name in retried:
            lines.append(f"- `{name}`: {' then '.join(runs[name])}")
            annotations.append(f"::warning title=Passed on retry::{name} ({' then '.join(runs[name])})")
        lines.append("")
    budgets = missed_budgets(build_dir)
    if budgets:
        lines += ["### Timing budgets missed (advisory on this runner)", ""]
        for name, detail in budgets:
            lines.append(f"- `{name}`: {detail}")
            annotations.append(f"::warning title=Timing budget missed::{name}: {detail}")
        lines.append("")
    return lines, annotations


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--title", default="Tests")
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
