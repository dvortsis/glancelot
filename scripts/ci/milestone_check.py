#!/usr/bin/env python3
"""Compare the milestone records with docs/REQUIREMENTS.md (audit F-104).

A record is docs/milestones/MILESTONE-<M2.1|M3|M4|1.0>.md. Its status lines are table rows that start with one
requirement ID, then the clause, the status and the evidence:

    | UX-03 | Core tree | verified | `tests/folder_tree_tests.cpp`: `lazyListingExpandsOneLevelAtATime` |

A requirement row needs a line in the record of every milestone its phase names. Ranges count for each milestone in
them. M0 to M2 have no record of their own, so they are due in M3's; M5 and M6 are due in the 1.0 record. Rows whose
phase names only 1.x or E1 to E3 need none. In the evidence, a name in backticks that contains a slash is a path.

Prints one line for each problem, and nothing when there is none:

- a requirement with no status line in a record where it is due, or with two in the same record;
- a verified line without a path, and any evidence path that Git does not track (compared with exact case);
- a status other than verified, partial or unverified, an unknown requirement ID, a phase that cannot be read.

Exit code 1 if anything was printed. Without --through every record is checked, so the output is not empty until the
1.0 record exists. Usage: python scripts/ci/milestone_check.py --through M3
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

RECORDS = ["M2.1", "M3", "M4", "1.0"]
STATUSES = {"verified", "partial", "unverified"}
ID = re.compile(r"^\|\s*([A-Z]+-\d+)\s*\|")
MILESTONE = re.compile(r"\bM(\d)(\.\d)?(?:\s*[-\u2013]\s*M(\d))?|\b(1\.0)\b")
LATER = re.compile(r"\b(?:1\.x|E[123])\b")
CODE = re.compile(r"`([^`]+)`")


def rows(text):
    """(ID, cells) for every table row that starts with a requirement ID."""
    return [(m.group(1), [c.strip() for c in line.strip().strip("|").split("|")])
            for line in text.splitlines() if (m := ID.match(line))]


def due_in(phase):
    """The records a phase cell names, or None if the cell cannot be read. An empty set means 1.x or E1 to E3 only."""
    due = set()
    for start, minor, end, release in MILESTONE.findall(phase):
        if release:
            due.add("1.0")
        elif minor:
            due.add(f"M{start}{minor}")
        else:
            for number in range(int(start), int(end or start) + 1):
                due.add("M3" if number <= 3 else "M4" if number == 4 else "1.0")
    if not due <= set(RECORDS) or (not due and not LATER.search(phase)):
        return None
    return due


def check(requirements, records, tracked, through="1.0"):
    """List of problems. `records` maps a record name to its text (missing records are left out)."""
    problems, due = [], {}
    for name, cells in rows(requirements):
        due[name] = due_in(cells[2]) if len(cells) == 4 else None
        if due[name] is None:
            problems.append(f"REQUIREMENTS.md: {name}: the phase cannot be read")
    if not due:
        problems.append("REQUIREMENTS.md: no requirement rows found")
    for record in RECORDS[: RECORDS.index(through) + 1]:
        where, seen = f"MILESTONE-{record}.md", set()
        for name, cells in rows(records.get(record, "")):
            if name not in due:
                problems.append(f"{where}: {name}: not in REQUIREMENTS.md")
            if name in seen:
                problems.append(f"{where}: {name}: more than one status line")
            seen.add(name)
            if len(cells) != 4 or cells[2] not in STATUSES:
                problems.append(f"{where}: {name}: needs four cells with verified, partial or unverified in the third")
                continue
            paths = [code for code in CODE.findall(cells[3]) if "/" in code]
            if cells[2] == "verified" and not paths:
                problems.append(f"{where}: {name}: verified without an evidence path")
            problems += [f"{where}: {name}: evidence path does not exist: {p}" for p in paths if p not in tracked]
        problems += [f"{where}: {name}: no status line" for name in due if record in (due[name] or ()) and name not in seen]
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--through", choices=RECORDS, default="1.0", help="last milestone record to check")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    args = parser.parse_args()
    tracked = set(subprocess.run(["git", "-C", str(args.root), "ls-files", "-z"], check=True, capture_output=True)
                  .stdout.decode("utf-8").split("\0"))
    records = {}
    for record in RECORDS:
        path = args.root / "docs" / "milestones" / f"MILESTONE-{record}.md"
        if path.is_file():
            records[record] = path.read_text(encoding="utf-8")
    problems = check((args.root / "docs" / "REQUIREMENTS.md").read_text(encoding="utf-8"), records, tracked, args.through)
    for problem in problems:
        print(problem)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
